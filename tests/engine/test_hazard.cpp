// Noyau des risques constants par morceaux (engine/hazard.hpp) et calendrier.

#include "microsim/calendar.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/rng/philox.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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
using namespace microsim::hazard;
using namespace std::chrono;

constexpr Date d(int y, unsigned m, unsigned dd) {
    return sys_days{year{y} / month{m} / day{dd}};
}

}  // namespace

TEST_CASE("calendrier : âge révolu et prochain anniversaire", "[fast][engine]") {
    STATIC_REQUIRE(age_on(d(2000, 3, 15), d(2020, 3, 14)) == 19);
    STATIC_REQUIRE(age_on(d(2000, 3, 15), d(2020, 3, 15)) == 20);
    STATIC_REQUIRE(age_on(d(2000, 3, 15), d(2000, 3, 15)) == 0);
    STATIC_REQUIRE(next_birthday_after(d(2000, 3, 15), d(2020, 3, 15)) == d(2021, 3, 15));
    STATIC_REQUIRE(next_birthday_after(d(2000, 3, 15), d(2020, 1, 1)) == d(2020, 3, 15));
    // 29 février : un an de plus le 28 février des années non bissextiles (add_years).
    STATIC_REQUIRE(age_on(d(2000, 2, 29), d(2021, 2, 27)) == 20);
    STATIC_REQUIRE(age_on(d(2000, 2, 29), d(2021, 2, 28)) == 21);
    STATIC_REQUIRE(next_birthday_after(d(2000, 2, 29), d(2023, 3, 1)) == d(2024, 2, 29));
}

TEST_CASE("risque par morceaux : premier passage exact, censure, risques nul et infini", "[fast][engine]") {
    Pieces<4> p;
    p.push(10.0, 0.1);  // H(10) = 1
    p.push(5.0, 0.0);   // H reste 1
    p.push(20.0, 0.5);  // H(35) = 11
    REQUIRE(first_passage(p.view(), 0.5) == 5.0);
    REQUIRE(first_passage(p.view(), 1.0) == 10.0);
    REQUIRE(first_passage(p.view(), 2.0) == 17.0);  // 15 + (2 − 1) / 0,5
    REQUIRE(first_passage(p.view(), 11.0) == 35.0);
    REQUIRE_FALSE(first_passage(p.view(), 11.5).has_value());  // censure à l'horizon

    Pieces<2> q;
    q.push(30.0, 0.0);
    q.push(10.0, kInfinite);  // décès certain au début du morceau
    REQUIRE(first_passage(q.view(), 100.0) == 30.0);
    REQUIRE(effect_offset(30.0) == 30);

    REQUIRE(effect_offset(0.0) == 1);
    REQUIRE(effect_offset(0.25) == 1);
    REQUIRE(effect_offset(1.0) == 1);
    REQUIRE(effect_offset(1.0001) == 2);
}

TEST_CASE("risque par morceaux : horloge interrompue puis reprise", "[fast][engine]") {
    Pieces<4> p;
    p.push(10.0, 0.1);  // H(10) = 1
    p.push(5.0, 0.0);   // H reste 1
    p.push(20.0, 0.5);  // H(35) = 11
    REQUIRE(cumulative_until(p.view(), 0.0) == 0.0);
    REQUIRE(cumulative_until(p.view(), 5.0) == 0.5);
    REQUIRE(cumulative_until(p.view(), 12.0) == 1.0);
    REQUIRE(cumulative_until(p.view(), 17.0) == 2.0);
    REQUIRE(cumulative_until(p.view(), 35.0) == cumulative(p.view()));
    REQUIRE(cumulative_until(p.view(), 100.0) == cumulative(p.view()));

    // Interrompue au jour 17, l'horloge E = 4 repart avec E − H(17) = 2 et sonne au
    // même jour (21) que sans interruption.
    REQUIRE(first_passage(p.view(), 4.0) == 21.0);
    Pieces<1> rest;
    rest.push(18.0, 0.5);
    REQUIRE(17.0 + first_passage(rest.view(), 4.0 - cumulative_until(p.view(), 17.0)).value() == 21.0);

    Pieces<2> q;
    q.push(30.0, 0.0);
    q.push(10.0, kInfinite);
    REQUIRE(cumulative_until(q.view(), 30.0) == 0.0);
    REQUIRE(cumulative_until(q.view(), 31.0) == kInfinite);
}

TEST_CASE("risque par morceaux : découpe par dates", "[fast][engine]") {
    const Date from = d(2020, 1, 1);
    const Date to = d(2021, 1, 1);
    // Coupure hors intervalle, doublon et coupure au bord : ignorés.
    const std::array<Date, 5> cuts{d(2020, 6, 1), d(2019, 1, 1), d(2020, 3, 1), d(2020, 6, 1), to};
    const auto pieces = date_pieces(from, to, cuts, [&](Date s) { return s == from ? 1.0 : 2.0; });
    REQUIRE(pieces.size() == 3);
    const auto v = pieces.view();
    REQUIRE(v[0].length == 60.0);  // janvier + février 2020 (bissextile)
    REQUIRE(v[1].length == 92.0);
    REQUIRE(v[2].length == 214.0);
    REQUIRE(v[0].rate == 1.0);
    REQUIRE(v[2].rate == 2.0);
}

TEST_CASE("risque constant : durées exponentielles (Kolmogorov-Smirnov)", "[fast][engine]") {
    // N = 20 000 tirages par inversion, λ = 1/400 par jour, horizon quasi infini.
    // Seuil : la valeur critique asymptotique de KS à α = 0,001 est 1,95 / √N
    // ≈ 0,0138. La graine est fixée : le test est déterministe ; α ne mesure que
    // la probabilité d'avoir choisi une graine qui échoue.
    constexpr std::size_t kN = 20'000;
    constexpr double kLambda = 1.0 / 400.0;
    Pieces<1> p;
    p.push(1e9, kLambda);
    const rng::StreamKey key{rng::Seed{20201}, rng::StreamId::MarcheTravail, Year{2020}};

    std::vector<double> tau(kN);
    std::size_t censored = 0;
    for (std::size_t i = 0; i < kN; ++i) {
        const double u = rng::uniform(key, PersonId{static_cast<std::uint32_t>(i)}, rng::EventRank{0});
        const auto t = first_passage(p.view(), unit_exponential(u));
        censored += t ? 0U : 1U;
        tau[i] = t.value_or(0.0);
    }
    REQUIRE(censored == 0);
    std::ranges::sort(tau);
    double ks = 0.0;
    for (std::size_t i = 0; i < kN; ++i) {
        const double f = 1.0 - std::exp(-kLambda * tau[i]);
        const double lo = static_cast<double>(i) / kN;
        const double hi = static_cast<double>(i + 1) / kN;
        ks = std::max({ks, f - lo, hi - f});
    }
    INFO("D = " << ks);
    REQUIRE(ks < 1.95 / std::sqrt(static_cast<double>(kN)));
}
