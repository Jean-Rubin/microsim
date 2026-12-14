#pragma once

// Outils de test du moteur temporel (tâche 6).

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace microsim::testing {

/// Population synthétique prête à simuler, SANS rejeu des droits.
///
/// Droits non rejoués : le moteur de la tâche 6 ne lit ni DroitsRg ni Pensions,
/// qui restent vides. À remplacer par le rejeu de la tâche 9. Ni le code de
/// production ni le CLI n'appellent into_population_for_replay() ainsi.
inline Population generated_population_without_replay(rng::Seed seed, std::uint32_t households) {
    SyntheticParams params;
    params.households = households;
    auto generated = generate_synthetic_population(seed, params);
    REQUIRE(generated.has_value());
    return std::move(*generated).into_population_for_replay();
}

/// Paramètres sans aucun événement : ni décès, ni naissance, ni transition, et
/// multiplicateurs d'âge neutres. Les tests ajoutent les risques qu'ils étudient.
inline EngineParams quiet_params() {
    EngineParams p;
    p.mortality.gompertz_a = {0.0, 0.0};
    p.fertility.annual_rate = 0.0;
    for (auto& row : p.labour.annual_rates) {
        row.fill(0.0);
    }
    p.labour.age_multiplier = {1.0, 1.0, 1.0, 1.0};
    return p;
}

/// Trajectoire d'une personne : date de décès et épisodes (début, fin, état, salaire).
struct Trajectory {
    std::optional<Date> death;
    std::vector<std::tuple<Date, std::optional<Date>, EpisodeState, Cents>> episodes;

    friend bool operator==(const Trajectory&, const Trajectory&) = default;
};

inline std::vector<Trajectory> trajectories(const Population& pop) {
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::vector<Trajectory> out(pop.size<Persons>());
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        Trajectory& t = out[p.value()];
        t.death = pop.get<persons::DeathDate>()[p];
        for (const EpisodeId e : groups[p]) {
            t.episodes.emplace_back(pop.get<episodes::Start>()[e], pop.get<episodes::End>()[e],
                                    pop.get<episodes::State>()[e], pop.get<episodes::Wage>()[e]);
        }
    }
    return out;
}

}  // namespace microsim::testing
