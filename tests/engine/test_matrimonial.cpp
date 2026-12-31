// Vie des unions (J2, tâche 3) : durées conformes à la loi, première des deux
// dates entre séparation et décès, mariage, indexation des tirages, threads.
//
// Le module tourne seul (registre réduit à son étape) sur des couples construits à
// la main ; la boucle complète est couverte par test_simulate.cpp (validate chaque
// année) et test_paired.cpp (la réforme de l'âge ne change aucune union).
//
// Comme dans test_transitions.cpp, P(durée > n) = exp(−H(n)) exactement aux jours
// entiers. Graine fixée : chaque test est déterministe ; les seuils disent la
// probabilité qu'une graine prise au hasard échoue.

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/matrimonial.hpp"
#include "microsim/engine/simulate.hpp"
#include "support/engine_support.hpp"
#include "support/ks.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

using UnionsOnly = Schedule<InitialColumns, Step<Stage::Unions, MarcheMatrimonial>>;

constexpr Date kJan2020 = sys_days{2020y / January / 1};
constexpr Date kBirth = sys_days{1980y / March / 1};
constexpr rng::Seed kSeed{20201};
/// Couples des tests statistiques : sous le seuil de parallélisme du module.
constexpr std::size_t kN = 4'000;
/// Risque annuel tel que l'événement a lieu le premier jour (H(1 jour) ≈ 2,7·10⁶).
constexpr double kCertain = 1e9;

EngineParams union_params(double separation, double married_multiplier, double marriage) {
    EngineParams p;
    p.unions.separation_annual_rates.fill(separation);
    p.unions.married_multiplier = married_multiplier;
    p.unions.marriage_annual_rates.fill(marriage);
    return p;
}

PersonId add_adult(Population& pop, std::optional<Date> death = std::nullopt) {
    return add_person(pop, add_household(pop), kBirth, death);
}

/// n couples non mariés, en union depuis le 1er janvier 2020.
Population couples(std::size_t n) {
    Population pop{2020y};
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId a = add_adult(pop);
        const PersonId b = add_adult(pop);
        add_union(pop, a, b, kJan2020, std::nullopt, UnionEndReason::Ongoing);
    }
    return pop;
}

void run(Population& pop, const EngineParams& params, Year last_year) {
    REQUIRE(check_params(params).has_value());
    const Scheduler<UnionsOnly> scheduler{MarcheMatrimonial{params}};
    REQUIRE(simulate(pop, scheduler,
                     SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = ValidateEachYear::No})
                .has_value());
}

struct UnionState {
    std::optional<Date> end;
    UnionEndReason reason;
    std::optional<Date> marriage;
    friend bool operator==(const UnionState&, const UnionState&) = default;
};

UnionState state(const Population& pop, UnionId u) {
    return {pop.get<unions::End>()[u], pop.get<unions::EndReason>()[u], pop.get<unions::MarriageDate>()[u]};
}

}  // namespace

TEST_CASE("unions : séparation selon l'ancienneté, durées conformes à la loi (Kolmogorov-Smirnov)",
          "[fast][engine][unions]") {
    // Risques annuels 0,8 / 0,3 / 1,0 / 2,0, coupés à 1, 3 et 6 ans d'ancienneté.
    // H(n) par morceaux ; survie fin 2027 : exp(−(0,8 + 0,6 + 3 + 4)) ≈ 2·10⁻⁴,
    // soit environ 0,9 censure attendue. Seuil KS à α = 0,001 : 0,031.
    EngineParams params = union_params(0.0, 1.0, 0.0);
    params.unions.seniority_cuts = {years{1}, years{3}, years{6}};
    params.unions.separation_annual_rates = {0.8, 0.3, 1.0, 2.0};
    Population pop = couples(kN);
    run(pop, params, 2027y);

    std::vector<std::int64_t> n;
    std::size_t bad = 0;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const UnionState s = state(pop, u);
        bad += s.marriage || s.reason == UnionEndReason::Widowhood ? 1U : 0U;
        if (s.end) {
            n.push_back((*s.end - kJan2020).count());
        }
    }
    CHECK(bad == 0);
    CHECK(kN - n.size() < 10);
    const auto g = [&](std::int64_t x) {
        const auto d = static_cast<double>(x);
        double h = 0.0;
        double from = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            const double to =
                k < 3 ? hazard::days_between(kJan2020, add_years(kJan2020, params.unions.seniority_cuts[k])) : 1e9;
            h += hazard::per_day(params.unions.separation_annual_rates[k]) * std::max(std::min(d, to) - from, 0.0);
            from = to;
        }
        return 1.0 - std::exp(-h);
    };
    const double d = ks_distance(n, kN, g);
    INFO("D = " << d << ", censurées : " << kN - n.size());
    CHECK(d < ks_threshold(kN));
}

TEST_CASE("unions : mariage en concurrence avec la séparation, puis risque des couples mariés",
          "[fast][engine][unions]") {
    // Séparation 0,3 par an, mariage 0,6, multiplicateur 3 après le mariage. Donc :
    //   - premier événement : exponentielle de risque 0,9 ;
    //   - part des mariages parmi les premiers événements : 2/3 (tolérance de
    //     4 écarts-types binomiaux, 0,030 ; mariage et séparation le même jour, sans
    //     mariage écrit : ≈ 5·10⁻⁴, négligeable devant la tolérance) ;
    //   - du mariage à la séparation : exponentielle de risque 0,3 × 3 = 0,9.
    // Le mariage tombe en cours d'année : le troisième point échoue si le risque ne
    // change qu'au 1er janvier suivant. Quinze ans : ≈ 0,1 censure attendue.
    Population pop = couples(kN);
    run(pop, union_params(0.3, 3.0, 0.6), 2034y);

    std::vector<std::int64_t> first;
    std::vector<std::int64_t> married;
    std::size_t marriages = 0;
    std::size_t out_of_range = 0;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const UnionState s = state(pop, u);
        if (s.marriage) {
            ++marriages;
            out_of_range += *s.marriage <= kJan2020 || (s.end && *s.marriage >= *s.end) ? 1U : 0U;
            if (s.end) {
                married.push_back((*s.end - *s.marriage).count());
            }
        }
        if (s.marriage || s.end) {
            first.push_back(((s.marriage ? *s.marriage : *s.end) - kJan2020).count());
        }
    }
    CHECK(out_of_range == 0);
    CHECK(kN - first.size() < 5);
    CHECK(marriages - married.size() < 5);
    const auto g = [](std::int64_t x) { return 1.0 - std::exp(-hazard::per_day(0.9) * static_cast<double>(x)); };
    const double d_first = ks_distance(first, kN, g);
    const double d_married = ks_distance(married, marriages, g);
    const double share = static_cast<double>(marriages) / static_cast<double>(first.size());
    INFO("D premier événement " << d_first << ", D après mariage " << d_married << ", part des mariages " << share);
    CHECK(d_first < ks_threshold(kN));
    CHECK(d_married < ks_threshold(marriages));
    CHECK(std::abs(share - 2.0 / 3.0) < 4.0 * std::sqrt(2.0 / 9.0 / static_cast<double>(kN)));
}

TEST_CASE("unions : fin à la première des deux dates, séparation ou décès", "[fast][engine][unions]") {
    const Date jan2 = kJan2020 + days{1};
    const Date jan3 = kJan2020 + days{2};
    const Date june = sys_days{2020y / June / 1};
    const Date start = sys_days{2010y / May / 1};
    const Date before = sys_days{2015y / June / 1};
    const auto one = [&](std::optional<Date> death_a, std::optional<Date> death_b, const EngineParams& params,
                         std::optional<Date> marriage = std::nullopt) {
        Population pop{2020y};
        const PersonId a = add_adult(pop, death_a);
        const PersonId b = add_adult(pop, death_b);
        const UnionId u = add_union(pop, a, b, start, std::nullopt, UnionEndReason::Ongoing, marriage);
        run(pop, params, 2020y);
        return state(pop, u);
    };
    const EngineParams none = union_params(0.0, 1.0, 0.0);
    const EngineParams separation = union_params(kCertain, 1.0, 0.0);
    const EngineParams marriage = union_params(0.0, 1.0, kCertain);
    using enum UnionEndReason;

    CHECK(one({}, {}, none) == UnionState{std::nullopt, Ongoing, std::nullopt});
    CHECK(one({}, {}, separation) == UnionState{jan2, Separation, std::nullopt});
    // Veuvage : premier des deux décès, quel que soit le partenaire.
    CHECK(one(june, {}, none) == UnionState{june, Widowhood, std::nullopt});
    CHECK(one({}, june, none) == UnionState{june, Widowhood, std::nullopt});
    CHECK(one(june, jan3, none) == UnionState{jan3, Widowhood, std::nullopt});
    // Séparation avant le décès ; le même jour, le veuvage l'emporte.
    CHECK(one(jan3, {}, separation) == UnionState{jan2, Separation, std::nullopt});
    CHECK(one(jan2, {}, separation) == UnionState{jan2, Widowhood, std::nullopt});
    // Mariage : avant la fin de l'union seulement ; une date existante est gardée.
    CHECK(one({}, {}, marriage) == UnionState{std::nullopt, Ongoing, jan2});
    CHECK(one(jan3, {}, marriage) == UnionState{jan3, Widowhood, jan2});
    CHECK(one(jan2, {}, marriage) == UnionState{jan2, Widowhood, std::nullopt});
    CHECK(one({}, {}, union_params(kCertain, 1.0, kCertain)) == UnionState{jan2, Separation, std::nullopt});
    CHECK(one({}, {}, marriage, before) == UnionState{std::nullopt, Ongoing, before});
    // Couple marié, multiplicateur nul : jamais de séparation.
    CHECK(one({}, {}, union_params(kCertain, 0.0, 0.0), start) == UnionState{std::nullopt, Ongoing, start});
}

TEST_CASE("unions : tirages indexés par le plus petit PersonId, ni par la ligne ni par l'ordre des partenaires",
          "[fast][engine][unions]") {
    constexpr std::uint32_t n = 300;
    // Mêmes couples (2i, 2i + 1) ; dans la seconde population, les lignes sont en
    // ordre inverse, les partenaires échangés, et une union finie occupe la ligne 0.
    const auto build = [](bool reversed) {
        Population pop{2020y};
        for (std::uint32_t i = 0; i < 2 * n; ++i) {
            add_adult(pop);
        }
        if (reversed) {
            add_union(pop, PersonId{0}, PersonId{3}, kJan2020 - days{900}, kJan2020 - days{400},
                      UnionEndReason::Separation);
        }
        for (std::uint32_t k = 0; k < n; ++k) {
            const std::uint32_t i = reversed ? n - 1 - k : k;
            const PersonId a{2 * i};
            const PersonId b{2 * i + 1};
            add_union(pop, reversed ? b : a, reversed ? a : b, kJan2020, std::nullopt, UnionEndReason::Ongoing);
        }
        return pop;
    };
    const EngineParams params = union_params(0.2, 0.5, 0.3);
    Population direct = build(false);
    Population reversed = build(true);
    run(direct, params, 2023y);
    run(reversed, params, 2023y);

    std::size_t differ = 0;
    std::size_t ended = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const UnionState s = state(direct, UnionId{i});
        ended += s.end ? 1U : 0U;
        differ += s == state(reversed, UnionId{n - i}) ? 0U : 1U;
    }
    CHECK(ended > 0);
    CHECK(ended < n);
    CHECK(differ == 0);
    // L'union déjà finie n'est pas touchée.
    CHECK(state(reversed, UnionId{0}) ==
          UnionState{kJan2020 - days{400}, UnionEndReason::Separation, std::nullopt});
}

TEST_CASE("unions : résultats identiques avec 1 et 4 threads", "[fast][engine][unions][omp]") {
    // 5 000 couples : au-dessus du seuil de parallélisme du module (4 096), que
    // test_simulate_threads.cpp n'atteint pas pour les unions.
    const Population initial = couples(5'000);
    const EngineParams params = union_params(0.05, 0.5, 0.05);
    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    Population one = initial;
    run(one, params, 2021y);
    omp_set_num_threads(4);
    Population four = initial;
    run(four, params, 2021y);
    omp_set_num_threads(saved);
    CHECK(!first_difference(initial, one).empty());
    INFO(first_difference(one, four));
    CHECK(first_difference(one, four).empty());
}

TEST_CASE("unions : le risque de mariage dépend de l'ancienneté du couple", "[fast][engine][unions]") {
    // Mariage certain dans la deuxième tranche seulement, qui commence à trois ans d'union.
    EngineParams params = union_params(0.0, 1.0, 0.0);
    params.unions.seniority_cuts = {years{3}, years{6}, years{9}};
    params.unions.marriage_annual_rates = {0.0, kCertain, 0.0, 0.0};
    Population pop = couples(20);
    run(pop, params, 2024y);
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        CHECK(state(pop, u).marriage == Date{sys_days{2023y / January / 2}});
    }
}
