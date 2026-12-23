// Formation des unions (J2, tâche 4) : loi d'entrée en recherche, appariement
// stable, interdits, dates, journal, threads, effet du retrait d'une personne.
//
// Le noyau (matching::match_seekers) est comparé à la définition de l'appariement,
// prendre les paires admissibles par rang croissant, écrite ici sans optimisation.
// Le module tourne seul, sur des personnes construites à la main ; la boucle
// complète est couverte par test_simulate.cpp (validate chaque année) et
// test_paired.cpp (la réforme de l'âge ne change aucune union).
//
// Graine fixée pour les tests statistiques : déterministes ; les seuils disent la
// probabilité qu'une graine prise au hasard échoue.

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/matching.hpp"
#include "microsim/engine/simulate.hpp"
#include "support/ks.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>
#include <rapidcheck.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using matching::kUnmatched;
using matching::Kinship;
using matching::PersonLists;
using matching::Seeker;

// Les ménages suivent les unions : sans HouseholdDynamics, validate refuserait un couple en deux ménages.
using MatchingOnly = Schedule<InitialColumns, Step<Stage::Matching, PartnerMatching>,
                              Step<Stage::Households, HouseholdDynamics>>;

constexpr Date kJan2020 = sys_days{2020y / January / 1};
constexpr Date kJan2 = kJan2020 + days{1};
constexpr Date kBirth = sys_days{1980y / March / 1};
constexpr rng::Seed kSeed{20201};
/// Risque annuel tel que l'événement a lieu le premier jour d'exposition.
constexpr double kCertain = 1e9;

/// Entrée en recherche au même risque pour tous, vivier « autre sexe ».
EngineParams entry_params(double rate) {
    EngineParams p;
    for (auto& row : p.matching.entry_annual_rates) {
        row.fill(rate);
    }
    p.matching.repartner_multiplier = 1.0;
    p.matching.p_same_sex = 0.0;
    return p;
}

void run(Population& pop, const EngineParams& params, Year last_year, ValidateEachYear check = ValidateEachYear::Yes) {
    REQUIRE(check_params(params).has_value());
    const Scheduler<MatchingOnly> scheduler{PartnerMatching{params}, HouseholdDynamics{params}};
    const auto r =
        simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = check});
    INFO((r ? std::string{} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

PersonId add(Population& pop, Sex sex, Date birth = kBirth, std::optional<Date> death = std::nullopt) {
    return add_person(pop, add_household(pop), birth, death, sex);
}

struct UnionRow {
    PersonId a, b;
    Date start;
    std::optional<Date> end;
    UnionEndReason reason;
    friend bool operator==(const UnionRow&, const UnionRow&) = default;
};

UnionRow row(const Population& pop, UnionId u) {
    return {pop.get<unions::PartnerA>()[u], pop.get<unions::PartnerB>()[u], pop.get<unions::Start>()[u],
            pop.get<unions::End>()[u], pop.get<unions::EndReason>()[u]};
}

// --- Noyau -----------------------------------------------------------------------

struct Market {
    MatchingParams params;
    std::vector<Seeker> seekers;
    Kinship kin{PersonLists{0, {}}, PersonLists{0, {}}};
    rng::StreamKey key{kSeed, rng::StreamId::Appariement, 2020y};
};

std::vector<std::uint32_t> solve(const Market& m) {
    return matching::match_seekers(m.params, m.key, m.seekers, m.kin);
}

/// Définition de l'appariement : paires admissibles prises par rang croissant.
std::vector<std::uint32_t> greedy(const Market& m) {
    std::vector<std::pair<matching::PairRank, std::pair<std::uint32_t, std::uint32_t>>> pairs;
    for (std::uint32_t i = 0; i < m.seekers.size(); ++i) {
        for (std::uint32_t j = i + 1; j < m.seekers.size(); ++j) {
            if (matching::admissible(m.params, m.seekers, m.kin, i, j)) {
                pairs.push_back({matching::pair_rank(m.params, m.key, m.seekers[i], m.seekers[j]), {i, j}});
            }
        }
    }
    std::ranges::sort(pairs, [](const auto& x, const auto& y) { return x.first < y.first; });
    std::vector<std::uint32_t> partner(m.seekers.size(), kUnmatched);
    for (const auto& [rank, ij] : pairs) {
        if (partner[ij.first] == kUnmatched && partner[ij.second] == kUnmatched) {
            partner[ij.first] = ij.second;
            partner[ij.second] = ij.first;
        }
    }
    return partner;
}

/// Petit marché quelconque. Peu de dates de naissance et, une fois sur deux, pas de
/// bruit : les scores égaux sont fréquents et le départage par identifiants compte.
Market gen_market() {
    const auto draw = [](std::uint32_t n) { return *rc::gen::inRange<std::uint32_t>(0, n); };
    Market m;
    m.params.noise_weight = draw(2) == 0 ? 0.0 : 10.0;
    m.params.max_age_gap = years{static_cast<int>(draw(30))};
    const std::uint32_t n = draw(36);
    std::uint32_t id = 0;
    std::vector<std::pair<std::uint32_t, PersonId>> parents;
    std::vector<std::pair<std::uint32_t, PersonId>> former;
    for (std::uint32_t i = 0; i < n; ++i) {
        id += 1 + draw(3);
        const Date since = kJan2 + days{static_cast<int>(draw(360))};
        m.seekers.push_back(Seeker{PersonId{id}, draw(2) == 0 ? Sex::Male : Sex::Female, static_cast<Diploma>(draw(3)),
                                   kBirth + days{400 * static_cast<int>(draw(25))}, since,
                                   draw(5) == 0 ? std::optional<Date>{since + days{1 + static_cast<int>(draw(200))}}
                                                : std::nullopt,
                                   draw(3) == 0 ? PartnerPool::SameSex : PartnerPool::OtherSex});
        // Parents : d'autres personnes en recherche, ou des absents (1000 et plus) ;
        // peu de valeurs, donc des fratries.
        if (i > 0 && draw(3) == 0) {
            parents.emplace_back(i, draw(2) == 0 ? m.seekers[draw(i)].id : PersonId{1000 + draw(4)});
        }
        if (i > 0 && draw(4) == 0) {
            const std::uint32_t j = draw(i);
            former.emplace_back(i, m.seekers[j].id);
            former.emplace_back(j, m.seekers[i].id);
        }
    }
    m.kin = Kinship{PersonLists{n, std::move(parents)}, PersonLists{n, std::move(former)}};
    return m;
}

/// Marché de n personnes de 20 à 60 ans, sans liens, entrées dans l'année.
Market large_market(std::size_t n) {
    Market m;
    const rng::StreamKey draws{kSeed, rng::StreamId::PopulationSynthetique, 2020y};
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto u = rng::uniforms<5>(draws, PersonId{i}, rng::EventRank{0});
        m.seekers.push_back(Seeker{PersonId{i}, u[0] < 0.5 ? Sex::Male : Sex::Female,
                                   static_cast<Diploma>(static_cast<int>(3.0 * u[1])),
                                   sys_days{1960y / January / 1} + days{static_cast<int>(40.0 * 365.25 * u[2])},
                                   kJan2 + days{static_cast<int>(365.0 * u[3])}, std::nullopt,
                                   u[4] < 0.03 ? PartnerPool::SameSex : PartnerPool::OtherSex});
    }
    m.kin = Kinship{PersonLists{n, {}}, PersonLists{n, {}}};
    return m;
}

}  // namespace

TEST_CASE("appariement : paires prises par rang croissant, et stables", "[fast][engine][matching]") {
    const bool ok = rc::check("match_seekers == définition, stable", [] {
        const Market m = gen_market();
        const auto partner = solve(m);
        RC_ASSERT(partner == greedy(m));
        const auto rank = [&](std::uint32_t i, std::uint32_t j) {
            return matching::pair_rank(m.params, m.key, m.seekers[i], m.seekers[j]);
        };
        const auto n = static_cast<std::uint32_t>(m.seekers.size());
        for (std::uint32_t i = 0; i < n; ++i) {
            if (partner[i] != kUnmatched) {
                RC_ASSERT(partner[partner[i]] == i);
                RC_ASSERT(matching::admissible(m.params, m.seekers, m.kin, i, partner[i]));
            }
            for (std::uint32_t j = 0; j < n; ++j) {
                const bool pair_ok = matching::admissible(m.params, m.seekers, m.kin, i, j);
                RC_ASSERT(pair_ok == matching::admissible(m.params, m.seekers, m.kin, j, i));
                // Paire bloquante : admissible, et chacun la préfère à sa situation.
                const auto prefers = [&](std::uint32_t x, std::uint32_t y) {
                    return partner[x] == kUnmatched || rank(x, y) < rank(x, partner[x]);
                };
                RC_ASSERT(!(pair_ok && partner[i] != j && prefers(i, j) && prefers(j, i)));
            }
        }
    });
    REQUIRE(ok);
}

TEST_CASE("appariement : entrée en recherche conforme à la loi (Kolmogorov-Smirnov)", "[fast][engine][matching][omp]") {
    // Hommes seulement : personne n'est apparié, SearchSince reste. Nés le
    // 1er janvier 1996, 24 ans au départ ; coupures à 25, 27, 30 et 40 ans. Risques
    // 0,8 / 0,3 / 1,0 / 2,0 ; survie fin 2027 : exp(−(0,8 + 0,6 + 3 + 4)) ≈ 2·10⁻⁴,
    // soit environ 0,9 censure attendue. La moitié des hommes a une union passée :
    // multiplicateur 0,5, donc 60 censures attendues sur 4 000 (écart-type 7,7).
    // Seuil KS à α = 0,001 : 0,031.
    constexpr std::size_t kN = 4'000;
    EngineParams params = entry_params(0.0);
    params.matching.age_cuts = {years{25}, years{27}, years{30}, years{40}};
    params.matching.entry_annual_rates[0] = {0.8, 0.3, 1.0, 2.0, 2.0};
    params.matching.repartner_multiplier = 0.5;
    const Date birth = sys_days{1996y / January / 1};
    Population pop{2020y};
    for (std::size_t i = 0; i < kN; ++i) {
        add(pop, Sex::Male, birth);
    }
    const PersonId former = add(pop, Sex::Female, birth);  // risque nul
    for (std::size_t i = 0; i < kN; ++i) {
        const PersonId p = add(pop, Sex::Male, birth);
        add_union(pop, former, p, sys_days{2015y / January / 1}, sys_days{2016y / January / 1},
                  UnionEndReason::Separation);
    }
    run(pop, params, 2027y, ValidateEachYear::No);  // unions passées simultanées de `former`

    const auto cumulative = [&](std::int64_t x) {
        const auto d = static_cast<double>(x);
        double h = 0.0;
        double from = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            const double to =
                k < 3 ? hazard::days_between(kJan2020, add_years(birth, params.matching.age_cuts[k])) : 1e9;
            h += hazard::per_day(params.matching.entry_annual_rates[0][k]) * std::max(std::min(d, to) - from, 0.0);
            from = to;
        }
        return h;
    };
    for (const bool past : {false, true}) {
        std::vector<std::int64_t> n;
        for (std::uint32_t i = 0; i < kN; ++i) {
            const PersonId p{past ? static_cast<std::uint32_t>(kN) + 1 + i : i};
            if (const auto s = pop.get<persons::SearchSince>()[p]) {
                n.push_back((*s - kJan2020).count());
            }
        }
        const double mult = past ? 0.5 : 1.0;
        const double d = ks_distance(n, kN, [&](std::int64_t x) { return 1.0 - std::exp(-mult * cumulative(x)); });
        INFO("union passée " << past << " : D = " << d << ", censurées " << kN - n.size());
        CHECK(kN - n.size() < (past ? 95U : 10U));
        CHECK(d < ks_threshold(kN));
    }
    CHECK(pop.size<Unions>() == kN);
    CHECK_FALSE(pop.get<persons::SearchSince>()[former]);
}

TEST_CASE("appariement : date de l'union, exposition, décès dans l'année", "[fast][engine][matching]") {
    using enum UnionEndReason;
    const EngineParams certain = entry_params(kCertain);
    const Date adult_march = sys_days{2002y / March / 1};  // 18 ans le 1er mars 2020
    const Date march2 = sys_days{2020y / March / 2};
    const Date june = sys_days{2020y / June / 1};
    EngineParams wide = certain;
    wide.matching.max_age_gap = years{40};
    const PersonId m{0};
    const PersonId w{1};
    const auto two = [&](Date birth_w, std::optional<Date> death_m, std::optional<Date> death_w) {
        Population pop{2020y};
        add(pop, Sex::Male, kBirth, death_m);
        add(pop, Sex::Female, birth_w, death_w);
        run(pop, wide, 2020y);
        return pop;
    };

    // Entrée le lendemain du début de l'exposition ; union à la plus tardive des deux.
    Population pop = two(kBirth, {}, {});
    REQUIRE(pop.size<Unions>() == 1);
    CHECK(row(pop, UnionId{0}) == UnionRow{m, w, kJan2, std::nullopt, Ongoing});
    CHECK_FALSE(pop.get<unions::MarriageDate>()[UnionId{0}]);
    CHECK_FALSE(pop.get<persons::SearchSince>()[m]);
    CHECK_FALSE(pop.get<persons::SearchSince>()[w]);
    pop = two(adult_march, {}, {});
    REQUIRE(pop.size<Unions>() == 1);
    CHECK(row(pop, UnionId{0}) == UnionRow{m, w, march2, std::nullopt, Ongoing});

    // Décès après le début : union close par veuvage, au premier des deux décès.
    pop = two(adult_march, june, {});
    REQUIRE(pop.size<Unions>() == 1);
    CHECK(row(pop, UnionId{0}) == UnionRow{m, w, march2, june, Widowhood});
    pop = two(adult_march, june, june - days{1});
    REQUIRE(pop.size<Unions>() == 1);
    CHECK(row(pop, UnionId{0}) == UnionRow{m, w, march2, june - days{1}, Widowhood});

    // Décès le jour où l'union commencerait : pas d'union, l'autre reste en recherche.
    pop = two(adult_march, march2, {});
    CHECK(pop.size<Unions>() == 0);
    CHECK_FALSE(pop.get<persons::SearchSince>()[m]);
    CHECK(pop.get<persons::SearchSince>()[w] == march2);

    // Mineure toute l'année : hors recherche.
    pop = two(sys_days{2003y / March / 1}, {}, {});
    CHECK(pop.size<Unions>() == 0);
    CHECK_FALSE(pop.get<persons::SearchSince>()[w]);

    // Séparation dans l'année : la recherche suit la fin de l'union, et les anciens
    // partenaires ne se retrouvent pas. Union en cours : pas de recherche.
    Population p2{2020y};
    const PersonId a = add(p2, Sex::Male);
    const PersonId b = add(p2, Sex::Female);
    const PersonId c = add(p2, Sex::Female, kBirth + days{3'000});
    const PersonId d = add(p2, Sex::Male);
    const PersonId e = add_person(p2, p2.get<persons::Household>()[d], kBirth, std::nullopt, Sex::Female);
    add_union(p2, a, b, sys_days{2010y / May / 1}, june, Separation);
    add_union(p2, d, e, sys_days{2010y / May / 1}, std::nullopt, Ongoing);
    run(p2, wide, 2020y);
    REQUIRE(p2.size<Unions>() == 3);
    CHECK(row(p2, UnionId{2}) == UnionRow{a, c, june + days{1}, std::nullopt, Ongoing});
    CHECK(p2.get<persons::SearchSince>()[b] == june + days{1});
    CHECK_FALSE(p2.get<persons::SearchSince>()[d]);
    CHECK_FALSE(p2.get<persons::SearchSince>()[e]);

    // Restée en recherche, elle s'unit l'année où un partenaire possible arrive.
    Population p3{2020y};
    add(p3, Sex::Male);
    add(p3, Sex::Female, sys_days{2003y / June / 1});
    run(p3, wide, 2021y);
    REQUIRE(p3.size<Unions>() == 1);
    CHECK(row(p3, UnionId{0}) == UnionRow{m, w, sys_days{2021y / June / 2}, std::nullopt, Ongoing});
}

TEST_CASE("appariement : parents, fratries, écart d'âge et vivier", "[fast][engine][matching]") {
    EngineParams wide = entry_params(kCertain);
    wide.matching.max_age_gap = years{40};
    const auto unions_of = [](Population pop, const EngineParams& params) {
        run(pop, params, 2020y);
        return pop.size<Unions>();
    };
    const auto pair = [](Sex a, Sex b, Date birth_b = kBirth) {
        Population pop{2020y};
        add(pop, a);
        add(pop, b, birth_b);
        return pop;
    };
    using enum Sex;

    Population family = pair(Male, Female, sys_days{2000y / January / 1});
    CHECK(unions_of(family, wide) == 1);
    add_filiation(family, PersonId{0}, PersonId{1});
    CHECK(unions_of(family, wide) == 0);

    // Un seul parent commun suffit ; il est mort, et ne cherche donc pas.
    Population siblings = pair(Male, Female);
    const PersonId mother = add(siblings, Female, sys_days{1950y / January / 1}, sys_days{2010y / January / 1});
    add_filiation(siblings, mother, PersonId{0});
    CHECK(unions_of(siblings, wide) == 1);
    add_filiation(siblings, mother, PersonId{1});
    CHECK(unions_of(siblings, wide) == 0);

    EngineParams narrow = wide;
    narrow.matching.max_age_gap = years{5};
    CHECK(unions_of(pair(Male, Female, sys_days{1984y / March / 1}), narrow) == 1);
    CHECK(unions_of(pair(Male, Female, sys_days{1986y / March / 1}), narrow) == 0);
    CHECK(unions_of(pair(Male, Female, sys_days{1974y / March / 1}), narrow) == 0);

    EngineParams same = wide;
    same.matching.p_same_sex = 1.0;
    CHECK(unions_of(pair(Male, Male), wide) == 0);
    CHECK(unions_of(pair(Male, Female), same) == 0);
    CHECK(unions_of(pair(Male, Male), same) == 1);
    CHECK(unions_of(pair(Female, Female), same) == 1);
}

TEST_CASE("appariement : journal, vivier stable, threads", "[fast][engine][matching][omp]") {
    // 6 000 personnes exposées, environ 5 700 en recherche la première année : au-dessus
    // du seuil de parallélisme du module et du noyau (4 096).
    Population initial{2020y};
    const Market market = large_market(6'000);
    for (const Seeker& s : market.seekers) {
        const PersonId p = add(initial, s.sex, s.birth);
        initial.get_mut<persons::Diploma>()[p] = s.diploma;
    }
    EngineParams params = entry_params(3.0);
    params.matching.p_same_sex = 0.1;
    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    Population one = initial;
    run(one, params, 2022y);
    omp_set_num_threads(4);
    Population four = initial;
    run(four, params, 2022y);
    omp_set_num_threads(saved);
    INFO(first_difference(one, four));
    CHECK(first_difference(one, four).empty());

    // Journal : 4 lignes par an ; les restants d'une année cherchent la suivante,
    // dans le même vivier (il se recalcule) ; autant d'hommes que de femmes appariés
    // dans le vivier « autre sexe », effectifs pairs dans l'autre ; total cohérent
    // avec les unions et les recherches en cours.
    const auto& log = one.table<MatchingLog>();
    REQUIRE(log.size() == 12);
    const auto at = [](std::size_t r) { return MatchingLogId{static_cast<std::uint32_t>(r)}; };
    Count matched{0};
    Count remaining{0};
    for (std::size_t r = 0; r < log.size(); ++r) {
        matched += log.get<matching_log::Matched>()[at(r)];
        if (r >= 4) {
            CHECK(log.get<matching_log::Searching>()[at(r)] == log.get<matching_log::Remaining>()[at(r - 4)]);
        }
        if (r >= 8) {
            remaining += log.get<matching_log::Remaining>()[at(r)];
        }
        if (r % 4 == 0) {
            CHECK(log.get<matching_log::Matched>()[at(r)] == log.get<matching_log::Matched>()[at(r + 1)]);
            CHECK(log.get<matching_log::Matched>()[at(r)] > Count{0});
        } else if (r % 4 >= 2) {
            CHECK(log.get<matching_log::Matched>()[at(r)].value() % 2 == 0);
            if (r < 4) {  // non vide ; ensuite, ce petit vivier est presque épuisé
                CHECK(log.get<matching_log::Matched>()[at(r)] > Count{0});
            }
        }
    }
    CHECK(matched.value() == 2 * static_cast<std::int64_t>(one.size<Unions>()));
    CHECK(remaining.value() == std::ranges::count_if(one.get<persons::SearchSince>(),
                                                     [](const std::optional<Date>& d) { return d.has_value(); }));
}

TEST_CASE("appariement : effet du retrait d'une personne sur les autres couples", "[slow][engine][matching][omp]") {
    // Retrait d'une personne sans partenaire : aucun effet (propriété de
    // l'appariement par rang croissant). Retrait d'une personne appariée : son
    // partenaire peut en prendre un autre, et ainsi de suite en chaîne. On mesure le
    // nombre de couples de la référence défaits, hors celui de la personne retirée.
    const std::size_t n = slow_test_size(4'000);
    const Market full = large_market(n);
    const auto before = solve(full);
    std::size_t couples = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        couples += before[i] != kUnmatched && i < before[i] ? 1U : 0U;
    }
    std::vector<std::size_t> broken;
    std::size_t unmatched_effect = 0;
    for (std::uint32_t k = 0; k < 400; ++k) {
        const auto removed = static_cast<std::uint32_t>(k * n / 400);
        Market m = full;
        m.seekers.erase(m.seekers.begin() + removed);
        const auto after = solve(m);
        const auto rank_after = [&](std::uint32_t i) { return i < removed ? i : i - 1; };
        std::size_t changed = 0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint32_t j = before[i];
            if (j == kUnmatched || i > j || i == removed || j == removed) {
                continue;
            }
            changed += after[rank_after(i)] == rank_after(j) ? 0U : 1U;
        }
        if (before[removed] == kUnmatched) {
            unmatched_effect += changed;
        } else {
            broken.push_back(changed);
        }
    }
    CHECK(unmatched_effect == 0);
    REQUIRE(broken.size() > 100);
    std::ranges::sort(broken);
    double mean = 0.0;
    for (const std::size_t x : broken) {
        mean += static_cast<double>(x) / static_cast<double>(broken.size());
    }
    WARN(n << " personnes en recherche, " << couples << " couples ; retrait d'une personne appariée ("
           << broken.size() << " essais) : couples défaits en moyenne " << mean << ", médiane "
           << broken[broken.size() / 2] << ", 9e décile " << broken[broken.size() * 9 / 10] << ", maximum "
           << broken.back());
    // Effet local : une chaîne ne touche qu'une petite part des couples.
    CHECK(mean < 0.02 * static_cast<double>(couples));
}
