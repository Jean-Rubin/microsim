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
                          pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
}

Jours employment_days(const BilanAnnuel& b) {
    return b.jours_en(EpisodeState::EmploymentPrivate) + b.jours_en(EpisodeState::EmploymentFpSedentaire) +
           b.jours_en(EpisodeState::EmploymentFpActive);
}

Cents total_wage(const BilanAnnuel& b) {
    return b.salaire_de(Emploi::Prive) + b.salaire_de(Emploi::FpSedentaire) + b.salaire_de(Emploi::FpActive);
}

/// Dans le champ : vivant au 1er janvier de T0, jour du décès compris, ou né ensuite.
bool in_scope(const std::optional<Date>& death, Date t0_start) { return legislation::vivant_le(death, t0_start); }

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

/// Premier jour où les épisodes diffèrent (état, salaire, quotité ou bornes), en
/// parcourant les deux carrières contiguës dans l'ordre chronologique.
std::optional<Date> first_episode_difference(const Population& pa, std::span<const EpisodeId> a,
                                             const Population& pb, std::span<const EpisodeId> b) {
    const EpisodeColumns ca = episode_columns(pa);
    const EpisodeColumns cb = episode_columns(pb);
    const auto qa = pa.get<episodes::Quotite>();
    const auto qb = pb.get<episodes::Quotite>();
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t k = 0; k < n; ++k) {
        const EpisodeId x = a[k];
        const EpisodeId y = b[k];
        if (ca.start[x] != cb.start[y]) {
            return std::min(ca.start[x], cb.start[y]);
        }
        if (ca.state[x] != cb.state[y] || ca.wage[x] != cb.wage[y] || qa[x] != qb[y]) {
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
        return std::tuple{pop.get<droits_reversion::Regime>()[r], pop.get<droits_reversion::Kind>()[r],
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
                          pop.get<droits_rg::TrimestresCotises>()[r], pop.get<droits_rg::TrimestresAssimiles>()[r],
                          pop.get<droits_rg::TrimestresAvpf>()[r]};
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
                          pop.get<pensions::Capital>()[r], pop.get<pensions::TrimestresManquants>()[r],
                          pop.get<pensions::End>()[r], pop.get<pensions::MontantEntier>()[r],
                          pop.get<pensions::Plancher>()[r], pop.get<pensions::CoefficientTemporaire>()[r],
                          pop.get<pensions::FinCoefficientTemporaire>()[r]};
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
                          pop.get<droits_fp::PointsRafp>()[r],
                          pop.get<TraitementTempsPlein>()[r],
                          pop.get<JoursLiquidables>()[r]};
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

/// Premier écart des réductions de cumul d'une personne : 1er janvier de l'année.
std::optional<Date> first_reduction_difference(const Population& ra, std::span<const ReductionCumulId> a,
                                               const Population& rb, std::span<const ReductionCumulId> b) {
    using namespace reductions_cumul;
    const auto row = [](const Population& pop, ReductionCumulId r) {
        return std::tuple{pop.get<reductions_cumul::Year>()[r], pop.get<Regle>()[r], pop.get<Revenu>()[r],
                          pop.get<ReductionBase>()[r], pop.get<ReductionComplementaire>()[r],
                          pop.get<SuspensionBase>()[r], pop.get<MoisSuspendus>()[r]};
    };
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        const auto x = row(ra, a[k]);
        const auto y = row(rb, b[k]);
        if (x != y) {
            return first_day_of(std::min(std::get<0>(x), std::get<0>(y)));
        }
    }
    if (a.size() > b.size()) {
        return first_day_of(ra.get<reductions_cumul::Year>()[a[b.size()]]);
    }
    if (b.size() > a.size()) {
        return first_day_of(rb.get<reductions_cumul::Year>()[b[a.size()]]);
    }
    return std::nullopt;
}

/// Premier écart des droits acquis en cumul intégral : premier jour qui compte de l'année.
std::optional<Date> first_droits_cumul_difference(const Population& ra, std::span<const DroitsCumulId> a,
                                                  const Population& rb, std::span<const DroitsCumulId> b) {
    using namespace droits_cumul;
    const auto row = [](const Population& pop, DroitsCumulId r) {
        return std::tuple{pop.get<Debut>()[r], pop.get<droits_cumul::SalairePorteAuCompte>()[r],
                          pop.get<droits_cumul::TrimestresCotises>()[r], pop.get<droits_cumul::Jours>()[r],
                          pop.get<droits_cumul::Points>()[r]};
    };
    for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
        const auto x = row(ra, a[k]);
        const auto y = row(rb, b[k]);
        if (x != y) {
            return std::min(std::get<0>(x), std::get<0>(y));
        }
    }
    if (a.size() > b.size()) {
        return ra.get<Debut>()[a[b.size()]];
    }
    if (b.size() > a.size()) {
        return rb.get<Debut>()[b[a.size()]];
    }
    return std::nullopt;
}

/// Premier écart, droits et réductions compris. La même année, celui des droits : une pension qui
/// change déplace aussi la réduction de l'année, et sa date est plus précise que le 1er janvier.
std::optional<Date> avec_les_reductions(std::optional<Date> droits, std::optional<Date> reductions) noexcept {
    return droits && reductions && year_of(*droits) == year_of(*reductions) ? droits : min_date(droits, reductions);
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

/// Champ de Liquidation d'une pension propre.
std::optional<Cents> Liquidation::* liquidation_de(Regime r) {
    switch (r) {
        case Regime::Rg: return &Liquidation::rg;
        case Regime::AgircArrco: return &Liquidation::aa;
        case Regime::Sre: return &Liquidation::sre;
        case Regime::Cnracl: return &Liquidation::cnracl;
        case Regime::Rafp: return &Liquidation::rafp;
    }
    return nullptr;
}

/// Cumuls des tables appariées, dans l'ordre des colonnes ; sans préfixe, régime général.
struct ColonneCumul {
    std::string_view name;
    Indicator indicateur;
    Cents (*valeur)(const Servi&);
};
constexpr std::array kCumuls{
    ColonneCumul{"pension_cumul", Indicator::PensionCumul, [](const Servi& s) { return s.pension; }},
    ColonneCumul{"reversion_cumul", Indicator::ReversionCumul, [](const Servi& s) { return s.reversion; }},
    ColonneCumul{"aa_pension_cumul", Indicator::AaPensionCumul, [](const Servi& s) { return s.aa_pension; }},
    ColonneCumul{"aa_reversion_cumul", Indicator::AaReversionCumul, [](const Servi& s) { return s.aa_reversion; }},
    ColonneCumul{"sre_pension_cumul", Indicator::SrePensionCumul, [](const Servi& s) { return s.sre_pension; }},
    ColonneCumul{"sre_reversion_cumul", Indicator::SreReversionCumul, [](const Servi& s) { return s.sre_reversion; }},
    ColonneCumul{"cnracl_pension_cumul", Indicator::CnraclPensionCumul,
                 [](const Servi& s) { return s.cnracl_pension; }},
    ColonneCumul{"cnracl_reversion_cumul", Indicator::CnraclReversionCumul,
                 [](const Servi& s) { return s.cnracl_reversion; }},
    ColonneCumul{"rafp_pension_cumul", Indicator::RafpPensionCumul, [](const Servi& s) { return s.rafp_pension; }},
    ColonneCumul{"rafp_reversion_cumul", Indicator::RafpReversionCumul,
                 [](const Servi& s) { return s.rafp_reversion; }},
    ColonneCumul{"aspa_cumul", Indicator::AspaCumul, [](const Servi& s) { return s.aspa; }},
    ColonneCumul{"total_cumul", Indicator::TotalCumul, [](const Servi& s) { return s.total(); }},
    ColonneCumul{"rafp_capital_cumul", Indicator::RafpCapitalCumul, [](const Servi& s) { return s.rafp_capital; }},
    ColonneCumul{"reduction_base_cumul", Indicator::ReductionBaseCumul,
                 [](const Servi& s) { return s.reduction_base; }},
    ColonneCumul{"reduction_complementaire_cumul", Indicator::ReductionComplementaireCumul,
                 [](const Servi& s) { return s.reduction_complementaire; }},
    ColonneCumul{"suspension_cumul", Indicator::SuspensionCumul, [](const Servi& s) { return s.suspension; }},
    ColonneCumul{"total_servi_cumul", Indicator::TotalServiCumul, [](const Servi& s) { return s.total_servi(); }},
};

/// Pensions à la liquidation, dans l'ordre des colonnes : `name`, puis le nom court des effectifs.
struct ColonneLiquidation {
    std::string_view name;
    std::string_view effectif;
    std::optional<Cents> (*valeur)(const Liquidation&);
};
constexpr std::array kLiquidations{
    ColonneLiquidation{"pension_liq", "pension_rg", [](const Liquidation& l) { return l.rg; }},
    ColonneLiquidation{"aa_pension_liq", "pension_aa", [](const Liquidation& l) { return l.aa; }},
    ColonneLiquidation{"sre_pension_liq", "pension_sre", [](const Liquidation& l) { return l.sre; }},
    ColonneLiquidation{"cnracl_pension_liq", "pension_cnracl", [](const Liquidation& l) { return l.cnracl; }},
    ColonneLiquidation{"rafp_pension_liq", "pension_rafp", [](const Liquidation& l) { return l.rafp; }},
    ColonneLiquidation{"total_pension_liq", "pension", [](const Liquidation& l) { return l.total(); }},
};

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
                                                  CareerWindow window, const SalaireParams* salaires) {
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), n);
    EpisodeColumns cols = episode_columns(pop);
    cols.salarie = SalarieColumns{salaires, pop.get<episodes::Person>(), pop.get<persons::BirthDate>()};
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
    servi_.resize(n);
    const auto death = pop.get<persons::DeathDate>();
    const Date jan1 = first_day_of(y);
    const Date suivant = first_day_of(y + years{1});
    const double prix = indices_->prix(y);
    // Mois m de y servis : 1er de m >= date d'effet, < fin et <= décès. Le mois du décès est dû en
    // entier, même s'il commence ce jour-là (est_due, cumul.catala_fr).
    const auto mois_servis = [&](PersonId p, Date effet, std::optional<Date> fin) -> std::int64_t {
        const Date debut = std::max(effet, jan1);
        Date borne = suivant;
        if (death[p]) {
            borne = std::min(borne, first_of_month_plus(*death[p], std::chrono::months{1}));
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
    const auto capital = pop.get<pensions::Capital>();
    for (const PensionId id : pop.table<Pensions>().row_ids()) {
        Servi& servi = servi_[person[id].value()];
        if (capital[id] > Cents{0}) {
            if (start[id] >= jan1 && start[id] < suivant) {
                servi.rafp_capital += macro::en_euros_constants(capital[id], prix);
            }
            continue;
        }
        if (is_reversion(kind[id]) && regime[id] != Regime::AgircArrco) {
            continue;  // comptée plus bas
        }
        const std::int64_t mois = mois_servis(person[id], start[id], end[id]);
        if (mois == 0) {
            continue;
        }
        const std::size_t r = id.value();
        const Cents monthly = r < snapshot_.size() ? snapshot_[r] : at_start[id];
        servi.*cumul_de(regime[id], kind[id]) += macro::en_euros_constants(monthly * mois, prix);
    }
    // Réversions, sauf celle de l'Agirc-Arrco : la mensualité change en cours d'année, la
    // législation tient le compte.
    const auto beneficiaire = pop.get<droits_reversion::Person>();
    const auto regime_droit = pop.get<droits_reversion::Regime>();
    const auto servi_annee = pop.get<droits_reversion::ServiAnnee>();
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        const PersonId p = beneficiaire[r];
        if (legislation::vivant_le(death[p], jan1)) {
            servi_[p.value()].*cumul_de(regime_droit[r], PensionKind::Reversion) +=
                macro::en_euros_constants(servi_annee[r], prix);
        }
    }
    // ASPA : rien ne change entre deux 1ers janvier. Les lignes ajoutées pendant y ne
    // commencent qu'au 1er janvier y+1, les lignes closes ont un montant nul.
    const auto allocataire = pop.get<allocations::Person>();
    for (std::size_t r = 0; r < snapshot_aspa_.size(); ++r) {
        const PersonId p = allocataire[AllocationId{static_cast<AllocationId::rep>(r)}];
        servi_[p.value()].aspa += macro::en_euros_constants(snapshot_aspa_[r] * mois_servis(p, jan1, std::nullopt), prix);
    }
    // Ce que le cumul d'un emploi et d'une retraite retient sur les pensions de y.
    const auto cumulant = pop.get<reductions_cumul::Person>();
    const auto annee = pop.get<reductions_cumul::Year>();
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        if (annee[r] != y) {
            continue;
        }
        Servi& servi = servi_[cumulant[r].value()];
        servi.reduction_base += macro::en_euros_constants(pop.get<reductions_cumul::ReductionBase>()[r], prix);
        servi.reduction_complementaire +=
            macro::en_euros_constants(pop.get<reductions_cumul::ReductionComplementaire>()[r], prix);
        servi.suspension += macro::en_euros_constants(pop.get<reductions_cumul::SuspensionBase>()[r], prix);
    }
}

// --- Champ de la réforme --------------------------------------------------------------

namespace {

/// Leviers de ReformeRg, rangés par famille : chaque champ est dans une seule.
struct FamillesRg {
    legislation::ReformeRg reversion;
    legislation::ReformeRg minimum;
    legislation::ReformeRg age;
    legislation::ReformeRg duree;
    legislation::ReformeRg autres;  ///< pension propre, tout levier nouveau compris
};

FamillesRg familles(const legislation::ReformeRg& r) {
    FamillesRg f{.reversion = {}, .minimum = {}, .age = {}, .duree = {}, .autres = r};
    const auto ranger = [&](legislation::ReformeRg& famille, auto... champ) {
        ((famille.*champ = r.*champ, (f.autres.*champ).reset()), ...);
    };
    using R = legislation::ReformeRg;
    ranger(f.reversion, &R::reversion_effet_a_partir_du, &R::plafond_ressources_reversion, &R::taux_reversion,
           &R::age_reversion, &R::heures_smic_plafond_reversion, &R::coefficient_menage_reversion,
           &R::abattement_activite_reversion, &R::taux_majoration_reversion);
    ranger(f.minimum, &R::minimum_effet_a_partir_du, &R::coefficient_minimum_simple, &R::coefficient_minimum_majore,
           &R::seuil_minimum_majore, &R::coefficient_plafond_minimum);
    ranger(f.age, &R::decalage_age_ouverture_droits, &R::decalage_aod_nes_a_partir_du,
           &R::decalage_aod_effet_a_partir_du);
    ranger(f.duree, &R::decalage_duree_requise, &R::decalage_duree_effet_a_partir_du);
    return f;
}

/// Plus ancienne date des scénarios où la famille est réglée ; absente si elle l'est de même façon
/// des deux côtés. Une date non renseignée vaut « depuis toujours ».
template <class Famille, class DateDe>
std::optional<Date> premiere_date(const Famille& reference, const Famille& reforme, DateDe date_de) {
    if (reference == reforme) {
        return std::nullopt;
    }
    Date d = Date::max();
    for (const Famille* f : {&reference, &reforme}) {
        if (*f != Famille{}) {
            d = std::min(d, date_de(*f).value_or(kToujours));
        }
    }
    return d;
}

}  // namespace

ReformScope reform_scope(const Leviers& reference, const Leviers& reforme, Date nouvelles_regles,
                         const std::optional<Anticipation>& anticipation) {
    ReformScope scope;
    // Date avant laquelle rien ne change : la plus ancienne des dates d'effet.
    const auto effet = [&](std::optional<Date> d) {
        if (d) {
            scope.effect_from = std::min(scope.effect_from.value_or(Date::max()), *d);
        }
    };
    // Et celle des leviers qui visent une génération, que lit la valeur d'un départ.
    std::optional<Date> generations;
    const auto effet_generations = [&](std::optional<Date> d) {
        effet(d);
        generations = min_date(generations, d);
    };
    const FamillesRg fa = familles(reference.rg);
    const FamillesRg fb = familles(reforme.rg);
    using R = legislation::ReformeRg;
    scope.reversion_from =
        premiere_date(fa.reversion, fb.reversion, [](const R& r) { return r.reversion_effet_a_partir_du; });
    effet(scope.reversion_from);
    scope.pension_from = premiere_date(fa.minimum, fb.minimum, [](const R& r) { return r.minimum_effet_a_partir_du; });
    effet(scope.pension_from);
    if (fa.autres != fb.autres) {
        scope.born_from = kToujours;
        effet_generations(kToujours);
    } else {
        scope.born_from = premiere_date(fa.age, fb.age, [](const R& r) { return r.decalage_aod_nes_a_partir_du; });
        effet_generations(premiere_date(fa.age, fb.age, [](const R& r) { return r.decalage_aod_effet_a_partir_du; }));
    }
    // Durée requise : toutes les générations, mais des pensions prenant effet à compter d'une date.
    if (const auto d =
            premiere_date(fa.duree, fb.duree, [](const R& r) { return r.decalage_duree_effet_a_partir_du; })) {
        scope.born_from = kToujours;
        effet_generations(d);
    }
    // Points acquis et valeur du point : toutes les générations, pensions en cours comprises.
    if (const auto d = premiere_date(reference.agirc_arrco, reforme.agirc_arrco,
                                     [](const auto& r) { return r.effet_a_partir_du; })) {
        scope.born_from = kToujours;
        effet_generations(d);
    }
    scope.aspa_from =
        premiere_date(reference.aspa, reforme.aspa, [](const auto& r) { return r.effet_a_partir_du; });
    effet(scope.aspa_from);
    scope.publique_from = premiere_date(reference.fp, reforme.fp, [](const auto& r) { return r.effet_a_partir_du; });
    effet(scope.publique_from);
    // Une personne dont la première jouissance est entre les deux dates d'application change de jeu
    // de règles ; après la plus tardive, les autres leviers la touchent dans les deux scénarios.
    const Date date_reference = reference.cumul.date_application.value_or(nouvelles_regles);
    const Date date_reforme = reforme.cumul.date_application.value_or(nouvelles_regles);
    legislation::ReformeCumul a = reference.cumul;
    legislation::ReformeCumul b = reforme.cumul;
    a.date_application.reset();
    b.date_application.reset();
    if (a != b || date_reference != date_reforme) {
        scope.cumul = CumulScope{.jouissance_from = std::min(date_reference, date_reforme),
                                 .regles_until = std::max(date_reference, date_reforme),
                                 .autres_leviers = a != b};
        effet(scope.cumul->jouissance_from);
    }
    // Les leviers que lit la valeur d'un départ. Une décision du 31 décembre connaît les réformes
    // annoncées ce jour-là ou avant : elle porte sur l'année qui suit.
    const std::optional<Date> lus = min_date(generations, min_date(scope.pension_from, scope.publique_from));
    if (anticipation && lus) {
        const std::optional<Date>& annonce = anticipation->annonce;
        scope.departs = DepartScope{
            .depuis = annonce ? std::min(first_day_of(year_of(*annonce) + years{1}), *lus) : kToujours,
            .age_examen = anticipation->age_examen,
            .age_limite = anticipation->age_limite,
            .effet_generations = generations};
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

/// Départs encore à décider (DepartScope) : premier jour où celui de chacun peut différer, et ses
/// conséquences avec lui ; Date::max() pour les autres. `t0` : les départs antérieurs sont rejoués, communs.
std::vector<Date> departs_a_decider(const Population& ref, const ReformScope& scope, Date t0) {
    const std::size_t n = ref.size<Persons>();
    std::vector<Date> out(n, Date::max());
    if (!scope.departs) {
        return out;
    }
    const DepartScope& d = *scope.departs;
    const Date depuis = std::max(d.depuis, t0);
    const Date fin = first_day_of(ref.first_unsimulated_year());
    const auto birth = ref.get<persons::BirthDate>();
    const auto death = ref.get<persons::DeathDate>();
    const auto depart = ref.get<persons::DateDepart>();
    std::vector<unsigned char> services(n, 0);
    if (scope.publique_from) {
        for (const PersonId p : ref.get<droits_fp::Person>()) {
            services[p.value()] = 1;
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = person_at(i);
        if (depart[p] && *depart[p] < depuis) {
            continue;
        }
        // Première année où la personne est candidate, et dernière date qu'elle envisage : le premier 1er du
        // mois où elle a `age_limite` ans. Plus tard, elle part dès que le droit s'ouvre,
        // quel que soit le montant.
        const Date candidature = std::max(depuis, first_day_of(year_of(add_years(birth[p], d.age_examen))));
        const Date anniversaire = add_years(birth[p], d.age_limite);
        const Date mois = first_of_month_plus(anniversaire, std::chrono::months{0});
        const Date limite = mois == anniversaire ? mois : first_of_month_plus(anniversaire, std::chrono::months{1});
        const auto envisage = [&](const std::optional<Date>& effet) { return effet && *effet <= limite; };
        const bool lit = (scope.born_from && birth[p] >= *scope.born_from && envisage(d.effet_generations)) ||
                         envisage(scope.pension_from) || (services[i] != 0 && envisage(scope.publique_from));
        if (lit && candidature < fin && legislation::vivant_le(death[p], candidature)) {
            out[i] = candidature;
        }
    }
    return out;
}

Champ champ(const Population& ref, const ReformScope& scope, Date t0) {
    const std::size_t n = ref.size<Persons>();
    Champ c{std::vector<unsigned char>(n, 0), std::vector<Link>(n, Link::None)};
    const auto birth = ref.get<persons::BirthDate>();
    const auto death = ref.get<persons::DeathDate>();

    // Visés par la pension propre : âge ou montant (`born_from`), minimum (`pension_from`), puis,
    // plus bas, pension publique (`publique_from`) et règles du cumul (`cumul`).
    const auto ne_apres = [&](PersonId p) { return scope.born_from && birth[p] >= *scope.born_from; };
    const std::vector<Date> a_decider = departs_a_decider(ref, scope, t0);
    const auto peut_partir_autrement = [&](PersonId p) { return a_decider[p.value()] != Date::max(); };
    std::vector<unsigned char> propre(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = person_at(i);
        const bool minimum = scope.pension_from && legislation::vivant_le(death[p], *scope.pension_from);
        propre[i] = ne_apres(p) || peut_partir_autrement(p) || minimum ? 1 : 0;
    }
    if (scope.pension_from) {
        for (const PensionId r : ref.table<Pensions>().row_ids()) {
            const PersonId p = ref.get<pensions::Person>()[r];
            if (ref.get<pensions::Regime>()[r] == Regime::Rg &&
                ref.get<pensions::Kind>()[r] == PensionKind::DroitPropre &&
                ref.get<pensions::Start>()[r] < *scope.pension_from && !ne_apres(p) && !peut_partir_autrement(p)) {
                propre[p.value()] = 0;
            }
        }
    }
    // Premier jour où les pensions de chacun, réversions comprises, peuvent changer. Une
    // réversion n'existe pas avant le mois qui suit le décès : le défunt n'en dépend pas.
    // Un départ déplacé peut venir avant l'effet de la réforme ; l'ASPA du 1er janvier de son
    // année était déjà fixée.
    const Date effet_reforme = scope.effect_from.value_or(kToujours);
    const auto propre_depuis = [&](PersonId p) {
        return peut_partir_autrement(p) ? std::min(effet_reforme, a_decider[p.value()] + std::chrono::days{1})
                                        : effet_reforme;
    };
    std::vector<Date> change_depuis(n, Date::max());
    for (std::size_t i = 0; i < n; ++i) {
        if (propre[i] != 0) {
            change_depuis[i] = propre_depuis(person_at(i));
        }
    }

    // Visés par la pension publique, à partir de son effet. `transmet` : défunts dont la
    // réversion publique change aussi, pension propre ou mort sans pension. Plus bas, s'y ajoutent ceux
    // dont le départ, ou la seconde pension, peut changer.
    std::vector<unsigned char> transmet(n, 0);
    if (scope.publique_from) {
        for (const PersonId p : ref.get<droits_fp::Person>()) {
            transmet[p.value()] = death[p] && first_of_month_plus(*death[p], std::chrono::months{1}) >= *scope.publique_from;
        }
        for (const PensionId r : ref.table<Pensions>().row_ids()) {
            const PensionKind kind = ref.get<pensions::Kind>()[r];
            if (!is_public_base(ref.get<pensions::Regime>()[r]) ||
                (kind != PensionKind::DroitPropre && kind != PensionKind::Progressive)) {
                continue;
            }
            const std::size_t i = ref.get<pensions::Person>()[r].value();
            const Date debut = ref.get<pensions::Start>()[r];
            const bool visee = debut >= *scope.publique_from;
            // La fraction d'une retraite progressive ne se transmet pas : seule compte la date du décès.
            if (kind == PensionKind::DroitPropre) {
                transmet[i] = visee;
            }
            if (visee) {
                propre[i] = 1;
                change_depuis[i] = std::min(change_depuis[i], std::max(effet_reforme, debut));
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (peut_partir_autrement(person_at(i)) && death[person_at(i)]) {
            transmet[i] = 1;
        }
    }
    c.concerned = propre;

    // Visés par les règles du cumul, à partir de leur première année de cumul. Qui change de jeu de
    // règles peut avoir une autre seconde pension, une autre suspension : il lie aussi.
    if (scope.cumul) {
        std::vector<Date> jouissance(n, Date::max());
        for (const PensionId r : ref.table<Pensions>().row_ids()) {
            const PensionKind kind = ref.get<pensions::Kind>()[r];
            const Regime regime = ref.get<pensions::Regime>()[r];
            if ((kind == PensionKind::DroitPropre || kind == PensionKind::Progressive) &&
                (regime == Regime::Rg || is_public_base(regime))) {
                Date& d = jouissance[ref.get<pensions::Person>()[r].value()];
                d = std::min(d, ref.get<pensions::Start>()[r]);
            }
        }
        for (const ReductionCumulId r : ref.table<ReductionsCumul>().row_ids()) {
            const PersonId p = ref.get<reductions_cumul::Person>()[r];
            const std::size_t i = p.value();
            if (!scope.cumul->vise(jouissance[i])) {
                continue;
            }
            c.concerned[i] = 1;
            if (scope.cumul->change_de_regles(jouissance[i])) {
                propre[i] = 1;
                if (death[p]) {
                    transmet[i] = 1;
                }
                // L'ASPA du 1er janvier de cette année-là était déjà fixée.
                change_depuis[i] = std::min(
                    change_depuis[i], first_day_of(ref.get<reductions_cumul::Year>()[r]) + std::chrono::days{1});
            }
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
        const auto reversion_change = [&](Date depuis) {
            change_depuis[p.value()] = std::min(change_depuis[p.value()], std::max(depuis, premier_effet));
        };
        if (scope.reversion_from && (effet[r] ? *effet[r] >= *scope.reversion_from
                                              : legislation::vivant_le(death[p], *scope.reversion_from))) {
            c.concerned[p.value()] = 1;
            reversion_change(effet_reforme);
        }
        const auto lier_par = [&](PersonId q) {
            c.link[p.value()] = Link::Reversion;
            reversion_change(propre_depuis(q));
        };
        if (ne_apres(origin[r]) || peut_partir_autrement(origin[r])) {
            lier_par(origin[r]);
        }
        for (const UnionId u : unions_de[p]) {
            const PersonId q = a[u] == p ? b[u] : a[u];
            if (propre[q.value()] != 0 && (!end[u] || *end[u] > premier_effet)) {
                lier_par(q);
            }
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
            if (!death[q] || (!ne_apres(q) && transmet[q.value()] == 0)) {
                continue;
            }
            const Date premier_effet = first_of_month_plus(*death[q], std::chrono::months{1});
            if (legislation::vivant_le(death[p], premier_effet)) {
                c.link[p.value()] = Link::Reversion;
                change_depuis[p.value()] =
                    std::min(change_depuis[p.value()], std::max(propre_depuis(q), premier_effet));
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
    const auto rc_a = group_by<reductions_cumul::Person>(ref.table<ReductionsCumul>(), n);
    const auto rc_b = group_by<reductions_cumul::Person>(reform.table<ReductionsCumul>(), n);
    const auto dc_a = group_by<droits_cumul::Person>(ref.table<DroitsCumul>(), n);
    const auto dc_b = group_by<droits_cumul::Person>(reform.table<DroitsCumul>(), n);
    const EpisodeColumns ca = episode_columns(ref);
    const EpisodeColumns cb = episode_columns(reform);
    const Date t0_start = first_day_of(spec.t0);
    const Champ vises = champ(ref, spec.scope, t0_start);
    const Fenetre horizon{t0_start, first_day_of(spec.last_year + years{1})};

    const auto liquidation = [&](const Population& pop, std::span<const PensionId> rows, std::optional<Date>& effet_rg) {
        Liquidation l;
        for (const PensionId r : rows) {
            if (pop.get<pensions::Kind>()[r] != PensionKind::DroitPropre || pop.get<pensions::Capital>()[r] > Cents{0}) {
                continue;
            }
            const Regime regime = pop.get<pensions::Regime>()[r];
            const Date effet = pop.get<pensions::Start>()[r];
            if (regime == Regime::Rg) {
                effet_rg = effet;
            }
            l.*liquidation_de(regime) = macro::en_euros_constants(pop.get<pensions::AmountAtStart>()[r],
                                                                  spec.indices->prix(year_of(effet)));
        }
        return l;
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
        x.liq_ref = liquidation(ref, pn_a[p], x.effet_rg_ref);
        x.liq_reform = liquidation(reform, pn_b[p], x.effet_rg_reform);
        x.servi_ref = cumul_ref.de(p);
        x.servi_reform = cumul_reform.de(p);
        x.emploi_ref = employment_days(bilan(ca, ep_a[p], horizon));
        x.emploi_reform = employment_days(bilan(cb, ep_b[p], horizon));

        std::optional<Date> d = first_episode_difference(ref, ep_a[p], reform, ep_b[p]);
        if (death_a[p] != death_b[p]) {
            d = min_date(d, min_date(death_a[p], death_b[p]));
        }
        if (d) {
            x.divergence = d;
            x.divergence_kind = (death_a[p] == death_b[p] && x.departure_ref == d) ? DivergenceKind::AtReferenceDeparture
                                                                                   : DivergenceKind::Other;
        } else if (const auto l = avec_les_reductions(
                       min_date(min_date(min_date(first_legislation_difference(ref, dr_a[p], pn_a[p], reform, dr_b[p], pn_b[p]),
                                                  first_droits_cumul_difference(ref, dc_a[p], reform, dc_b[p])),
                                         first_points_difference(ref, aa_a[p], reform, aa_b[p])),
                                min_date(first_services_difference(ref, fp_a[p], reform, fp_b[p]),
                                         min_date(first_reversion_difference(ref, rv_a[p], reform, rv_b[p]),
                                                  first_allocation_difference(ref, al_a[p], reform, al_b[p])))),
                       first_reduction_difference(ref, rc_a[p], reform, rc_b[p]))) {
            x.divergence = l;
            x.divergence_kind = DivergenceKind::LegislationOnly;
        } else if (x.servi_ref != x.servi_reform) {
            // Mêmes lignes à la fin, mais pas les mêmes montants servis : une réversion ou
            // une allocation réduite un temps dans un seul scénario. Date : celle du premier
            // droit servi.
            for (const DroitsReversionId r : rv_a[p]) {
                const auto champ = cumul_de(ref.get<droits_reversion::Regime>()[r], PensionKind::Reversion);
                if (x.servi_ref.*champ != x.servi_reform.*champ) {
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
        Montants,  // référence, réforme et écart de chaque pension à la liquidation, puis de chaque cumul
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
    assert(t.columns.size() == Montants);
    for (const ColonneLiquidation& l : kLiquidations) {
        const std::string name{l.name};
        t.columns.push_back(nullable(int64_col(name + "_ref")));
        t.columns.push_back(nullable(int64_col(name + "_reforme")));
        t.columns.push_back(nullable(int64_col("delta_" + name)));
    }
    for (const ColonneCumul& c : kCumuls) {
        const std::string name{c.name};
        t.columns.push_back(int64_col(name + "_ref"));
        t.columns.push_back(int64_col(name + "_reforme"));
        t.columns.push_back(int64_col("delta_" + name));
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
        std::size_t k = Montants;
        for (const ColonneLiquidation& l : kLiquidations) {
            const std::optional<Cents> ref = l.valeur(x.liq_ref);
            const std::optional<Cents> reform = l.valeur(x.liq_reform);
            const std::optional<Cents> delta = ref && reform ? std::optional{*reform - *ref} : std::nullopt;
            for (const std::optional<Cents>& v : {ref, reform, delta}) {
                push_opt(c[k], i64(c[k]), v, as_cents);
                ++k;
            }
        }
        for (const ColonneCumul& cumul : kCumuls) {
            const Cents ref = cumul.valeur(x.servi_ref);
            const Cents reform = cumul.valeur(x.servi_reform);
            for (const Cents v : {ref, reform, reform - ref}) {
                i64(c[k++]).push_back(v.value());
            }
        }
        i32(c[k++]).push_back(x.emploi_ref.value());
        i32(c[k++]).push_back(x.emploi_reform.value());
        i32(c[k++]).push_back((x.emploi_reform - x.emploi_ref).value());
        push_opt(c[k], d32(c[k]), x.divergence, as_date);
        codes(c[k + 1]).push_back(code(x.divergence_kind));
        assert(k + 2 == c.size());
    }
    return t;
}

namespace {

/// Mesures d'une personne dans les agrégats appariés, dans l'ordre des colonnes :
/// `ajouter(avant, tronc, apres, valeur)`, le nom étant la concaténation des trois premiers.
/// Effectifs et sommes exactes ; les montants sont en centimes constants.
template <class F>
void mesurer(const PairedPerson& x, const F& ajouter) {
    const auto compter = [&](std::string_view nom, bool oui) { ajouter("", nom, "", oui ? 1 : 0); };
    compter("persons", true);                       // personnes du champ
    compter("concerned", x.concerned);              // visées par la réforme
    compter("linked", x.linked() && !x.concerned);  // non visées, mais liées à une personne visée
    compter("diverged", x.divergence_kind != DivergenceKind::None);  // trajectoires différentes
    // Départ : épisode de retraite.
    const bool parties = x.departure_ref && x.departure_reform;
    compter("departed_ref", x.departure_ref.has_value());
    compter("departed_reforme", x.departure_reform.has_value());
    compter("departed_both", parties);
    const auto age = [&](std::optional<Date> d) { return d ? age_in_months(x.birth, *d) : 0; };
    ajouter("sum_", "age_departure_months", "_ref", age(x.departure_ref));  // mois révolus, parmi departed_ref
    ajouter("sum_", "age_departure_months", "_reforme", age(x.departure_reform));  // parmi departed_reforme
    ajouter("sum_", "delta_departure_months", "",  // parmi departed_both
            parties ? months_between(*x.departure_ref, *x.departure_reform) : 0);
    // Pensions propres à la liquidation, par régime puis tous régimes. À part du départ : une
    // personne partie peut attendre encore sa pension du régime général. Effectifs, puis sommes :
    // référence parmi with_…_ref, réforme parmi with_…_reforme, écart parmi with_…_both.
    for (const ColonneLiquidation& l : kLiquidations) {
        const std::optional<Cents> ref = l.valeur(x.liq_ref);
        const std::optional<Cents> reform = l.valeur(x.liq_reform);
        ajouter("with_", l.effectif, "_ref", ref ? 1 : 0);
        ajouter("with_", l.effectif, "_reforme", reform ? 1 : 0);
        ajouter("with_", l.effectif, "_both", ref && reform ? 1 : 0);
        ajouter("sum_", l.name, "_ref", ref.value_or(Cents{0}).value());
        ajouter("sum_", l.name, "_reforme", reform.value_or(Cents{0}).value());
        ajouter("sum_delta_", l.name, "", ref && reform ? (*reform - *ref).value() : 0);
    }
    // Personnes à qui une réversion du régime général, ou l'ASPA, a été servie sur l'horizon.
    compter("with_reversion_ref", x.servi_ref.reversion > Cents{0});
    compter("with_reversion_reforme", x.servi_reform.reversion > Cents{0});
    compter("with_aspa_ref", x.servi_ref.aspa > Cents{0});
    compter("with_aspa_reforme", x.servi_reform.aspa > Cents{0});
    for (const ColonneCumul& c : kCumuls) {
        ajouter("sum_", c.name, "_ref", c.valeur(x.servi_ref).value());
        ajouter("sum_", c.name, "_reforme", c.valeur(x.servi_reform).value());
    }
    ajouter("sum_", "jours_emploi", "_ref", x.emploi_ref.value());
    ajouter("sum_", "jours_emploi", "_reforme", x.emploi_reform.value());
}

constexpr std::size_t kDecileCells = 11;  // 0 : non classé, 1 à 10

}  // namespace

TableData paired_aggregates_table(std::span<const PairedPerson> paired, const PairedKeys& keys) {
    TableData t;
    add_paired_keys(t, keys);
    t.columns.push_back(int32_col("generation"));
    t.columns.push_back(dict_col<Sex>("sex"));
    t.columns.push_back(nullable(int32_col("decile")));
    const std::size_t cles = t.columns.size();
    mesurer(PairedPerson{}, [&](std::string_view avant, std::string_view tronc, std::string_view apres, std::int64_t) {
        t.columns.push_back(int64_col(std::string{avant} + std::string{tronc} + std::string{apres}));
    });
    const std::size_t mesures = t.columns.size() - cles;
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
    // Une ligne de `mesures` sommes par cellule ; la première est l'effectif.
    std::vector<std::int64_t> cells(generations * sexes * kDecileCells * mesures, 0);
    for (const PairedPerson& x : paired) {
        const auto g = static_cast<std::size_t>(static_cast<int>(x.generation) - gmin);
        const auto s = static_cast<std::size_t>(code(x.sex));
        const std::size_t d = x.decile ? static_cast<std::size_t>(static_cast<std::uint8_t>(*x.decile)) : 0U;
        std::size_t k = ((g * sexes + s) * kDecileCells + d) * mesures;
        mesurer(x, [&](std::string_view, std::string_view, std::string_view, std::int64_t v) { cells[k++] += v; });
    }
    for (std::size_t g = 0; g < generations; ++g) {
        for (std::size_t s = 0; s < sexes; ++s) {
            for (std::size_t d = 0; d < kDecileCells; ++d) {
                const std::size_t debut = ((g * sexes + s) * kDecileCells + d) * mesures;
                if (cells[debut] == 0) {
                    continue;
                }
                push_paired_keys(t, keys);
                i32(t.columns[3]).push_back(static_cast<std::int32_t>(gmin + static_cast<int>(g)));
                codes(t.columns[4]).push_back(static_cast<std::int8_t>(s));
                i32(t.columns[5]).push_back(static_cast<std::int32_t>(d));
                t.columns[5].valid.push_back(d == 0 ? 0 : 1);
                for (std::size_t k = 0; k < mesures; ++k) {
                    i64(t.columns[cles + k]).push_back(cells[debut + k]);
                }
            }
        }
    }
    return t;
}

std::string_view indicator_name(Indicator i) noexcept {
    switch (i) {
        case Indicator::JoursEmploi: return "jours_emploi";
        case Indicator::AgeDepartureMonths: return "age_departure_months";
        case Indicator::PensionLiq: return "pension_liq";
        case Indicator::TotalPensionLiq: return "total_pension_liq";
        case Indicator::PensionCumul:
        case Indicator::ReversionCumul:
        case Indicator::AaPensionCumul:
        case Indicator::AaReversionCumul:
        case Indicator::SrePensionCumul:
        case Indicator::SreReversionCumul:
        case Indicator::CnraclPensionCumul:
        case Indicator::CnraclReversionCumul:
        case Indicator::RafpPensionCumul:
        case Indicator::RafpReversionCumul:
        case Indicator::AspaCumul:
        case Indicator::TotalCumul:
        case Indicator::RafpCapitalCumul:
        case Indicator::ReductionBaseCumul:
        case Indicator::ReductionComplementaireCumul:
        case Indicator::SuspensionCumul:
        case Indicator::TotalServiCumul: break;  // nom de la colonne du cumul
    }
    const auto cumul = std::ranges::find(kCumuls, i, &ColonneCumul::indicateur);
    return cumul != kCumuls.end() ? cumul->name : "?";
}

std::vector<GenerationMeans> generation_means(std::span<const PairedPerson> paired) {
    // Sommes exactes par (génération, sexe ou ensemble), divisées une fois à la fin.
    using Valeurs = std::array<std::int64_t, kIndicatorCount>;
    struct Sums {
        std::int64_t persons = 0;
        std::array<std::int64_t, 2> departed{};
        std::array<std::int64_t, 2> liquidated{};  // une pension du régime général
        std::array<std::int64_t, 2> pensioned{};   // une pension propre, tous régimes
        std::array<Valeurs, 2> sum{};
    };
    const auto rang = [](Indicator i) { return static_cast<std::size_t>(i); };
    // Âge au départ : parmi les partants du scénario ; pension à la liquidation : parmi ceux
    // dont la pension (du régime général, ou d'un régime au moins) est ouverte ; les autres
    // indicateurs, sur tous.
    const auto effectif_de = [&](const Sums& g, std::size_t s, std::size_t k) {
        if (k == rang(Indicator::AgeDepartureMonths)) {
            return g.departed[s];
        }
        if (k == rang(Indicator::TotalPensionLiq)) {
            return g.pensioned[s];
        }
        return k == rang(Indicator::PensionLiq) ? g.liquidated[s] : g.persons;
    };
    const auto valeurs = [&](const PairedPerson& x, const Servi& servi, Jours emploi, std::optional<Date> depart,
                             const Liquidation& liquidation) {
        Valeurs v{};
        for (const ColonneCumul& c : kCumuls) {
            v[rang(c.indicateur)] = c.valeur(servi).value();
        }
        v[rang(Indicator::JoursEmploi)] = emploi.value();
        if (depart) {
            v[rang(Indicator::AgeDepartureMonths)] = age_in_months(x.birth, *depart);
        }
        v[rang(Indicator::PensionLiq)] = liquidation.rg.value_or(Cents{0}).value();
        v[rang(Indicator::TotalPensionLiq)] = liquidation.total().value_or(Cents{0}).value();
        return v;
    };
    // Rang 0 : les deux sexes ; puis code(sexe) + 1.
    std::map<std::pair<Year, std::size_t>, Sums> by_generation;
    for (const PairedPerson& x : paired) {
        const std::array<Valeurs, 2> v{
            valeurs(x, x.servi_ref, x.emploi_ref, x.departure_ref, x.liq_ref),
            valeurs(x, x.servi_reform, x.emploi_reform, x.departure_reform, x.liq_reform)};
        const std::array<bool, 2> parti{x.departure_ref.has_value(), x.departure_reform.has_value()};
        const std::array<bool, 2> liquide{x.liq_ref.rg.has_value(), x.liq_reform.rg.has_value()};
        const std::array<bool, 2> pensionne{x.liq_ref.total().has_value(), x.liq_reform.total().has_value()};
        for (const std::size_t groupe : {std::size_t{0}, static_cast<std::size_t>(code(x.sex)) + 1}) {
            Sums& g = by_generation[{x.generation, groupe}];
            ++g.persons;
            for (std::size_t s = 0; s < 2; ++s) {
                g.departed[s] += parti[s] ? 1 : 0;
                g.liquidated[s] += liquide[s] ? 1 : 0;
                g.pensioned[s] += pensionne[s] ? 1 : 0;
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
