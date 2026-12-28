// Moteur temporel : résultats identiques au bit près avec 1 et 4 threads
// (SPEC.md § 9 et § 12). Fichier à part, comme test_rng_parallel.cpp : la
// population doit dépasser le seuil de parallélisme des modules.

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/transition_params.hpp"
#include "support/engine_support.hpp"
#include "support/population_equal.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <cstddef>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

void run(Population& pop, Year last_year, const EngineParams& params = {}) {
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = ValidateEachYear::No}).has_value());
}

}  // namespace

TEST_CASE("moteur : résultats identiques avec 1 et 4 threads", "[fast][long][engine][omp]") {
    // 1 300 foyers d'origine : environ 4 400 personnes, dont plus de 4 096 vivantes
    // (seuil de parallélisme des modules) ; les premières années passent donc par
    // les régions parallèles.
    const Population initial = replayed_population(kSeed, 1300);
    std::size_t alive = 0;
    for (const auto& d : initial.get<persons::DeathDate>()) {
        alive += d ? 0U : 1U;
    }
    REQUIRE(alive > 4096);

    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    Population one = initial;
    run(one, 2021y);
    omp_set_num_threads(4);
    Population four = initial;
    run(four, 2021y);
    omp_set_num_threads(saved);

    REQUIRE(one.size<Episodes>() > initial.size<Episodes>());
    INFO(first_difference(one, four));
    REQUIRE(first_difference(one, four).empty());
}


TEST_CASE("moteur : alignement démographique, résultats identiques avec 1 et 4 threads", "[fast][long][engine][omp]") {
    // Mêmes 1 300 foyers ; décès et naissances alignés sur les cibles fictives.
    // Seuils, θ par bande (régions parallèles sur les bandes) et dates ne doivent
    // dépendre ni du nombre de threads ni de l'ordonnancement.
    const Population initial = replayed_population(kSeed, 1300);
    EngineParams params;
    params.alignment = fictive_alignment(params, 2020y, 2021y);

    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    Population one = initial;
    run(one, 2021y, params);
    omp_set_num_threads(4);
    Population four = initial;
    run(four, 2021y, params);
    omp_set_num_threads(saved);

    REQUIRE(one.size<AlignmentLog>() == params.alignment.targets.size());
    INFO(first_difference(one, four));
    REQUIRE(first_difference(one, four).empty());
}
