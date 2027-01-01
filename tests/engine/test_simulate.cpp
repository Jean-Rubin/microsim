// Moteur temporel sur population générée (tâche 6) : invariants après chaque
// année, entrée dans l'historique, naissances, nombres aléatoires communs,
// performance. Indépendance au nombre de threads : test_simulate_threads.cpp.

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"
#include "support/engine_support.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>  // omp_get_max_threads (test lent)

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};
constexpr Date kJan2020 = sys_days{2020y / January / 1};

const EngineParams kParams{};

std::expected<void, YearFailure> run(Population& pop, Year last_year, const HazardScales& scales = kUnitScales,
                                     ValidateEachYear validate_each_year = ValidateEachYear::No) {
    const AnnualScheduler scheduler = make_annual_scheduler(kParams, reference_legislation());
    return simulate(pop, scheduler,
                    SimulationOptions{.seed = kSeed, .last_year = last_year, .scales = &scales,
                                      .validate = validate_each_year});
}

/// Petite population (250 foyers d'origine, environ 550 personnes vivantes) simulée de
/// 2020 à 2030 avec validate après chaque année ; calculée une fois, partagée.
struct SmallRun {
    std::size_t initial_persons = 0;
    std::size_t initial_episodes = 0;
    Population pop{2020y};
    std::expected<void, YearFailure> result;
};

std::string describe_failure(const std::expected<void, YearFailure>& r);

const SmallRun& small_run() {
    static const SmallRun run_ = [] {
        SmallRun r;
        r.pop = replayed_population(kSeed, 250);
        r.initial_persons = r.pop.size<Persons>();
        r.initial_episodes = r.pop.size<Episodes>();
        r.result = run(r.pop, 2030y, kUnitScales, ValidateEachYear::Yes);
        return r;
    }();
    return run_;
}

std::string describe_failure(const std::expected<void, YearFailure>& r) {
    if (r) {
        return "aucune violation";
    }
    return "année " + std::to_string(static_cast<int>(r.error().year)) + " : " + describe(r.error().violations);
}

}  // namespace

TEST_CASE("moteur : paramètres par défaut cohérents, paramètres incohérents refusés", "[fast][engine]") {
    REQUIRE(check_params(kParams).has_value());
    const auto refused = [](auto mutate, std::string_view field) {
        EngineParams p;
        mutate(p);
        const auto r = check_params(p);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().field == field);
    };
    refused([](EngineParams& p) { p.mortality.omega = years{121}; }, "mortality.omega");
    refused([](EngineParams& p) { p.fertility.min_gap = days{182}; }, "fertility.min_gap");
    refused([](EngineParams& p) { p.fertility.ages.max = years{61}; }, "fertility.ages");
    refused([](EngineParams& p) { p.labour.annual_rates[career_index(EpisodeState::Studies)]
                                                       [career_index(EpisodeState::UnemploymentCompensated)] = 0.1; },
            "labour.annual_rates");
    refused([](EngineParams& p) { p.labour.annual_rates[0][1] = -1.0; }, "labour.annual_rates");
    refused([](EngineParams& p) { p.sorties_seniors.multiplicateur[1][0] = -1.0; }, "sorties_seniors.multiplicateur");
    refused([](EngineParams& p) { p.sorties_seniors.ages = {60, 60}; }, "sorties_seniors.ages");
    refused([](EngineParams& p) { p.sorties_seniors.ages = {-1, 60}; }, "sorties_seniors.ages");
    // Vérifiés même quand le module choisi est TauxPlein.
    refused([](EngineParams& p) { p.departure.hasard.age_certain = years{54}; }, "departure.hasard.age_certain");
    refused([](EngineParams& p) { p.departure.hasard.age_certain = years{200}; }, "departure.hasard.age_certain");
    refused([](EngineParams& p) { p.departure.hasard.decote_cuts[0] = Trimestres{0}; }, "departure.hasard.decote_cuts");
    refused([](EngineParams& p) { p.departure.hasard.decote_cuts[1] = p.departure.hasard.decote_cuts[0]; },
            "departure.hasard.decote_cuts");
    refused([](EngineParams& p) { p.departure.hasard.risque_decote[1] = -0.1; }, "departure.hasard.risque_decote");
    refused([](EngineParams& p) { p.departure.hasard.risque_taux_plein = -0.1; }, "departure.hasard.risque_taux_plein");
    refused([](EngineParams& p) { p.departure.hasard.risque_surcote = -0.1; }, "departure.hasard.risque_surcote");
    refused([](EngineParams& p) { p.departure.hasard.age_cuts[1] = p.departure.hasard.age_cuts[0]; },
            "departure.hasard.age_cuts");
    refused([](EngineParams& p) { p.departure.hasard.age_multiplier[2] = -1.0; }, "departure.hasard.age_multiplier");
    refused([](EngineParams& p) { p.departure.progressive.propension[1] = 1.1; }, "departure.progressive.propension");
    refused([](EngineParams& p) { p.departure.progressive.quotite.min = Quotite{0}; }, "departure.progressive.quotite");
    refused([](EngineParams& p) { p.departure.progressive.quotite.min = Quotite{81}; }, "departure.progressive.quotite");
    refused([](EngineParams& p) { p.departure.progressive.quotite.max = Quotite{100}; }, "departure.progressive.quotite");
    refused([](EngineParams& p) { p.unions.seniority_cuts[0] = years{0}; }, "unions.seniority_cuts");
    refused([](EngineParams& p) { p.unions.seniority_cuts[2] = p.unions.seniority_cuts[1]; }, "unions.seniority_cuts");
    refused([](EngineParams& p) { p.unions.separation_annual_rates[3] = -0.1; }, "unions.separation_annual_rates");
    refused([](EngineParams& p) { p.unions.married_multiplier = -1.0; }, "unions.married_multiplier");
    refused([](EngineParams& p) { p.unions.marriage_annual_rates[1] = -1.0; }, "unions.marriage_annual_rates");
    refused([](EngineParams& p) { p.matching.age_cuts[1] = p.matching.age_cuts[0]; }, "matching.age_cuts");
    refused([](EngineParams& p) { p.matching.entry_annual_rates[1][2] = -0.1; }, "matching.entry_annual_rates");
    refused([](EngineParams& p) { p.matching.p_same_sex = 1.5; }, "matching.p_same_sex");
    refused([](EngineParams& p) { p.fertility.single_multiplier = -1.0; }, "fertility.multipliers");
    refused([](EngineParams& p) { p.households.leave_home_age.min = years{17}; }, "households.leave_home_age");
    refused([](EngineParams& p) { p.households.leave_home_age.max = years{17}; }, "households.leave_home_age");
    refused([](EngineParams& p) { p.households.p_custody_mother = 1.5; }, "households");
    refused([](EngineParams& p) { p.matching.max_age_gap = std::chrono::years{-1}; }, "matching.max_age_gap");
    refused([](EngineParams& p) { p.cumul_emploi.age_cuts[0] = years{0}; }, "cumul_emploi.age_cuts");
    refused([](EngineParams& p) { p.cumul_emploi.age_cuts[2] = p.cumul_emploi.age_cuts[1]; }, "cumul_emploi.age_cuts");
    refused([](EngineParams& p) { p.cumul_emploi.anciennete_cuts[1] = p.cumul_emploi.anciennete_cuts[0]; },
            "cumul_emploi.anciennete_cuts");
    refused([](EngineParams& p) { p.cumul_emploi.reprise_annual_rates[3] = -0.1; }, "cumul_emploi.reprise_annual_rates");
    refused([](EngineParams& p) { p.cumul_emploi.anciennete_multiplier[2] = -0.1; }, "cumul_emploi.anciennete_multiplier");
    refused([](EngineParams& p) { p.cumul_emploi.diploma_multiplier[0] = -0.1; }, "cumul_emploi.diploma_multiplier");
    refused([](EngineParams& p) { p.cumul_emploi.arret_annual_rates[0] = -0.1; }, "cumul_emploi.arret_annual_rates");
    refused([](EngineParams& p) { p.cumul_emploi.p_temps_partiel = 1.1; }, "cumul_emploi.p_temps_partiel");
    refused([](EngineParams& p) { p.cumul_emploi.quotite_partielle.min = Quotite{0}; }, "cumul_emploi.quotite_partielle");
    refused([](EngineParams& p) { p.cumul_emploi.quotite_partielle.min = Quotite{81}; }, "cumul_emploi.quotite_partielle");
    refused([](EngineParams& p) { p.cumul_emploi.quotite_partielle.max = Quotite{100}; }, "cumul_emploi.quotite_partielle");
}

TEST_CASE("moteur : validate après chaque année, 2020-2030", "[fast][long][engine][omp]") {
    const SmallRun& run_ = small_run();
    const Population& pop = run_.pop;
    const std::size_t initial_persons = run_.initial_persons;
    const std::size_t initial_episodes = run_.initial_episodes;
    INFO(describe_failure(run_.result));
    REQUIRE(run_.result.has_value());
    REQUIRE(pop.first_unsimulated_year() == 2031y);

    // Le moteur a fait quelque chose : décès, unions, naissances, épisodes.
    std::size_t deaths = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto d = pop.get<persons::DeathDate>()[p];
        deaths += d && *d > kJan2020 ? 1U : 0U;
    }
    std::size_t widowhoods = 0;
    std::size_t separations = 0;
    std::size_t marriages = 0;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const auto e = pop.get<unions::End>()[u];
        widowhoods += e && *e > kJan2020 && pop.get<unions::EndReason>()[u] == UnionEndReason::Widowhood ? 1U : 0U;
        separations += e && *e > kJan2020 && pop.get<unions::EndReason>()[u] == UnionEndReason::Separation ? 1U : 0U;
        const auto m = pop.get<unions::MarriageDate>()[u];
        marriages += m && *m > kJan2020 ? 1U : 0U;
    }
    const std::size_t newborns = pop.size<Persons>() - initial_persons;
    INFO("décès " << deaths << ", veuvages " << widowhoods << ", séparations " << separations
                  << ", mariages " << marriages << ", naissances " << newborns << ", épisodes ajoutés "
                  << pop.size<Episodes>() - initial_episodes);
    CHECK(deaths > 0);
    CHECK(widowhoods > 0);
    CHECK(separations > 0);
    CHECK(marriages > 0);
    CHECK(newborns > 0);
    CHECK(pop.size<Episodes>() > initial_episodes);
}

TEST_CASE("moteur : entrée dans l'historique au 16e anniversaire, nouveau-nés chez un parent",
          "[fast][long][engine][omp]") {
    const SmallRun& run_ = small_run();
    const Population& pop = run_.pop;
    const std::size_t initial_persons = run_.initial_persons;
    REQUIRE(run_.result.has_value());

    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    std::size_t entered = 0;
    std::size_t bad_entry = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const Date s16 = add_years(birth[p], kParams.history_start_age);
        const Date limit = death[p] ? *death[p] : pop.as_of();
        const auto g = groups[p];
        // Un enfant devenu majeur avant T0 est sorti du modèle, sans carrière (EAD-085).
        const bool sorti = p.value() < initial_persons && limit == add_years(birth[p], years{18}) && limit < kJan2020;
        const bool has_career = s16 < limit && !sorti;
        if (g.empty() != !has_career) {
            ++bad_entry;
            continue;
        }
        if (has_career && s16 >= kJan2020) {
            ++entered;
            const EpisodeId first = g.front();
            if (pop.get<episodes::Start>()[first] != s16 ||
                pop.get<episodes::State>()[first] != EpisodeState::Studies) {
                ++bad_entry;
            }
        }
    }
    INFO(entered << " entrées dans l'historique");
    CHECK(entered > 0);
    CHECK(bad_entry == 0);

    // Nouveau-nés : une filiation à une mère (femme), éventuellement un second
    // parent, dans le ménage de l'un des deux (la mère, sauf garde par l'autre ou
    // décès) ; aucun épisode avant 16 ans.
    const auto by_child = group_by<filiations::Child>(pop.table<Filiations>(), pop.size<Persons>());
    std::size_t bad_newborn = 0;
    for (std::size_t i = initial_persons; i < pop.size<Persons>(); ++i) {
        const PersonId c{static_cast<std::uint32_t>(i)};
        const auto fs = by_child[c];
        const bool mother_ok =
            !fs.empty() && pop.get<persons::Sex>()[pop.get<filiations::Parent>()[fs.front()]] == Sex::Female &&
            std::ranges::any_of(fs, [&](FiliationId f) {
                return pop.get<persons::Household>()[pop.get<filiations::Parent>()[f]] ==
                       pop.get<persons::Household>()[c];
            });
        if (!mother_ok || fs.size() > 2 || birth[c] <= kJan2020 || !groups[c].empty()) {
            ++bad_newborn;
        }
    }
    CHECK(pop.size<Persons>() > initial_persons);
    CHECK(bad_newborn == 0);
}

TEST_CASE("moteur : nombres aléatoires communs, une réforme d'une seule cause", "[fast][long][engine][omp]") {
    // Réforme : risque d'entrée en chômage indemnisé × 0,5 (toutes origines).
    // Avec un temps latent par cause (plan D2), le temps latent de la cause
    // réformée ne peut que reculer et les autres ne bougent pas. Donc :
    //   (i)   une personne jamais exposée (jamais en emploi pendant la simulation)
    //         a la même trajectoire ;
    //   (ii)  plus fort : une personne chez qui la cause ne s'est jamais réalisée
    //         dans la référence a la même trajectoire, même si elle y était
    //         exposée. Avec la méthode du risque total (b), c'est faux : changer
    //         un risque déplace la date de tous les événements des exposés ;
    //   (iii) décès et naissances sont identiques pour tous (horloge de décès par
    //         personne et par année ; naissances indépendantes du travail).
    const Population initial = replayed_population(kSeed, 250);
    Population reference = initial;
    Population reform = initial;
    HazardScales scales;
    scales.set_family(labour_family(EpisodeState::UnemploymentCompensated), 0.5);
    REQUIRE(run(reference, 2030y).has_value());
    REQUIRE(run(reform, 2030y, scales).has_value());

    // (iii)
    REQUIRE(reference.size<Persons>() == reform.size<Persons>());
    REQUIRE(std::ranges::equal(reference.get<persons::DeathDate>(), reform.get<persons::DeathDate>()));
    REQUIRE(std::ranges::equal(reference.get<filiations::Parent>(), reform.get<filiations::Parent>()));
    REQUIRE(std::ranges::equal(reference.get<filiations::Child>(), reform.get<filiations::Child>()));

    const auto ref = trajectories(reference);
    const auto alt = trajectories(reform);
    std::size_t untouched = 0;
    std::size_t untouched_differ = 0;
    std::size_t never_exposed = 0;
    std::size_t never_exposed_differ = 0;
    std::size_t touched = 0;
    std::size_t differ = 0;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        bool occurred = false;
        bool exposed = false;
        for (const auto& [start, end, state, wage] : ref[i].episodes) {
            const bool in_simulation = !end || *end > kJan2020;
            occurred = occurred || (state == EpisodeState::UnemploymentCompensated && start > kJan2020);
            exposed = exposed || (in_simulation && is_employment(state));
        }
        const bool same = ref[i] == alt[i];
        differ += same ? 0U : 1U;
        if (occurred) {
            ++touched;
            continue;
        }
        ++untouched;
        untouched_differ += same ? 0U : 1U;
        if (!exposed) {
            ++never_exposed;
            never_exposed_differ += same ? 0U : 1U;
        }
    }
    INFO(ref.size() << " personnes ; cause réalisée chez " << touched << " ; trajectoires différentes " << differ
                    << " ; jamais exposées " << never_exposed << " ; cause non réalisée " << untouched);
    CHECK(touched > 0);
    CHECK(differ > 0);  // la réforme agit
    CHECK(never_exposed > 0);
    CHECK(untouched > never_exposed);  // (ii) porte bien sur des personnes exposées
    CHECK(never_exposed_differ == 0);  // (i)
    CHECK(untouched_differ == 0);      // (ii)
}

// --- Test lent : 10⁵ personnes, 2020-2070 --------------------------------------

TEST_CASE("moteur : 10⁵ personnes vivantes, 2020-2070, validate chaque année, temps mesuré",
          "[slow][engine][omp]") {
    // 10⁴ personnes sous sanitizers (support/test_scale.hpp).
    Population pop = replayed_population(kSeed, slow_test_size(45'000));
    const AnnualScheduler scheduler = make_annual_scheduler(kParams, reference_legislation());
    const std::size_t initial_persons = pop.size<Persons>();
    const std::size_t initial_episodes = pop.size<Episodes>();

    double t_engine = 0.0;
    double t_validate = 0.0;
    double t_slowest_year = 0.0;
    std::size_t max_events_in_year = 0;
    while (pop.first_unsimulated_year() <= 2070y) {
        const Year y = pop.first_unsimulated_year();
        const std::size_t episodes_before = pop.size<Episodes>();
        auto t = steady_clock::now();
        const auto r = simulate(pop, scheduler,
                                SimulationOptions{.seed = kSeed, .last_year = y, .validate = ValidateEachYear::No});
        const double dt = duration<double>(steady_clock::now() - t).count();
        REQUIRE(r.has_value());
        t_engine += dt;
        t_slowest_year = std::max(t_slowest_year, dt);

        // Nombre maximal d'épisodes ajoutés à une même personne dans l'année
        // (entrée et transitions) : borne le nombre de tours.
        // Maximum suivi dans la boucle : std::ranges::max(added) déclenche un
        // faux positif -Wnull-dereference de GCC 14 en -O2/-O3.
        std::vector<std::uint32_t> added(pop.size<Persons>(), 0);
        std::uint32_t most_added = 0;
        for (std::size_t e = episodes_before; e < pop.size<Episodes>(); ++e) {
            const auto p = pop.get<episodes::Person>()[EpisodeId{static_cast<std::uint32_t>(e)}].value();
            most_added = std::max(most_added, ++added[p]);
        }
        max_events_in_year = std::max<std::size_t>(max_events_in_year, most_added);

        t = steady_clock::now();
        const auto violations = validate(pop);
        t_validate += duration<double>(steady_clock::now() - t).count();
        INFO("année " << static_cast<int>(y) << " : " << describe(violations));
        REQUIRE(violations.empty());
    }

    // Familles et ménages en fin de simulation (J2, tâche 5) : chaque situation
    // apparaît, y compris celles que le générateur ne produit pas.
    const CoverageReport families = coverage(pop);
    for (const CoverageCase c :
         {CoverageCase::BlendedFamily, CoverageCase::WidowedWithMinor, CoverageCase::AdultChildAtHome,
          CoverageCase::ChildrenOfSeveralCouples, CoverageCase::FullOrphanMinor, CoverageCase::SingleParent,
          CoverageCase::ChildLeftHome}) {
        if (kSanitizedBuild && c == CoverageCase::FullOrphanMinor) {
            continue;  // trop rare dans une population dix fois plus petite
        }
        INFO(coverage_case_name(c));
        CHECK(families[c] > 0);
    }

    std::size_t alive = 0;
    for (const auto& d : pop.get<persons::DeathDate>()) {
        alive += d ? 0U : 1U;
    }
    WARN("couverture en 2071 :\n" << format(families));
    WARN("10⁵ : " << initial_persons << " personnes en 2020, " << pop.size<Persons>() << " en 2071 dont " << alive
                  << " vivantes ; épisodes " << initial_episodes << " → " << pop.size<Episodes>()
                  << "\nmoteur " << t_engine << " s (année la plus lente " << t_slowest_year << " s), validate "
                  << t_validate << " s ; au plus " << max_events_in_year
                  << " épisodes ajoutés à une personne dans une année ; " << omp_get_max_threads() << " threads");
}
