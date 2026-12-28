#include "microsim/calendar.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"
#include "support/mutators.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

}  // namespace

TEST_CASE("validate : liste des invariants exhaustive et noms uniques", "[fast][population]") {
    std::set<std::uint16_t> values;
    std::set<std::string_view> names;
    for (const InvariantId id : kAllInvariants) {
        values.insert(static_cast<std::uint16_t>(id));
        names.insert(invariant_name(id));
        REQUIRE_FALSE(invariant_name(id).empty());
    }
    REQUIRE(values.size() == kAllInvariants.size());
    REQUIRE(names.size() == kAllInvariants.size());
    REQUIRE_FALSE(values.contains(0));

    // Toute valeur nommée par invariant_name (un case du switch) figure dans
    // kAllInvariants : la liste est complète.
    std::size_t named = 0;
    for (std::uint32_t v = 0; v <= 0xFFFFU; ++v) {
        if (!invariant_name(static_cast<InvariantId>(v)).empty()) {
            ++named;
        }
    }
    REQUIRE(named == kAllInvariants.size());
}

TEST_CASE("validate : population vide valide", "[fast][population]") {
    REQUIRE(validate(Population{2020y}).empty());
}

TEST_CASE("validate : renvoie toutes les violations, triées", "[fast][population]") {
    Population pop{2020y};
    const Date a = pop.as_of();
    const HouseholdId hh = add_household(pop);
    const PersonId p = add_person(pop, hh, add_years(a, years{-40}));
    const PersonId q = add_person(pop, HouseholdId{5}, add_years(a, years{-30}));  // ménage inexistant
    add_episode(pop, p, add_years(a, years{-20}), std::nullopt, EpisodeState::Inactivity, Cents{100});
    add_episode(pop, p, add_years(a, years{-10}), std::nullopt, EpisodeState::EmploymentPrivate, Cents{-1});
    add_pension(pop, q, add_years(a, years{-1}), Cents{1});  // 29 ans

    const std::vector<Violation> expected{
        {InvariantId::PersonHouseholdRef, q},
        {InvariantId::EpisodeOverlap, EpisodeId{1}},  // le premier épisode est resté en cours
        {InvariantId::EpisodeWageNegative, EpisodeId{1}},
        {InvariantId::WageOutsideEmployment, EpisodeId{0}},
        {InvariantId::PensionBeforeMinAge, PensionId{0}},
    };
    const auto got = validate(pop);
    INFO(describe(got));
    REQUIRE(got == expected);
}

TEST_CASE("validate : l'âge et le 1er du mois ne valent que pour le départ", "[fast][population]") {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), sys_days{1955y / March / 10});
    const auto carriere = [&](Date depart) {
        Population q = pop;
        const EpisodeId e = add_episode(q, p, depart, depart + days{9}, EpisodeState::Retirement, Cents{0});
        add_episode(q, p, depart + days{9}, depart + days{400}, EpisodeState::EmploymentPrivate, Cents{100}, Quotite{1});
        add_episode(q, p, depart + days{400}, std::nullopt, EpisodeState::Retirement, Cents{0});
        return std::pair{validate(q), e};
    };
    CHECK(carriere(sys_days{2017y / April / 1}).first.empty());
    // Une seule violation, sur le premier épisode.
    const auto [tot, premier] = carriere(sys_days{1995y / April / 1});
    CHECK(tot == std::vector<Violation>{{InvariantId::RetirementBeforeMinAge, premier}});
    const auto [milieu, e] = carriere(sys_days{2017y / April / 2});
    CHECK(milieu == std::vector<Violation>{{InvariantId::RetirementNotFirstOfMonth, e}});
}

TEST_CASE("validate : accepte toute population valide générée", "[fast][population]") {
    // Couverture du générateur : chaque structure apparaît sur la graine fixée.
    std::size_t with_unions = 0, with_widowhood = 0, with_filiations = 0, with_deaths = 0, with_open = 0,
                with_droits = 0, with_pensions = 0, with_cumul = 0, with_progressive = 0;
    const bool ok = rc::check("validate(build(plan)) est vide", [&] {
        const PopulationPlan plan = *gen_plan();
        const Population pop = build(plan);
        const auto violations = validate(pop);
        if (!violations.empty()) {
            RC_FAIL(describe(violations));
        }
        with_unions += pop.size<Unions>() > 0 ? 1U : 0U;
        with_filiations += pop.size<Filiations>() > 0 ? 1U : 0U;
        with_droits += pop.size<DroitsRg>() > 0 ? 1U : 0U;
        with_pensions += pop.size<Pensions>() > 0 ? 1U : 0U;
        bool widow = false, dead = false, open = false;
        for (const auto r : pop.get<unions::EndReason>()) {
            widow = widow || r == UnionEndReason::Widowhood;
        }
        for (const auto d : pop.get<persons::DeathDate>()) {
            dead = dead || d.has_value();
        }
        for (const auto e : pop.get<episodes::End>()) {
            open = open || !e.has_value();
        }
        with_widowhood += widow ? 1U : 0U;
        with_deaths += dead ? 1U : 0U;
        with_open += open ? 1U : 0U;
        bool cumul = false;
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const std::optional<Date> depart = pop.get<persons::DateDepart>()[pop.get<episodes::Person>()[e]];
            cumul = cumul || (depart && pop.get<episodes::Start>()[e] > *depart && is_employment(pop.get<episodes::State>()[e]));
        }
        with_cumul += cumul ? 1U : 0U;
        bool progressive = false;
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const std::optional<Date> depart = pop.get<persons::DateDepart>()[pop.get<episodes::Person>()[e]];
            progressive = progressive || (pop.get<episodes::Quotite>()[e] != kTempsPlein &&
                                          (!depart || pop.get<episodes::Start>()[e] < *depart));
        }
        with_progressive += progressive ? 1U : 0U;
    });
    REQUIRE(ok);
    CHECK(with_unions > 0);
    CHECK(with_widowhood > 0);
    CHECK(with_filiations > 0);
    CHECK(with_deaths > 0);
    CHECK(with_open > 0);
    CHECK(with_droits > 0);
    CHECK(with_pensions > 0);
    CHECK(with_cumul > 0);
    CHECK(with_progressive > 0);
}

namespace {

/// Invariants d'avant rejeu : contrôlés par validate(PopulationBeforeReplay)
/// seulement, testés dans test_synthetic.cpp, hors du harnais des mutateurs.
/// Invariants de cohérence épisodes ↔ droits : contrôlés par validate_droits,
/// testés dans test_validate_droits.cpp.
bool is_before_replay(InvariantId id) {
    return std::ranges::find(kBeforeReplayInvariants, id) != kBeforeReplayInvariants.end() ||
           std::ranges::find(kDroitsCoherenceInvariants, id) != kDroitsCoherenceInvariants.end();
}

/// Casse l'invariant `id` dans une copie de `valid` et vérifie que validate
/// signale CET invariant, sur CETTE entité, et rien d'autre.
void check_isolated(InvariantId id, const Population& valid) {
    const Mutation m = mutate(id, valid);
    RC_ASSERT(static_cast<std::size_t>(entity_of(id)) == m.expected.index());
    const auto got = validate(m.population);
    const std::vector<Violation> expected{{id, m.expected}};
    if (got != expected) {
        RC_FAIL(std::string{invariant_name(id)} + " : attendu " + describe(expected) + " ; obtenu " +
                describe(got));
    }
}

}  // namespace

// Chaque cas est construit séparément : population valide générée, greffe, une
// seule modification, sur une copie.
//
// [fast] : chaque population générée est mutée pour un quart des invariants
// (quart tiré par RapidCheck, donc reproductible au shrinking), une copie par
// invariant : environ 25 cas par invariant pour 100 cas. Sous ASan, en Debug,
// une génération coûte environ 1,6 ms, une mutation 0,25 ms, un appel à validate
// 0,36 ms : tester les 37 invariants à chaque cas prendrait 2,3 s.
// [slow] : 100 générations indépendantes par invariant.

TEST_CASE("validate : chaque mutateur casse exactement son invariant", "[fast][long][population]") {
    std::array<std::size_t, 4> cases_per_quarter{};
    const bool ok = rc::check("un mutateur par invariant, sur la même population", [&] {
        const Population valid = *gen_valid_population();
        // Taille fixée : sans cela, inRange favorise 0 pour les petites tailles.
        const auto quarter = *rc::gen::resize(100, rc::gen::inRange<std::size_t>(0, 4));
        ++cases_per_quarter[quarter];
        for (std::size_t i = quarter; i < kAllInvariants.size(); i += 4) {
            if (!is_before_replay(kAllInvariants[i])) {
                check_isolated(kAllInvariants[i], valid);
            }
        }
    });
    REQUIRE(ok);
    // Chaque invariant a bien été testé plusieurs fois (graine fixée sous ctest).
    for (const std::size_t n : cases_per_quarter) {
        CHECK(n >= 10);
    }
}

TEST_CASE("validate : chaque mutateur casse exactement son invariant, générations indépendantes",
          "[slow][population]") {
    for (const InvariantId id : kAllInvariants) {
        if (is_before_replay(id)) {
            continue;  // test_synthetic.cpp
        }
        DYNAMIC_SECTION(invariant_name(id)) {
            const bool ok = rc::check(std::string{invariant_name(id)},
                                      [id] { check_isolated(id, *gen_valid_population()); });
            REQUIRE(ok);
        }
    }
}
