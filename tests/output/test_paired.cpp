// Écarts appariés référence / réforme (tâche 11, output/paired.hpp).
//
// Cinq réformes. Premier contrefactuel (scenarios/aod_plus_1an.toml) : âge
// d'ouverture + 12 mois pour les assurés nés à compter du 1er janvier 1965, sur
// les pensions prenant effet à compter du 1er janvier 2028. Second
// (scenarios/reversion_sans_plafond.toml, tâche 10 de J2) : fin du plafond de
// ressources des réversions prenant effet à compter de cette date. Troisième
// (scenarios/mico_releve.toml, tâche 11 de J3) : minimum contributif majoré relevé de 100 €
// par mois, pour les pensions prenant effet à compter de cette date. Quatrième
// (scenarios/fp_traitement_reference.toml, tâche 11 de J4) : pension publique calculée sur la
// moyenne des 25 meilleures années, à compter de la même date. Cinquième
// (scenarios/cumul_anciennes_regles.toml, tâche 11 de J4 bis) : anciennes règles du cumul d'un
// emploi et d'une retraite maintenues pour les pensions d'après 2027. Les deux scénarios
// partent de la même population rejouée (copie), comme dans `microsim compare`.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/non_recours_aspa.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/population/replay.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace microsim::output;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

constexpr Date ymd(int y, unsigned m, unsigned d) {
    return sys_days{year{y} / month{m} / day{d}};
}

constexpr Date kConcernedFrom = ymd(1965, 1, 1);
constexpr Date kEffect = ymd(2028, 1, 1);

legislation::ReformeRg aod_plus_12_months() {
    legislation::ReformeRg r;
    r.decalage_age_ouverture_droits = months{12};
    r.decalage_aod_nes_a_partir_du = kConcernedFrom;
    r.decalage_aod_effet_a_partir_du = kEffect;
    return r;
}

legislation::ReformeRg reversion_sans_plafond() {
    legislation::ReformeRg r;
    r.plafond_ressources_reversion = legislation::PlafondRessources::Supprime;
    r.reversion_effet_a_partir_du = kEffect;
    return r;
}

legislation::ReformeRg minimum_releve() {
    legislation::ReformeRg r;
    r.coefficient_minimum_majore = Taux{113'405};
    r.minimum_effet_a_partir_du = kEffect;
    return r;
}

legislation::ReformeFp traitement_moyen_25_ans() {
    return {.effet_a_partir_du = kEffect, .annees_traitement_reference = years{25}};
}

/// La même réforme de la pension publique, avec le backend choisi.
template <class Legislation>
Legislation loi_traitement_moyen() {
    return Legislation{legislation::ReformeRg{}, test_hypotheses(), legislation::ReformeAgircArrco{},
                       legislation::ReformeAspa{}, traitement_moyen_25_ans()};
}

constexpr Date kNouvellesRegles = ymd(2027, 1, 1);

legislation::ReformeCumul anciennes_regles() {
    legislation::ReformeCumul r;
    r.date_application = ymd(2200, 1, 1);
    return r;
}

/// Une branche simulée : population et cumul des pensions.
struct Branch {
    Population pop;
    PensionCumul cumul;
    rng::Replication replication{0};

    Branch(const Population& initial, const legislation::ContexteRg& ctx, rng::Replication rep = rng::Replication{0})
        : pop{initial}, cumul{*ctx.indices}, replication{rep} {}

    void run_until(const EngineParams& params, const legislation::ContexteRg& ctx, Year last) {
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        const SimulationOptions opts{
            .seed = kSeed, .last_year = last, .validate = ValidateEachYear::No, .replication = replication};
        const auto r = simulate_tracked(pop, scheduler, opts, cumul);
        REQUIRE(r.has_value());
    }
};

/// Extraits par personne, départ (dates et qualification) et retraite progressive planifiés mis à part.
std::vector<PersonRecord> records_without_plan(const Population& pop) {
    auto r = person_records(pop);
    for (PersonRecord& x : r) {
        std::get<5>(x.person) = std::nullopt;
        std::get<6>(x.person) = std::nullopt;
        std::get<12>(x.person) = std::nullopt;
        // Qualifie un départ : une décision tant qu'il n'est que planifié.
        if (std::ranges::none_of(x.episodes, [](const auto& e) { return std::get<2>(e) == EpisodeState::Retirement; })) {
            std::get<10>(x.person) = std::nullopt;
        }
        // Fin des révisions d'une réversion, connue d'avance : l'âge légal du bénéficiaire, s'il
        // n'a aucun droit propre. La réforme le déplace ; ce n'est qu'une date tant qu'elle est à venir.
        for (auto& droit : x.droits_reversion) {
            if (std::get<5>(droit) >= pop.as_of()) {
                std::get<5>(droit) = std::nullopt;
            }
        }
    }
    return r;
}

/// Le relèvement de l'âge ne touche pas les âges abaissés d'une carrière longue : un départ
/// anticipé l'est dans les deux scénarios. Il peut en revanche rendre anticipé un départ qui ne
/// l'était pas, quand l'âge légal passe au-delà de sa date. Vrai si cette qualification est la
/// même, ou acquise sous la réforme seulement.
bool check_anticipe(const PersonRecord& ref, const PersonRecord& reforme) {
    const auto a = std::get<10>(ref.person);
    const auto b = std::get<10>(reforme.person);
    return a == b || (!a && b == DepartAnticipe::CarriereLongue);
}

/// Extrait sans la qualification du départ.
PersonRecord without_anticipe(PersonRecord r) {
    std::get<10>(r.person) = std::nullopt;
    return r;
}

/// Extrait sans l'ASPA : seule partie qu'une personne liée par l'ASPA peut voir changer.
PersonRecord without_aspa(PersonRecord r) {
    r.allocations.clear();
    return r;
}

/// Sans la réversion ni l'ASPA : la trajectoire, les droits et la pension propres.
/// La qualification du départ n'en fait pas partie (check_anticipe).
PersonRecord own_record(PersonRecord r) {
    std::get<10>(r.person) = std::nullopt;
    r.allocations.clear();
    r.droits_reversion.clear();
    std::erase_if(r.pensions, [](const auto& x) { return is_reversion(std::get<1>(x)); });
    return r;
}

/// Pension publique propre à sa date d'effet : montant, part de la surcote, complément
/// jusqu'au minimum garanti.
struct PensionPublique {
    Date effet;
    Cents montant;
    Cents surcote;
    Cents complement;
};

std::optional<PensionPublique> pension_publique(const PersonRecord& r) {
    for (const auto& x : r.pensions) {
        if (is_public_base(std::get<0>(x)) && std::get<1>(x) == PensionKind::DroitPropre) {
            return PensionPublique{std::get<3>(x), std::get<4>(x), std::get<7>(x), std::get<9>(x)};
        }
    }
    return std::nullopt;
}

/// Complément du minimum contributif compris dans la pension propre du régime général.
Cents minimum_rg(const PersonRecord& r) {
    for (const auto& x : r.pensions) {
        if (std::get<0>(x) == Regime::Rg && std::get<1>(x) == PensionKind::DroitPropre) {
            return std::get<9>(x);
        }
    }
    return Cents{0};
}

/// Réforme de l'âge (12 mois de plus), RAFP d'une personne partie le même jour dans les deux
/// scénarios. Elle suit l'âge légal : jamais avancée, reculée de 12 mois au plus, ou perdue si
/// le décès ou la fin de l'horizon la précède. À la même date, la prestation est identique ;
/// plus tard, les points sont les mêmes et la majoration ne baisse pas. Renvoie la date de
/// référence si elle change.
std::optional<Date> check_rafp(const PersonRecord& a, const PersonRecord& b, Year last) {
    using std::chrono::months;
    const auto rafp = [](const PersonRecord& r) {
        const auto it = std::ranges::find_if(r.pensions, [](const auto& x) {
            return std::get<0>(x) == Regime::Rafp && std::get<1>(x) == PensionKind::DroitPropre;
        });
        return it == r.pensions.end() ? std::nullopt : std::optional{*it};
    };
    const auto ref = rafp(a);
    const auto reforme = rafp(b);
    if (!ref) {
        CHECK_FALSE(reforme.has_value());
        return std::nullopt;
    }
    const Date due = std::get<3>(*ref);
    const Date au_plus_tard =
        std::chrono::sys_days{std::chrono::year_month_day{due} + months{12}};  // un 1er du mois
    if (!reforme) {
        const auto deces = std::get<3>(a.person);
        CHECK(std::min(deces.value_or(Date::max()), ymd(static_cast<int>(last) + 1, 1, 1)) <= au_plus_tard);
        CHECK(due >= kEffect);
        return due;
    }
    if (std::get<3>(*reforme) == due) {
        CHECK((*reforme == *ref));
        return std::nullopt;
    }
    CHECK(due >= kEffect);
    CHECK(std::get<3>(*reforme) > due);
    CHECK(std::get<3>(*reforme) <= au_plus_tard);
    CHECK(std::get<10>(*reforme) == std::get<10>(*ref));  // points
    CHECK(std::get<11>(*reforme) >= std::get<11>(*ref));  // majoration
    return due;
}

/// Effet de la fraction publique d'une retraite progressive, si la personne en a eu une.
std::optional<Date> fraction_publique(const PersonRecord& r) {
    for (const auto& x : r.pensions) {
        if (is_public_base(std::get<0>(x)) && std::get<1>(x) == PensionKind::Progressive) {
            return std::get<3>(x);
        }
    }
    return std::nullopt;
}

/// Date d'effet de la première prestation de réversion qui diffère entre les deux scénarios,
/// `Date::max()` si aucune. Une ligne présente d'un seul côté diffère de toute autre.
Date premiere_reversion_changee(const PersonRecord& a, const PersonRecord& b) {
    Date d = Date::max();
    for (const auto& [r, s] : {std::pair{&a, &b}, std::pair{&b, &a}}) {
        for (const auto& x : r->pensions) {
            if (is_reversion(std::get<1>(x)) && std::ranges::find(s->pensions, x) == s->pensions.end()) {
                d = std::min(d, std::get<3>(x));
            }
        }
    }
    return d;
}

/// Effet de la première réversion dont la fin des révisions diffère, `Date::max()` si aucune. Les
/// extraits taisent cette fin tant qu'elle est à venir (records_without_plan) ; paired.cpp la compte, et
/// date l'écart de l'effet de la réversion. Cas : une RAFP ouverte dans les trois derniers mois
/// simulés d'un seul scénario y fixe cette fin, trois mois plus tard.
Date premiere_fin_de_revision_changee(const Population& a, const Population& b, PersonId p) {
    const auto fins = [p](const Population& pop) {
        std::vector<std::pair<std::optional<Date>, std::optional<Date>>> v;  // effet, fin des révisions
        for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
            if (pop.get<droits_reversion::Person>()[r] == p) {
                v.emplace_back(pop.get<droits_reversion::DateEffet>()[r], pop.get<droits_reversion::DateDefinitive>()[r]);
            }
        }
        return v;
    };
    const auto x = fins(a);
    const auto y = fins(b);
    Date d = Date::max();
    for (std::size_t k = 0; k < std::min(x.size(), y.size()); ++k) {
        if (x[k].second != y[k].second) {
            d = std::min({d, x[k].first.value_or(Date::max()), y[k].first.value_or(Date::max())});
        }
    }
    return d;
}

/// Réforme de l'âge, personne partie le même jour dans les deux scénarios : 1er janvier de la première
/// année où la réduction de cumul diffère. Mêmes années, mêmes règles, mêmes revenus : seul peut
/// changer ce qui est retenu. Si toutes les pensions sont égales, l'âge légal en est la seule cause :
/// 62 ans et 9 mois à 64 ans, un an de plus sous la réforme, et le mois qui suit l'anniversaire.
std::optional<Date> check_reductions(const PairedPerson& x, const PersonRecord& a, const PersonRecord& b) {
    REQUIRE(a.reductions_cumul.size() == b.reductions_cumul.size());
    const auto propres = [](const PersonRecord& r) { return own_record(r).pensions; };
    const bool memes_pensions = propres(a) == propres(b);
    std::optional<Date> premiere;
    for (std::size_t k = 0; k < a.reductions_cumul.size(); ++k) {
        const auto& r = a.reductions_cumul[k];
        const auto& s = b.reductions_cumul[k];
        CHECK(std::get<0>(r) == std::get<0>(s));
        CHECK(std::get<1>(r) == std::get<1>(s));
        CHECK(std::get<2>(r) == std::get<2>(s));
        if (r == s) {
            continue;
        }
        if (memes_pensions) {
            const int age = static_cast<int>(std::get<0>(r)) - static_cast<int>(year_of(x.birth));
            CHECK((age >= 62 && age <= 66));
        }
        if (!premiere) {
            premiere = first_day_of(std::get<0>(r));
        }
    }
    return premiere;
}

/// Premier droit acquis en cumul intégral qui diffère, `Date::max()` si aucun : le cumul intégral
/// commence à l'âge légal, que la réforme recule.
Date premier_droit_cumul_change(const PersonRecord& a, const PersonRecord& b) {
    Date d = Date::max();
    for (const auto& [r, s] : {std::pair{&a, &b}, std::pair{&b, &a}}) {
        for (const auto& x : r->droits_cumul) {
            if (std::ranges::find(s->droits_cumul, x) == s->droits_cumul.end()) {
                d = std::min(d, std::get<1>(x));
            }
        }
    }
    return d;
}

/// Effet d'une retraite progressive que seule la réforme fait naître : elle n'est jamais prise
/// l'année d'un départ, donc un départ reculé d'une année civile l'autorise. C'est la seule façon
/// de diverger avant le départ de référence, et dans la même année que lui.
bool progressive_de_l_annee_du_depart(const PairedPerson& x, const PersonRecord& a, const PersonRecord& b) {
    const auto effet = [](const PersonRecord& r) {
        const auto it = std::ranges::find_if(r.pensions,
                                             [](const auto& y) { return std::get<1>(y) == PensionKind::Progressive; });
        return it == r.pensions.end() ? std::nullopt : std::optional{std::get<3>(*it)};
    };
    return !effet(a) && effet(b) == x.divergence && x.divergence && x.departure_ref &&
           *x.divergence < *x.departure_ref && year_of(*x.divergence) == year_of(*x.departure_ref) &&
           (!x.departure_reform || year_of(*x.departure_reform) > year_of(*x.departure_ref));
}

/// Divergence attendue d'après celle des pensions et celle des réductions (paired.cpp).
Date avec_reductions(Date pensions, const std::optional<Date>& reductions) {
    return reductions && (pensions == Date::max() || year_of(*reductions) < year_of(pensions)) ? *reductions : pensions;
}

/// Divergence avancée par une réversion ou une allocation. Une réduction ne donne que l'année : si
/// l'une ou l'autre change la même année, c'est sa date qui compte, plus tardive (paired.cpp).
bool divergence_avancee(Date divergence, Date attendue, const std::optional<Date>& reductions) {
    return divergence <= attendue || (reductions == attendue && year_of(divergence) == year_of(attendue));
}

/// Réforme de l'âge, personne partie le même jour dans les deux scénarios avec une pension
/// publique. Au départ, seule la surcote publique peut baisser ; le minimum garanti peut
/// compenser cette baisse, en partie ou en entier, par un complément plus élevé. Ensuite, la pension du régime
/// général a son propre effet : même jour et au plus le même montant, ou plus tard, peut-être
/// au-delà du décès ou de l'horizon. Une seule hausse possible, celle du minimum contributif : son
/// plafond ne compte pas une rente de la RAFP que la réforme recule après le départ. La RAFP a le sien (`rafp` : date de référence d'une
/// prestation changée, check_rafp). Renvoie vrai si l'effet du régime général suit le départ.
bool check_polypensioned(const PairedPerson& x, const PensionPublique& publique, const std::optional<Date>& rafp,
                         const std::optional<Date>& reductions, Date fin_de_revision, const PersonRecord& a,
                         const PersonRecord& b) {
    const auto reforme = pension_publique(b);
    REQUIRE(reforme.has_value());
    CHECK(publique.effet == *x.departure_ref);
    CHECK(reforme->effet == publique.effet);
    CHECK(reforme->montant <= publique.montant);
    CHECK(reforme->surcote <= publique.surcote);
    CHECK(reforme->complement >= publique.complement);
    bool rg_change = false;
    if (x.effet_rg_reform != x.effet_rg_ref) {
        REQUIRE(x.effet_rg_ref.has_value());  // jamais avancé
        CHECK(x.effet_rg_reform.value_or(Date::max()) > *x.effet_rg_ref);
        rg_change = true;
    } else {
        CHECK((x.liq_reform.rg <= x.liq_ref.rg || (rafp && minimum_rg(b) > minimum_rg(a))));
        rg_change = x.liq_reform.rg != x.liq_ref.rg;
    }
    // Le total peut rester le même, et seule sa ventilation changer : surcote plus faible,
    // complément plus élevé.
    const bool publique_change = reforme->montant < publique.montant || reforme->surcote < publique.surcote;
    CHECK((rg_change || publique_change || rafp || reductions));
    // La divergence est l'effet de la première pension changée, ou l'année d'une réduction changée
    // avant elle.
    const Date attendue =
        avec_reductions(std::min({premier_droit_cumul_change(a, b), publique_change ? publique.effet : Date::max(),
                                  rg_change ? x.effet_rg_ref.value() : Date::max(), rafp.value_or(Date::max())}),
                        reductions);
    CHECK(attendue >= kEffect);
    if (a.droits_reversion == b.droits_reversion && a.allocations == b.allocations) {
        // Droits égaux, mais prestation différente : capital de la RAFP d'un conjoint mort avant
        // l'âge légal, liquidé fictivement à cet âge, que la réforme recule.
        CHECK(*x.divergence == std::min({attendue, premiere_reversion_changee(a, b), fin_de_revision}));
    } else {
        CHECK(divergence_avancee(*x.divergence, attendue, reductions));  // réversion ou allocation ouverte avant
    }
    return rg_change && x.effet_rg_ref > x.departure_ref;
}

/// Une réversion s'ouvre plus tard dans `b` que dans `a`, ou ne s'y ouvre pas.
bool reversion_retardee(const PersonRecord& a, const PersonRecord& b) {
    return std::ranges::any_of(a.droits_reversion, [&](const auto& x) {
        return std::get<4>(x) && std::ranges::any_of(b.droits_reversion, [&](const auto& y) {
                   return std::get<0>(y) == std::get<0>(x) && std::get<1>(y) == std::get<1>(x) &&
                          std::get<2>(y) == std::get<2>(x) &&
                          std::get<4>(y).value_or(Date::max()) > *std::get<4>(x);
               });
    });
}

/// Personne ni concernée ni liée : tout est identique, au bit près. Liée : seul ce que le
/// lien explique peut changer. Renvoie vrai si rien ne change.
bool check_unconcerned(const PairedPerson& x, const PersonRecord& a, const PersonRecord& b) {
    const bool same = a == b && x.servi_ref == x.servi_reform;
    CHECK(x.divergence_kind == (same ? DivergenceKind::None : DivergenceKind::LegislationOnly));
    CHECK(x.departure_ref == x.departure_reform);
    CHECK(x.liq_ref.rg == x.liq_reform.rg);
    CHECK(x.servi_ref.pension == x.servi_reform.pension);
    CHECK(x.servi_ref.aa_pension == x.servi_reform.aa_pension);
    CHECK(x.emploi_ref == x.emploi_reform);
    CHECK(x.servi_ref.reduction_base == x.servi_reform.reduction_base);
    CHECK(x.servi_ref.reduction_complementaire == x.servi_reform.reduction_complementaire);
    CHECK(x.servi_ref.suspension == x.servi_reform.suspension);
    CHECK(a.reductions_cumul == b.reductions_cumul);
    CHECK(a.droits_cumul == b.droits_cumul);
    switch (x.link) {
        case Link::None: CHECK(same); break;
        case Link::Aspa:
            CHECK(without_aspa(a) == without_aspa(b));
            CHECK(x.servi_ref.reversion == x.servi_reform.reversion);
            CHECK(x.servi_ref.aa_reversion == x.servi_reform.aa_reversion);
            break;
        case Link::Reversion:
            CHECK(own_record(a) == own_record(b));
            CHECK(std::get<10>(a.person) == std::get<10>(b.person));
            break;
    }
    return same;
}

/// Effectifs d'une réforme : le lien doit rester étroit pour que le contrôle garde son
/// pouvoir, et mordre pour qu'il ne soit pas vide.
struct ScopeCounts {
    std::size_t concerned = 0;
    std::size_t neither = 0;
    std::array<std::size_t, 3> linked{};          ///< par Link, sans être concernées
    std::array<std::size_t, 3> linked_changed{};  ///< dont l'extrait ou les montants changent

    void add(const PairedPerson& x, bool same) {
        const auto k = static_cast<std::size_t>(x.link);
        if (x.concerned) {
            ++concerned;
        } else if (x.link == Link::None) {
            ++neither;
        } else {
            ++linked[k];
            linked_changed[k] += same ? 0U : 1U;
        }
    }
    [[nodiscard]] std::string describe(std::string_view reform) const {
        return std::format("{} : {} concernées ; liées sans l'être, {} par la réversion ({} changent), {} par l'ASPA "
                           "seulement ({} changent) ; ni l'un ni l'autre {}",
                           reform, concerned, linked[2], linked_changed[2], linked[1], linked_changed[1], neither);
    }
};

/// Le scénario réformé pris pour référence : mêmes différences entre les populations, et personne ne
/// change hors du champ, qui se lit cette fois dans la population réformée.
void check_scenarios_inverses(const Branch& ref, const Branch& reform, const Leviers& leviers, Year last,
                              const macro::IndicesMacro& indices) {
    const PairingSpec spec{2020y, last, reform_scope(leviers, {}), &indices};
    const auto inverse = pair_individuals(reform.pop, ref.pop, reform.cumul, ref.cumul, {}, spec);
    REQUIRE(inverse.has_value());
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    std::size_t concernes = 0;
    std::size_t changes = 0;
    for (const PairedPerson& x : *inverse) {
        const std::size_t i = x.person.value();
        INFO("scénarios inversés, personne " << i << ", née le " << std::chrono::year_month_day{x.birth});
        const bool same = ra[i] == rb[i] && x.servi_ref == x.servi_reform;
        CHECK((same || x.concerned || x.linked()));
        concernes += x.concerned ? 1U : 0U;
        changes += same ? 0U : 1U;
    }
    CHECK(concernes > 0);
    CHECK(changes > 0);
}

/// Contrôles communs aux tests rapide et lent (points 7.1 à 7.3 et 7.5 du plan).
/// `propension` : la même pour les deux sexes ; absente, celle par défaut.
void check_pair(std::uint32_t households, Year last, std::optional<double> propension = std::nullopt) {
    const TestLegislation reform_law{aod_plus_12_months()};
    const legislation::ContexteRg& ref_ctx = reference_legislation();
    const legislation::ContexteRg& reform_ctx = reform_law.context();
    EngineParams params;
    if (propension) {
        params.departure.progressive.propension = {*propension, *propension};
    }
    params.alignment = fictive_alignment(params, 2020y, last);
    const Population initial = replayed_population(kSeed, households, params);

    Branch ref{initial, ref_ctx};
    Branch reform{initial, reform_ctx};

    // Tout est identique jusqu'à la planification faite fin 2026 (départs de 2027,
    // date d'effet antérieure au 1er janvier 2028) : les deux populations entières.
    ref.run_until(params, ref_ctx, 2026y);
    reform.run_until(params, reform_ctx, 2026y);
    CHECK(first_difference(ref.pop, reform.pop).empty());

    // Fin 2027 : seuls les départs planifiés pour 2028 peuvent différer.
    ref.run_until(params, ref_ctx, 2027y);
    reform.run_until(params, reform_ctx, 2027y);
    CHECK(records_without_plan(ref.pop) == records_without_plan(reform.pop));

    ref.run_until(params, ref_ctx, last);
    reform.run_until(params, reform_ctx, last);

    // 7.2 : mêmes personnes, mêmes décès et naissances, même alignement (θ au bit près).
    REQUIRE(ref.pop.size<Persons>() == reform.pop.size<Persons>());
    CHECK(std::ranges::equal(ref.pop.get<persons::DeathDate>(), reform.pop.get<persons::DeathDate>()));
    CHECK(std::ranges::equal(ref.pop.get<persons::BirthDate>(), reform.pop.get<persons::BirthDate>()));
    CHECK(std::ranges::equal(ref.pop.get<persons::Sex>(), reform.pop.get<persons::Sex>()));
    // Ménages (départs, séparations, orphelins), éducation des enfants et fécondité.
    CHECK(ref.pop.size<Households>() == reform.pop.size<Households>());
    CHECK(ref.pop.size<Households>() > initial.size<Households>());
    CHECK(std::ranges::equal(ref.pop.get<persons::Household>(), reform.pop.get<persons::Household>()));
    CHECK(std::ranges::equal(ref.pop.get<filiations::Upbringing>(), reform.pop.get<filiations::Upbringing>()));
    CHECK(std::ranges::equal(ref.pop.get<filiations::Parent>(), reform.pop.get<filiations::Parent>()));
    CHECK(std::ranges::equal(ref.pop.get<filiations::Child>(), reform.pop.get<filiations::Child>()));
    // Mêmes unions formées, mêmes recherches, même journal d'appariement.
    CHECK(std::ranges::equal(ref.pop.get<unions::PartnerA>(), reform.pop.get<unions::PartnerA>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::PartnerB>(), reform.pop.get<unions::PartnerB>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::Start>(), reform.pop.get<unions::Start>()));
    CHECK(std::ranges::equal(ref.pop.get<persons::SearchSince>(), reform.pop.get<persons::SearchSince>()));
    CHECK(std::ranges::equal(ref.pop.get<matching_log::Matched>(), reform.pop.get<matching_log::Matched>()));
    CHECK(std::ranges::equal(ref.pop.get<matching_log::Remaining>(), reform.pop.get<matching_log::Remaining>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::End>(), reform.pop.get<unions::End>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::EndReason>(), reform.pop.get<unions::EndReason>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::MarriageDate>(), reform.pop.get<unions::MarriageDate>()));
    // Non vide : des unions se terminent et des mariages ont lieu pendant la
    // simulation ; quand elle est longue (test lent), aussi pendant que la réforme
    // agit, à compter de 2028.
    const Date active_from = last >= 2040y ? ymd(2028, 1, 1) : ymd(2020, 1, 2);
    const auto active = [&](const std::optional<Date>& d) { return d && *d >= active_from; };
    CHECK(std::ranges::any_of(ref.pop.table<Unions>().row_ids(), [&](UnionId u) {
        return ref.pop.get<unions::EndReason>()[u] == UnionEndReason::Separation &&
               active(ref.pop.get<unions::End>()[u]);
    }));
    CHECK(std::ranges::any_of(ref.pop.get<unions::MarriageDate>(), active));
    CHECK(std::ranges::any_of(ref.pop.get<unions::Start>(), [&](Date d) { return d >= active_from; }));
    REQUIRE(ref.pop.size<AlignmentLog>() == reform.pop.size<AlignmentLog>());
    CHECK(ref.pop.size<AlignmentLog>() > 0);
    CHECK(std::ranges::equal(ref.pop.get<alignment_log::Theta>(), reform.pop.get<alignment_log::Theta>()));
    CHECK(std::ranges::equal(ref.pop.get<alignment_log::Realized>(), reform.pop.get<alignment_log::Realized>()));
    CHECK(std::ranges::equal(ref.pop.get<alignment_log::Exposed>(), reform.pop.get<alignment_log::Exposed>()));

    // Les deux scénarios sont cohérents avec leur propre législation.
    CHECK(legislation::audit_legislation(ref.pop, ref_ctx).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_ctx).empty());

    // Déciles figés dans la référence ; recalculés sur la réforme : identiques
    // (fenêtre close à 55 ans, avant tout effet de la réforme).
    const auto deciles = career_deciles(ref.pop, 2020y, last);
    CHECK(deciles == career_deciles(reform.pop, 2020y, last));

    const PairingSpec spec{2020y, last, reform_scope({}, {.rg = aod_plus_12_months()}), ref_ctx.indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul,
                                         deciles, spec);
    REQUIRE(paired.has_value());
    check_scenarios_inverses(ref, reform, {.rg = aod_plus_12_months()}, last, *ref_ctx.indices);
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    const auto ra_states = records_without_plan(ref.pop);
    const auto rb_states = records_without_plan(reform.pop);

    ScopeCounts scope;
    std::size_t reversion_only = 0;
    std::size_t at_departure = 0;
    std::size_t concerned_identical = 0;
    std::size_t legislation_only = 0;
    std::size_t publics_changes = 0;
    std::size_t rafp_changes = 0;
    std::size_t rafp_seule = 0;  // carrière longue : le départ ne bouge pas, la RAFP recule
    std::size_t reduction_seule = 0;  // carrière longue, sans RAFP : la réduction de cumul seule change
    std::size_t progressives = 0;  // retraite progressive née de la réforme, l'année du départ de référence
    std::size_t anticipes = 0;   // carrières longues que la réforme laisse intactes
    std::size_t inaptes = 0;     // partis pour inaptitude, même pension : leur emploi de retraité seul change
    std::map<int, std::array<std::size_t, 11>> decile_counts;
    for (const PairedPerson& x : *paired) {
        const std::size_t i = x.person.value();
        INFO("personne " << i << ", née le " << std::chrono::year_month_day{x.birth} << ", départs "
                          << (x.departure_ref ? std::format("{}", *x.departure_ref) : "-") << " / "
                          << (x.departure_reform ? std::format("{}", *x.departure_reform) : "-") << ", pensions "
                          << x.liq_ref.rg.value_or(Cents{-1}).value() << " / "
                          << x.liq_reform.rg.value_or(Cents{-1}).value() << ", divergence "
                          << divergence_kind_name(x.divergence_kind) << " "
                          << (x.divergence ? std::format("{}", *x.divergence) : "-"));
        CHECK(x.concerned == (x.birth >= kConcernedFrom));
        if (x.decile) {
            ++decile_counts[static_cast<int>(x.generation)][static_cast<std::uint8_t>(*x.decile)];
        }
        // 7.1 : générations non concernées, trajectoires identiques bit à bit
        // (épisodes, droits, pensions, journal, départ planifié). La pension d'un
        // conjoint concerné entre dans la réversion, et celle-ci dans l'ASPA : pour une
        // personne liée, l'identité exclut ce que le lien explique, et cela seul.
        if (!x.concerned) {
            const bool same = check_unconcerned(x, ra[i], rb[i]);
            scope.add(x, same);
            legislation_only += same ? 0U : 1U;
            reversion_only += same ? 0U : 1U;
            continue;
        }
        scope.add(x, false);
        // 7.3 : une personne concernée diverge le jour de son départ de référence,
        // à partir de la date d'effet. Soit elle part plus tard (ou pas dans
        // l'horizon), soit elle part le même jour parce que la durée, et non
        // l'âge, la retenait : sa pension peut alors changer seule (surcote, qui
        // ne compte que les trimestres postérieurs à l'âge d'ouverture). Avec une pension
        // publique, le départ peut ne pas bouger alors que l'effet au régime général recule :
        // voir check_polypensioned. Une exception : progressive_de_l_annee_du_depart.
        const bool progressive = progressive_de_l_annee_du_depart(x, ra[i], rb[i]);
        progressives += progressive ? 1U : 0U;
        CHECK((x.divergence_kind == DivergenceKind::Other) == progressive);
        if (x.divergence_kind == DivergenceKind::LegislationOnly) {
            ++legislation_only;
            CHECK(x.departure_reform == x.departure_ref);
            CHECK(x.divergence.has_value());
            CHECK(check_anticipe(ra_states[i], rb_states[i]));
            if (own_record(ra_states[i]) == own_record(rb_states[i])) {
                ++reversion_only;
                CHECK(x.liq_ref.rg == x.liq_reform.rg);
                continue;
            }
            REQUIRE(x.departure_ref.has_value());
            REQUIRE(x.divergence.has_value());
            CHECK(ra_states[i].episodes == rb_states[i].episodes);
            CHECK(ra_states[i].droits == rb_states[i].droits);
            const std::optional<Date> rafp = check_rafp(ra_states[i], rb_states[i], last);
            rafp_changes += rafp ? 1U : 0U;
            const std::optional<Date> reductions = check_reductions(x, ra_states[i], rb_states[i]);
            const Date fin_de_revision = premiere_fin_de_revision_changee(ref.pop, reform.pop, x.person);
            if (const auto publique = pension_publique(ra_states[i])) {
                publics_changes +=
                    check_polypensioned(x, *publique, rafp, reductions, fin_de_revision, ra_states[i], rb_states[i]) ? 1U : 0U;
                continue;
            }
            CHECK(!pension_publique(rb_states[i]));
            REQUIRE(x.liq_ref.rg.has_value());
            REQUIRE(x.liq_reform.rg.has_value());
            CHECK(*x.liq_reform.rg <= *x.liq_ref.rg);
            const bool rg_baisse = *x.liq_reform.rg < *x.liq_ref.rg;
            // Pension du régime général identique : parti pour carrière longue avant l'âge
            // légal, seuls changent sa RAFP, servie à cet âge, qui recule, et la réduction de sa
            // pension s'il travaille : tout le revenu est retenu jusqu'à cet âge. De même pour un inapte.
            // Ou encore les droits qu'il acquiert en cumul intégral, à partir de l'âge légal.
            const bool droits_cumul = premier_droit_cumul_change(ra_states[i], rb_states[i]) != Date::max();
            CHECK((rg_baisse || rafp || reductions || droits_cumul));
            if (!rg_baisse) {
                // Inapte ou ex-invalide : parti lui aussi avant l'âge légal, à 62 ans au moins (L. 351-1-5).
                const std::optional<Date> inapte_depuis = reform.pop.get<persons::DebutInaptitude>()[x.person];
                const bool inaptitude = inapte_depuis && *inapte_depuis <= *x.departure_reform &&
                                        *x.departure_reform >= add_years(x.birth, years{62});
                CHECK((std::get<10>(rb_states[i].person) == DepartAnticipe::CarriereLongue || inaptitude));
                inaptes += inaptitude ? 1U : 0U;
                rafp_seule += rafp ? 1U : 0U;
                reduction_seule += !rafp && reductions ? 1U : 0U;
            }
            const Date attendue = avec_reductions(
                std::min({premier_droit_cumul_change(ra_states[i], rb_states[i]),
                          rg_baisse ? *x.departure_ref : Date::max(), rafp.value_or(Date::max())}),
                reductions);
            CHECK(attendue >= kEffect);
            if (ra_states[i].droits_reversion == rb_states[i].droits_reversion &&
                ra_states[i].allocations == rb_states[i].allocations) {
                CHECK(x.divergence == std::min(attendue, fin_de_revision));
            } else {
                CHECK(divergence_avancee(*x.divergence, attendue, reductions));  // réversion ou allocation ouverte avant
            }
            continue;
        }
        if (x.divergence_kind == DivergenceKind::None) {
            // Pas de divergence dans l'horizon ; le départ planifié pour l'année
            // qui suit la dernière simulée peut différer (décision, pas un état).
            ++concerned_identical;
            CHECK(x.servi_ref == x.servi_reform);
            CHECK(without_anticipe(ra_states[i]) == without_anticipe(rb_states[i]));
            CHECK(check_anticipe(ra_states[i], rb_states[i]));
            anticipes += std::get<10>(ra_states[i].person) ? 1U : 0U;
            continue;
        }
        at_departure += progressive ? 0U : 1U;
        REQUIRE(x.divergence.has_value());
        REQUIRE(x.departure_ref.has_value());
        CHECK((progressive || *x.divergence == *x.departure_ref));
        CHECK(*x.divergence >= kEffect);
        if (x.departure_reform) {
            CHECK(*x.departure_reform > *x.departure_ref);
        }
        // Épisodes identiques avant D, droits identiques avant l'année de D.
        const Date d = *x.divergence;
        const auto before = [&](const PersonRecord& r) {
            std::vector<std::tuple<Date, EpisodeState, Cents, Quotite>> e;
            for (const auto& [s, end, state, wage, quotite] : r.episodes) {
                if (s < d) {
                    e.emplace_back(s, state, wage, quotite);
                }
            }
            std::vector<std::tuple<Year, Cents, Trimestres, Trimestres, Trimestres>> dr;
            for (const auto& row : r.droits) {
                if (std::get<0>(row) < year_of(d)) {
                    dr.push_back(row);
                }
            }
            return std::pair{e, dr};
        };
        CHECK(before(ra[i]) == before(rb[i]));
    }
    // Un test vide ne prouve rien : il faut des deux.
    CHECK(scope.neither > 0);
    CHECK(at_departure > 0);
    const auto counts = count_divergences(*paired);
    CHECK(counts[static_cast<std::size_t>(DivergenceKind::Other)] == static_cast<std::int64_t>(progressives));
    CHECK(counts[static_cast<std::size_t>(DivergenceKind::AtReferenceDeparture)] ==
          static_cast<std::int64_t>(at_departure));
    // Déciles : effectifs égaux à 1 près dans chaque génération.
    for (const auto& [g, c] : decile_counts) {
        INFO("génération " << g);
        const auto [lo, hi] = std::minmax_element(c.begin() + 1, c.end());
        CHECK(*hi - *lo <= 1);
    }
    CHECK(counts[static_cast<std::size_t>(DivergenceKind::LegislationOnly)] ==
          static_cast<std::int64_t>(legislation_only));
    if (last >= 2060y) {
        CHECK(reversion_only > 0);   // la réforme atteint bien des conjoints
        // Et des pensions du régime général qui suivent un départ public : trop rares sous sanitizers.
        CHECK((publics_changes > 0 || kSanitizedBuild));
        CHECK(rafp_changes > 0);     // ou la RAFP, à l'âge légal
        CHECK(rafp_seule > 0);
        CHECK(reduction_seule > 0);
        CHECK(anticipes > 0);
        CHECK(inaptes > 0);
        // Le lien reste étroit : le contrôle 7.1 garde son pouvoir.
        CHECK(scope.linked[1] + scope.linked[2] < scope.neither / 2);
        if (propension == 1.0 && households >= 4300) {
            CHECK(progressives > 0);
        }
        WARN(scope.describe("âge + 1 an") << " ; " << progressives << " retraites progressives nées de la réforme");
    }
    static_cast<void>(concerned_identical);
}

/// Réforme de la réversion : seules changent les réversions des personnes concernées.
void check_reversion_pair(std::uint32_t households, Year last) {
    const TestLegislation reform_law{reversion_sans_plafond()};
    const legislation::ContexteRg& ref_ctx = reference_legislation();
    const legislation::ContexteRg& reform_ctx = reform_law.context();
    EngineParams params;
    params.alignment = fictive_alignment(params, 2020y, last);
    const Population initial = replayed_population(kSeed, households, params);
    Branch ref{initial, ref_ctx};
    Branch reform{initial, reform_ctx};
    // Aucune réversion n'est visée avant le 1er janvier 2028 : populations identiques.
    ref.run_until(params, ref_ctx, 2027y);
    reform.run_until(params, reform_ctx, 2027y);
    CHECK(first_difference(ref.pop, reform.pop).empty());
    ref.run_until(params, ref_ctx, last);
    reform.run_until(params, reform_ctx, last);
    CHECK(legislation::audit_legislation(ref.pop, ref_ctx).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_ctx).empty());
    // Mêmes unions, mêmes ménages, mêmes enfants, et des unions formées pendant que la
    // réforme agit.
    CHECK(std::ranges::equal(ref.pop.get<unions::PartnerA>(), reform.pop.get<unions::PartnerA>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::PartnerB>(), reform.pop.get<unions::PartnerB>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::Start>(), reform.pop.get<unions::Start>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::End>(), reform.pop.get<unions::End>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::MarriageDate>(), reform.pop.get<unions::MarriageDate>()));
    CHECK(std::ranges::equal(ref.pop.get<persons::Household>(), reform.pop.get<persons::Household>()));
    CHECK(std::ranges::equal(ref.pop.get<filiations::Upbringing>(), reform.pop.get<filiations::Upbringing>()));
    CHECK(std::ranges::any_of(ref.pop.get<unions::Start>(), [](Date d) { return d >= kEffect; }));

    const PairingSpec spec{2020y, last, reform_scope({}, {.rg = reversion_sans_plafond()}), ref_ctx.indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    check_scenarios_inverses(ref, reform, {.rg = reversion_sans_plafond()}, last, *ref_ctx.indices);
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    ScopeCounts scope;
    std::size_t gained = 0;
    for (const PairedPerson& x : *paired) {
        const std::size_t i = x.person.value();
        INFO("personne " << i << ", née le " << std::chrono::year_month_day{x.birth} << ", réversions "
                         << x.servi_ref.reversion.value() << " / " << x.servi_reform.reversion.value());
        // La réversion d'autrui n'atteint personne, sauf par l'ASPA d'un couple.
        CHECK(x.link != Link::Reversion);
        // Trajectoire, droits et pension propres : identiques pour tous, au bit près.
        CHECK(own_record(ra[i]) == own_record(rb[i]));
        CHECK(x.servi_ref.pension == x.servi_reform.pension);
        CHECK(x.servi_ref.aa_pension == x.servi_reform.aa_pension);
        CHECK(x.servi_ref.aa_reversion == x.servi_reform.aa_reversion);
        CHECK(x.emploi_ref == x.emploi_reform);
        // Les lignes finales ne disent pas tout : une réversion réduite un temps dans un
        // seul scénario se voit au cumul.
        const bool same = ra[i] == rb[i] && x.servi_ref == x.servi_reform;
        CHECK(x.divergence_kind == (same ? DivergenceKind::None : DivergenceKind::LegislationOnly));
        scope.add(x, same);
        if (!x.concerned) {
            check_unconcerned(x, ra[i], rb[i]);
            continue;
        }
        // La fin du plafond ne fait perdre personne.
        CHECK(x.servi_reform.reversion >= x.servi_ref.reversion);
        gained += x.servi_reform.reversion > x.servi_ref.reversion ? 1U : 0U;
    }
    CHECK(scope.concerned > 0);
    CHECK(gained > 0);
    CHECK(scope.neither > 0);
    if (last >= 2060y) {
        CHECK(scope.linked[1] < scope.neither / 2);
        WARN(scope.describe("fin du plafond") << " ; " << gained << " gagnent");
    }
}

/// Taille de référence des simulations appariées : environ 10⁴ personnes à T0.
constexpr std::uint32_t kReferenceHouseholds = 4300;

/// Minimum contributif relevé : aucune trajectoire ne change (TauxPlein ne lit pas de
/// montant). La pension propre augmente chez des personnes concernées ; les réversions et
/// l'ASPA, qui la comptent dans leurs ressources, baissent ou restent égales, sauf une
/// réversion dont l'ouverture recule.
void check_minimum_pair(std::uint32_t households, Year last) {
    const TestLegislation reform_law{minimum_releve()};
    const legislation::ContexteRg& ref_ctx = reference_legislation();
    const legislation::ContexteRg& reform_ctx = reform_law.context();
    EngineParams params;
    params.alignment = fictive_alignment(params, 2020y, last);
    const Population initial = replayed_population(kSeed, households, params);
    Branch ref{initial, ref_ctx};
    Branch reform{initial, reform_ctx};
    ref.run_until(params, ref_ctx, 2027y);
    reform.run_until(params, reform_ctx, 2027y);
    CHECK(first_difference(ref.pop, reform.pop).empty());
    ref.run_until(params, ref_ctx, last);
    reform.run_until(params, reform_ctx, last);
    CHECK(legislation::audit_legislation(ref.pop, ref_ctx).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_ctx).empty());

    const PairingSpec spec{2020y, last, reform_scope({}, {.rg = minimum_releve()}), ref_ctx.indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    check_scenarios_inverses(ref, reform, {.rg = minimum_releve()}, last, *ref_ctx.indices);
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    ScopeCounts scope;
    std::size_t gained = 0;
    Servi delta;
    for (const PairedPerson& x : *paired) {
        const std::size_t i = x.person.value();
        INFO("personne " << i << ", née le " << std::chrono::year_month_day{x.birth} << ", pensions "
                         << x.servi_ref.pension.value() << " / " << x.servi_reform.pension.value() << ", ASPA "
                         << x.servi_ref.aspa.value() << " / " << x.servi_reform.aspa.value());
        // Départ planifié compris. Double parenthèse : clang 19 refuse un std::tuple comme
        // opérande de Catch2.
        CHECK((ra[i].person == rb[i].person));
        CHECK(ra[i].episodes == rb[i].episodes);
        CHECK(ra[i].droits == rb[i].droits);
        CHECK(ra[i].points == rb[i].points);
        CHECK(x.servi_ref.aa_pension == x.servi_reform.aa_pension);
        CHECK(x.servi_ref.aa_reversion == x.servi_reform.aa_reversion);
        CHECK(x.servi_reform.pension >= x.servi_ref.pension);
        // Un partenaire mieux servi peut retarder l'ouverture d'une réversion différentielle. Son
        // montant, figé à cette date, est alors calculé sur d'autres ressources, et peut être
        // plus élevé.
        CHECK((x.servi_reform.reversion <= x.servi_ref.reversion || reversion_retardee(ra[i], rb[i])));
        const bool same = ra[i] == rb[i] && x.servi_ref == x.servi_reform;
        CHECK(x.divergence_kind == (same ? DivergenceKind::None : DivergenceKind::LegislationOnly));
        scope.add(x, same);
        if (!x.concerned) {
            check_unconcerned(x, ra[i], rb[i]);
        }
        gained += x.servi_reform.pension > x.servi_ref.pension ? 1U : 0U;
        delta.pension += x.servi_reform.pension - x.servi_ref.pension;
        delta.reversion += x.servi_reform.reversion - x.servi_ref.reversion;
        delta.aspa += x.servi_reform.aspa - x.servi_ref.aspa;
    }
    CHECK(scope.concerned > 0);
    CHECK(scope.neither > 0);
    CHECK(gained > 0);
    CHECK(delta.pension > Cents{0});
    if (last >= 2060y) {
        // Une réversion ou une ASPA réduite par un minimum relevé est rare : aucune sur 10³ personnes
        // (taille du test sous sanitizers). Présence exigée à la taille de référence.
        CHECK(delta.aspa <= Cents{0});
        if (households >= kReferenceHouseholds) {
            CHECK(delta.reversion < Cents{0});
            CHECK(delta.aspa < Cents{0});
        }
        CHECK(scope.linked[1] + scope.linked[2] < scope.neither / 2);
        WARN(scope.describe("minimum relevé") << " ; " << gained << " gagnent ; écarts cumulés (centimes) : pension "
                                             << delta.pension.value() << ", réversion " << delta.reversion.value()
                                             << ", ASPA " << delta.aspa.value());
    }
}

/// Pensions d'une personne sans aucun montant, réversions du régime général à part : régime,
/// type, origine, effet, points, coefficient, fin.
auto pensions_sans_montant(const PersonRecord& r) {
    std::vector<std::tuple<Regime, PensionKind, PersonId, Date, CentiPoints, Taux, std::optional<Date>>> v;
    for (const auto& x : r.pensions) {
        if (std::get<0>(x) != Regime::Rg || std::get<1>(x) == PensionKind::DroitPropre) {
            v.emplace_back(std::get<0>(x), std::get<1>(x), std::get<2>(x), std::get<3>(x), std::get<10>(x),
                           std::get<11>(x), std::get<15>(x));
        }
    }
    return v;
}

/// Traitement de référence remplacé par la moyenne des 25 meilleures années : aucune date de
/// départ, d'effet, aucune trajectoire ne change, puisque les modules de départ ne lisent aucun
/// montant. La pension publique propre change chez les seuls concernés, et avec elle leur minimum
/// contributif, dont le plafond la compte.
void check_traitement_pair(std::uint32_t households, Year last, DepartureModule module = DepartureModule::TauxPlein) {
    const auto reform_law = loi_traitement_moyen<TestLegislation>();
    const legislation::ContexteRg& ref_ctx = reference_legislation();
    const legislation::ContexteRg& reform_ctx = reform_law.context();
    EngineParams params;
    params.departure.module = module;
    params.alignment = fictive_alignment(params, 2020y, last);
    const Population initial = replayed_population(kSeed, households, params);
    Branch ref{initial, ref_ctx};
    Branch reform{initial, reform_ctx};
    // Fin 2027, départs planifiés pour 2028 compris : ils ne lisent pas de montant.
    ref.run_until(params, ref_ctx, 2027y);
    reform.run_until(params, reform_ctx, 2027y);
    CHECK(first_difference(ref.pop, reform.pop).empty());
    ref.run_until(params, ref_ctx, last);
    reform.run_until(params, reform_ctx, last);
    CHECK(legislation::audit_legislation(ref.pop, ref_ctx).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_ctx).empty());

    const PairingSpec spec{2020y, last, reform_scope({}, {.fp = traitement_moyen_25_ans()}), ref_ctx.indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    check_scenarios_inverses(ref, reform, {.fp = traitement_moyen_25_ans()}, last, *ref_ctx.indices);
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    std::vector<int> enfants(ref.pop.size<Persons>(), 0);
    for (const PersonId p : ref.pop.get<filiations::Parent>()) {
        ++enfants[p.value()];
    }
    ScopeCounts scope;
    std::size_t gagnants = 0;
    std::size_t perdants = 0;
    std::size_t releves = 0;      // complément du minimum garanti plus élevé
    std::size_t minimum_rg = 0;   // pension du régime général changée
    std::size_t reversions = 0;   // réversions publiques changées
    std::size_t fractions_seules = 0;  // retraite progressive, sans pension complète
    for (const PairedPerson& x : *paired) {
        const PersonRecord& a = ra[x.person.value()];
        const PersonRecord& b = rb[x.person.value()];
        INFO("personne " << x.person.value() << ", née le " << std::chrono::year_month_day{x.birth}
                         << ", pension publique " << (x.servi_ref.sre_pension + x.servi_ref.cnracl_pension).value()
                         << " / " << (x.servi_reform.sre_pension + x.servi_reform.cnracl_pension).value());
        CHECK(x.divergence_kind != DivergenceKind::Other);
        CHECK(x.divergence_kind != DivergenceKind::AtReferenceDeparture);
        // Trajectoire et droits acquis, dates de départ et d'effet : identiques pour tous.
        // Départ planifié compris.
        CHECK((a.person == b.person));
        CHECK(a.episodes == b.episodes);
        CHECK(a.droits == b.droits);
        CHECK(a.points == b.points);
        CHECK(a.services_fp == b.services_fp);
        CHECK(a.legislation_log == b.legislation_log);
        CHECK(x.departure_ref == x.departure_reform);
        CHECK(x.effet_rg_ref == x.effet_rg_reform);
        CHECK(pensions_sans_montant(a) == pensions_sans_montant(b));
        // RAFP et Agirc-Arrco ne lisent ni le traitement de référence ni la pension publique.
        CHECK(x.servi_ref.rafp_pension == x.servi_reform.rafp_pension);
        CHECK(x.servi_ref.rafp_capital == x.servi_reform.rafp_capital);
        CHECK(x.servi_ref.rafp_reversion == x.servi_reform.rafp_reversion);
        CHECK(x.servi_ref.aa_pension == x.servi_reform.aa_pension);
        CHECK(x.servi_ref.aa_reversion == x.servi_reform.aa_reversion);

        const auto pa = pension_publique(a);
        const auto pb = pension_publique(b);
        REQUIRE(pa.has_value() == pb.has_value());
        const auto fraction = fraction_publique(a);
        CHECK(x.concerned == ((pa && pa->effet >= kEffect) || (fraction && *fraction >= kEffect)));
        const bool same = a == b && x.servi_ref == x.servi_reform;
        CHECK(x.divergence_kind == (same ? DivergenceKind::None : DivergenceKind::LegislationOnly));
        scope.add(x, same);
        const Cents rev_a = x.servi_ref.sre_reversion + x.servi_ref.cnracl_reversion;
        const Cents rev_b = x.servi_reform.sre_reversion + x.servi_reform.cnracl_reversion;
        if (rev_a != rev_b) {
            CHECK(x.link == Link::Reversion);
            ++reversions;
        }
        if (!x.concerned) {
            check_unconcerned(x, a, b);
            CHECK(x.servi_ref.sre_pension == x.servi_reform.sre_pension);
            CHECK(x.servi_ref.cnracl_pension == x.servi_reform.cnracl_pension);
            continue;
        }
        if (!pa || pa->effet < kEffect) {
            ++fractions_seules;  // morte ou encore en retraite progressive : pas de pension complète
            CHECK_FALSE(pa.has_value());
            continue;
        }
        gagnants += pb->montant > pa->montant ? 1U : 0U;
        perdants += pb->montant < pa->montant ? 1U : 0U;
        releves += pb->complement > pa->complement ? 1U : 0U;
        // Le minimum garanti ne dépend pas du traitement : le complément comble une perte, en
        // partie ou en entier. Seule exception, la majoration pour enfants : la pension ne peut
        // dépasser le traitement (L. 18), et la réforme abaisse aussi cette limite.
        if (pb->montant < pa->montant && pb->complement < pa->complement) {
            CHECK(enfants[x.person.value()] >= 3);
        }
        if (x.liq_ref.rg != x.liq_reform.rg) {
            ++minimum_rg;
            // Le plafond compte la pension publique sans sa surcote, sauf si le minimum garanti
            // la porte : quand elle passe d'un cas à l'autre, le montant compté peut varier en
            // sens inverse de la pension servie.
            const bool seuil = (pa->complement > Cents{0}) != (pb->complement > Cents{0}) &&
                               std::max(pa->surcote, pb->surcote) > Cents{0};
            CHECK(((*x.liq_reform.rg > *x.liq_ref.rg) == (pb->montant < pa->montant) || seuil));
        }
    }
    CHECK(scope.concerned > 0);
    CHECK(scope.neither > 0);
    CHECK(perdants > 0);
    if (last >= 2060y) {
        CHECK(gagnants > 0);
        CHECK(reversions > 0);
        CHECK(scope.linked[1] + scope.linked[2] < scope.neither / 2);
        if (households >= kReferenceHouseholds) {
            CHECK(releves > 0);
            CHECK(minimum_rg > 0);
        }
        WARN(scope.describe("traitement moyen") << " ; " << gagnants << " gagnent, " << perdants << " perdent, " << releves
                                               << " avec un minimum garanti plus élevé ; pension RG changée "
                                               << minimum_rg << ", réversions publiques changées " << reversions
                                               << ", retraites progressives seules " << fractions_seules);
    }
}

/// Une réforme du dépôt, et la loi qui l'applique.
struct Reforme {
    std::string_view nom;
    Leviers leviers;
    bool deplace_des_departs;  ///< sous ValeurOption : compte dans la valeur d'un départ
};

std::array<Reforme, 5> reformes_du_depot() {
    return {{{"aod_plus_1an", {.rg = aod_plus_12_months()}, true},
             {"reversion_sans_plafond", {.rg = reversion_sans_plafond()}, false},
             {"mico_releve", {.rg = minimum_releve()}, true},
             {"fp_traitement_reference", {.fp = traitement_moyen_25_ans()}, true},
             {"cumul_anciennes_regles", {.cumul = anciennes_regles()}, false}}};
}

/// Ce qui change dans une paire de scénarios, par rapport à un champ.
struct Ecarts {
    ScopeCounts champ;
    std::size_t concernes_changes = 0;
    std::size_t hors_champ = 0;  ///< ni concernés ni liés, et pourtant changés : doit rester nul
    std::size_t departs = 0;     ///< dates de départ différentes
    std::size_t avances = 0;     ///< départs avancés par la réforme (divergence `other`)
};

/// Écarts entre deux branches. `strict` : contrôle aussi ce qui peut changer chez un lié, et où commence la
/// divergence ; sans lui, on ne fait que compter (contrôle négatif).
Ecarts ecarts(const Branch& ref, const Branch& reform, const ReformScope& scope, Year last,
              const macro::IndicesMacro& indices, bool strict) {
    const PairingSpec spec{2020y, last, scope, &indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    Ecarts e;
    for (const PairedPerson& x : *paired) {
        const PersonRecord& a = ra[x.person.value()];
        const PersonRecord& b = rb[x.person.value()];
        const bool same = a == b && x.servi_ref == x.servi_reform;
        e.champ.add(x, same);
        e.concernes_changes += x.concerned && !same ? 1U : 0U;
        e.hors_champ += !x.concerned && !x.linked() && !same ? 1U : 0U;
        e.departs += x.departure_ref != x.departure_reform ? 1U : 0U;
        if (!strict) {
            continue;
        }
        INFO("personne " << x.person.value() << ", née le " << std::chrono::year_month_day{x.birth});
        // Un départ encore planifié, ou un droit en attente, peut changer sans que la trajectoire diverge.
        CHECK((x.divergence_kind == DivergenceKind::None || !same));
        CHECK((x.divergence_kind != DivergenceKind::None || x.servi_ref == x.servi_reform));
        if (!x.concerned) {
            check_unconcerned(x, a, b);
        }
        // Aucune date de départ ne change avant le premier jour où un départ peut différer, ou, pour un module
        // qui ne compare aucun montant, avant l'effet de la réforme.
        if (x.departure_ref != x.departure_reform) {
            const Date debut = std::max(scope.departs ? scope.departs->depuis : *scope.effect_from, ymd(2020, 1, 1));
            CHECK(std::min(x.departure_ref.value_or(Date::max()), x.departure_reform.value_or(Date::max())) >= debut);
        }
        // `other` : la réforme fait partir plus tôt, ou touche une retraite progressive, qui précède le départ.
        if (x.divergence_kind == DivergenceKind::Other) {
            const bool avance = x.departure_reform && x.divergence == x.departure_reform &&
                                x.departure_ref.value_or(Date::max()) > *x.departure_reform;
            const auto progressive = [](const PersonRecord& r) {
                return std::ranges::any_of(r.pensions, [](const auto& y) { return std::get<1>(y) == PensionKind::Progressive; });
            };
            CHECK((avance || progressive(a) || progressive(b)));
            e.avances += avance ? 1U : 0U;
        }
    }
    return e;
}

/// Les cinq réformes du dépôt sous chaque module de départ, `ValeurOption` avec et sans date d'annonce :
/// rien ne change hors du champ, dans un sens ni dans l'autre. Contrôle négatif : le champ d'une réforme qui
/// ne déplacerait aucun départ laisse échapper des personnes sous `ValeurOption`.
void check_reformes_et_modules(std::uint32_t households, Year last) {
    struct Module {
        std::string_view nom;
        DepartureModule module;
        std::optional<Anticipation> anticipation;
    };
    const std::array<Module, 4> modules{{{"TauxPlein", DepartureModule::TauxPlein, std::nullopt},
                                         {"HasardCale", DepartureModule::HasardCale, std::nullopt},
                                         {"ValeurOption", DepartureModule::ValeurOption, Anticipation{}},
                                         {"ValeurOption, annonce", DepartureModule::ValeurOption,
                                          Anticipation{.annonce = ymd(2025, 7, 1)}}}};
    const NativeTestLegislation ref_law;
    // Avec le non-recours à l'ASPA : les mêmes rangs dans les deux scénarios, donc rien hors du champ.
    legislation::NonRecoursAspaParams non_recours;
    non_recours.coefficient = Taux{100'000};
    legislation::ContexteRg ref_ctx = ref_law.context();
    ref_ctx.non_recours_aspa = non_recours.actifs();
    for (const Module& m : modules) {
        EngineParams params;
        params.departure.module = m.module;
        if (m.anticipation) {
            REQUIRE(params.departure.age_examen == m.anticipation->age_examen);
            REQUIRE(params.departure.valeur.age_limite == m.anticipation->age_limite);
        }
        const Population initial = replayed_population(kSeed, households, params);
        Branch ref{initial, ref_ctx};
        ref.run_until(params, ref_ctx, last);
        std::size_t echappes = 0;
        for (const Reforme& r : reformes_du_depot()) {
            const Leviers& l = r.leviers;
            const NativeTestLegislation loi{l.rg, test_hypotheses(), l.agirc_arrco, l.aspa, l.fp, l.cumul};
            legislation::ContexteRg ctx = loi.context();
            ctx.non_recours_aspa = non_recours.actifs();
            if (m.anticipation && m.anticipation->annonce) {
                ctx.avant_annonce = &ref_ctx;
                ctx.annonce = *m.anticipation->annonce;
            }
            Branch reform{initial, ctx};
            reform.run_until(params, ctx, last);
            INFO(m.nom << ", " << r.nom);
            const auto scope = [&](const Leviers& x, const Leviers& y) {
                return reform_scope(x, y, kNouvellesRegles, m.anticipation);
            };
            const Ecarts e = ecarts(ref, reform, scope({}, l), last, *ref_ctx.indices, true);
            CHECK(e.hors_champ == 0);
            CHECK(ecarts(reform, ref, scope(l, {}), last, *ref_ctx.indices, false).hors_champ == 0);
            CHECK(e.champ.neither > 0);
            // Un minimum relevé change peu de pensions, et moins encore de départs : 1 sur 1 300 personnes.
            const bool exige = households >= kReferenceHouseholds || !l.rg.coefficient_minimum_majore;
            CHECK((e.concernes_changes > 0 || !exige));
            if (m.anticipation && !r.deplace_des_departs) {
                CHECK_FALSE(scope({}, l).departs.has_value());
                CHECK(e.departs == 0);
            }
            if (m.anticipation && r.deplace_des_departs) {
                CHECK((e.departs > 0 || !exige));
                echappes += ecarts(ref, reform, reform_scope({}, l), last, *ref_ctx.indices, false).hors_champ;
            }
            WARN(e.champ.describe(std::format("{}, {}", m.nom, r.nom))
                 << " ; concernées dont quelque chose change " << e.concernes_changes << ", départs changés " << e.departs
                 << " (avancés : " << e.avances << ')');
        }
        if (m.anticipation) {
            CHECK(echappes > 0);
        }
    }
}

/// Première entrée en jouissance d'une pension de base, retraite progressive comprise, si la
/// personne a travaillé après son départ, une pension de base complète ayant pris effet. Refaite ici
/// d'après les épisodes et les pensions : le modèle lit la table reductions_cumul.
std::optional<Date> jouissance_d_un_cumulant(const PersonRecord& r, Year last) {
    const std::optional<Date> depart = std::get<11>(r.person);
    std::optional<Date> complete;
    std::optional<Date> premiere;
    for (const auto& x : r.pensions) {
        const Regime regime = std::get<0>(x);
        const PensionKind kind = std::get<1>(x);
        const Date effet = std::get<3>(x);
        if ((regime != Regime::Rg && !is_public_base(regime)) ||
            (kind != PensionKind::DroitPropre && kind != PensionKind::Progressive)) {
            continue;
        }
        premiere = std::min(premiere.value_or(effet), effet);
        if (kind == PensionKind::DroitPropre) {
            complete = std::min(complete.value_or(effet), effet);
        }
    }
    if (!depart || !complete) {
        return std::nullopt;
    }
    const bool travaille = std::ranges::any_of(r.episodes, [&](const auto& e) {
        const auto& [debut, fin, etat, salaire, quotite] = e;
        return is_employment(etat) && debut >= *depart && debut < first_day_of(last + years{1}) &&
               (!fin || *fin > first_day_of(year_of(*complete)));
    });
    return travaille ? premiere : std::nullopt;
}

/// Retenues du cumul depuis 2020, en euros constants : base, complémentaires, suspensions. Celles des
/// années rejouées sont dans la table, pas dans les cumuls de la simulation.
std::array<Cents, 3> retenues(const PersonRecord& r, const macro::IndicesMacro& indices) {
    std::array<Cents, 3> t{};
    for (const auto& x : r.reductions_cumul) {
        if (std::get<0>(x) < 2020y) {
            continue;
        }
        const double prix = indices.prix(std::get<0>(x));
        t[0] += macro::en_euros_constants(std::get<3>(x), prix);
        t[1] += macro::en_euros_constants(std::get<4>(x), prix);
        t[2] += macro::en_euros_constants(std::get<5>(x), prix);
    }
    return t;
}

/// Pensions de droit propre d'une personne, retraite progressive comprise, sans les secondes pensions.
auto premieres_pensions(PersonRecord r) {
    std::erase_if(r.pensions, [](const auto& x) { return is_nouvelle(std::get<1>(x)) || is_reversion(std::get<1>(x)); });
    return r.pensions;
}

/// Règles du cumul, `reforme` contre le droit en vigueur. Départs et emplois ne les lisent pas :
/// seuls changent les réductions, les droits du cumul intégral, les secondes pensions, et les
/// réversions et l'ASPA qui en dépendent.
void check_cumul_pair(const legislation::ReformeCumul& reforme, const EngineParams& params, std::uint32_t households,
                      Year last) {
    const NativeTestLegislation ref_law;
    const NativeTestLegislation reform_law{{}, test_hypotheses(), {}, {}, {}, reforme};
    const legislation::ContexteRg& ref_ctx = ref_law.context();
    const legislation::ContexteRg& reform_ctx = reform_law.context();
    const bool change_de_regles = reforme.date_application.has_value();
    const Population initial = replayed_population(kSeed, households, params);
    Branch ref{initial, ref_ctx};
    Branch reform{initial, reform_ctx};
    ref.run_until(params, ref_ctx, 2026y);
    reform.run_until(params, reform_ctx, 2026y);
    CHECK(first_difference(ref.pop, reform.pop).empty());
    ref.run_until(params, ref_ctx, last);
    reform.run_until(params, reform_ctx, last);
    CHECK(legislation::audit_legislation(ref.pop, ref_ctx).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_ctx).empty());
    CHECK(std::ranges::equal(ref.pop.get<unions::Start>(), reform.pop.get<unions::Start>()));
    CHECK(std::ranges::equal(ref.pop.get<unions::End>(), reform.pop.get<unions::End>()));

    const PairingSpec spec{2020y, last, reform_scope({}, {.cumul = reforme}),
                           ref_ctx.indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    // Dans l'autre sens, les mêmes personnes sont visées et liées.
    const PairingSpec inverse{2020y, last, reform_scope({.cumul = reforme}, {}),
                              ref_ctx.indices};
    const auto retour = pair_individuals(reform.pop, ref.pop, reform.cumul, ref.cumul, {}, inverse);
    REQUIRE(retour.has_value());
    REQUIRE(retour->size() == paired->size());

    const auto ra = person_records(ref.pop);
    const auto rb = person_records(reform.pop);
    ScopeCounts scope;
    std::size_t reduites = 0;
    std::size_t suspendues = 0;
    std::size_t integral = 0;           // droits de cumul intégral changés
    std::array<std::size_t, 2> secondes{};
    for (std::size_t k = 0; k < paired->size(); ++k) {
        const PairedPerson& x = (*paired)[k];
        const PersonRecord& a = ra[x.person.value()];
        const PersonRecord& b = rb[x.person.value()];
        INFO("personne " << x.person.value() << ", née le " << std::chrono::year_month_day{x.birth}
                         << (x.concerned ? ", concernée" : "") << ", lien " << static_cast<int>(x.link));
        CHECK((*retour)[k].concerned == x.concerned);
        CHECK((*retour)[k].link == x.link);
        // Aucun épisode, aucune date, aucune première pension ne change.
        CHECK(x.divergence_kind != DivergenceKind::Other);
        CHECK(x.divergence_kind != DivergenceKind::AtReferenceDeparture);
        CHECK((a.person == b.person));
        CHECK(a.episodes == b.episodes);
        CHECK(a.droits == b.droits);
        CHECK(a.points == b.points);
        CHECK(a.services_fp == b.services_fp);
        CHECK(a.legislation_log == b.legislation_log);
        CHECK(x.departure_ref == x.departure_reform);
        CHECK(x.effet_rg_ref == x.effet_rg_reform);
        CHECK(x.liq_ref == x.liq_reform);
        CHECK(premieres_pensions(a) == premieres_pensions(b));

        const std::optional<Date> jouissance = jouissance_d_un_cumulant(a, last);
        CHECK(jouissance.has_value() == !a.reductions_cumul.empty());
        CHECK(x.concerned == (jouissance && *jouissance >= kNouvellesRegles));
        // Les cumuls sont ceux des lignes ; le total dû ne les compte pas.
        for (const auto& [r, servi] : {std::pair{&a, &x.servi_ref}, std::pair{&b, &x.servi_reform}}) {
            const auto t = retenues(*r, *ref_ctx.indices);
            CHECK(servi->reduction_base == t[0]);
            CHECK(servi->reduction_complementaire == t[1]);
            CHECK(servi->suspension == t[2]);
            CHECK(servi->total_servi() == servi->total() - t[0] - t[1] - t[2]);
            CHECK(servi->total_servi() >= Cents{0});
        }
        const bool same = a == b && x.servi_ref == x.servi_reform;
        CHECK(x.divergence_kind == (same ? DivergenceKind::None : DivergenceKind::LegislationOnly));
        scope.add(x, same);
        if (!x.concerned) {
            check_unconcerned(x, a, b);
            continue;
        }
        REQUIRE(a.reductions_cumul.size() == b.reductions_cumul.size());
        for (std::size_t j = 0; j < a.reductions_cumul.size(); ++j) {
            const auto& r = a.reductions_cumul[j];
            const auto& s = b.reductions_cumul[j];
            CHECK(std::get<0>(r) == std::get<0>(s));
            CHECK(std::get<1>(r) == RegleCumul::Nouvelles);
            CHECK(std::get<1>(s) == (change_de_regles ? RegleCumul::Anciennes : RegleCumul::Nouvelles));
            CHECK(std::get<2>(r) == std::get<2>(s));
        }
        if (change_de_regles) {
            // Le jeu de règles change dès la première ligne : la divergence est de cette année-là.
            CHECK(x.divergence_kind == DivergenceKind::LegislationOnly);
            REQUIRE(x.divergence.has_value());
            CHECK(year_of(*x.divergence) <= std::get<0>(a.reductions_cumul.front()));
            CHECK(x.servi_reform.suspension == Cents{0});  // une règle nouvelle
        } else {
            // Le seuil et les parts : les réductions, et rien d'autre.
            CHECK(x.link == Link::None);
            CHECK(x.servi_ref.total() == x.servi_reform.total());
            CHECK(x.servi_ref.suspension == x.servi_reform.suspension);
            CHECK(a.droits_cumul == b.droits_cumul);
            CHECK(a.pensions == b.pensions);
        }
        reduites += x.servi_ref.reduction_base != x.servi_reform.reduction_base ? 1U : 0U;
        suspendues += x.servi_ref.suspension > Cents{0} ? 1U : 0U;
        integral += a.droits_cumul != b.droits_cumul ? 1U : 0U;
        for (const auto& [r, n] : {std::pair{&a, &secondes[0]}, std::pair{&b, &secondes[1]}}) {
            *n += std::ranges::any_of(r->pensions, [](const auto& y) { return std::get<1>(y) == PensionKind::NouvellePension; })
                      ? 1U : 0U;
        }
    }
    WARN(scope.describe("cumul") << " ; base réduite autrement " << reduites << " ; suspendues " << suspendues
                                 << " ; droits du cumul intégral changés " << integral << " ; secondes pensions "
                                 << secondes[0] << " / " << secondes[1]);
    CHECK(scope.concerned > 10);
    CHECK(scope.neither > scope.concerned);
    CHECK(reduites > 5);
    if (change_de_regles) {
        CHECK(suspendues > 0);
        CHECK(integral > 5);
        CHECK(secondes[1] > secondes[0]);  // le cumul intégral vient plus tôt
        if (last >= 2060y) {  // un décès doit suivre un emploi de retraité
            CHECK((scope.linked_changed[2] > 0 || kSanitizedBuild));
            CHECK(scope.linked[1] + scope.linked[2] < scope.neither / 2);
        }
    } else {
        CHECK(scope.linked[1] + scope.linked[2] == 0);
    }
}

/// Emplois de retraités fréquents, retraites progressives aussi : assez de personnes visées, et
/// d'effets d'une fraction avant la date d'application, dans une petite population.
EngineParams reprises_frequentes() {
    EngineParams params;
    params.departure.progressive.propension = {1.0, 1.0};
    params.cumul_emploi.reprise_annual_rates.fill(0.8);
    params.cumul_emploi.arret_annual_rates.fill(0.4);
    return params;
}

/// Moyennes par génération de la réplication `rep` : référence et réforme
/// appariées (nombres aléatoires communs) ; sans référence, la réforme seule,
/// dans les deux champs de GenerationMeans.
std::vector<GenerationMeans> replication_means(std::uint32_t households, Year last, std::uint32_t rep,
                                               bool with_reference) {
    static const TestLegislation reform_law{aod_plus_12_months()};
    const legislation::ContexteRg& ref_ctx = reference_legislation();
    EngineParams params;
    params.alignment = fictive_alignment(params, 2020y, last);
    const rng::Replication replication{rep};
    const Population initial = replayed_population(kSeed, households, params, replication);
    Branch reform{initial, reform_law.context(), replication};
    reform.run_until(params, reform_law.context(), last);
    const PairingSpec spec{2020y, last, reform_scope({}, {.rg = aod_plus_12_months()}), ref_ctx.indices};
    if (!with_reference) {
        const auto self = pair_individuals(reform.pop, reform.pop, reform.cumul, reform.cumul,
                                           {}, spec);
        REQUIRE(self.has_value());
        return generation_means(*self);
    }
    Branch ref{initial, ref_ctx, replication};
    ref.run_until(params, ref_ctx, last);
    const auto paired =
        pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
    REQUIRE(paired.has_value());
    return generation_means(*paired);
}

/// Valeurs d'un indicateur pour une génération, une par réplication.
std::vector<double> series(const std::vector<std::vector<GenerationMeans>>& reps, Year g, Indicator k, bool reform) {
    std::vector<double> v;
    for (const auto& rep : reps) {
        const auto it = std::ranges::find(rep, g, &GenerationMeans::generation);
        REQUIRE(it != rep.end());
        const auto& value = (reform ? it->reform : it->ref)[static_cast<std::size_t>(k)];
        REQUIRE(value.has_value());
        v.push_back(*value);
    }
    return v;
}

/// Jours passés dans un état différent entre les deux scénarios, de la divergence
/// au décès ou à la fin de l'horizon, pour les personnes « Other ».
struct StateGap {
    std::int64_t different = 0;
    std::int64_t exposed = 0;

    [[nodiscard]] double share() const {
        return exposed == 0 ? 0.0 : static_cast<double>(different) / static_cast<double>(exposed);
    }
};

/// Part des jours passés dans un état différent après la divergence. Contrairement
/// au nombre de personnes « Other », elle ne compte pas une divergence vite refermée
/// comme une divergence durable.
StateGap state_gap(const Population& ref, const Population& reform, std::span<const PairedPerson> paired, Date end) {
    const std::vector<Trajectory> a = trajectories(ref);
    const std::vector<Trajectory> b = trajectories(reform);
    StateGap gap;
    for (const PairedPerson& x : paired) {
        if (x.divergence_kind != DivergenceKind::Other) {
            continue;
        }
        REQUIRE(x.divergence.has_value());
        const Trajectory& ta = a[x.person.value()];
        const Trajectory& tb = b[x.person.value()];
        const Date from = *x.divergence;
        const Date to = std::min(ta.death.value_or(end), end);
        if (from >= to) {
            continue;
        }
        gap.exposed += (to - from).count();
        // Épisodes contigus dans chaque branche : les recouvrements d'épisodes
        // d'états égaux donnent les jours passés dans le même état.
        std::int64_t same = 0;
        for (const auto& [sa, ea, state_a, wage_a] : ta.episodes) {
            for (const auto& [sb, eb, state_b, wage_b] : tb.episodes) {
                const Date lo = std::max({sa, sb, from});
                const Date hi = std::min({ea.value_or(to), eb.value_or(to), to});
                if (state_a == state_b && lo < hi) {
                    same += (hi - lo).count();
                }
            }
        }
        gap.different += (to - from).count() - same;
    }
    return gap;
}

}  // namespace

TEST_CASE("écarts appariés : non-concernés identiques, divergence au départ de référence",
          "[fast][long][paired][omp]") {
    check_pair(130, 2030y);
}

TEST_CASE("écarts appariés : non-concernés identiques sur 10⁴ personnes, 2020-2070", "[slow][paired][omp]") {
    // Sous sanitizers, au moins 600 ménages, pour atteindre la plupart des situations rares.
    check_pair(std::max(slow_test_size(4300), 600U), 2070y);
}

TEST_CASE("écarts appariés : non-concernés identiques, chacun disposé à une retraite progressive",
          "[slow][paired][omp][progressive]") {
    check_pair(std::max(slow_test_size(4300), 600U), 2070y, 1.0);
}

TEST_CASE("écarts appariés avec HasardCale : non-concernés identiques, départs avancés expliqués",
          "[fast][long][paired][omp]") {
    // Un âge d'ouverture relevé retarde le début de la surcote. À date égale, une
    // personne concernée peut donc être au taux plein sous la réforme et en surcote
    // dans la référence. Si le risque de partir est plus élevé au taux plein, elle part
    // plus tôt sous la réforme : divergence « other », effet du comportement choisi.
    // Preuve par neutralisation : à risques égaux avec et sans surcote, la réforme ne
    // fait que fermer des mois, et plus personne ne part plus tôt. Sans retraite progressive, qui
    // donne une autre raison de diverger avant le départ de référence.
    const NativeTestLegislation ref_law;
    const NativeTestLegislation reform_law{aod_plus_12_months()};
    const Year horizon = 2036y;
    const auto others = [&](double risque_surcote) {
        EngineParams params;
        params.departure.module = DepartureModule::HasardCale;
        params.departure.hasard.risque_surcote = risque_surcote;
        params.departure.progressive.propension = {0.0, 0.0};
        const Population initial = replayed_population(kSeed, 700, params);
        Branch ref{initial, ref_law.context()};
        Branch reform{initial, reform_law.context()};
        ref.run_until(params, ref_law.context(), horizon);
        reform.run_until(params, reform_law.context(), horizon);
        const PairingSpec spec{2020y, horizon, reform_scope({}, {.rg = aod_plus_12_months()}), ref_law.context().indices};
        const auto paired =
            pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, career_deciles(ref.pop, 2020y, horizon), spec);
        REQUIRE(paired.has_value());
        std::size_t other = 0;
        std::size_t at_departure = 0;
        for (const PairedPerson& x : *paired) {
            INFO("personne " << x.person.value());
            if (!x.concerned && !x.linked()) {
                CHECK(x.divergence_kind == DivergenceKind::None);
            }
            at_departure += x.divergence_kind == DivergenceKind::AtReferenceDeparture ? 1U : 0U;
            if (x.divergence_kind == DivergenceKind::Other) {
                ++other;
                CHECK(x.concerned);
                REQUIRE(x.departure_reform.has_value());
                CHECK(x.divergence == x.departure_reform);
                CHECK(*x.departure_reform >= kEffect);
                CHECK((!x.departure_ref || *x.departure_ref > *x.departure_reform));
            }
        }
        CHECK(at_departure > 0);
        return other;
    };
    const HasardCaleParams defaut;
    REQUIRE(defaut.risque_surcote < defaut.risque_taux_plein);
    CHECK(others(defaut.risque_surcote) > 0);
    CHECK(others(defaut.risque_taux_plein) == 0);
}

TEST_CASE("écarts appariés : le champ lit les deux scénarios", "[fast][paired]") {
    const Date toujours = ymd(1800, 1, 1);
    const Date plus_tot = ymd(2026, 1, 1);
    const auto champ = [](const ReformScope& s) {
        return std::tuple{s.born_from,     s.reversion_from, s.pension_from, s.aspa_from,
                          s.publique_from, s.cumul,          s.departs,       s.effect_from};
    };
    legislation::ReformeAgircArrco aa;
    aa.effet_a_partir_du = kEffect;
    aa.sous_indexation = Taux{500};
    legislation::ReformeAspa aspa;
    aspa.effet_a_partir_du = kEffect;
    aspa.coefficient_montant_seul = Taux{110'000};
    for (const Leviers& l :
         {Leviers{.rg = aod_plus_12_months()}, Leviers{.rg = reversion_sans_plafond()},
          Leviers{.rg = minimum_releve()}, Leviers{.agirc_arrco = aa}, Leviers{.aspa = aspa},
          Leviers{.fp = traitement_moyen_25_ans()}, Leviers{.cumul = anciennes_regles()}}) {
        // L'ordre des scénarios est indifférent.
        CHECK(reform_scope(l, {}).effect_from.has_value());
        CHECK((champ(reform_scope(l, {})) == champ(reform_scope({}, l))));
        const Anticipation annonce{.annonce = ymd(2025, 7, 1)};
        CHECK((champ(reform_scope(l, {}, kNouvellesRegles, annonce)) == champ(reform_scope({}, l, kNouvellesRegles, annonce))));
        CHECK((champ(reform_scope(l, l, kNouvellesRegles, annonce)) == champ(ReformScope{})));
        // Un levier commun aux deux ne vise personne : tous les champs sont vides.
        CHECK((champ(reform_scope(l, l)) == champ(ReformScope{})));
        // Avec un levier commun, seul celui qui diffère compte.
        Leviers avec = l;
        if (l.rg == legislation::ReformeRg{}) {
            avec.rg = minimum_releve();
        } else {
            avec.aspa = aspa;
        }
        const Leviers seul = l.rg == legislation::ReformeRg{} ? Leviers{.rg = minimum_releve()} : Leviers{.aspa = aspa};
        CHECK((champ(reform_scope(l, avec)) == champ(reform_scope({}, seul))));
    }
    // Deux réglages d'une même famille : le champ est la réunion, soit la plus ancienne date.
    legislation::ReformeRg age = aod_plus_12_months();
    age.decalage_aod_nes_a_partir_du = ymd(1960, 1, 1);
    CHECK(reform_scope({.rg = age}, {.rg = aod_plus_12_months()}).born_from == ymd(1960, 1, 1));
    CHECK(reform_scope({.rg = aod_plus_12_months()}, {.rg = age}).born_from == ymd(1960, 1, 1));
    legislation::ReformeRg minimum = minimum_releve();
    minimum.minimum_effet_a_partir_du = plus_tot;
    CHECK(reform_scope({.rg = minimum}, {.rg = minimum_releve()}).pension_from == plus_tot);
    legislation::ReformeRg reversion = reversion_sans_plafond();
    reversion.reversion_effet_a_partir_du = plus_tot;
    CHECK(reform_scope({.rg = reversion}, {.rg = reversion_sans_plafond()}).reversion_from == plus_tot);
    legislation::ReformeAspa aspa_tot = aspa;
    aspa_tot.effet_a_partir_du = plus_tot;
    CHECK(reform_scope({.aspa = aspa_tot}, {.aspa = aspa}).aspa_from == plus_tot);
    legislation::ReformeFp fp = traitement_moyen_25_ans();
    fp.effet_a_partir_du = plus_tot;
    CHECK(reform_scope({.fp = fp}, {.fp = traitement_moyen_25_ans()}).publique_from == plus_tot);
    // Un autre levier de la pension propre, dans la seule référence : toutes les générations.
    legislation::ReformeRg autre = aod_plus_12_months();
    autre.sous_indexation = Taux{100};
    CHECK(reform_scope({.rg = autre}, {.rg = aod_plus_12_months()}).born_from == toujours);
    // Présent des deux côtés, il ne compte pas : reste la condition de génération.
    legislation::ReformeRg commun;
    commun.sous_indexation = Taux{100};
    CHECK(reform_scope({.rg = commun}, {.rg = autre}).born_from == kConcernedFrom);
}

TEST_CASE("écarts appariés : champ d'une réforme", "[fast][paired]") {
    using legislation::ReformeRg;
    const auto scope = [](const ReformeRg& r) {
        const ReformScope c = reform_scope({}, {.rg = r});
        return std::pair{c.born_from, c.reversion_from};
    };
    const Date toujours = ymd(1800, 1, 1);
    CHECK(scope(ReformeRg{}) == std::pair{std::optional<Date>{}, std::optional<Date>{}});
    CHECK(scope(aod_plus_12_months()) == std::pair{std::optional{kConcernedFrom}, std::optional<Date>{}});
    CHECK(scope(reversion_sans_plafond()) == std::pair{std::optional<Date>{}, std::optional{kEffect}});
    ReformeRg r = aod_plus_12_months();
    r.decalage_aod_nes_a_partir_du.reset();
    CHECK(scope(r).first == toujours);
    r = aod_plus_12_months();
    r.sous_indexation = Taux{100};  // vise toutes les générations
    r.taux_reversion = Taux{60'000};
    r.reversion_effet_a_partir_du = kEffect;
    CHECK(scope(r) == std::pair{std::optional{toujours}, std::optional{kEffect}});
    // Durée requise : toutes les générations, à compter de sa date d'effet.
    r = {};
    r.decalage_duree_requise = Trimestres{4};
    r.decalage_duree_effet_a_partir_du = kEffect;
    CHECK(scope(r) == std::pair{std::optional{toujours}, std::optional<Date>{}});
    CHECK(reform_scope({}, {.rg = r}).effect_from == kEffect);
    // Agirc-Arrco : la valeur du point touche aussi les pensions en cours.
    legislation::ReformeAgircArrco aa;
    aa.effet_a_partir_du = kEffect;
    aa.sous_indexation = Taux{500};
    CHECK(reform_scope({}, {.agirc_arrco = aa}).born_from == toujours);
    CHECK(reform_scope({}, {.agirc_arrco = aa}).effect_from == kEffect);

    // Minimum contributif seul, puis avec l'âge : deux champs distincts.
    CHECK(reform_scope({}, {.rg = minimum_releve()}).pension_from == kEffect);
    CHECK(reform_scope({}, {.rg = minimum_releve()}).effect_from == kEffect);
    CHECK(scope(minimum_releve()) == std::pair{std::optional<Date>{}, std::optional<Date>{}});
    r = aod_plus_12_months();
    r.coefficient_plafond_minimum = Taux{120'000};
    r.minimum_effet_a_partir_du = ymd(2026, 1, 1);
    CHECK(reform_scope({}, {.rg = r}).born_from == kConcernedFrom);
    CHECK(reform_scope({}, {.rg = r}).pension_from == ymd(2026, 1, 1));
    CHECK(reform_scope({}, {.rg = r}).effect_from == ymd(2026, 1, 1));  // la plus ancienne
    // ASPA : ni pension, ni réversion.
    legislation::ReformeAspa aspa;
    aspa.effet_a_partir_du = kEffect;
    aspa.coefficient_montant_seul = Taux{110'000};
    const ReformScope a = reform_scope({}, {.aspa = aspa});
    CHECK(a.aspa_from == kEffect);
    CHECK((!a.born_from && !a.pension_from && !a.reversion_from));
    // Pension publique : ni génération, ni minimum contributif, ni réversion du régime général.
    const ReformScope f = reform_scope({}, {.fp = traitement_moyen_25_ans()});
    CHECK(f.publique_from == kEffect);
    CHECK(f.effect_from == kEffect);
    CHECK((!f.born_from && !f.pension_from && !f.reversion_from && !f.aspa_from));
    CHECK_FALSE(reform_scope({}, {}).publique_from.has_value());

    // Règles du cumul : entre les deux dates d'application, quel que soit leur ordre.
    const auto cumul = [](const legislation::ReformeCumul& reference, const legislation::ReformeCumul& reforme) {
        return reform_scope({.cumul = reference}, {.cumul = reforme});
    };
    const legislation::ReformeCumul anciennes = anciennes_regles();
    const ReformScope c = cumul({}, anciennes);
    CHECK(c.cumul == CumulScope{kNouvellesRegles, ymd(2200, 1, 1), false});
    CHECK(c.effect_from == kNouvellesRegles);
    CHECK((!c.born_from && !c.pension_from && !c.reversion_from && !c.aspa_from && !c.publique_from));
    CHECK(cumul(anciennes, {}).cumul == c.cumul);
    CHECK_FALSE(cumul({}, {}).cumul.has_value());
    CHECK_FALSE(cumul(anciennes, anciennes).cumul.has_value());
    // Le seuil seul : à compter de 2027, sans changer de règles ; avec la date, les deux.
    legislation::ReformeCumul seuil;
    seuil.coefficient_seuil = Taux{50'000};
    CHECK(cumul({}, seuil).cumul == CumulScope{kNouvellesRegles, kNouvellesRegles, true});
    seuil.date_application = ymd(2030, 1, 1);
    CHECK(cumul({}, seuil).cumul == CumulScope{kNouvellesRegles, ymd(2030, 1, 1), true});
    legislation::ReformeCumul part;
    part.part_avant_age_legal = Taux{0};
    CHECK(cumul({}, part).cumul->autres_leviers);
    part = {};
    part.part_apres_age_legal = Taux{0};
    CHECK(cumul({}, part).cumul->autres_leviers);
    const CumulScope s = *cumul({}, seuil).cumul;
    CHECK_FALSE((s.vise(ymd(2026, 12, 1)) || s.change_de_regles(ymd(2026, 12, 1))));
    CHECK((s.vise(kNouvellesRegles) && s.change_de_regles(kNouvellesRegles)));
    CHECK((s.vise(ymd(2030, 1, 1)) && !s.change_de_regles(ymd(2030, 1, 1))));
    CHECK_FALSE(c.cumul->vise(ymd(2200, 1, 1)));
}

TEST_CASE("écarts appariés : anciennes règles du cumul maintenues, ni date ni épisode ne change",
          "[fast][long][paired][omp][cumul]") {
    check_cumul_pair(anciennes_regles(), reprises_frequentes(), 250, 2038y);
}

TEST_CASE("écarts appariés : anciennes règles du cumul maintenues sur 10⁴ personnes, 2020-2070",
          "[slow][paired][omp][cumul]") {
    EngineParams params;  // reprises d'emploi par défaut
    if (kSanitizedBuild) {
        params = reprises_frequentes();  // population dix fois plus petite
    }
    params.departure.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    params.alignment = fictive_alignment(params, 2020y, 2070y);
    check_cumul_pair(anciennes_regles(), params, slow_test_size(kReferenceHouseholds), 2070y);
}

TEST_CASE("écarts appariés : seuil et part du cumul, seules les réductions changent", "[slow][paired][omp][cumul]") {
    legislation::ReformeCumul reforme;
    reforme.coefficient_seuil = Taux{0};
    reforme.part_apres_age_legal = Taux{100'000};
    check_cumul_pair(reforme, reprises_frequentes(), 250, 2038y);
}

TEST_CASE("écarts appariés : champ des règles du cumul, à la main", "[fast][paired][cumul]") {
    // Horizon : fin 2034. Chacun part à sa première pension complète, puis travaille en 2029.
    Population pop{2035y};
    const auto personne = [&](Date birth, std::optional<Date> death = std::nullopt) {
        return add_person(pop, add_household(pop), birth, death);
    };
    const auto conjoint_de = [&](PersonId p, Date naissance, std::optional<Date> fin = std::nullopt,
                                 UnionEndReason motif = UnionEndReason::Ongoing) {
        const PersonId q = personne(naissance);
        add_union(pop, p, q, ymd(1990, 1, 1), fin, motif, ymd(1990, 1, 1));
        return q;
    };
    const auto cumulant = [&](Date effet, std::optional<Date> deces = std::nullopt) {
        const PersonId p = personne(ymd(1964, 3, 10), deces);
        add_pension(pop, p, effet, Cents{150'000});
        add_reduction_cumul(pop, p, 2029y, Cents{1'000'000}, Cents{0});
        return p;
    };
    const Date age = ymd(1960, 6, 1);     // 65 ans avant 2030
    const Date jeune = ymd(1980, 1, 1);

    // Première pension au 1er janvier 2027, puis la veille du champ.
    const PersonId vise = cumulant(kNouvellesRegles);
    const PersonId conjoint = conjoint_de(vise, age);
    const PersonId avant = cumulant(ymd(2026, 12, 1));
    const PersonId conjoint_avant = conjoint_de(avant, age);
    // Même date, sans emploi après le départ.
    const PersonId oisif = personne(ymd(1964, 3, 10));
    add_pension(pop, oisif, kNouvellesRegles, Cents{150'000});
    const PersonId conjoint_oisif = conjoint_de(oisif, age);
    // La retraite progressive est la première entrée en jouissance.
    const PersonId fraction_avant = cumulant(ymd(2028, 1, 1));
    add_pension_progressive(pop, fraction_avant, Regime::Rg, ymd(2026, 12, 1), Cents{60'000}, Cents{150'000});
    const PersonId fraction = cumulant(ymd(2028, 1, 1));
    add_pension_progressive(pop, fraction, Regime::Rg, kNouvellesRegles, Cents{60'000}, Cents{150'000});
    // Pension publique d'abord ; une complémentaire et une réversion ne comptent pas.
    const PersonId publique_avant = cumulant(ymd(2029, 1, 1));
    add_pension_publique(pop, publique_avant, Regime::Sre, publique_avant, ymd(2026, 12, 1), Cents{100'000});
    const PersonId complementaire_avant = cumulant(kNouvellesRegles);
    add_pension_agirc_arrco(pop, complementaire_avant, ymd(2026, 12, 1), CentiPoints{100'000}, Cents{12'000});
    const PersonId defunt_ancien = personne(ymd(1950, 1, 1), ymd(2019, 5, 10));
    const PersonId veuf_cumulant = cumulant(kNouvellesRegles);
    add_reversion(pop, veuf_cumulant, defunt_ancien, ymd(2019, 6, 1), Cents{30'000});
    // Mort : son conjoint survivant est lié par la réversion ; le nouveau partenaire de celui-ci, par l'ASPA.
    const PersonId mort = cumulant(kNouvellesRegles, ymd(2031, 5, 10));
    const PersonId veuf = conjoint_de(mort, jeune, ymd(2031, 5, 10), UnionEndReason::Widowhood);
    const PersonId second = personne(age);
    add_union(pop, veuf, second, ymd(2032, 6, 1), std::nullopt, UnionEndReason::Ongoing);
    const PersonId mort_avant = cumulant(ymd(2026, 12, 1), ymd(2031, 5, 10));
    const PersonId veuf_avant = conjoint_de(mort_avant, jeune, ymd(2031, 5, 10), UnionEndReason::Widowhood);
    // Réversion du régime général, dont les ressources comptent celles du partenaire visé.
    const PersonId partenaire = cumulant(kNouvellesRegles);
    const PersonId beneficiaire = conjoint_de(partenaire, jeune);
    const PersonId premier_mari = personne(ymd(1950, 1, 1), ymd(2025, 5, 10));
    add_droits_reversion(pop, beneficiaire, premier_mari, ymd(2025, 6, 1), Regime::Rg);
    // Séparé avant le premier examen de l'ASPA qui suit l'emploi (1er janvier 2030) ; puis après.
    const PersonId separe = cumulant(kNouvellesRegles);
    const PersonId ancien = conjoint_de(separe, age, ymd(2029, 12, 1), UnionEndReason::Separation);
    const PersonId separe_apres = cumulant(kNouvellesRegles);
    const PersonId ancien_apres = conjoint_de(separe_apres, age, ymd(2030, 2, 1), UnionEndReason::Separation);

    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2035}};
    const PensionCumul cumul{indices};
    const auto apparier = [&](const legislation::ReformeCumul& reforme) {
        const PairingSpec spec{2020y, 2034y, reform_scope({}, {.cumul = reforme}), &indices};
        const auto r = pair_individuals(pop, pop, cumul, cumul, {}, spec);
        REQUIRE(r.has_value());
        std::map<PersonId, std::pair<bool, Link>> place;
        for (const PairedPerson& x : *r) {
            place[x.person] = {x.concerned, x.link};
        }
        return place;
    };
    const std::pair rien{false, Link::None};
    auto place = apparier(anciennes_regles());
    CHECK(place[vise] == std::pair{true, Link::None});
    CHECK(place[conjoint] == std::pair{false, Link::Aspa});
    CHECK(place[avant] == rien);
    CHECK(place[conjoint_avant] == rien);
    CHECK(place[oisif] == rien);
    CHECK(place[conjoint_oisif] == rien);
    CHECK(place[fraction_avant] == rien);
    CHECK(place[fraction] == std::pair{true, Link::None});
    CHECK(place[publique_avant] == rien);
    CHECK(place[complementaire_avant] == std::pair{true, Link::None});
    CHECK(place[veuf_cumulant] == std::pair{true, Link::None});
    CHECK(place[mort] == std::pair{true, Link::None});
    CHECK(place[veuf] == std::pair{false, Link::Reversion});
    CHECK(place[second] == std::pair{false, Link::Aspa});
    CHECK(place[mort_avant] == rien);
    CHECK(place[veuf_avant] == rien);
    CHECK(place[partenaire] == std::pair{true, Link::Aspa});  // par la réversion de son conjoint
    CHECK(place[beneficiaire] == std::pair{false, Link::Reversion});
    CHECK(place[separe] == std::pair{true, Link::None});
    CHECK(place[ancien] == rien);
    CHECK(place[ancien_apres] == std::pair{false, Link::Aspa});

    // Le seuil : les mêmes personnes, et aucun lien.
    legislation::ReformeCumul seuil;
    seuil.coefficient_seuil = Taux{0};
    const auto place_seuil = apparier(seuil);
    for (const auto& [p, x] : place) {
        INFO("personne " << p.value());
        CHECK(place_seuil.at(p) == std::pair{x.first, Link::None});
    }
    // Une date intermédiaire : qui commence après garde les nouvelles règles.
    legislation::ReformeCumul en_2028;
    en_2028.date_application = ymd(2028, 1, 1);
    const PersonId tardif = cumulant(ymd(2028, 1, 1));
    place = apparier(en_2028);
    CHECK(place[tardif] == rien);
    CHECK(place[vise].first);
}

TEST_CASE("écarts appariés : fin du plafond de la réversion, seuls les bénéficiaires visés changent",
          "[fast][long][paired][omp]") {
    // [omp] : l'audit de 60 ménages dépasse une tranche, donc ouvre une région OpenMP.
    check_reversion_pair(100, 2032y);
}

TEST_CASE("écarts appariés : fin du plafond de la réversion sur 10⁴ personnes, 2020-2070", "[slow][paired][omp]") {
    check_reversion_pair(slow_test_size(4300), 2070y);
}

TEST_CASE("écarts appariés : minimum contributif relevé, aucune trajectoire ne change", "[fast][long][paired][omp]") {
    check_minimum_pair(300, 2032y);
}

TEST_CASE("écarts appariés : minimum contributif relevé sur 10⁴ personnes, 2020-2070", "[slow][paired][omp]") {
    check_minimum_pair(slow_test_size(kReferenceHouseholds), 2070y);
}

TEST_CASE("écarts appariés : traitement moyen de 25 ans, aucune date ne change", "[fast][long][paired][omp][fp]") {
    // Assez de foyers pour que des fonctionnaires partent de 2028 à 2032.
    check_traitement_pair(300, 2032y);
}

TEST_CASE("écarts appariés : traitement moyen de 25 ans sur 10⁴ personnes, 2020-2070", "[slow][paired][omp][fp]") {
    check_traitement_pair(slow_test_size(kReferenceHouseholds), 2070y);
}

TEST_CASE("écarts appariés avec HasardCale : traitement moyen de 25 ans, aucune date ne change",
          "[fast][long][paired][omp][fp]") {
    // Le risque de partir dépend de l'âge, de la décote et de la surcote, jamais d'un montant.
    check_traitement_pair(300, 2032y, DepartureModule::HasardCale);
}

TEST_CASE("écarts appariés : champ de la réforme du traitement de référence, à la main", "[fast][paired][fp]") {
    // Horizon : fin 2034. Un décès du mois m ouvre la réversion au premier du mois suivant.
    Population pop{2035y};
    const auto personne = [&](Date birth, std::optional<Date> death = std::nullopt) {
        return add_person(pop, add_household(pop), birth, death);
    };
    // Époux depuis 1990 ; l'union cesse au décès.
    const auto epoux_de = [&](PersonId p, std::optional<Date> deces, Date naissance = ymd(1980, 1, 1)) {
        const PersonId q = personne(naissance);
        add_union(pop, p, q, ymd(1990, 1, 1), deces, deces ? UnionEndReason::Widowhood : UnionEndReason::Ongoing,
                  ymd(1990, 1, 1));
        return q;
    };
    const auto agent = [&](std::optional<Date> death, std::optional<Date> effet) {
        const PersonId p = personne(ymd(1965, 3, 10), death);
        add_droits_fp(pop, p, 2019y, Cents{2'400'000}, Jours{365});
        if (effet) {
            add_pension_publique(pop, p, Regime::Sre, p, *effet, Cents{150'000});
        }
        return p;
    };
    // Pension à compter du 1er janvier 2028, puis la veille du champ.
    const PersonId vise = agent(ymd(2032, 5, 10), kEffect);
    const PersonId veuf_vise = epoux_de(vise, ymd(2032, 5, 10));
    const PersonId avant = agent(ymd(2032, 5, 10), ymd(2027, 12, 1));
    const PersonId veuf_avant = epoux_de(avant, ymd(2032, 5, 10));
    // Morts sans pension : réversion due au 1er janvier 2028, puis au 1er décembre 2027.
    const PersonId mort = agent(ymd(2027, 12, 10), std::nullopt);
    const PersonId veuf_mort = epoux_de(mort, ymd(2027, 12, 10));
    const PersonId mort_avant = agent(ymd(2027, 11, 30), std::nullopt);
    const PersonId veuf_mort_avant = epoux_de(mort_avant, ymd(2027, 11, 30));
    // Le partenaire actuel d'un veuf lié, 70 ans en 2028 : son ASPA dépend des ressources du couple.
    const PersonId second = personne(ymd(1958, 3, 10));
    add_union(pop, veuf_mort, second, ymd(2029, 6, 1), std::nullopt, UnionEndReason::Ongoing);
    // Conjoints vivants d'un concerné : 65 ans avant la fin de l'horizon, ou non.
    const PersonId vivant = agent(std::nullopt, ymd(2030, 4, 1));
    const PersonId conjoint_age = epoux_de(vivant, std::nullopt, ymd(1968, 6, 1));
    const PersonId autre = agent(std::nullopt, ymd(2030, 4, 1));
    const PersonId conjoint_jeune = epoux_de(autre, std::nullopt, ymd(1975, 6, 1));
    // Séparés après la date de la réforme, avant la pension : rien n'a pu changer pour l'autre.
    const PersonId separe = agent(std::nullopt, ymd(2030, 4, 1));
    const PersonId ancien_conjoint = personne(ymd(1958, 6, 1));
    add_union(pop, separe, ancien_conjoint, ymd(1990, 1, 1), ymd(2029, 6, 1), UnionEndReason::Separation,
              ymd(1990, 1, 1));
    // Un agent vivant sans pension, et sa conjointe âgée : rien ne change avant sa pension.
    const PersonId actif = agent(std::nullopt, std::nullopt);
    const PersonId conjoint_actif = epoux_de(actif, std::nullopt, ymd(1958, 6, 1));
    // En retraite progressive, sans pension complète avant la fin de l'horizon : la fraction change
    // si elle prend effet dans le champ, et l'ASPA de la conjointe avec elle.
    const auto progressif = [&](Date effet, std::optional<Date> deces) {
        const PersonId p = agent(deces, std::nullopt);
        add_pension_progressive(pop, p, Regime::Sre, effet, Cents{60'000}, Cents{150'000});
        return p;
    };
    const PersonId fraction = progressif(kEffect, std::nullopt);
    const PersonId conjoint_fraction = epoux_de(fraction, std::nullopt, ymd(1958, 6, 1));
    const PersonId fraction_avant = progressif(ymd(2027, 12, 1), std::nullopt);
    const PersonId conjoint_fraction_avant = epoux_de(fraction_avant, std::nullopt, ymd(1958, 6, 1));
    // Mort pendant une retraite progressive d'avant le champ : réversion d'un actif, donc visée.
    const PersonId fraction_mort = progressif(ymd(2027, 12, 1), ymd(2028, 5, 10));
    const PersonId veuf_fraction = epoux_de(fraction_mort, ymd(2028, 5, 10));
    // Mort sans services publics.
    const PersonId prive = personne(ymd(1965, 3, 10), ymd(2029, 5, 10));
    const PersonId veuf_prive = epoux_de(prive, ymd(2029, 5, 10));

    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2035}};
    const PensionCumul cumul{indices};
    const PairingSpec spec{2020y, 2034y, reform_scope({}, {.fp = traitement_moyen_25_ans()}), &indices};
    const auto r = pair_individuals(pop, pop, cumul, cumul, {}, spec);
    REQUIRE(r.has_value());
    REQUIRE(r->size() == pop.size<Persons>());
    const auto place = [&](PersonId p) { return std::pair{(*r)[p.value()].concerned, (*r)[p.value()].link}; };
    CHECK(place(vise) == std::pair{true, Link::None});
    CHECK(place(veuf_vise) == std::pair{false, Link::Reversion});
    CHECK(place(avant) == std::pair{false, Link::None});
    CHECK(place(veuf_avant) == std::pair{false, Link::None});
    CHECK(place(mort) == std::pair{false, Link::None});
    CHECK(place(veuf_mort) == std::pair{false, Link::Reversion});
    CHECK(place(mort_avant) == std::pair{false, Link::None});
    CHECK(place(veuf_mort_avant) == std::pair{false, Link::None});
    CHECK(place(second) == std::pair{false, Link::Aspa});
    CHECK(place(vivant) == std::pair{true, Link::None});
    CHECK(place(conjoint_age) == std::pair{false, Link::Aspa});
    CHECK(place(conjoint_jeune) == std::pair{false, Link::None});
    CHECK(place(separe) == std::pair{true, Link::None});
    CHECK(place(ancien_conjoint) == std::pair{false, Link::None});
    CHECK(place(actif) == std::pair{false, Link::None});
    CHECK(place(conjoint_actif) == std::pair{false, Link::None});
    CHECK(place(fraction) == std::pair{true, Link::None});
    CHECK(place(conjoint_fraction) == std::pair{false, Link::Aspa});
    CHECK(place(fraction_avant) == std::pair{false, Link::None});
    CHECK(place(conjoint_fraction_avant) == std::pair{false, Link::None});
    CHECK(place(fraction_mort) == std::pair{false, Link::None});
    CHECK(place(veuf_fraction) == std::pair{false, Link::Reversion});
    CHECK(place(veuf_prive) == std::pair{false, Link::None});
}

TEST_CASE("écarts appariés : aucun écart hors du champ, cinq réformes et trois modules de départ",
          "[fast][long][paired][omp][valeur_option]") {
    check_reformes_et_modules(300, 2030y);
}

TEST_CASE("écarts appariés : aucun écart hors du champ, cinq réformes et trois modules, 10⁴ personnes, 2020-2070",
          "[slow][paired][omp][valeur_option]") {
    check_reformes_et_modules(slow_test_size(4300), 2070y);
}

TEST_CASE("écarts appariés : départs qui dépendent des montants, champ d'une réforme", "[fast][paired][valeur_option]") {
    const Date toujours = ymd(1800, 1, 1);
    legislation::ReformeAgircArrco aa;
    aa.effet_a_partir_du = kEffect;
    aa.sous_indexation = Taux{500};
    legislation::ReformeAspa aspa;
    aspa.effet_a_partir_du = kEffect;
    aspa.coefficient_montant_seul = Taux{110'000};
    legislation::ReformeRg duree;
    duree.decalage_duree_requise = Trimestres{4};
    duree.decalage_duree_effet_a_partir_du = kEffect;
    const auto departs = [](const Leviers& l, std::optional<Date> annonce) {
        return reform_scope({}, l, kNouvellesRegles, Anticipation{.annonce = annonce}).departs;
    };
    // Lus par la valeur d'un départ ; seuls ceux qui visent une génération ont leur effet à part.
    for (const auto& [l, generations] : {std::pair{Leviers{.rg = aod_plus_12_months()}, true},
                                         std::pair{Leviers{.rg = duree}, true},
                                         std::pair{Leviers{.agirc_arrco = aa}, true},
                                         std::pair{Leviers{.rg = minimum_releve()}, false},
                                         std::pair{Leviers{.fp = traitement_moyen_25_ans()}, false}}) {
        const std::optional<Date> effet = generations ? std::optional{kEffect} : std::nullopt;
        const auto attendu = [&](Date depuis) { return DepartScope{depuis, years{55}, years{70}, effet}; };
        // Connue depuis toujours ; annoncée en cours d'année, le 31 décembre, puis le lendemain ; annoncée
        // après son effet : elle peut alors fermer un droit déjà choisi, dès cet effet.
        CHECK(departs(l, std::nullopt) == attendu(toujours));
        CHECK(departs(l, ymd(2025, 7, 1)) == attendu(ymd(2026, 1, 1)));
        CHECK(departs(l, ymd(2025, 12, 31)) == attendu(ymd(2026, 1, 1)));
        CHECK(departs(l, ymd(2026, 1, 1)) == attendu(ymd(2027, 1, 1)));
        CHECK(departs(l, kEffect) == attendu(kEffect));
        // Les autres modules de départ ne comparent aucun montant.
        CHECK_FALSE(reform_scope({}, l).departs.has_value());
    }
    // Ni réversion, ni ASPA, ni règle du cumul dans cette valeur (EAD-089).
    for (const Leviers& l : {Leviers{.rg = reversion_sans_plafond()}, Leviers{.aspa = aspa},
                             Leviers{.cumul = anciennes_regles()}}) {
        CHECK_FALSE(departs(l, std::nullopt).has_value());
        CHECK_FALSE(departs(l, ymd(2025, 7, 1)).has_value());
    }
}

TEST_CASE("écarts appariés : départs qui dépendent des montants, champ à la main", "[fast][paired][valeur_option][fp]") {
    // Horizon : fin 2034. Traitement de référence changé au 1er janvier 2028. Trois champs : départs fixés
    // d'avance, réforme annoncée le 1er juillet 2025 (départs à compter de 2026), connue depuis toujours (2020).
    Population pop{2035y};
    struct Cas {
        std::string nom;
        PersonId p;
        std::array<std::pair<bool, Link>, 3> attendu;
    };
    std::vector<Cas> cas;
    constexpr std::pair kHors{false, Link::None};
    constexpr std::pair kVise{true, Link::None};
    constexpr std::pair kReversion{false, Link::Reversion};
    constexpr std::pair kAspa{false, Link::Aspa};
    const auto personne = [&](Date naissance, std::optional<Date> deces = std::nullopt) {
        return add_person(pop, add_household(pop), naissance, deces);
    };
    const auto agent = [&](Date naissance, std::optional<Date> depart, std::optional<Date> deces = std::nullopt) {
        const PersonId p = personne(naissance, deces);
        add_droits_fp(pop, p, 2019y, Cents{2'400'000}, Jours{365});
        if (depart) {
            pop.get_mut<persons::DateDepart>()[p] = depart;
            add_pension_publique(pop, p, Regime::Sre, p, *depart, Cents{150'000});
        }
        return p;
    };
    const auto epoux_de = [&](PersonId p, Date naissance, std::optional<Date> fin = std::nullopt,
                              UnionEndReason motif = UnionEndReason::Widowhood) {
        const PersonId q = personne(naissance);
        add_union(pop, p, q, ymd(1990, 1, 1), fin, fin ? motif : UnionEndReason::Ongoing, ymd(1990, 1, 1));
        return q;
    };
    const Date ne = ymd(1965, 3, 10);
    // Départ : la veille du premier jour où il peut différer, puis ce jour.
    cas.push_back({"parti en décembre 2019", agent(ymd(1958, 3, 10), ymd(2019, 12, 1)), {kHors, kHors, kHors}});
    cas.push_back({"parti en janvier 2020", agent(ymd(1958, 3, 10), ymd(2020, 1, 1)), {kHors, kHors, kVise}});
    cas.push_back({"parti en décembre 2025", agent(ymd(1963, 3, 10), ymd(2025, 12, 1)), {kHors, kHors, kVise}});
    cas.push_back({"parti en janvier 2026", agent(ymd(1963, 3, 10), ymd(2026, 1, 1)), {kHors, kVise, kVise}});
    cas.push_back({"parti en 2028", agent(ne, kEffect), {kVise, kVise, kVise}});
    cas.push_back({"pas encore parti", agent(ne, std::nullopt), {kHors, kVise, kVise}});
    cas.push_back({"sans services publics", personne(ne), {kHors, kHors, kHors}});
    // Dernière date envisagée : le premier 1er du mois où l'agent a 70 ans, décembre 2027 puis janvier 2028.
    cas.push_back({"70 ans le 1er décembre 2027", agent(ymd(1957, 12, 1), ymd(2026, 6, 1)), {kHors, kHors, kHors}});
    cas.push_back({"70 ans le 2 décembre 2027", agent(ymd(1957, 12, 2), ymd(2026, 6, 1)), {kHors, kVise, kVise}});
    // Candidat l'année de ses 55 ans : 2034, la dernière simulée, puis 2035.
    cas.push_back({"55 ans fin 2034", agent(ymd(1979, 12, 31), std::nullopt), {kHors, kVise, kVise}});
    cas.push_back({"55 ans en 2035", agent(ymd(1980, 1, 1), std::nullopt), {kHors, kHors, kHors}});
    // Mort avant d'avoir pu décider en connaissant la réforme, ou ce jour-là. Veuf : la réversion d'un mort
    // sans pension est due en 2026, avant l'effet de la réforme ; seul un départ avancé la change.
    const PersonId mort_avant = agent(ne, std::nullopt, ymd(2025, 12, 31));
    cas.push_back({"mort la veille", mort_avant, {kHors, kHors, kVise}});
    cas.push_back({"son veuf", epoux_de(mort_avant, ymd(1980, 1, 1), ymd(2025, 12, 31)), {kHors, kHors, kReversion}});
    const PersonId mort = agent(ne, std::nullopt, ymd(2026, 1, 1));
    cas.push_back({"mort le jour", mort, {kHors, kVise, kVise}});
    const PersonId veuf = epoux_de(mort, ymd(1980, 1, 1), ymd(2026, 1, 1));
    cas.push_back({"son veuf, plus jeune", veuf, {kHors, kReversion, kReversion}});
    // Second degré : le partenaire actuel de ce veuf, 65 ans en 2024 ; une ressource du couple change.
    const PersonId second = personne(ymd(1959, 3, 10));
    add_union(pop, veuf, second, ymd(2027, 6, 1), std::nullopt, UnionEndReason::Ongoing);
    cas.push_back({"nouveau partenaire du veuf", second, {kHors, kAspa, kAspa}});
    // Partenaires d'un agent qui n'est pas parti : examinés pour l'ASPA avant 2035, ou non.
    cas.push_back({"époux âgé", epoux_de(agent(ne, std::nullopt), ymd(1958, 6, 1)), {kHors, kAspa, kAspa}});
    cas.push_back({"époux jeune", epoux_de(agent(ne, std::nullopt), ymd(1975, 6, 1)), {kHors, kHors, kHors}});
    // Séparés en cours de 2026 : l'ASPA du 1er janvier 2026 était fixée avant qu'un départ ne change.
    cas.push_back({"séparé en 2026", epoux_de(agent(ne, std::nullopt), ymd(1958, 6, 1), ymd(2026, 12, 31), UnionEndReason::Separation),
                   {kHors, kHors, kAspa}});
    cas.push_back({"séparé en 2027", epoux_de(agent(ne, std::nullopt), ymd(1958, 6, 1), ymd(2027, 1, 2), UnionEndReason::Separation),
                   {kHors, kAspa, kAspa}});
    // Bénéficiaire d'une réversion ouverte en 2021, dont les ressources comptent celles du nouveau partenaire.
    const PersonId defunt = personne(ymd(1950, 3, 10), ymd(2021, 5, 10));
    const PersonId beneficiaire = epoux_de(defunt, ymd(1975, 6, 1), ymd(2021, 5, 10));
    add_droits_reversion(pop, beneficiaire, defunt, ymd(2021, 6, 1));
    add_union(pop, beneficiaire, agent(ne, std::nullopt), ymd(2022, 6, 1), std::nullopt, UnionEndReason::Ongoing);
    cas.push_back({"bénéficiaire d'une réversion", beneficiaire, {kHors, kReversion, kReversion}});

    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2035}};
    const PensionCumul cumul{indices};
    const std::array<std::optional<Anticipation>, 3> anticipations{
        std::nullopt, Anticipation{.annonce = ymd(2025, 7, 1)}, Anticipation{}};
    for (std::size_t k = 0; k < anticipations.size(); ++k) {
        const PairingSpec spec{2020y, 2034y,
                               reform_scope({}, {.fp = traitement_moyen_25_ans()}, kNouvellesRegles, anticipations[k]),
                               &indices};
        const auto r = pair_individuals(pop, pop, cumul, cumul, {}, spec);
        REQUIRE(r.has_value());
        for (const Cas& c : cas) {
            INFO(c.nom << ", champ " << k);
            const PairedPerson& x = (*r)[c.p.value()];
            CHECK(std::pair{x.concerned, x.link} == c.attendu[k]);
        }
    }

    // Âge d'ouverture : générations visées seulement ; minimum contributif : sans condition de services.
    Population prive{2035y};
    const auto parti = [&](Date naissance, Date depart) {
        const PersonId p = add_person(prive, add_household(prive), naissance);
        prive.get_mut<persons::DateDepart>()[p] = depart;
        add_pension(prive, p, depart, Cents{100'000});
        return p;
    };
    const PersonId avant_1965 = parti(ymd(1964, 12, 31), ymd(2026, 3, 1));
    const PersonId avant_annonce = parti(ymd(1963, 1, 10), ymd(2025, 12, 1));
    const auto vise = [&](const legislation::ReformeRg& rg, PersonId p) {
        const PairingSpec spec{2020y, 2034y, reform_scope({}, {.rg = rg}, kNouvellesRegles, anticipations[1]), &indices};
        const auto r = pair_individuals(prive, prive, cumul, cumul, {}, spec);
        REQUIRE(r.has_value());
        return (*r)[p.value()].concerned;
    };
    CHECK_FALSE(vise(aod_plus_12_months(), avant_1965));
    CHECK(vise(minimum_releve(), avant_1965));
    CHECK_FALSE(vise(minimum_releve(), avant_annonce));
}

TEST_CASE("écarts appariés : le gain sur le minimum est repris par l'ASPA du couple", "[fast][paired]") {
    // Un couple de deux allocataires. Lui, né en 1950, n'a aucune pension. Elle, née le
    // 10 juin 1962, a cotisé 35 ans à bas salaire : 140 trimestres, donc le montant majoré,
    // au prorata. Taux plein à 67 ans : départ au 1er juillet 2029.
    // Sous la réforme, sa pension augmente de d par mois. L'ASPA du couple est l'écart entre
    // le plafond et les ressources : au 1er janvier 2030, elle baisse d'autant. Le gain net
    // du couple est donc de 6 d, de juillet à décembre 2029, puis de zéro, aux arrondis près.
    const EngineParams params = quiet_params();
    Population pop{2020y};
    const HouseholdId menage = add_household(pop);
    const PersonId lui = add_person(pop, menage, ymd(1950, 3, 1), std::nullopt, Sex::Male);
    const PersonId elle = add_person(pop, menage, ymd(1962, 6, 10), std::nullopt, Sex::Female);
    add_union(pop, lui, elle, ymd(1985, 1, 1), std::nullopt, UnionEndReason::Ongoing);
    add_episode(pop, elle, ymd(1982, 1, 1), ymd(2017, 1, 1), EpisodeState::EmploymentPrivate, Cents{1'000'000});
    add_episode(pop, elle, ymd(2017, 1, 1), std::nullopt, EpisodeState::Inactivity, Cents{0});
    auto replayed = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), params,
                                   rng::Seed{0}, rng::Replication{0});
    REQUIRE(replayed.has_value());
    const TestLegislation reform_law{minimum_releve()};
    Branch ref{*replayed, reference_legislation()};
    Branch reform{*replayed, reform_law.context()};
    const auto ecarts = [&](Year last_year) {
        ref.run_until(params, reference_legislation(), last_year);
        reform.run_until(params, reform_law.context(), last_year);
        const PairingSpec spec{2020y, last_year, reform_scope({}, {.rg = minimum_releve()}), reference_legislation().indices};
        auto r = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
        REQUIRE(r.has_value());
        REQUIRE(r->size() == 2);
        return std::move(*r);
    };
    const auto net = [](const PairedPerson& x) { return x.servi_reform.total() - x.servi_ref.total(); };

    const auto en_2029 = ecarts(2029y);
    const PairedPerson& elle_2029 = en_2029[elle.value()];
    CHECK(elle_2029.departure_ref == ymd(2029, 7, 1));
    CHECK(elle_2029.departure_reform == ymd(2029, 7, 1));
    REQUIRE(elle_2029.liq_ref.rg.has_value());
    const Cents d = *elle_2029.liq_reform.rg - *elle_2029.liq_ref.rg;
    // Montant majoré : 10 513,61 € par an au 1/1/2024, soit 876,13 € par mois, projeté sur les
    // salaires (1,015 × 1,007 = 1,022105 par an dans les tests). En 2029, en euros de 2020 :
    // 876,134 × 1,022105⁵ / 1,015⁹ = 854,77 €. Relevé de 13,405 %, au prorata de 140
    // trimestres sur 169 (génération 1962) : 854,77 × 0,13405 × 140 / 169 = 94,92 €.
    CHECK(std::abs((d - Cents{9'492}).value()) <= 1);
    CHECK(std::abs((net(elle_2029) - d * std::int64_t{6}).value()) <= 6);
    CHECK(net(en_2029[lui.value()]) == Cents{0});  // l'ASPA de 2029 est fixée au 1er janvier

    const auto en_2032 = ecarts(2032y);
    const PairedPerson& x = en_2032[elle.value()];
    const PairedPerson& y = en_2032[lui.value()];
    CHECK((x.concerned && x.divergence_kind == DivergenceKind::LegislationOnly));
    CHECK((!y.concerned && y.link == Link::Aspa && y.divergence_kind == DivergenceKind::LegislationOnly));
    CHECK(x.servi_ref.aspa > Cents{0});
    CHECK(y.servi_ref.aspa > Cents{0});
    CHECK(x.servi_reform.aspa < x.servi_ref.aspa);
    CHECK(y.servi_reform.aspa < y.servi_ref.aspa);
    // Trois ans de plus : le couple ne gagne plus rien. Arrondis : au plus 2 centimes par
    // mois et par allocation, sur 36 mois.
    const Cents couple_2029 = net(elle_2029) + net(en_2029[lui.value()]);
    CHECK(std::abs((net(x) + net(y) - couple_2029).value()) <= 144);
}

TEST_CASE("écarts appariés : un départ décalé de 12 mois, construit à la main", "[fast][paired]") {
    // Née le 15 juin 1965 (concernée), en emploi privé depuis le 1er juillet
    // 1985, cinq années de chômage (1988-1992) exceptées : validées, elles comptent pour
    // la durée requise, mais quatre trimestres seulement pour la durée cotisée, ce qui
    // ferme le départ pour carrière longue (test suivant). Aucun événement aléatoire (quiet_params) : taux plein par
    // la durée dès l'âge d'ouverture. Référence : 63 ans (génération 1965 née à
    // compter du 1er avril, LFSS 2026), départ au 1er juillet 2028. Réforme :
    // 64 ans, départ au 1er juillet 2029. Calcul de la pension : cas type 9 de
    // legislation/regime_general/tests/test_rg_liquidation.catala_fr, ici
    // vérifiée par l'audit (recalcul indépendant de la liquidation).
    const EngineParams params = quiet_params();
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1965, 6, 15), std::nullopt, Sex::Female);
    add_episode(pop, p, ymd(1985, 7, 1), ymd(1988, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, p, ymd(1988, 1, 1), ymd(1993, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, ymd(1993, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
    auto replayed = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), params,
                                   rng::Seed{0}, rng::Replication{0});
    REQUIRE(replayed.has_value());

    const TestLegislation reform_law{aod_plus_12_months()};
    Branch ref{*replayed, reference_legislation()};
    Branch reform{*replayed, reform_law.context()};
    ref.run_until(params, reference_legislation(), 2030y);
    reform.run_until(params, reform_law.context(), 2030y);
    CHECK(legislation::audit_legislation(ref.pop, reference_legislation()).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_law.context()).empty());

    const PairingSpec spec{2020y, 2030y, reform_scope({}, {.rg = aod_plus_12_months()}), reference_legislation().indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul,
                                         career_deciles(ref.pop, 2020y, 2030y), spec);
    REQUIRE(paired.has_value());
    REQUIRE(paired->size() == 1);
    const PairedPerson& x = paired->front();
    CHECK(x.concerned);
    CHECK(x.departure_ref == ymd(2028, 7, 1));
    CHECK(x.departure_reform == ymd(2029, 7, 1));
    CHECK(months_between(*x.departure_ref, *x.departure_reform) == 12);
    CHECK(age_in_months(x.birth, *x.departure_ref) == 63 * 12 + 0);   // 63 ans et 16 jours
    CHECK(age_in_months(x.birth, *x.departure_reform) == 64 * 12);
    CHECK(x.divergence == ymd(2028, 7, 1));
    CHECK(x.divergence_kind == DivergenceKind::AtReferenceDeparture);
    // Un an d'emploi de plus : du 1er juillet 2028 au 1er juillet 2029, 365 jours.
    CHECK((x.emploi_reform - x.emploi_ref) == Jours{365});
    // Montant à la liquidation : celui de la table des pensions, en euros constants.
    REQUIRE(x.liq_ref.rg.has_value());
    REQUIRE(x.liq_reform.rg.has_value());
    const Cents at_start_ref = ref.pop.get<pensions::AmountAtStart>()[PensionId{0}];
    CHECK(*x.liq_ref.rg ==
          macro::en_euros_constants(at_start_ref, reference_legislation().indices->prix(2028y)));
    // Un an de pension de moins sur l'horizon : le cumul de la réforme est plus faible.
    CHECK(x.servi_reform.pension < x.servi_ref.pension);
    CHECK(x.servi_ref.pension > Cents{0});

    // Points Agirc-Arrco seuls différents : écart daté du 1er janvier de leur année.
    Population autre = ref.pop;
    const DroitsAgircArrcoId dernier{static_cast<DroitsAgircArrcoId::rep>(autre.size<DroitsAgircArrco>() - 1)};
    CHECK(autre.get<droits_agirc_arrco::Year>()[dernier] == 2028y);
    autre.get_mut<droits_agirc_arrco::PointsTranche1>()[dernier] += CentiPoints{1};
    const auto points = pair_individuals(ref.pop, autre, ref.cumul, ref.cumul, career_deciles(ref.pop, 2020y, 2030y),
                                         spec);
    REQUIRE(points.has_value());
    CHECK(points->front().divergence == ymd(2028, 1, 1));
    CHECK(points->front().divergence_kind == DivergenceKind::LegislationOnly);

    // Services publics seuls différents : même convention. Un versant différent vaut pour
    // toutes les années, donc dès la première.
    Population fp_ref = ref.pop;
    add_droits_fp(fp_ref, p, 2026y, Cents{2'000'000}, Jours{365});
    const DroitsFpId ligne = add_droits_fp(fp_ref, p, 2027y, Cents{2'000'000}, Jours{365});
    const ReductionCumulId cumul = add_reduction_cumul(fp_ref, p, 2029y, Cents{800'000}, Cents{50'000});
    const auto divergence = [&](const auto& modifier) {
        Population fp_reform = fp_ref;
        modifier(fp_reform);
        const auto r = pair_individuals(fp_ref, fp_reform, ref.cumul, ref.cumul,
                                        career_deciles(fp_ref, 2020y, 2030y), spec);
        REQUIRE(r.has_value());
        CHECK(r->front().divergence_kind ==
              (r->front().divergence ? DivergenceKind::LegislationOnly : DivergenceKind::None));
        return r->front().divergence;
    };
    CHECK_FALSE(divergence([](Population&) {}).has_value());
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::Traitement>()[ligne] += Cents{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::JoursSedentaires>()[ligne] -= Jours{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::JoursActifs>()[ligne] += Jours{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::Trimestres>()[ligne] -= Trimestres{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::PointsRafp>()[ligne] += CentiPoints{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::TraitementTempsPlein>()[ligne] += Cents{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_fp::JoursLiquidables>()[ligne] -= CentiJours{1}; }) ==
          ymd(2027, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<pensions::Capital>()[PensionId{0}] += Cents{1}; }) ==
          fp_ref.get<pensions::Start>()[PensionId{0}]);
    // Réduction de cumul seule différente : 1er janvier de son année. Une pension qui change avec
    // elle donne sa propre date.
    CHECK(divergence([&](Population& m) { m.get_mut<reductions_cumul::ReductionBase>()[cumul] += Cents{1}; }) ==
          ymd(2029, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<reductions_cumul::SuspensionBase>()[cumul] += Cents{1}; }) ==
          ymd(2029, 1, 1));
    CHECK(divergence([&](Population& m) { add_reduction_cumul(m, p, 2030y, Cents{800'000}, Cents{0}); }) ==
          ymd(2030, 1, 1));
    CHECK(divergence([&](Population& m) {
              m.get_mut<reductions_cumul::ReductionBase>()[cumul] += Cents{1};
              m.get_mut<pensions::TrimestresManquants>()[PensionId{0}] += Trimestres{1};
          }) == fp_ref.get<pensions::Start>()[PensionId{0}]);
    // La même année, la date de la pension ; une année avant elle, celle de la réduction.
    CHECK(fp_ref.get<pensions::Start>()[PensionId{0}] == ymd(2028, 7, 1));
    for (const auto& [annee, attendue] : {std::pair{2028y, ymd(2028, 7, 1)}, std::pair{2027y, ymd(2027, 1, 1)}}) {
        CHECK(divergence([&](Population& m) {
                  m.get_mut<reductions_cumul::Year>()[cumul] = annee;
                  m.get_mut<pensions::TrimestresManquants>()[PensionId{0}] += Trimestres{1};
              }) == attendue);
    }
    // Droits en cumul intégral seuls différents : premier jour qui compte dans l'année.
    add_droits_cumul(fp_ref, p, ymd(2029, 7, 1), Cents{800'000}, Trimestres{2}, Jours{180}, CentiPoints{4'000});
    const DroitsCumulId dc = add_droits_cumul(fp_ref, p, ymd(2030, 1, 1), Cents{800'000}, Trimestres{4}, Jours{360},
                                              CentiPoints{4'000});
    CHECK(divergence([&](Population& m) { m.get_mut<droits_cumul::SalairePorteAuCompte>()[dc] += Cents{1}; }) ==
          ymd(2030, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_cumul::TrimestresCotises>()[dc] -= Trimestres{1}; }) ==
          ymd(2030, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_cumul::Jours>()[dc] -= Jours{1}; }) == ymd(2030, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_cumul::Points>()[dc] += CentiPoints{1}; }) ==
          ymd(2030, 1, 1));
    CHECK(divergence([&](Population& m) { m.get_mut<droits_cumul::Debut>()[DroitsCumulId{0}] = ymd(2029, 5, 1); }) ==
          ymd(2029, 5, 1));
    CHECK(divergence([&](Population& m) {
              add_droits_cumul(m, p, ymd(2031, 1, 1), Cents{1}, Trimestres{0}, Jours{1}, CentiPoints{0});
          }) == ymd(2031, 1, 1));
    CHECK(divergence([&](Population& m) { add_droits_fp(m, p, 2028y, Cents{1}, Jours{1}); }) == ymd(2028, 1, 1));
    CHECK(divergence([&](Population& m) {
              m.get_mut<persons::Versant>()[p] = VersantFp::TerritorialHospitalier;
          }) == ymd(2026, 1, 1));
}

TEST_CASE("écarts appariés : l'âge abaissé d'une carrière longue ne suit pas l'âge légal", "[fast][paired][carriere_longue]") {
    // Même personne que ci-dessus, sans chômage : 1965, début à 20 ans, donc 5 trimestres
    // avant la fin de l'année civile de ses 21 ans. 174 trimestres cotisés au 1er juillet 2028
    // (1985 : 4 ; 1986 à 2027 : 168 ; 2028 : 2), pour une durée requise de 171 : départ à 63 ans
    // pour carrière longue (D351-1-1, début avant 21 ans). Référence : l'âge légal est aussi de
    // 63 ans, le départ n'est pas anticipé. Réforme : l'âge légal passe à 64 ans, le départ
    // reste à 63 ans, désormais pour carrière longue ; ni date ni pension ne changent.
    const EngineParams params = quiet_params();
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1965, 6, 15), std::nullopt, Sex::Female);
    add_episode(pop, p, ymd(1985, 7, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
    auto replayed = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), params,
                                   rng::Seed{0}, rng::Replication{0});
    REQUIRE(replayed.has_value());
    const TestLegislation reform_law{aod_plus_12_months()};
    Branch ref{*replayed, reference_legislation()};
    Branch reform{*replayed, reform_law.context()};
    ref.run_until(params, reference_legislation(), 2030y);
    reform.run_until(params, reform_law.context(), 2030y);
    CHECK(legislation::audit_legislation(ref.pop, reference_legislation()).empty());
    CHECK(legislation::audit_legislation(reform.pop, reform_law.context()).empty());
    CHECK_FALSE(ref.pop.get<persons::DepartAnticipe>()[p].has_value());
    CHECK(reform.pop.get<persons::DepartAnticipe>()[p] == DepartAnticipe::CarriereLongue);
    const PairingSpec spec{2020y, 2030y, reform_scope({}, {.rg = aod_plus_12_months()}), reference_legislation().indices};
    const auto paired = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul,
                                         career_deciles(ref.pop, 2020y, 2030y), spec);
    REQUIRE(paired.has_value());
    REQUIRE(paired->size() == 1);
    const PairedPerson& x = paired->front();
    CHECK(x.concerned);
    CHECK(x.departure_ref == ymd(2028, 7, 1));
    CHECK(x.departure_reform == ymd(2028, 7, 1));
    CHECK(x.liq_ref.rg == x.liq_reform.rg);
    CHECK(x.divergence_kind == DivergenceKind::None);
}

TEST_CASE("écarts appariés : divergence à la première pension changée, quel que soit son rang", "[fast][paired]") {
    // La réforme recule d'un an une prestation de 2022, inscrite avant une réversion ouverte plus
    // tôt dans l'année. La réversion est la même : la divergence date de la prestation.
    Population ref{2023y};
    const PersonId p = add_person(ref, add_household(ref), ymd(1958, 3, 10));
    const PersonId mari = add_person(ref, add_household(ref), ymd(1955, 3, 10), ymd(2021, 12, 10), Sex::Male);
    add_pension_publique(ref, p, Regime::Sre, p, ymd(2020, 5, 1), Cents{90'000});
    Population reform = ref;
    add_pension_publique(ref, p, Regime::Rafp, p, ymd(2022, 2, 1), Cents{3'000});
    for (Population* pop : {&ref, &reform}) {
        add_pension_publique(*pop, p, Regime::Sre, mari, ymd(2022, 1, 1), Cents{40'000});
    }
    add_pension_publique(reform, p, Regime::Rafp, p, ymd(2023, 2, 1), Cents{3'100});
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};
    const PensionCumul cumul{indices};
    const PairingSpec spec{2020y, 2022y, {}, &indices};
    const auto paired = pair_individuals(ref, reform, cumul, cumul, {}, spec);
    REQUIRE(paired.has_value());
    CHECK(paired->front().divergence == ymd(2022, 2, 1));
    CHECK(paired->front().divergence_kind == DivergenceKind::LegislationOnly);
    // Dans l'autre sens, la réforme avance la prestation : même date.
    const auto inverse = pair_individuals(reform, ref, cumul, cumul, {}, spec);
    REQUIRE(inverse.has_value());
    CHECK(inverse->front().divergence == ymd(2022, 2, 1));
}

TEST_CASE("écarts appariés : divergence sur la seule quotité d'un emploi de retraité", "[fast][paired]") {
    Population pop{2023y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1955, 3, 10));
    add_episode(pop, p, ymd(2017, 4, 1), ymd(2021, 2, 3), EpisodeState::Retirement, Cents{0});
    Population reform = pop;
    add_episode(pop, p, ymd(2021, 2, 3), std::nullopt, EpisodeState::EmploymentPrivate, Cents{100}, Quotite{50});
    add_episode(reform, p, ymd(2021, 2, 3), std::nullopt, EpisodeState::EmploymentPrivate, Cents{100}, Quotite{60});
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};
    const PensionCumul cumul{indices};
    const PairingSpec spec{2020y, 2022y, {}, &indices};
    const auto paired = pair_individuals(pop, reform, cumul, cumul, {}, spec);
    REQUIRE(paired.has_value());
    CHECK(paired->front().divergence == ymd(2021, 2, 3));
    CHECK(paired->front().divergence_kind == DivergenceKind::Other);
    CHECK(paired->front().departure_ref == ymd(2017, 4, 1));
    CHECK(pair_individuals(pop, pop, cumul, cumul, {}, spec)->front().divergence_kind == DivergenceKind::None);
}

TEST_CASE("écarts appariés : cumul des pensions, mois servis et euros constants", "[fast][paired]") {
    // Indices des tests : inflation 1,5 % à partir de 2021, I_p(2021) = 1,015 et
    // I_p(2022) = 1,030225.
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};
    Population pop{2021y};
    const PersonId a = add_person(pop, add_household(pop), ymd(1958, 3, 10), ymd(2022, 5, 15), Sex::Male);
    const PersonId b = add_person(pop, add_household(pop), ymd(1958, 3, 10), ymd(2022, 5, 1), Sex::Female);
    PensionCumul cumul{indices};

    // 2021 : pensions prises le 1er mars 2021 (après l'instantané), 1 000 € par mois.
    cumul.before_year(pop);
    add_pension(pop, a, ymd(2021, 3, 1), Cents{100'000});
    add_pension(pop, b, ymd(2021, 3, 1), Cents{100'000});
    cumul.after_year(pop, 2021y);
    // Mars à décembre, 10 mois : 1 000 000 / 1,015 = 985 221,67 → 985 222 centimes.
    CHECK(cumul.de(a).pension == Cents{985'222});
    CHECK(cumul.de(b).pension == Cents{985'222});

    // Revalorisation au 1er janvier 2022 : 1 010 €.
    pop.get_mut<pensions::MonthlyAmount>()[PensionId{0}] = Cents{101'000};
    pop.get_mut<pensions::MonthlyAmount>()[PensionId{1}] = Cents{101'000};
    cumul.before_year(pop);
    cumul.after_year(pop, 2022y);
    // a, décédé le 15 mai : janvier à mai, 5 mois ; 505 000 / 1,030225 = 490 184,18.
    CHECK(cumul.de(a).pension == Cents{985'222 + 490'184});
    // b, décédée le 1er mai : le mois du décès est dû en entier, 5 mois aussi.
    CHECK(cumul.de(b).pension == Cents{985'222 + 490'184});

    // 2023 : décédés, plus rien.
    cumul.before_year(pop);
    cumul.after_year(pop, 2023y);
    CHECK(cumul.de(a).pension == Cents{985'222 + 490'184});
}

TEST_CASE("écarts appariés : cumul de l'Agirc-Arrco et de l'ASPA", "[fast][paired]") {
    // I_p(2022) = 1,030225 ; depuis 2015, date de la pension à la liquidation.
    const macro::IndicesMacro indices{test_hypotheses(), Year{2015}, Year{2023}};
    Population pop{2022y};
    const PersonId a = add_person(pop, add_household(pop), ymd(1950, 3, 10), ymd(2022, 10, 20), Sex::Female);
    const PersonId b = add_person(pop, add_household(pop), ymd(1950, 3, 10), std::nullopt, Sex::Male);
    // a : pension Agirc-Arrco de 200 €, et ASPA de 300 € par mois.
    add_pension_agirc_arrco(pop, a, ymd(2015, 1, 1), CentiPoints{10'000}, Cents{20'000});
    add_allocation(pop, a, ymd(2020, 1, 1), Cents{30'000});
    // b : réversion Agirc-Arrco de 100 € par mois, éteinte au 1er juillet 2022.
    const PensionId reversion =
        add_pension_agirc_arrco(pop, b, ymd(2016, 1, 1), CentiPoints{5'000}, Cents{10'000});
    pop.get_mut<pensions::Kind>()[reversion] = PensionKind::Reversion;

    PensionCumul cumul{indices};
    cumul.before_year(pop);
    pop.get_mut<pensions::End>()[reversion] = ymd(2022, 7, 1);
    pop.get_mut<pensions::MonthlyAmount>()[reversion] = Cents{0};
    // Ouverte pendant le réexamen de fin d'année : due à partir de 2023 seulement.
    add_allocation(pop, b, ymd(2023, 1, 1), Cents{40'000});
    cumul.after_year(pop, 2022y);
    // a, décédée le 20 octobre : janvier à octobre, 10 mois. 200 000 / 1,030225 = 194 132,35
    // et 300 000 / 1,030225 = 291 198,52.
    CHECK(cumul.de(a).aa_pension == Cents{194'132});
    CHECK(cumul.de(a).aspa == Cents{291'199});
    // b : janvier à juin, 6 mois. 60 000 / 1,030225 = 58 239,70.
    CHECK(cumul.de(b).aa_reversion == Cents{58'240});
    CHECK(cumul.de(b).aa_pension == Cents{0});
    CHECK(cumul.de(b).aspa == Cents{0});
    CHECK(cumul.de(a).pension == Cents{0});  // rien au régime général
    CHECK(cumul.de(b).reversion == Cents{0});

    const PairingSpec spec{2022y, 2022y, {}, &indices};
    const auto paired = pair_individuals(pop, pop, cumul, cumul, {}, spec);
    REQUIRE(paired.has_value());
    CHECK(paired->front().servi_ref.total() == Cents{194'132 + 291'199});
    CHECK((paired->front().liq_ref == Liquidation{.rg = {}, .aa = Cents{20'000}, .sre = {}, .cnracl = {}, .rafp = {}}));
}

TEST_CASE("écarts appariés : cumul de la fonction publique et de la RAFP", "[fast][paired][rafp]") {
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};  // I_p(2022) = 1,030225
    Population pop{2022y};
    const PersonId a = add_person(pop, add_household(pop), ymd(1960, 3, 10), std::nullopt, Sex::Female);
    const PersonId b = add_person(pop, add_household(pop), ymd(1960, 3, 10), ymd(2022, 5, 15), Sex::Male);
    const PersonId defunt = add_person(pop, add_household(pop), ymd(1955, 3, 10), ymd(2021, 5, 15), Sex::Male);
    PensionCumul cumul{indices};
    cumul.before_year(pop);
    // a : pension du SRE de 1 500 € et capital de la RAFP de 5 000 €, au 1er avril 2022.
    add_pension_publique(pop, a, Regime::Sre, a, ymd(2022, 4, 1), Cents{150'000});
    const PensionId capital = add_pension_publique(pop, a, Regime::Rafp, a, ymd(2022, 4, 1), Cents{0});
    pop.get_mut<pensions::Capital>()[capital] = Cents{500'000};
    // b, mort le 15 mai : pension de la CNRACL de 300 € et rente de 20 €, au 1er février 2022.
    add_pension_publique(pop, b, Regime::Cnracl, b, ymd(2022, 2, 1), Cents{30'000});
    add_pension_publique(pop, b, Regime::Rafp, b, ymd(2022, 2, 1), Cents{2'000});
    // a, encore : réversions du même défunt, dont une suspendue après trois mensualités. Leur compte
    // est celui de la législation ; le montant de la ligne Pensions n'y change rien.
    for (const auto& [regime, servi] : {std::pair{Regime::Sre, Cents{90'000}}, std::pair{Regime::Cnracl, Cents{120'000}},
                                        std::pair{Regime::Rafp, Cents{8'000}}}) {
        add_pension_publique(pop, a, regime, defunt, ymd(2022, 1, 1), Cents{77'777});
        const DroitsReversionId d = add_droits_reversion(pop, a, defunt, ymd(2022, 1, 1), regime);
        pop.get_mut<droits_reversion::ServiAnnee>()[d] = servi;
    }
    cumul.after_year(pop, 2022y);

    // a : 9 mois, 1 350 000 / 1,030225 = 1 310 393,36 ; capital, 500 000 / 1,030225 = 485 330,87 ;
    // réversions, 90 000 → 87 359,56, 120 000 → 116 479,41 et 8 000 → 7 765,29.
    const Servi attendu_a{.sre_pension = Cents{1'310'393},
                          .sre_reversion = Cents{87'360},
                          .cnracl_reversion = Cents{116'479},
                          .rafp_reversion = Cents{7'765},
                          .rafp_capital = Cents{485'331}};
    CHECK(cumul.de(a) == attendu_a);
    // Le capital n'est pas dans le total : 1 310 393 + 87 360 + 116 479 + 7 765 = 1 521 997.
    CHECK(cumul.de(a).total() == Cents{1'521'997});
    // b : février à mai, 4 mois. 120 000 → 116 479,41 et 8 000 → 7 765,29.
    CHECK((cumul.de(b) == Servi{.cnracl_pension = Cents{116'479}, .rafp_pension = Cents{7'765}}));
    CHECK(cumul.de(defunt) == Servi{});

    // Pensions à la liquidation : le capital n'en est pas une.
    const PairingSpec spec{2022y, 2022y, {}, &indices};
    const auto paired = pair_individuals(pop, pop, cumul, cumul, {}, spec);
    REQUIRE(paired.has_value());
    REQUIRE(paired->size() == 2);  // le défunt est mort avant T0
    const Liquidation& la = paired->at(0).liq_ref;
    CHECK((la == Liquidation{.rg = {}, .aa = {}, .sre = Cents{145'599}, .cnracl = {}, .rafp = {}}));  // 145 599,26
    CHECK(la.total() == Cents{145'599});
    const Liquidation& lb = paired->at(1).liq_ref;  // 29 119,85 et 1 941,32
    CHECK((lb == Liquidation{.rg = {}, .aa = {}, .sre = {}, .cnracl = Cents{29'120}, .rafp = Cents{1'941}}));
    CHECK(lb.total() == Cents{31'061});
    CHECK_FALSE(Liquidation{}.total().has_value());

    // Le capital n'est versé qu'une fois.
    cumul.before_year(pop);
    cumul.after_year(pop, 2023y);
    CHECK(cumul.de(a).rafp_capital == Cents{485'331});

    // Mêmes lignes, mais une réversion publique servie moins longtemps : la divergence est
    // celle de cette réversion.
    PensionCumul autre{indices};
    autre.after_year(pop, 2022y);
    const PensionCumul reference = autre;
    pop.get_mut<droits_reversion::ServiAnnee>()[DroitsReversionId{1}] = Cents{40'000};
    PensionCumul reduit{indices};
    reduit.after_year(pop, 2022y);
    const auto ecart = pair_individuals(pop, pop, reference, reduit, {}, spec);
    REQUIRE(ecart.has_value());
    CHECK(ecart->at(0).divergence == ymd(2022, 1, 1));
    CHECK(ecart->at(0).divergence_kind == DivergenceKind::LegislationOnly);
    CHECK(ecart->at(1).divergence_kind == DivergenceKind::None);
}

TEST_CASE("écarts appariés : retenues du cumul, à part du total dû", "[fast][paired][cumul]") {
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2023}};  // I_p(2022) = 1,030225
    Population pop{2023y};
    const PersonId a = add_person(pop, add_household(pop), ymd(1958, 3, 10));
    add_pension(pop, a, ymd(2020, 3, 1), Cents{100'000});
    const ReductionCumulId r = add_reduction_cumul(pop, a, 2022y, Cents{2'000'000}, Cents{300'000});
    pop.get_mut<reductions_cumul::ReductionComplementaire>()[r] = Cents{50'000};
    pop.get_mut<reductions_cumul::SuspensionBase>()[r] = Cents{200'000};
    PensionCumul cumul{indices};
    // 2021 : la ligne est d'une autre année.
    cumul.before_year(pop);
    cumul.after_year(pop, 2021y);
    CHECK(cumul.de(a).total_servi() == cumul.de(a).total());
    const Cents en_2021 = cumul.de(a).total();
    cumul.before_year(pop);
    cumul.after_year(pop, 2022y);
    // 300 000 / 1,030225 = 291 198,52 ; 50 000 → 48 533,09 ; 200 000 → 194 132,35.
    const Servi s = cumul.de(a);
    CHECK(s.reduction_base == Cents{291'199});
    CHECK(s.reduction_complementaire == Cents{48'533});
    CHECK(s.suspension == Cents{194'132});
    // Dû : douze mois, 1 200 000 / 1,030225 = 1 164 794,10.
    CHECK(s.pension == en_2021 + Cents{1'164'794});
    CHECK(s.total() == s.pension);
    CHECK(s.total_servi() == en_2021 + Cents{1'164'794 - 291'199 - 48'533 - 194'132});
    // Une seule fois.
    cumul.before_year(pop);
    cumul.after_year(pop, 2023y);
    CHECK(cumul.de(a).reduction_base == Cents{291'199});
}

TEST_CASE("écarts appariés : populations non appariables et calendrier", "[fast][paired]") {
    Population a{2020y};
    Population b{2020y};
    add_person(a, add_household(a), ymd(1960, 1, 1), std::nullopt, Sex::Male);
    const macro::IndicesMacro indices{test_hypotheses(), Year{2019}, Year{2021}};
    const PairingSpec spec{2020y, 2020y, {}, &indices};
    const PensionCumul cumul{indices};
    CHECK_FALSE(pair_individuals(a, b, cumul, cumul, {}, spec).has_value());
    add_person(b, add_household(b), ymd(1960, 1, 2), std::nullopt, Sex::Male);
    CHECK_FALSE(pair_individuals(a, b, cumul, cumul, {}, spec).has_value());

    CHECK(months_between(ymd(2028, 7, 1), ymd(2029, 7, 1)) == 12);
    CHECK(months_between(ymd(2029, 7, 1), ymd(2028, 11, 1)) == -8);
    CHECK(age_in_months(ymd(1965, 6, 15), ymd(2028, 7, 1)) == 756);
    CHECK(age_in_months(ymd(1965, 6, 15), ymd(2028, 6, 14)) == 755);
    CHECK(age_in_months(ymd(1965, 6, 15), ymd(2028, 6, 15)) == 756);
}

TEST_CASE("écarts appariés : effet au régime général distinct du départ", "[fast][paired][effet_rg]") {
    // Née le 15/9/1965, salariée jusqu'en 2000 (trois ans de chômage : pas de carrière longue,
    // dont l'âge abaissé ne suivrait pas la réforme), puis agente de catégorie active, partie le
    // 1/11/2022 avec une pension publique ; durée complète, tous régimes confondus. Taux plein à l'âge d'ouverture : 63 ans dans la référence
    // (LFSS 2026), un an de plus dans la réforme. Même départ, donc mêmes épisodes : seul l'effet
    // au régime général est décalé.
    const EngineParams params = quiet_params();
    Population pop{2023y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1965, 9, 15), std::nullopt, Sex::Female);
    add_episode(pop, p, ymd(1980, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, p, ymd(1990, 1, 1), ymd(1993, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, ymd(1993, 1, 1), ymd(2000, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, p, ymd(2000, 1, 1), ymd(2022, 11, 1), EpisodeState::EmploymentFpActive, Cents{3'000'000});
    add_episode(pop, p, ymd(2022, 11, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    auto replayed = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), params,
                                   rng::Seed{0}, rng::Replication{0});
    REQUIRE(replayed.has_value());
    const TestLegislation reform_law{aod_plus_12_months()};
    const auto ecarts = [&](Year last_year) {
        Branch ref{*replayed, reference_legislation()};
        Branch reform{*replayed, reform_law.context()};
        ref.run_until(params, reference_legislation(), last_year);
        reform.run_until(params, reform_law.context(), last_year);
        const PairingSpec spec{2023y, last_year, reform_scope({}, {.rg = aod_plus_12_months()}), reference_legislation().indices};
        auto r = pair_individuals(ref.pop, reform.pop, ref.cumul, reform.cumul, {}, spec);
        REQUIRE(r.has_value());
        REQUIRE(r->size() == 1);
        return r->front();
    };
    const PairedPerson x = ecarts(2031y);
    CHECK(x.departure_ref == ymd(2022, 11, 1));
    CHECK(x.departure_reform == ymd(2022, 11, 1));
    CHECK(x.effet_rg_ref == ymd(2028, 10, 1));
    CHECK(x.effet_rg_reform == ymd(2029, 10, 1));
    CHECK(x.liq_ref.rg.has_value());
    CHECK(x.liq_reform.rg.has_value());
    CHECK(x.divergence_kind == DivergenceKind::LegislationOnly);
    CHECK(x.divergence == ymd(2028, 10, 1));
    CHECK(x.servi_ref.pension > x.servi_reform.pension);
    CHECK(x.emploi_ref == x.emploi_reform);

    // Horizon entre les deux effets : partie dans les deux scénarios, liquidée dans un seul.
    // Les moyennes et les sommes de la pension ne portent que sur les pensions ouvertes.
    const PairedPerson y = ecarts(2028y);
    CHECK(y.effet_rg_ref == ymd(2028, 10, 1));
    CHECK_FALSE(y.effet_rg_reform.has_value());
    CHECK_FALSE(y.liq_reform.rg.has_value());
    const std::vector<PairedPerson> deux{x, y};
    const auto m = generation_means(deux);
    const auto liq = static_cast<std::size_t>(Indicator::PensionLiq);
    REQUIRE(m.front().reform.at(liq).has_value());
    CHECK(*m.front().reform.at(liq) == static_cast<double>(x.liq_reform.rg->value()));
    const TableData t = paired_aggregates_table(deux, PairedKeys{.reform = "aod", .reference = "ref"});
    const auto somme = [&](const char* nom) {
        const auto col = std::ranges::find(t.columns, std::string{nom}, &ColumnData::name);
        REQUIRE(col != t.columns.end());
        REQUIRE(t.rows() == 1);
        return std::get<Int64Data>(col->values).v.front();
    };
    CHECK(somme("departed_both") == 2);
    CHECK(somme("with_pension_rg_ref") == 2);
    CHECK(somme("with_pension_rg_reforme") == 1);
    CHECK(somme("with_pension_rg_both") == 1);
    CHECK(somme("sum_pension_liq_ref") == 2 * x.liq_ref.rg->value());
    CHECK(somme("sum_pension_liq_reforme") == x.liq_reform.rg->value());
    CHECK(somme("sum_delta_pension_liq") == x.liq_reform.rg->value() - x.liq_ref.rg->value());
}

TEST_CASE("Monte Carlo : statistiques calculées à la main", "[fast][paired]") {
    // D = {1, 2, 0} : moyenne 1, variance (0 + 1 + 1) / 2 = 1.
    // Var M_ref = Var {1, 2, 3} = 1 ; Var M_reforme = Var {2, 4, 3} = 1 ; sd_indep = √2.
    const std::vector<double> ref{1.0, 2.0, 3.0};
    const std::vector<double> reform{2.0, 4.0, 3.0};
    const MonteCarloStats st = monte_carlo_stats(ref, reform);
    CHECK(st.replications == 3);
    CHECK(st.mean_ref == 2.0);
    CHECK(st.mean_reform == 3.0);
    CHECK(st.mean_delta == 1.0);
    REQUIRE(st.sd_crn.has_value());
    CHECK(*st.sd_crn == 1.0);
    CHECK(*st.sd_indep == std::sqrt(2.0));
    CHECK_FALSE(monte_carlo_stats(std::vector{1.0}, std::vector{2.0}).sd_crn.has_value());

    // Moyennes par génération : inconditionnelles sur tous, conditionnelles sur les partants.
    PairedPerson a{};
    a.generation = 1965y;
    a.sex = Sex::Male;
    a.birth = ymd(1965, 6, 15);
    a.servi_ref.pension = Cents{1'000};
    a.servi_reform.pension = Cents{400};
    a.emploi_ref = Jours{10};
    a.emploi_reform = Jours{375};
    a.departure_ref = ymd(2028, 7, 1);  // 756 mois
    a.liq_ref.rg = Cents{100'000};
    PairedPerson b = a;
    b.departure_ref = std::nullopt;
    b.liq_ref.rg = std::nullopt;
    b.servi_ref.pension = Cents{0};
    b.sex = Sex::Female;
    b.servi_ref.reversion = Cents{600};
    b.servi_reform.reversion = Cents{700};
    PairedPerson c{};
    c.generation = 1950y;
    c.sex = Sex::Male;
    const std::vector<PairedPerson> paired{a, b, c};
    const auto m = generation_means(paired);
    // Pour chaque génération, les deux sexes ensemble, puis chaque sexe présent.
    REQUIRE(m.size() == 5);
    CHECK((m[0].generation == 1950y && !m[0].sex));
    CHECK((m[1].generation == 1950y && m[1].sex == Sex::Male));
    CHECK((m[2].generation == 1965y && !m[2].sex));
    CHECK((m[3].generation == 1965y && m[3].sex == Sex::Male));
    CHECK((m[4].generation == 1965y && m[4].sex == Sex::Female));
    CHECK(m[2].ref[4] == 300.0);
    CHECK(m[2].reform[4] == 350.0);
    CHECK(m[3].ref[4] == 0.0);  // a, homme, sans réversion
    CHECK(m[4].ref[4] == 600.0);
    CHECK(m[4].reform[4] == 700.0);
    CHECK(m[4].ref[0] == 0.0);
    CHECK(m[2].ref[0] == 500.0);
    CHECK(m[2].reform[0] == 400.0);
    CHECK(m[2].ref[1] == 10.0);
    CHECK(m[2].reform[1] == 375.0);
    CHECK(m[2].ref[2] == 756.0);
    CHECK(m[2].ref[3] == 100'000.0);
    CHECK_FALSE(m[2].reform[2].has_value());  // aucun partant dans la réforme
    CHECK_FALSE(m[0].ref[2].has_value());

    // Table : une ligne par (génération, sexe ou ensemble, indicateur) défini dans les deux
    // scénarios : dix-huit indicateurs inconditionnels (dix-sept cumuls et l'emploi), aucun partant
    // ni pension dans la réforme.
    const std::vector<std::vector<GenerationMeans>> reps{m, m};
    const TableData t = paired_by_generation_table(reps, "aod", "ref");
    CHECK(t.rows() == 5 * 18);
    CHECK(m[2].ref[static_cast<std::size_t>(Indicator::TotalCumul)] == 800.0);  // 500 + 300
    CHECK(m[2].ref[static_cast<std::size_t>(Indicator::TotalServiCumul)] == 800.0);
}

TEST_CASE("Monte Carlo : gain des nombres aléatoires communs (R = 16)", "[slow][full_size][paired][omp]") {
    constexpr std::uint32_t kR = 16;
    const std::uint32_t households = slow_test_size(1000);
    constexpr Year kLast = 2045y;  // départs des générations 1965 à 1975 compris (67 ans au plus tard en 2042)
    std::vector<std::vector<GenerationMeans>> crn;
    std::vector<std::vector<GenerationMeans>> independent;  // réforme seule, réplications 16 à 31
    for (std::uint32_t r = 0; r < kR; ++r) {
        crn.push_back(replication_means(households, kLast, r, true));
        independent.push_back(replication_means(households, kLast, kR + r, false));
    }
    // Seuils (graine fixe, donc test déterministe ; mesures de plan-J1, tâche 11) :
    //
    // 1. Générations non concernées (1950-1964) : départs et pensions liquidées
    //    identiques, donc D = 0 exactement dans chaque réplication. Pas les
    //    réversions ni l'ASPA, que change un conjoint concerné, ni le total, qui les
    //    contient : ils suivent la règle 2.
    // 2. Générations concernées (1965-1975) : Var_indep / Var_crn ≥ 4, soit un
    //    écart-type de D au moins divisé par 2 par l'appariement. Mesuré : 10,2 au
    //    plus bas (âge au départ, 1973), 10⁴ au plus haut (pension à la liquidation).
    // 3. sd_indep² prédit la variance de M_reforme(r + 16) − M_ref(r), calculée sur
    //    des réplications réellement indépendantes. Chaque rapport « empirique /
    //    prédit » est un rapport de deux variances estimées sur 15 degrés de
    //    liberté au moins : sous F(15, 15), [1/6, 6] contient 99,9 % de la masse
    //    (quantiles 0,05 % et 99,95 % : 0,16 et 6,2, par simulation). La moyenne de
    //    leurs logarithmes (écart-type ≈ √(4/15) ≈ 0,52 par cellule, ~26 cellules
    //    indépendantes au moins : une par génération) doit rester à 3 écarts-types
    //    de 0 : |moyenne| ≤ 0,3. Mesuré : rapports de 0,39 à 2,27.
    //
    // Hors des règles 2 et 3 : les rentes de réversion de la RAFP. La plupart de ces réversions
    // sont des capitaux ; il reste 0,3 rente par génération et par réplication à cette taille
    // (222 à 10⁵ personnes pour ces 26 générations, prises avant 2046). La variance y dépend d'une
    // ou deux personnes, loin des moyennes à peu près normales que suppose la loi F.
    //
    // Retenues du cumul (réductions, suspension) : trop rares elles aussi pour une génération. Au
    // plus 4,2 personnes réduites sur leur pension de base par génération et par réplication à
    // cette taille, 1,3 sur une complémentaire, 0,8 suspendue (seize réplications de 10⁴ personnes,
    // avant 2046). La règle 1 leur est appliquée génération par génération ; les règles 2 et 3, à
    // la somme des générations (gains mesurés : 12,9, 10,7 et 7,7 ; rapports de 0,81 à 0,91). Le
    // total servi, dont elles se déduisent, suit toutes les règles. Même à la somme, le gain est
    // un rapport de deux variances que fixent peu de personnes : sur cinq jeux de 32 réplications (J5,
    // tâche 10 bis), 9,4 à 23,0, 4,0 à 35,7 et 6,8 à 21,8 ; réunies, 14,2, 12,8 et 10,8. Leur seuil est
    // donc 2 : 12 divisé par 6, la borne de la règle 3.
    //
    // Réversions publiques : 0,7 servie par le SRE et 1,0 par la CNRACL, par génération et par réplication,
    // fin 2045, depuis que les agents partis avant 2011 avec moins de quinze ans de services n'en laissent plus
    // (EAD-076). La règle 2 et la moyenne des logarithmes les gardent génération par génération ; les bornes de la
    // règle 3 s'appliquent à la somme des générations. Mesuré sur trois jeux de 32 réplications : par génération,
    // quatre rapports sur 156 sortent de [1/6, 6], jamais deux fois la même génération pour un régime (1972, puis
    // aucune, puis 1952 et 1960) ; à la somme, de 0,82 à 2,78.
    //
    // Capitaux de la RAFP des générations 1950 à 1954 : même traitement. Presque toutes parties avant 2020 depuis que
    // le rejeu tire les départs passés (EAD-057), elles n'ont plus que 0,3 à 1,3 capital par génération et par
    // réplication, surtout de réversion, contre deux ou plus ensuite. Mesuré sur trois jeux de 32 réplications :
    // 6,02, 1,85 et 0,83 pour 1951 ; à la somme des générations, 1,06, 0,77 et 0,59 (gains de 149 à 718).
    // Leurs rentes aussi, depuis que les agents sont moins nombreux (J5, tâche 7) : rapport de 16,9 pour 1952 ;
    // à la somme des générations, 1,28 (gain de 715).
    const auto retenue = [](Indicator ind) {
        return ind == Indicator::ReductionBaseCumul || ind == Indicator::ReductionComplementaireCumul ||
               ind == Indicator::SuspensionCumul;
    };
    const auto reversion_publique = [](Indicator ind) {
        return ind == Indicator::SreReversionCumul || ind == Indicator::CnraclReversionCumul;
    };
    const auto rafp_rare = [](Indicator ind, int generation) {
        return (ind == Indicator::RafpCapitalCumul || ind == Indicator::RafpPensionCumul) && generation < 1955;
    };
    double log_sum = 0.0;
    int cells = 0;
    for (int gi = 1950; gi <= 1975; ++gi) {
        const Year g{gi};
        for (std::size_t k = 0; k < kIndicatorCount; ++k) {
            const auto ind = static_cast<Indicator>(k);
            if (ind == Indicator::RafpReversionCumul) {
                continue;
            }
            INFO(std::format("génération {}, {}", gi, indicator_name(ind)));
            const auto ref = series(crn, g, ind, false);
            const auto reform = series(crn, g, ind, true);
            const MonteCarloStats st = monte_carlo_stats(ref, reform);
            const MonteCarloStats indep = monte_carlo_stats(ref, series(independent, g, ind, true));
            REQUIRE(st.sd_crn.has_value());
            const double var_crn = *st.sd_crn * *st.sd_crn;
            const double var_indep = *st.sd_indep * *st.sd_indep;
            const bool propre = ind == Indicator::PensionCumul || ind == Indicator::JoursEmploi ||
                                ind == Indicator::AgeDepartureMonths || ind == Indicator::PensionLiq ||
                                ind == Indicator::AaPensionCumul || ind == Indicator::SrePensionCumul ||
                                ind == Indicator::CnraclPensionCumul || ind == Indicator::RafpPensionCumul ||
                                ind == Indicator::TotalPensionLiq || retenue(ind);
            if (gi < 1965 && propre) {
                CHECK(st.mean_delta == 0.0);
                CHECK(var_crn == 0.0);
            } else if (!retenue(ind)) {
                INFO("variances : " << var_indep << " / " << var_crn);
                CHECK(var_indep >= 4.0 * var_crn);
            }
            if (var_indep > 0.0 && !retenue(ind)) {  // 0 : indicateur constant (générations sorties de l'emploi avant T0)
                const double ratio = (*indep.sd_crn * *indep.sd_crn) / var_indep;
                if (!reversion_publique(ind) && !rafp_rare(ind, gi)) {
                    CHECK(ratio >= 1.0 / 6.0);
                    CHECK(ratio <= 6.0);
                }
                log_sum += std::log(ratio);
                ++cells;
            }
        }
    }
    REQUIRE(cells > 0);
    CHECK(std::abs(log_sum / cells) <= 0.3);
    for (const Indicator ind : {Indicator::ReductionBaseCumul, Indicator::ReductionComplementaireCumul,
                                Indicator::SuspensionCumul, Indicator::SreReversionCumul,
                                Indicator::CnraclReversionCumul, Indicator::RafpCapitalCumul,
                                Indicator::RafpPensionCumul}) {
        const auto toutes = [&](const std::vector<std::vector<GenerationMeans>>& reps, bool reform) {
            std::vector<double> somme(kR, 0.0);
            for (int gi = 1950; gi <= 1975; ++gi) {
                const auto v = series(reps, Year{gi}, ind, reform);
                std::ranges::transform(somme, v, somme.begin(), std::plus{});
            }
            return somme;
        };
        const auto ref = toutes(crn, false);
        const MonteCarloStats st = monte_carlo_stats(ref, toutes(crn, true));
        const MonteCarloStats indep = monte_carlo_stats(ref, toutes(independent, true));
        const double gain = (*st.sd_indep * *st.sd_indep) / (*st.sd_crn * *st.sd_crn);
        const double ratio = (*indep.sd_crn * *indep.sd_crn) / (*st.sd_indep * *st.sd_indep);
        INFO(indicator_name(ind) << " : gain " << gain << ", rapport " << ratio);
        CHECK(gain >= (retenue(ind) ? 2.0 : 4.0));
        CHECK(ratio >= 1.0 / 6.0);
        CHECK(ratio <= 6.0);
    }
}

TEST_CASE("divergence : réforme du marché du travail (chômage indemnisé × 0,5, tâche 6)", "[slow][paired][omp]") {
    // Mesure secondaire du plan (point 5), pour J3 : la même classification sur
    // une réforme qui laisse les deux branches dans des états non absorbants.
    // Ici la première différence n'est pas un départ en retraite : les personnes
    // divergentes sont classées « Other ». Les horloges sont indexées par (risque,
    // k-ième réalisation) : un événement de plus ne décale pas les autres tirages
    // de l'année (J3, tâche 1). L'efficacité des nombres aléatoires communs se lit
    // dans la part des jours passés dans un état différent après la divergence, pas
    // dans l'effectif « Other », qui compte aussi les effets réels de la réforme.
    const std::uint32_t households = slow_test_size(4300);
    constexpr Year kLast = 2030y;
    const legislation::ContexteRg& ctx = reference_legislation();
    EngineParams params;
    params.alignment = fictive_alignment(params, 2020y, kLast);
    const Population initial = replayed_population(kSeed, households, params);
    HazardScales scales;
    scales.set_family(labour_family(EpisodeState::UnemploymentCompensated), 0.5);
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    Population ref = initial;
    Population reform = initial;
    PensionCumul cumul_ref{*ctx.indices};
    PensionCumul cumul_reform{*ctx.indices};
    const SimulationOptions opts{.seed = kSeed, .last_year = kLast, .validate = ValidateEachYear::No};
    SimulationOptions opts_reform = opts;
    opts_reform.scales = &scales;
    REQUIRE(simulate_tracked(ref, scheduler, opts, cumul_ref).has_value());
    REQUIRE(simulate_tracked(reform, scheduler, opts_reform, cumul_reform).has_value());

    const PairingSpec spec{2020y, kLast, {}, ctx.indices};
    const auto paired = pair_individuals(ref, reform, cumul_ref, cumul_reform, {}, spec);
    REQUIRE(paired.has_value());
    const auto counts = count_divergences(*paired);
    // Personnes-années exposées : de l'année de divergence à la fin de l'horizon
    // ou au décès, pour les personnes « Other ».
    const auto death = ref.get<persons::DeathDate>();
    std::int64_t exposed_years = 0;
    for (const PairedPerson& x : *paired) {
        if (x.divergence_kind != DivergenceKind::Other) {
            continue;
        }
        REQUIRE(x.divergence.has_value());
        const auto d = death[x.person];
        const int end = d ? static_cast<int>(year_month_day{*d}.year()) : static_cast<int>(kLast);
        exposed_years += end - static_cast<int>(year_month_day{*x.divergence}.year()) + 1;
    }
    const StateGap gap = state_gap(ref, reform, *paired, ymd(2031, 1, 1));
    INFO(std::format("{} personnes ; None {}, AtReferenceDeparture {}, LegislationOnly {}, Other {} ; "
                     "personnes-années exposées {} ; jours dans un état différent {} / {} = {:.4f}",
                     paired->size(), counts[0], counts[1], counts[2], counts[3], exposed_years, gap.different,
                     gap.exposed, gap.share()));
    CHECK(counts[static_cast<std::size_t>(DivergenceKind::AtReferenceDeparture)] == 0);
    CHECK(counts[static_cast<std::size_t>(DivergenceKind::Other)] > 0);
    // Mesuré en release, réplication 0 : 0,2117 quand les tirages étaient indexés par
    // le rang de l'événement, 0,1903 depuis. Le seuil sépare les deux ; il n'a de sens
    // qu'à la taille de référence (écart-type entre réplications : 0,007).
    if constexpr (!kSanitizedBuild) {
        CHECK(gap.share() < 0.20);
    }
}
