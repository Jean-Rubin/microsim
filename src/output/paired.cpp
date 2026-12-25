#include "microsim/output/paired.hpp"

#include "columns.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace microsim::output {

namespace detail {

template <>
struct Names<DivergenceKind> {
    static constexpr std::array values{DivergenceKind::None, DivergenceKind::AtReferenceDeparture,
                                       DivergenceKind::LegislationOnly, DivergenceKind::Other};
    static constexpr std::string_view name(DivergenceKind v) {
        switch (v) {
            case DivergenceKind::None: return "none";
            case DivergenceKind::AtReferenceDeparture: return "at_reference_departure";
            case DivergenceKind::LegislationOnly: return "legislation_only";
            case DivergenceKind::Other: return "other";
        }
        return "?";
    }
};

}  // namespace detail

namespace {

using namespace detail;
using std::chrono::years;

/// Avant toute naissance : la réforme vise tout le monde.
constexpr Date kToujours = std::chrono::sys_days{std::chrono::year{1800} / 1 / 1};

PersonId person_at(std::size_t i) {
    return PersonId{static_cast<PersonId::rep>(i)};
}

EpisodeColumns episode_columns(const Population& pop) {
    return EpisodeColumns{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                          pop.get<episodes::Wage>()};
}

Jours employment_days(const BilanAnnuel& b) {
    return b.jours_en(EpisodeState::EmploymentPrivate) + b.jours_en(EpisodeState::EmploymentFpSedentaire) +
           b.jours_en(EpisodeState::EmploymentFpActive);
}

Cents total_wage(const BilanAnnuel& b) {
    return b.salaire_de(Emploi::Prive) + b.salaire_de(Emploi::FpSedentaire) + b.salaire_de(Emploi::FpActive);
}

/// Dans le champ : vivant au 1er janvier de T0, ou né ensuite (la date de décès
/// est la borne exclusive de la vie).
bool in_scope(const std::optional<Date>& death, Date t0_start) {
    return !death || *death > t0_start;
}

/// Vivant pendant l'année qui commence le 1er janvier `jan1` (décès le jour même exclu).
bool vivant_au(const std::optional<Date>& death, Date jan1) {
    return !death || *death > jan1;
}

std::optional<Date> first_retirement(const EpisodeColumns& c, std::span<const EpisodeId> eps) {
    for (const EpisodeId e : eps) {
        if (c.state[e] == EpisodeState::Retirement) {
            return c.start[e];
        }
    }
    return std::nullopt;
}

std::optional<Date> min_date(std::optional<Date> a, std::optional<Date> b) {
    if (!a) {
        return b;
    }
    if (!b) {
        return a;
    }
    return std::min(*a, *b);
}

/// Premier jour où les épisodes diffèrent (état, salaire ou bornes), en
/// parcourant les deux carrières contiguës dans l'ordre chronologique.
std::optional<Date> first_episode_difference(const EpisodeColumns& ca, std::span<const EpisodeId> a,
                                             const EpisodeColumns& cb, std::span<const EpisodeId> b) {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t k = 0; k < n; ++k) {
        const EpisodeId x = a[k];
        const EpisodeId y = b[k];
        if (ca.start[x] != cb.start[y]) {
            return std::min(ca.start[x], cb.start[y]);
        }
        if (ca.state[x] != cb.state[y] || ca.wage[x] != cb.wage[y]) {
            return ca.start[x];
        }
        if (ca.end[x] != cb.end[y]) {
            return min_date(ca.end[x], cb.end[y]);
        }
    }
    if (a.size() > n) {
        return ca.start[a[n]];
    }
    if (b.size() > n) {
        return cb.start[b[n]];
    }
    return std::nullopt;
}

/// Premier écart des droits à réversion d'une personne : date d'effet, ou décès de
/// l'assuré pour un droit qui n'est pas ouvert.
std::optional<Date> first_reversion_difference(const Population& ra, std::span<const DroitsReversionId> a,
                                               const Population& rb, std::span<const DroitsReversionId> b) {
    using namespace droits_reversion;
    const auto row = [](const Population& pop, DroitsReversionId r) {
        return std::tuple{pop.get<droits_reversion::Regime>()[r],
                          pop.get<Origin>()[r],         pop.get<Etat>()[r],          pop.get<DateEffet>()[r],
                          pop.get<DateDefinitive>()[r], pop.get<EnfantsEus>()[r],    pop.get<DureeAssurance>()[r],
                          pop.get<BaseAmount>()[r],     pop.get<SurcoteAmount>()[r], pop.get<BaseAmountTauxPlein>()[r],
                          pop.get<MontantReduit>()[r],  pop.get<ServiAnnee>()[r],    pop.get<MajorationAmount>()[r]};
    };
    const auto date = [](const Population& pop, DroitsReversionId r) {
        const std::optional<Date> effet = pop.get<DateEffet>()[r];
        return effet ? effet : pop.get<persons::DeathDate>()[pop.get<Origin>()[r]];
    };
    std::optional<Date> d;
    for (std::size_t k = 0; k < std::max(a.size(), b.size()); ++k) {
        if (k < a.size() && k < b.size() && row(ra, a[k]) == row(rb, b[k])) {
            continue;
        }
        d = min_date(d, k < a.size() ? date(ra, a[k]) : std::nullopt);
        d = min_date(d, k < b.size() ? date(rb, b[k]) : std::nullopt);
    }
    return d;
}

/// Premier écart des droits ou des pensions d'une personne aux épisodes identiques.
std::optional<Date> first_legislation_difference(const Population& ra, std::span<const DroitsRgId> da,
                                                 std::span<const PensionId> pa, const Population& rb,
                                                 std::span<const DroitsRgId> db, std::span<const PensionId> pb) {
    std::optional<Date> d;
    const auto row = [](const Population& pop, DroitsRgId r) {
        return std::tuple{pop.get<droits_rg::Year>()[r], pop.get<droits_rg::SalairePorteAuCompte>()[r],
                          pop.get<droits_rg::TrimestresCotises>()[r], pop.get<droits_rg::TrimestresAssimiles>()[r]};
    };
    const std::size_t nd = std::min(da.size(), db.size());
    for (std::size_t k = 0; k < nd; ++k) {
        const auto x = row(ra, da[k]);
        const auto y = row(rb, db[k]);
        if (x != y) {
            d = first_day_of(std::min(std::get<0>(x), std::get<0>(y)));
            break;
        }
    }
    if (!d && da.size() != db.size()) {
        d = first_day_of(da.size() > nd ? ra.get<droits_rg::Year>()[da[nd]] : rb.get<droits_rg::Year>()[db[nd]]);
    }
    const auto pension = [](const Population& pop, PensionId r) {
        return std::tuple{pop.get<pensions::Start>()[r], pop.get<pensions::Regime>()[r], pop.get<pensions::Kind>()[r],
                          pop.get<pensions::Origin>()[r],
                          pop.get<pensions::AmountAtStart>()[r], pop.get<pensions::MonthlyAmount>()[r],
                          pop.get<pensions::BaseAmount>()[r], pop.get<pensions::SurcoteAmount>()[r],
                          pop.get<pensions::BaseAmountTauxPlein>()[r], pop.get<pensions::MinimumAmount>()[r],
                          pop.get<pensions::Points>()[r],
                          pop.get<pensions::Coefficient>()[r], pop.get<pensions::PointsMajoration>()[r],
                          pop.get<pensions::Capital>()[r], pop.get<pensions::End>()[r]};
    };
    // Date de la première pension qui n'est pas, identique, dans l'autre scénario. Comparer rang par
    // rang donnerait une date trop ancienne : une pension reculée d'un an change le rang de celles
    // qui s'ouvrent entre-temps.
    const auto absentes = [&](const Population& rx, std::span<const PensionId> x, const Population& ry,
                              std::span<const PensionId> y) {
        for (const PensionId r : x) {
            const auto ligne = pension(rx, r);
            if (std::ranges::none_of(y, [&](PensionId q) { return pension(ry, q) == ligne; })) {
                d = min_date(d, std::get<0>(ligne));
            }
        }
    };
    absentes(ra, pa, rb, pb);
    absentes(rb, pb, ra, pa);
    return d;
}

/// Premier écart des points Agirc-Arrco d'une personne : 1er janvier de l'année.
std::optional<Date> first_points_difference(const Population& ra, std::span<const DroitsAgircArrcoId> a,
                                            const Population& rb, std::span<const DroitsAgircArrcoId> b) {
    using namespace droits_agirc_arrco;
    const auto row = [](const Population& pop, DroitsAgircArrcoId r) {
        return std::tuple{pop.get<droits_agirc_arrco::Year>()[r], pop.get<PointsTranche1>()[r],
                          pop.get<PointsTranche2>()[r]};
    };
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        const auto x = row(ra, a[k]);
        const auto y = row(rb, b[k]);
        if (x != y) {
            return first_day_of(std::min(std::get<0>(x), std::get<0>(y)));
        }
    }
    if (a.size() > b.size()) {
        return first_day_of(ra.get<droits_agirc_arrco::Year>()[a[b.size()]]);
    }
    if (b.size() > a.size()) {
        return first_day_of(rb.get<droits_agirc_arrco::Year>()[b[a.size()]]);
    }
    return std::nullopt;
}

/// Premier écart des services publics d'une personne, versant compris : 1er janvier de
/// l'année.
std::optional<Date> first_services_difference(const Population& ra, std::span<const DroitsFpId> a,
                                              const Population& rb, std::span<const DroitsFpId> b) {
    using namespace droits_fp;
    const auto row = [](const Population& pop, DroitsFpId r) {
        return std::tuple{pop.get<droits_fp::Year>()[r],
                          pop.get<persons::Versant>()[pop.get<droits_fp::Person>()[r]],
                          pop.get<Traitement>()[r],
                          pop.get<JoursSedentaires>()[r],
                          pop.get<JoursActifs>()[r],
                          pop.get<droits_fp::Trimestres>()[r],
                          pop.get<droits_fp::PointsRafp>()[r]};
    };
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        const auto x = row(ra, a[k]);
        const auto y = row(rb, b[k]);
        if (x != y) {
            return first_day_of(std::min(std::get<0>(x), std::get<0>(y)));
        }
    }
    if (a.size() > b.size()) {
        return first_day_of(ra.get<droits_fp::Year>()[a[b.size()]]);
    }
    if (b.size() > a.size()) {
        return first_day_of(rb.get<droits_fp::Year>()[b[a.size()]]);
    }
    return std::nullopt;
}

/// Premier écart des allocations d'une personne : début de la période.
std::optional<Date> first_allocation_difference(const Population& ra, std::span<const AllocationId> a,
                                                const Population& rb, std::span<const AllocationId> b) {
    const auto row = [](const Population& pop, AllocationId r) {
        return std::tuple{pop.get<allocations::Start>()[r], pop.get<allocations::End>()[r],
                          pop.get<allocations::MonthlyAmount>()[r]};
    };
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        const auto x = row(ra, a[k]);
        const auto y = row(rb, b[k]);
        if (x != y) {
            return std::min(std::get<0>(x), std::get<0>(y));
        }
    }
    if (a.size() > b.size()) {
        return ra.get<allocations::Start>()[a[b.size()]];
    }
    if (b.size() > a.size()) {
        return rb.get<allocations::Start>()[b[a.size()]];
    }
    return std::nullopt;
}

/// Pension de droit propre du régime général (une au plus par personne).
std::optional<PensionId> rg_pension(const Population& pop, std::span<const PensionId> rows) {
    for (const PensionId r : rows) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            return r;
        }
    }
    return std::nullopt;
}

ColumnData nullable(ColumnData c) {
    c.valid = std::vector<std::uint8_t>{};
    return c;
}

std::vector<std::int32_t>& d32(ColumnData& c) {
    return std::get<Date32Data>(c.values).v;
}

ColumnData date_col(std::string name) {
    return ColumnData{std::move(name), Date32Data{}, {}};
}

void add_paired_keys(TableData& t, const PairedKeys& keys) {
    t.columns.push_back(ColumnData{"scenario", DictData{{}, {keys.reform}}, {}});
    t.columns.push_back(int32_col("replication"));
    t.columns.push_back(ColumnData{"reference", DictData{{}, {keys.reference}}, {}});
}

void push_paired_keys(TableData& t, const PairedKeys& keys) {
    codes(t.columns[0]).push_back(0);
    i32(t.columns[1]).push_back(static_cast<std::int32_t>(keys.replication));
    codes(t.columns[2]).push_back(0);
}

/// Valeur facultative dans une colonne nullable.
template <class T, class V>
void push_opt(ColumnData& c, std::vector<T>& values, const std::optional<V>& v, auto to_value) {
    values.push_back(v ? to_value(*v) : T{});
    c.valid.push_back(v ? 1 : 0);
}

}  // namespace

// --- Déciles de salaire de carrière ---------------------------------------------------

std::vector<std::optional<Decile>> career_deciles(const Population& pop, Year t0, Year last_year,
                                                  CareerWindow window) {
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), n);
    const EpisodeColumns cols = episode_columns(pop);
    const Date t0_start = first_day_of(t0);
    const Date horizon = first_day_of(last_year + years{1});

    struct Career {
        std::int64_t total;  // centimes de l'année de base
        std::int64_t years;  // années civiles avec au moins un jour d'emploi
        PersonId person;
    };
    std::vector<std::vector<Career>> by_generation;
    int gmin = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < n; ++i) {
        gmin = std::min(gmin, static_cast<int>(year_of(birth[person_at(i)])));
    }
    std::vector<std::optional<Decile>> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = person_at(i);
        if (!in_scope(death[p], t0_start)) {
            continue;
        }
        const Date start = add_years(birth[p], window.start_age);
        Date end = std::min(add_years(birth[p], window.end_age), horizon);
        if (death[p]) {
            end = std::min(end, *death[p]);
        }
        if (end <= start) {
            continue;
        }
        std::int64_t total = 0;
        std::int64_t worked_years = 0;
        for (Year y = year_of(start); first_day_of(y) < end; y += years{1}) {
            const Date from = std::max(start, first_day_of(y));
            const Date to = std::min(end, first_day_of(y + years{1}));
            const BilanAnnuel b = bilan(cols, groups[p], Fenetre{from, to});
            if (employment_days(b) > Jours{0}) {
                ++worked_years;
                total += total_wage(b).value();
            }
        }
        if (worked_years == 0) {
            continue;
        }
        const auto g = static_cast<std::size_t>(static_cast<int>(year_of(birth[p])) - gmin);
        if (by_generation.size() <= g) {
            by_generation.resize(g + 1);
        }
        by_generation[g].push_back(Career{total, worked_years, p});
    }
    for (auto& gen : by_generation) {
        // Ordre (total / années, PersonId), sans division : produits croisés. Bornes :
        // total < 2⁴⁰ centimes (10¹⁰ € sur une vie) et années ≤ 40, loin de 2⁶³.
        std::ranges::sort(gen, [](const Career& a, const Career& b) {
            assert(a.total < (std::int64_t{1} << 40) && b.total < (std::int64_t{1} << 40));
            const std::int64_t lhs = a.total * b.years;
            const std::int64_t rhs = b.total * a.years;
            return lhs != rhs ? lhs < rhs : a.person < b.person;
        });
        const auto count = static_cast<std::int64_t>(gen.size());
        for (std::size_t k = 0; k < gen.size(); ++k) {
            const std::int64_t d = 10 * static_cast<std::int64_t>(k) / count + 1;
            out[gen[k].person.value()] = Decile{static_cast<std::uint8_t>(d)};
        }
    }
    return out;
}

// --- Cumul des pensions ---------------------------------------------------------------

void PensionCumul::before_year(const Population& pop) {
    const auto amount = pop.get<pensions::MonthlyAmount>();
    snapshot_.assign(amount.begin(), amount.end());
    const auto aspa = pop.get<allocations::MonthlyAmount>();
    snapshot_aspa_.assign(aspa.begin(), aspa.end());
}

void PensionCumul::after_year(const Population& pop, Year y) {
    const std::size_t n = pop.size<Persons>();
    for (std::vector<Cents>* c : {&by_person_, &reversions_, &aa_pensions_, &aa_reversions_, &aspa_}) {
        c->resize(n, Cents{0});
    }
    const auto death = pop.get<persons::DeathDate>();
    const Date jan1 = first_day_of(y);
    const double prix = indices_->prix(y);
    // Mois m de y servis : 1er de m >= date d'effet, < décès et < fin (deux 1ers du mois).
    const auto mois_servis = [&](PersonId p, Date effet, std::optional<Date> fin) -> std::int64_t {
        if (!vivant_au(death[p], jan1)) {
            return 0;
        }
        const Date debut = std::max(effet, jan1);
        Date borne = first_day_of(y + years{1});
        if (death[p]) {
            borne = std::min(borne, first_of_month_on_or_after(*death[p]));
        }
        if (fin) {
            borne = std::min(borne, *fin);
        }
        return debut < borne ? months_between(debut, borne) : 0;
    };

    const auto person = pop.get<pensions::Person>();
    const auto regime = pop.get<pensions::Regime>();
    const auto kind = pop.get<pensions::Kind>();
    const auto start = pop.get<pensions::Start>();
    const auto end = pop.get<pensions::End>();
    const auto at_start = pop.get<pensions::AmountAtStart>();
    for (const PensionId id : pop.table<Pensions>().row_ids()) {
        const bool reversion = kind[id] == PensionKind::Reversion;
        if (regime[id] == Regime::Rg && reversion) {
            continue;  // comptée plus bas
        }
        const std::int64_t mois = mois_servis(person[id], start[id], end[id]);
        if (mois == 0) {
            continue;
        }
        const std::size_t r = id.value();
        const Cents monthly = r < snapshot_.size() ? snapshot_[r] : at_start[id];
        std::vector<Cents>* cumul = nullptr;
        switch (regime[id]) {
            case Regime::Rg: cumul = &by_person_; break;  // droit propre : la réversion est écartée plus haut
            case Regime::AgircArrco: cumul = reversion ? &aa_reversions_ : &aa_pensions_; break;
            case Regime::Sre:
            case Regime::Cnracl:
            case Regime::Rafp: break;  // pas encore de cumul (tâche 10 de J4)
        }
        if (cumul != nullptr) {
            (*cumul)[person[id].value()] += macro::en_euros_constants(monthly * mois, prix);
        }
    }
    // Réversion du régime général : la mensualité change en cours d'année, la législation tient le
    // compte. Pas encore de cumul des réversions publiques (tâche 10 de J4).
    const auto beneficiaire = pop.get<droits_reversion::Person>();
    const auto servi = pop.get<droits_reversion::ServiAnnee>();
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        const PersonId p = beneficiaire[r];
        if (pop.get<droits_reversion::Regime>()[r] == Regime::Rg && vivant_au(death[p], jan1)) {
            reversions_[p.value()] += macro::en_euros_constants(servi[r], prix);
        }
    }
    // ASPA : rien ne change entre deux 1ers janvier. Les lignes ajoutées pendant y ne
    // commencent qu'au 1er janvier y+1, les lignes closes ont un montant nul.
    const auto allocataire = pop.get<allocations::Person>();
    for (std::size_t r = 0; r < snapshot_aspa_.size(); ++r) {
        const PersonId p = allocataire[AllocationId{static_cast<AllocationId::rep>(r)}];
        aspa_[p.value()] += macro::en_euros_constants(snapshot_aspa_[r] * mois_servis(p, jan1, std::nullopt), prix);
    }
}

// --- Champ de la réforme --------------------------------------------------------------

ReformScope reform_scope(const legislation::ReformeRg& reform, const legislation::ReformeAgircArrco& agirc_arrco,
                         const legislation::ReformeAspa& aspa) {
    ReformScope scope;
    // Date avant laquelle rien ne change : la plus ancienne des dates d'effet.
    const auto effet = [&](std::optional<Date> d) {
        scope.effect_from = std::min(scope.effect_from.value_or(Date::max()), d.value_or(kToujours));
    };
    // Leviers de la pension propre : ce qui reste une fois ôtés ceux de la réversion, puis
    // ceux du minimum contributif.
    legislation::ReformeRg propre = reform;
    propre.reversion_effet_a_partir_du.reset();
    propre.plafond_ressources_reversion.reset();
    propre.taux_reversion.reset();
    propre.age_reversion.reset();
    propre.heures_smic_plafond_reversion.reset();
    propre.coefficient_menage_reversion.reset();
    propre.abattement_activite_reversion.reset();
    propre.taux_majoration_reversion.reset();
    if (propre != reform) {
        scope.reversion_from = reform.reversion_effet_a_partir_du.value_or(kToujours);
        effet(scope.reversion_from);
    }
    const legislation::ReformeRg avec_minimum = propre;
    propre.minimum_effet_a_partir_du.reset();
    propre.coefficient_minimum_simple.reset();
    propre.coefficient_minimum_majore.reset();
    propre.seuil_minimum_majore.reset();
    propre.coefficient_plafond_minimum.reset();
    if (propre != avec_minimum) {
        scope.pension_from = reform.minimum_effet_a_partir_du.value_or(kToujours);
        effet(scope.pension_from);
    }
    if (propre != legislation::ReformeRg{}) {
        propre.decalage_age_ouverture_droits.reset();
        propre.decalage_aod_nes_a_partir_du.reset();
        propre.decalage_aod_effet_a_partir_du.reset();
        const bool age_seul = propre == legislation::ReformeRg{};
        scope.born_from = age_seul ? reform.decalage_aod_nes_a_partir_du.value_or(kToujours) : kToujours;
        effet(age_seul ? reform.decalage_aod_effet_a_partir_du : std::nullopt);
    }
    // Points acquis et valeur du point : toutes les générations, pensions en cours comprises.
    if (agirc_arrco != legislation::ReformeAgircArrco{}) {
        scope.born_from = kToujours;
        effet(agirc_arrco.effet_a_partir_du);
    }
    if (aspa != legislation::ReformeAspa{}) {
        scope.aspa_from = aspa.effet_a_partir_du.value_or(kToujours);
        effet(scope.aspa_from);
    }
    return scope;
}

namespace {

/// Personnes visées et liées (ReformScope), indexées par PersonId.
struct Champ {
    std::vector<unsigned char> concerned;
    std::vector<Link> link;
};

/// Premier 1er janvier à compter de `d`.
Date premier_janvier(Date d) {
    const Date jan1 = first_day_of(year_of(d));
    return jan1 == d ? d : first_day_of(year_of(d) + years{1});
}

Champ champ(const Population& ref, const ReformScope& scope) {
    const std::size_t n = ref.size<Persons>();
    Champ c{std::vector<unsigned char>(n, 0), std::vector<Link>(n, Link::None)};
    const auto birth = ref.get<persons::BirthDate>();
    const auto death = ref.get<persons::DeathDate>();

    // Visés par la pension propre : âge ou montant (`born_from`), minimum (`pension_from`).
    const auto ne_apres = [&](PersonId p) { return scope.born_from && birth[p] >= *scope.born_from; };
    std::vector<unsigned char> propre(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = person_at(i);
        propre[i] = ne_apres(p) || (scope.pension_from && legislation::vivant_le(death[p], *scope.pension_from)) ? 1 : 0;
    }
    if (scope.pension_from) {
        for (const PensionId r : ref.table<Pensions>().row_ids()) {
            const PersonId p = ref.get<pensions::Person>()[r];
            if (ref.get<pensions::Regime>()[r] == Regime::Rg &&
                ref.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
                ref.get<pensions::Start>()[r] < *scope.pension_from && !ne_apres(p)) {
                propre[p.value()] = 0;
            }
        }
    }
    c.concerned = propre;

    // Premier jour où les pensions de chacun, réversions comprises, peuvent changer. Une
    // réversion n'existe pas avant le mois qui suit le décès : le défunt n'en dépend pas.
    const Date effet_reforme = scope.effect_from.value_or(kToujours);
    std::vector<Date> change_depuis(n, Date::max());
    for (std::size_t i = 0; i < n; ++i) {
        if (propre[i] != 0) {
            change_depuis[i] = effet_reforme;
        }
    }

    // L'ASPA est calculée chaque 1er janvier, de T0 à la fin de la dernière année simulée.
    const Date dernier_examen = first_day_of(ref.first_unsimulated_year());
    const auto premier_examen = [&](PersonId p, Date depuis) {
        return premier_janvier(std::max(depuis, add_years(birth[p], legislation::kAgeExamenAspa)));
    };

    const auto a = ref.get<unions::PartnerA>();
    const auto b = ref.get<unions::PartnerB>();
    const auto start = ref.get<unions::Start>();
    const auto end = ref.get<unions::End>();
    const auto unions_de = group_by<unions::PartnerA, unions::PartnerB>(ref.table<Unions>(), n);
    const auto& droits = ref.table<DroitsReversion>();
    const auto person = droits.get<droits_reversion::Person>();
    const auto origin = droits.get<droits_reversion::Origin>();
    const auto effet = droits.get<droits_reversion::DateEffet>();
    for (const DroitsReversionId r : droits.row_ids()) {
        if (droits.get<droits_reversion::Regime>()[r] != Regime::Rg) {
            continue;  // publiques et RAFP : plus bas
        }
        const PersonId p = person[r];
        const Date premier_effet = first_of_month_plus(*death[origin[r]], std::chrono::months{1});
        const auto reversion_change = [&] {
            change_depuis[p.value()] = std::min(change_depuis[p.value()], std::max(effet_reforme, premier_effet));
        };
        if (scope.reversion_from && (effet[r] ? *effet[r] >= *scope.reversion_from
                                              : legislation::vivant_le(death[p], *scope.reversion_from))) {
            c.concerned[p.value()] = 1;
            reversion_change();
        }
        const bool partenaire = std::ranges::any_of(unions_de[p], [&](UnionId u) {
            const PersonId q = a[u] == p ? b[u] : a[u];
            return propre[q.value()] != 0 && (!end[u] || *end[u] > premier_effet);
        });
        if (ne_apres(origin[r]) || partenaire) {
            c.link[p.value()] = Link::Reversion;
            reversion_change();
        }
    }

    // Réversion publique et de la RAFP : une part des droits du défunt, sans rien lire d'autre. Le
    // lien suit le mariage et non la ligne de DroitsReversion, que la réforme peut créer (rente
    // de la RAFP au lieu d'un capital, services publics de plus).
    for (const UnionId u : ref.table<Unions>().row_ids()) {
        if (!ref.get<unions::MarriageDate>()[u]) {
            continue;
        }
        for (const auto& [p, q] : {std::pair{a[u], b[u]}, std::pair{b[u], a[u]}}) {
            if (!death[q] || !ne_apres(q)) {
                continue;
            }
            const Date premier_effet = first_of_month_plus(*death[q], std::chrono::months{1});
            if (legislation::vivant_le(death[p], premier_effet)) {
                c.link[p.value()] = Link::Reversion;
                change_depuis[p.value()] = std::min(change_depuis[p.value()], std::max(effet_reforme, premier_effet));
            }
        }
    }

    // ASPA : les pensions d'une personne changent si elle est concernée ou liée par la
    // réversion ; l'allocation de son partenaire en dépend. Rien ne dépend de celle-ci.
    const auto lier = [&](UnionId u, PersonId p, PersonId q) {
        if (c.link[p.value()] != Link::None || change_depuis[q.value()] == Date::max()) {
            return;
        }
        // Une union commencée le jour du calcul n'est pas encore connue (module_aspa.cpp).
        const Date jour = std::max(premier_examen(p, change_depuis[q.value()]),
                                   premier_janvier(start[u] + std::chrono::days{1}));
        if (jour <= dernier_examen && (!end[u] || *end[u] > jour)) {
            c.link[p.value()] = Link::Aspa;
        }
    };
    for (const UnionId u : ref.table<Unions>().row_ids()) {
        lier(u, a[u], b[u]);
        lier(u, b[u], a[u]);
    }

    // En dernier : une réforme de l'ASPA ne change aucune pension, donc ne lie personne.
    if (scope.aspa_from) {
        for (std::size_t i = 0; i < n; ++i) {
            const Date jour = premier_examen(person_at(i), *scope.aspa_from);
            if (jour <= dernier_examen && legislation::vivant_le(death[person_at(i)], jour)) {
                c.concerned[i] = 1;
            }
        }
    }
    return c;
}

}  // namespace

// --- Appariement ----------------------------------------------------------------------

std::expected<std::vector<PairedPerson>, std::string> pair_individuals(
    const Population& ref, const Population& reform, const PensionCumul& cumul_ref,
    const PensionCumul& cumul_reform, std::span<const std::optional<Decile>> deciles, const PairingSpec& spec) {
    assert(spec.indices != nullptr);
    const std::size_t n = ref.size<Persons>();
    if (reform.size<Persons>() != n) {
        return std::unexpected("populations non appariables : " + std::to_string(n) + " et " +
                               std::to_string(reform.size<Persons>()) + " personnes");
    }
    const auto birth = ref.get<persons::BirthDate>();
    const auto sex = ref.get<persons::Sex>();
    if (!std::ranges::equal(birth, reform.get<persons::BirthDate>()) ||
        !std::ranges::equal(sex, reform.get<persons::Sex>())) {
        return std::unexpected("populations non appariables : dates de naissance ou sexes différents");
    }
    const auto death_a = ref.get<persons::DeathDate>();
    const auto death_b = reform.get<persons::DeathDate>();
    const auto ep_a = group_by<episodes::Person>(ref.table<Episodes>(), n);
    const auto ep_b = group_by<episodes::Person>(reform.table<Episodes>(), n);
    const auto dr_a = group_by<droits_rg::Person>(ref.table<DroitsRg>(), n);
    const auto dr_b = group_by<droits_rg::Person>(reform.table<DroitsRg>(), n);
    const auto aa_a = group_by<droits_agirc_arrco::Person>(ref.table<DroitsAgircArrco>(), n);
    const auto aa_b = group_by<droits_agirc_arrco::Person>(reform.table<DroitsAgircArrco>(), n);
    const auto fp_a = group_by<droits_fp::Person>(ref.table<DroitsFp>(), n);
    const auto fp_b = group_by<droits_fp::Person>(reform.table<DroitsFp>(), n);
    const auto pn_a = group_by<pensions::Person>(ref.table<Pensions>(), n);
    const auto pn_b = group_by<pensions::Person>(reform.table<Pensions>(), n);
    const auto rv_a = group_by<droits_reversion::Person>(ref.table<DroitsReversion>(), n);
    const auto rv_b = group_by<droits_reversion::Person>(reform.table<DroitsReversion>(), n);
    const auto al_a = group_by<allocations::Person>(ref.table<Allocations>(), n);
    const auto al_b = group_by<allocations::Person>(reform.table<Allocations>(), n);
    const EpisodeColumns ca = episode_columns(ref);
    const EpisodeColumns cb = episode_columns(reform);
    const Date t0_start = first_day_of(spec.t0);
    const Champ vises = champ(ref, spec.scope);
    const auto servi = [](const PensionCumul& c, std::size_t i) {
        const auto de = [i](std::span<const Cents> v) { return i < v.size() ? v[i] : Cents{0}; };
        return Servi{.pension = de(c.by_person()),
                     .reversion = de(c.reversions()),
                     .aa_pension = de(c.aa_pensions()),
                     .aa_reversion = de(c.aa_reversions()),
                     .aspa = de(c.aspa())};
    };
    const Fenetre horizon{t0_start, first_day_of(spec.last_year + years{1})};

    const auto liquidation = [&](const Population& pop, std::span<const PensionId> rows, std::optional<Date>& effet,
                                 std::optional<Cents>& montant) {
        if (const std::optional<PensionId> r = rg_pension(pop, rows)) {
            effet = pop.get<pensions::Start>()[*r];
            montant = macro::en_euros_constants(pop.get<pensions::AmountAtStart>()[*r],
                                                spec.indices->prix(year_of(*effet)));
        }
    };

    std::vector<PairedPerson> out;
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = person_at(i);
        if (!in_scope(death_a[p], t0_start)) {
            continue;
        }
        PairedPerson x;
        x.person = p;
        x.birth = birth[p];
        x.generation = year_of(birth[p]);
        x.sex = sex[p];
        x.decile = i < deciles.size() ? deciles[i] : std::nullopt;
        x.concerned = vises.concerned[i] != 0;
        x.link = vises.link[i];
        x.departure_ref = first_retirement(ca, ep_a[p]);
        x.departure_reform = first_retirement(cb, ep_b[p]);
        liquidation(ref, pn_a[p], x.effet_rg_ref, x.pension_liq_ref);
        liquidation(reform, pn_b[p], x.effet_rg_reform, x.pension_liq_reform);
        x.servi_ref = servi(cumul_ref, i);
        x.servi_reform = servi(cumul_reform, i);
        x.emploi_ref = employment_days(bilan(ca, ep_a[p], horizon));
        x.emploi_reform = employment_days(bilan(cb, ep_b[p], horizon));

        std::optional<Date> d = first_episode_difference(ca, ep_a[p], cb, ep_b[p]);
        if (death_a[p] != death_b[p]) {
            d = min_date(d, min_date(death_a[p], death_b[p]));
        }
        if (d) {
            x.divergence = d;
            x.divergence_kind = (death_a[p] == death_b[p] && x.departure_ref == d) ? DivergenceKind::AtReferenceDeparture
                                                                                   : DivergenceKind::Other;
        } else if (const auto l =
                       min_date(min_date(first_legislation_difference(ref, dr_a[p], pn_a[p], reform, dr_b[p], pn_b[p]),
                                         first_points_difference(ref, aa_a[p], reform, aa_b[p])),
                                min_date(first_services_difference(ref, fp_a[p], reform, fp_b[p]),
                                         min_date(first_reversion_difference(ref, rv_a[p], reform, rv_b[p]),
                                                  first_allocation_difference(ref, al_a[p], reform, al_b[p]))))) {
            x.divergence = l;
            x.divergence_kind = DivergenceKind::LegislationOnly;
        } else if (x.servi_ref != x.servi_reform) {
            // Mêmes lignes à la fin, mais pas les mêmes montants servis : une réversion ou
            // une allocation réduite un temps dans un seul scénario. Date : celle du premier
            // droit servi.
            if (x.servi_ref.reversion != x.servi_reform.reversion) {
                for (const DroitsReversionId r : rv_a[p]) {
                    if (ref.get<droits_reversion::Regime>()[r] != Regime::Rg) {
                        continue;
                    }
                    x.divergence = min_date(x.divergence, ref.get<droits_reversion::DateEffet>()[r]);
                }
            }
            if (x.servi_ref.aspa != x.servi_reform.aspa) {
                for (const AllocationId r : al_a[p]) {
                    x.divergence = min_date(x.divergence, ref.get<allocations::Start>()[r]);
                }
            }
            x.divergence_kind = DivergenceKind::LegislationOnly;
        }
        out.push_back(x);
    }
    return out;
}

std::array<std::int64_t, kDivergenceKindCount> count_divergences(std::span<const PairedPerson> paired) {
    std::array<std::int64_t, kDivergenceKindCount> c{};
    for (const PairedPerson& x : paired) {
        ++c[static_cast<std::size_t>(x.divergence_kind)];
    }
    return c;
}

std::string_view divergence_kind_name(DivergenceKind k) noexcept {
    return Names<DivergenceKind>::name(k);
}

std::int32_t age_in_months(Date birth, Date d) noexcept {
    const std::chrono::year_month_day b{birth};
    const std::chrono::year_month_day x{d};
    const int months = (static_cast<int>(x.year()) - static_cast<int>(b.year())) * 12 +
                       static_cast<int>(static_cast<unsigned>(x.month())) -
                       static_cast<int>(static_cast<unsigned>(b.month())) - (x.day() < b.day() ? 1 : 0);
    return static_cast<std::int32_t>(months);
}

std::int32_t months_between(Date a, Date b) noexcept {
    const std::chrono::year_month_day x{a};
    const std::chrono::year_month_day y{b};
    return static_cast<std::int32_t>((static_cast<int>(y.year()) - static_cast<int>(x.year())) * 12 +
                                     static_cast<int>(static_cast<unsigned>(y.month())) -
                                     static_cast<int>(static_cast<unsigned>(x.month())));
}

// --- Tables ---------------------------------------------------------------------------

TableData paired_individuals_table(std::span<const PairedPerson> paired, const PairedKeys& keys) {
    TableData t;
    add_paired_keys(t, keys);
    enum Col : std::size_t {
        Person = 3,
        Generation,
        SexC,
        DecileC,
        Concerned,
        Linked,
        DepRef,
        DepReform,
        DeltaDep,
        EffetRef,
        EffetReform,
        LiqRef,
        LiqReform,
        DeltaLiq,
        CumulRef,
        CumulReform,
        DeltaCumul,
        ReversionRef,
        ReversionReform,
        DeltaReversion,
        AaPensionRef,
        AaPensionReform,
        DeltaAaPension,
        AaReversionRef,
        AaReversionReform,
        DeltaAaReversion,
        AspaRef,
        AspaReform,
        DeltaAspa,
        TotalRef,
        TotalReform,
        DeltaTotal,
        EmploiRef,
        EmploiReform,
        DeltaEmploi,
        DivDate,
        DivKind,
    };
    t.columns.push_back(int64_col("person_id"));
    t.columns.push_back(int32_col("generation"));
    t.columns.push_back(dict_col<Sex>("sex"));
    t.columns.push_back(nullable(int32_col("decile")));
    t.columns.push_back(int32_col("concerned"));
    t.columns.push_back(int32_col("linked"));
    t.columns.push_back(nullable(date_col("departure_ref")));
    t.columns.push_back(nullable(date_col("departure_reforme")));
    t.columns.push_back(nullable(int32_col("delta_departure_months")));
    t.columns.push_back(nullable(date_col("effet_rg_ref")));
    t.columns.push_back(nullable(date_col("effet_rg_reforme")));
    t.columns.push_back(nullable(int64_col("pension_liq_ref")));
    t.columns.push_back(nullable(int64_col("pension_liq_reforme")));
    t.columns.push_back(nullable(int64_col("delta_pension_liq")));
    for (const std::string cumul :
         {"pension_cumul", "reversion_cumul", "aa_pension_cumul", "aa_reversion_cumul", "aspa_cumul", "total_cumul"}) {
        t.columns.push_back(int64_col(cumul + "_ref"));
        t.columns.push_back(int64_col(cumul + "_reforme"));
        t.columns.push_back(int64_col("delta_" + cumul));
    }
    t.columns.push_back(int32_col("jours_emploi_ref"));
    t.columns.push_back(int32_col("jours_emploi_reforme"));
    t.columns.push_back(int32_col("delta_jours_emploi"));
    t.columns.push_back(nullable(date_col("divergence_date")));
    t.columns.push_back(dict_col<DivergenceKind>("divergence_kind"));

    const auto as_date = [](Date d) { return date32(d); };
    const auto as_cents = [](Cents c) { return c.value(); };
    for (const PairedPerson& x : paired) {
        push_paired_keys(t, keys);
        auto& c = t.columns;
        i64(c[Person]).push_back(static_cast<std::int64_t>(x.person.value()));
        i32(c[Generation]).push_back(static_cast<std::int32_t>(static_cast<int>(x.generation)));
        codes(c[SexC]).push_back(code(x.sex));
        push_opt(c[DecileC], i32(c[DecileC]), x.decile,
                 [](Decile d) { return static_cast<std::int32_t>(static_cast<std::uint8_t>(d)); });
        i32(c[Concerned]).push_back(x.concerned ? 1 : 0);
        i32(c[Linked]).push_back(x.linked() ? 1 : 0);
        push_opt(c[DepRef], d32(c[DepRef]), x.departure_ref, as_date);
        push_opt(c[DepReform], d32(c[DepReform]), x.departure_reform, as_date);
        std::optional<std::int32_t> delta_dep;
        if (x.departure_ref && x.departure_reform) {
            delta_dep = months_between(*x.departure_ref, *x.departure_reform);
        }
        push_opt(c[DeltaDep], i32(c[DeltaDep]), delta_dep, [](std::int32_t v) { return v; });
        push_opt(c[EffetRef], d32(c[EffetRef]), x.effet_rg_ref, as_date);
        push_opt(c[EffetReform], d32(c[EffetReform]), x.effet_rg_reform, as_date);
        push_opt(c[LiqRef], i64(c[LiqRef]), x.pension_liq_ref, as_cents);
        push_opt(c[LiqReform], i64(c[LiqReform]), x.pension_liq_reform, as_cents);
        std::optional<Cents> delta_liq;
        if (x.pension_liq_ref && x.pension_liq_reform) {
            delta_liq = *x.pension_liq_reform - *x.pension_liq_ref;
        }
        push_opt(c[DeltaLiq], i64(c[DeltaLiq]), delta_liq, as_cents);
        const auto push_cumul = [&](Col ref, Col reform, Col delta, Cents v_ref, Cents v_reform) {
            i64(c[ref]).push_back(v_ref.value());
            i64(c[reform]).push_back(v_reform.value());
            i64(c[delta]).push_back((v_reform - v_ref).value());
        };
        const Servi& s_ref = x.servi_ref;
        const Servi& s_reform = x.servi_reform;
        push_cumul(CumulRef, CumulReform, DeltaCumul, s_ref.pension, s_reform.pension);
        push_cumul(ReversionRef, ReversionReform, DeltaReversion, s_ref.reversion, s_reform.reversion);
        push_cumul(AaPensionRef, AaPensionReform, DeltaAaPension, s_ref.aa_pension, s_reform.aa_pension);
        push_cumul(AaReversionRef, AaReversionReform, DeltaAaReversion, s_ref.aa_reversion, s_reform.aa_reversion);
        push_cumul(AspaRef, AspaReform, DeltaAspa, s_ref.aspa, s_reform.aspa);
        push_cumul(TotalRef, TotalReform, DeltaTotal, s_ref.total(), s_reform.total());
        i32(c[EmploiRef]).push_back(x.emploi_ref.value());
        i32(c[EmploiReform]).push_back(x.emploi_reform.value());
        i32(c[DeltaEmploi]).push_back((x.emploi_reform - x.emploi_ref).value());
        push_opt(c[DivDate], d32(c[DivDate]), x.divergence, as_date);
        codes(c[DivKind]).push_back(code(x.divergence_kind));
    }
    return t;
}

namespace {

enum AggMeasure : std::size_t {
    Persons_,
    ConcernedCount,
    LinkedCount,
    Diverged,
    DepartedRef,
    DepartedReform,
    DepartedBoth,
    AgeDepartureRef,
    AgeDepartureReform,
    DeltaDepartureMonths,
    WithPensionRgRef,
    WithPensionRgReform,
    WithPensionRgBoth,
    PensionLiqRef,
    PensionLiqReform,
    DeltaPensionLiq,
    PensionCumulRef,
    PensionCumulReform,
    WithReversionRef,
    WithReversionReform,
    ReversionCumulRef,
    ReversionCumulReform,
    AaPensionCumulRef,
    AaPensionCumulReform,
    AaReversionCumulRef,
    AaReversionCumulReform,
    WithAspaRef,
    WithAspaReform,
    AspaCumulRef,
    AspaCumulReform,
    TotalCumulRef,
    TotalCumulReform,
    JoursEmploiRef,
    JoursEmploiReform,
    kAggCount
};
constexpr std::array<std::string_view, kAggCount> kAggNames{
    "persons",                          // personnes du champ
    "concerned",                        // visées par la réforme
    "linked",                           // non visées, mais liées à une personne visée
    "diverged",                         // trajectoires différentes
    "departed_ref",                     // parties (épisode Retirement), référence
    "departed_reforme",                 // parties, réforme
    "departed_both",                    // parties dans les deux scénarios
    "sum_age_departure_months_ref",     // âge au départ, mois révolus, parmi departed_ref
    "sum_age_departure_months_reforme", // parmi departed_reforme
    "sum_delta_departure_months",       // écart de date de départ, parmi departed_both
    "with_pension_rg_ref",              // pension propre du régime général ouverte : au départ, ou plus tard
    "with_pension_rg_reforme",
    "with_pension_rg_both",             // dans les deux scénarios
    "sum_pension_liq_ref",              // pension à la liquidation, centimes constants, parmi with_pension_rg_ref
    "sum_pension_liq_reforme",          // parmi with_pension_rg_reforme
    "sum_delta_pension_liq",            // parmi with_pension_rg_both
    "sum_pension_cumul_ref",            // droit propre cumulé sur l'horizon, centimes constants
    "sum_pension_cumul_reforme",
    "with_reversion_ref",               // personnes à qui une réversion a été servie sur l'horizon
    "with_reversion_reforme",
    "sum_reversion_cumul_ref",          // réversions cumulées sur l'horizon, centimes constants
    "sum_reversion_cumul_reforme",
    "sum_aa_pension_cumul_ref",         // Agirc-Arrco, droit propre
    "sum_aa_pension_cumul_reforme",
    "sum_aa_reversion_cumul_ref",       // Agirc-Arrco, réversion
    "sum_aa_reversion_cumul_reforme",
    "with_aspa_ref",                    // personnes à qui l'ASPA a été servie sur l'horizon
    "with_aspa_reforme",
    "sum_aspa_cumul_ref",
    "sum_aspa_cumul_reforme",
    "sum_total_cumul_ref",              // toutes pensions et ASPA
    "sum_total_cumul_reforme",
    "sum_jours_emploi_ref",             // jours d'emploi sur l'horizon
    "sum_jours_emploi_reforme",
};

constexpr std::size_t kDecileCells = 11;  // 0 : non classé, 1 à 10

}  // namespace

TableData paired_aggregates_table(std::span<const PairedPerson> paired, const PairedKeys& keys) {
    TableData t;
    add_paired_keys(t, keys);
    t.columns.push_back(int32_col("generation"));
    t.columns.push_back(dict_col<Sex>("sex"));
    t.columns.push_back(nullable(int32_col("decile")));
    for (const auto name : kAggNames) {
        t.columns.push_back(int64_col(std::string{name}));
    }
    if (paired.empty()) {
        return t;
    }
    int gmin = std::numeric_limits<int>::max();
    int gmax = std::numeric_limits<int>::min();
    for (const PairedPerson& x : paired) {
        gmin = std::min(gmin, static_cast<int>(x.generation));
        gmax = std::max(gmax, static_cast<int>(x.generation));
    }
    const auto generations = static_cast<std::size_t>(gmax - gmin + 1);
    constexpr auto sexes = Names<Sex>::values.size();
    std::vector<std::array<std::int64_t, kAggCount>> cells(generations * sexes * kDecileCells,
                                                           std::array<std::int64_t, kAggCount>{});
    for (const PairedPerson& x : paired) {
        const auto g = static_cast<std::size_t>(static_cast<int>(x.generation) - gmin);
        const auto s = static_cast<std::size_t>(code(x.sex));
        const std::size_t d = x.decile ? static_cast<std::size_t>(static_cast<std::uint8_t>(*x.decile)) : 0U;
        auto& m = cells[(g * sexes + s) * kDecileCells + d];
        ++m[Persons_];
        m[ConcernedCount] += x.concerned ? 1 : 0;
        m[LinkedCount] += x.linked() && !x.concerned ? 1 : 0;
        m[Diverged] += x.divergence_kind != DivergenceKind::None ? 1 : 0;
        m[PensionCumulRef] += x.servi_ref.pension.value();
        m[PensionCumulReform] += x.servi_reform.pension.value();
        m[WithReversionRef] += x.servi_ref.reversion > Cents{0} ? 1 : 0;
        m[WithReversionReform] += x.servi_reform.reversion > Cents{0} ? 1 : 0;
        m[ReversionCumulRef] += x.servi_ref.reversion.value();
        m[ReversionCumulReform] += x.servi_reform.reversion.value();
        m[AaPensionCumulRef] += x.servi_ref.aa_pension.value();
        m[AaPensionCumulReform] += x.servi_reform.aa_pension.value();
        m[AaReversionCumulRef] += x.servi_ref.aa_reversion.value();
        m[AaReversionCumulReform] += x.servi_reform.aa_reversion.value();
        m[WithAspaRef] += x.servi_ref.aspa > Cents{0} ? 1 : 0;
        m[WithAspaReform] += x.servi_reform.aspa > Cents{0} ? 1 : 0;
        m[AspaCumulRef] += x.servi_ref.aspa.value();
        m[AspaCumulReform] += x.servi_reform.aspa.value();
        m[TotalCumulRef] += x.servi_ref.total().value();
        m[TotalCumulReform] += x.servi_reform.total().value();
        m[JoursEmploiRef] += x.emploi_ref.value();
        m[JoursEmploiReform] += x.emploi_reform.value();
        if (x.departure_ref) {
            ++m[DepartedRef];
            m[AgeDepartureRef] += age_in_months(x.birth, *x.departure_ref);
        }
        if (x.departure_reform) {
            ++m[DepartedReform];
            m[AgeDepartureReform] += age_in_months(x.birth, *x.departure_reform);
        }
        if (x.departure_ref && x.departure_reform) {
            ++m[DepartedBoth];
            m[DeltaDepartureMonths] += months_between(*x.departure_ref, *x.departure_reform);
        }
        // À part : une personne partie peut attendre encore sa pension du régime général.
        if (x.pension_liq_ref) {
            ++m[WithPensionRgRef];
            m[PensionLiqRef] += x.pension_liq_ref->value();
        }
        if (x.pension_liq_reform) {
            ++m[WithPensionRgReform];
            m[PensionLiqReform] += x.pension_liq_reform->value();
        }
        if (x.pension_liq_ref && x.pension_liq_reform) {
            ++m[WithPensionRgBoth];
            m[DeltaPensionLiq] += (*x.pension_liq_reform - *x.pension_liq_ref).value();
        }
    }
    for (std::size_t g = 0; g < generations; ++g) {
        for (std::size_t s = 0; s < sexes; ++s) {
            for (std::size_t d = 0; d < kDecileCells; ++d) {
                const auto& m = cells[(g * sexes + s) * kDecileCells + d];
                if (m[Persons_] == 0) {
                    continue;
                }
                push_paired_keys(t, keys);
                i32(t.columns[3]).push_back(static_cast<std::int32_t>(gmin + static_cast<int>(g)));
                codes(t.columns[4]).push_back(static_cast<std::int8_t>(s));
                i32(t.columns[5]).push_back(static_cast<std::int32_t>(d));
                t.columns[5].valid.push_back(d == 0 ? 0 : 1);
                for (std::size_t k = 0; k < kAggCount; ++k) {
                    i64(t.columns[6 + k]).push_back(m[k]);
                }
            }
        }
    }
    return t;
}

std::string_view indicator_name(Indicator i) noexcept {
    switch (i) {
        case Indicator::PensionCumul: return "pension_cumul";
        case Indicator::JoursEmploi: return "jours_emploi";
        case Indicator::AgeDepartureMonths: return "age_departure_months";
        case Indicator::PensionLiq: return "pension_liq";
        case Indicator::ReversionCumul: return "reversion_cumul";
        case Indicator::AaPensionCumul: return "aa_pension_cumul";
        case Indicator::AaReversionCumul: return "aa_reversion_cumul";
        case Indicator::AspaCumul: return "aspa_cumul";
        case Indicator::TotalCumul: return "total_cumul";
    }
    return "?";
}

std::vector<GenerationMeans> generation_means(std::span<const PairedPerson> paired) {
    // Sommes exactes par (génération, sexe ou ensemble), divisées une fois à la fin.
    using Valeurs = std::array<std::int64_t, kIndicatorCount>;
    struct Sums {
        std::int64_t persons = 0;
        std::array<std::int64_t, 2> departed{};
        std::array<std::int64_t, 2> liquidated{};
        std::array<Valeurs, 2> sum{};
    };
    const auto rang = [](Indicator i) { return static_cast<std::size_t>(i); };
    // Âge au départ : parmi les partants du scénario ; pension à la liquidation : parmi ceux
    // dont la pension du régime général est ouverte ; les autres indicateurs, sur tous.
    const auto effectif_de = [&](const Sums& g, std::size_t s, std::size_t k) {
        if (k == rang(Indicator::AgeDepartureMonths)) {
            return g.departed[s];
        }
        return k == rang(Indicator::PensionLiq) ? g.liquidated[s] : g.persons;
    };
    const auto valeurs = [&](const PairedPerson& x, const Servi& servi, Jours emploi, std::optional<Date> depart,
                             std::optional<Cents> liquidation) {
        Valeurs v{};
        v[rang(Indicator::PensionCumul)] = servi.pension.value();
        v[rang(Indicator::ReversionCumul)] = servi.reversion.value();
        v[rang(Indicator::AaPensionCumul)] = servi.aa_pension.value();
        v[rang(Indicator::AaReversionCumul)] = servi.aa_reversion.value();
        v[rang(Indicator::AspaCumul)] = servi.aspa.value();
        v[rang(Indicator::TotalCumul)] = servi.total().value();
        v[rang(Indicator::JoursEmploi)] = emploi.value();
        if (depart) {
            v[rang(Indicator::AgeDepartureMonths)] = age_in_months(x.birth, *depart);
        }
        v[rang(Indicator::PensionLiq)] = liquidation.value_or(Cents{0}).value();
        return v;
    };
    // Rang 0 : les deux sexes ; puis code(sexe) + 1.
    std::map<std::pair<Year, std::size_t>, Sums> by_generation;
    for (const PairedPerson& x : paired) {
        const std::array<Valeurs, 2> v{
            valeurs(x, x.servi_ref, x.emploi_ref, x.departure_ref, x.pension_liq_ref),
            valeurs(x, x.servi_reform, x.emploi_reform, x.departure_reform, x.pension_liq_reform)};
        const std::array<bool, 2> parti{x.departure_ref.has_value(), x.departure_reform.has_value()};
        const std::array<bool, 2> liquide{x.pension_liq_ref.has_value(), x.pension_liq_reform.has_value()};
        for (const std::size_t groupe : {std::size_t{0}, static_cast<std::size_t>(code(x.sex)) + 1}) {
            Sums& g = by_generation[{x.generation, groupe}];
            ++g.persons;
            for (std::size_t s = 0; s < 2; ++s) {
                g.departed[s] += parti[s] ? 1 : 0;
                g.liquidated[s] += liquide[s] ? 1 : 0;
                for (std::size_t k = 0; k < kIndicatorCount; ++k) {
                    g.sum[s][k] += v[s][k];
                }
            }
        }
    }
    std::vector<GenerationMeans> out;
    out.reserve(by_generation.size());
    for (const auto& [cle, g] : by_generation) {
        GenerationMeans m{};
        m.generation = cle.first;
        if (cle.second > 0) {
            m.sex = Names<Sex>::values.at(cle.second - 1);
        }
        for (std::size_t s = 0; s < 2; ++s) {
            auto& dst = s == 0 ? m.ref : m.reform;
            for (std::size_t k = 0; k < kIndicatorCount; ++k) {
                const std::int64_t effectif = effectif_de(g, s, k);
                if (effectif > 0) {
                    dst[k] = static_cast<double>(g.sum[s][k]) / static_cast<double>(effectif);
                }
            }
        }
        out.push_back(m);
    }
    return out;
}

namespace {

double mean(std::span<const double> v) {
    double s = 0.0;
    for (const double x : v) {
        s += x;
    }
    return s / static_cast<double>(v.size());
}

/// Variance empirique, dénominateur n − 1 (n ≥ 2).
double variance(std::span<const double> v) {
    const double m = mean(v);
    double s = 0.0;
    for (const double x : v) {
        s += (x - m) * (x - m);
    }
    return s / static_cast<double>(v.size() - 1);
}

}  // namespace

MonteCarloStats monte_carlo_stats(std::span<const double> ref, std::span<const double> reform) {
    MonteCarloStats st;
    st.replications = static_cast<std::int32_t>(ref.size());
    if (ref.empty() || ref.size() != reform.size()) {
        return st;
    }
    std::vector<double> delta(ref.size());
    for (std::size_t r = 0; r < ref.size(); ++r) {
        delta[r] = reform[r] - ref[r];
    }
    st.mean_ref = mean(ref);
    st.mean_reform = mean(reform);
    st.mean_delta = mean(delta);
    if (ref.size() >= 2) {
        st.sd_crn = std::sqrt(variance(delta));
        st.sd_indep = std::sqrt(variance(ref) + variance(reform));
    }
    return st;
}

TableData paired_by_generation_table(std::span<const std::vector<GenerationMeans>> replications,
                                     const std::string& reform, const std::string& reference) {
    TableData t;
    t.columns.push_back(ColumnData{"scenario", DictData{{}, {reform}}, {}});
    t.columns.push_back(ColumnData{"reference", DictData{{}, {reference}}, {}});
    t.columns.push_back(int32_col("generation"));
    t.columns.push_back(nullable(dict_col<Sex>("sex")));  // nul : les deux sexes
    std::vector<std::string> indicators;
    for (std::size_t k = 0; k < kIndicatorCount; ++k) {
        indicators.emplace_back(indicator_name(static_cast<Indicator>(k)));
    }
    t.columns.push_back(ColumnData{"indicator", DictData{{}, std::move(indicators)}, {}});
    t.columns.push_back(int32_col("replications"));
    for (const char* name : {"mean_ref", "mean_reforme", "mean_delta"}) {
        t.columns.push_back(ColumnData{name, Float64Data{}, {}});
    }
    for (const char* name : {"sd_crn", "se_crn", "sd_indep", "variance_ratio"}) {
        t.columns.push_back(ColumnData{name, Float64Data{}, std::vector<std::uint8_t>{}});
    }
    const auto f64 = [&](std::size_t c) -> std::vector<double>& { return std::get<Float64Data>(t.columns[c].values).v; };
    const auto push_opt_f64 = [&](std::size_t c, std::optional<double> v) {
        f64(c).push_back(v.value_or(0.0));
        t.columns[c].valid.push_back(v ? 1 : 0);
    };

    // Valeurs par (génération, sexe ou ensemble, indicateur), dans l'ordre des réplications.
    struct Series {
        std::vector<double> ref;
        std::vector<double> reform;
    };
    std::map<std::pair<Year, std::optional<Sex>>, std::array<Series, kIndicatorCount>> series;
    for (const auto& rep : replications) {
        for (const GenerationMeans& g : rep) {
            auto& s = series[{g.generation, g.sex}];
            for (std::size_t k = 0; k < kIndicatorCount; ++k) {
                if (g.ref[k] && g.reform[k]) {
                    s[k].ref.push_back(*g.ref[k]);
                    s[k].reform.push_back(*g.reform[k]);
                }
            }
        }
    }
    for (const auto& [cle, by_indicator] : series) {
        for (std::size_t k = 0; k < kIndicatorCount; ++k) {
            const Series& s = by_indicator[k];
            if (s.ref.empty()) {
                continue;
            }
            const MonteCarloStats st = monte_carlo_stats(s.ref, s.reform);
            codes(t.columns[0]).push_back(0);
            codes(t.columns[1]).push_back(0);
            i32(t.columns[2]).push_back(static_cast<std::int32_t>(static_cast<int>(cle.first)));
            codes(t.columns[3]).push_back(cle.second ? code(*cle.second) : std::int8_t{0});
            t.columns[3].valid.push_back(cle.second ? 1 : 0);
            codes(t.columns[4]).push_back(static_cast<std::int8_t>(k));
            i32(t.columns[5]).push_back(st.replications);
            f64(6).push_back(st.mean_ref);
            f64(7).push_back(st.mean_reform);
            f64(8).push_back(st.mean_delta);
            push_opt_f64(9, st.sd_crn);
            push_opt_f64(10, st.sd_crn ? std::optional{*st.sd_crn / std::sqrt(static_cast<double>(st.replications))}
                                      : std::nullopt);
            push_opt_f64(11, st.sd_indep);
            // Rapport absent si D est constant (sd_crn = 0) : génération non touchée.
            push_opt_f64(12, st.sd_crn && *st.sd_crn > 0.0
                                 ? std::optional{(*st.sd_indep * *st.sd_indep) / (*st.sd_crn * *st.sd_crn)}
                                 : std::nullopt);
        }
    }
    return t;
}

}  // namespace microsim::output
