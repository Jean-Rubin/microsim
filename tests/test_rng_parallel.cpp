// Indépendance des tirages au nombre de threads (SPEC.md § 9 et § 12.5).

#include "microsim/rng/philox.hpp"

#include <catch2/catch_test_macros.hpp>

#include <omp.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::rng;

constexpr std::uint32_t kPersons = 100'000;
constexpr std::size_t kDraws = 4;

struct Run {
    std::vector<double> values;
    int team_size = 0;
};

// Remplit kPersons × kDraws uniformes avec `threads` threads. Ordonnancement
// dynamique par paquets de 64 : la répartition des personnes entre threads
// change d'une exécution à l'autre, le résultat ne doit pas changer.
Run fill(int threads) {
    Run run;
    run.values.assign(std::size_t{kPersons} * kDraws, 0.0);
    double* out = run.values.data();
    const StreamKey key{Seed{2026}, StreamId::MarcheTravail, Year{2025}};
    int team = 0;
#pragma omp parallel num_threads(threads)
    {
#pragma omp single
        team = omp_get_num_threads();
#pragma omp for schedule(dynamic, 64)
        for (std::int64_t i = 0; i < std::int64_t{kPersons}; ++i) {
            const auto id = static_cast<std::uint32_t>(i);
            const auto u = uniforms<kDraws>(key, PersonId{id}, EventRank{1});
            for (std::size_t j = 0; j < kDraws; ++j) {
                out[std::size_t{id} * kDraws + j] = u[j];
            }
        }
    }
    run.team_size = team;
    return run;
}

bool bitwise_equal(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

}  // namespace

TEST_CASE("Philox : résultats identiques avec 1 et N threads", "[fast][rng][omp]") {
    const Run one = fill(1);
    const Run four = fill(4);
    const Run seven = fill(7);

    // Les régions parallèles ont bien tourné avec plusieurs threads.
    REQUIRE(one.team_size == 1);
    REQUIRE(four.team_size == 4);
    REQUIRE(seven.team_size == 7);

    CHECK(bitwise_equal(one.values, four.values));
    CHECK(bitwise_equal(one.values, seven.values));
}
