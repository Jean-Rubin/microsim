#include "microsim/calendar.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/population/validate.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sys/resource.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date d(year y, month m, unsigned dd) {
    return sys_days{y / m / day{dd}};
}

}  // namespace

TEST_CASE("couverture : liste des cas exhaustive, contiguë, noms uniques", "[fast][population]") {
    std::set<std::string_view> names;
    for (std::size_t i = 0; i < kAllCoverageCases.size(); ++i) {
        const CoverageCase c = kAllCoverageCases[i];
        REQUIRE(static_cast<std::size_t>(c) == i);  // indexe le rapport
        REQUIRE_FALSE(coverage_case_name(c).empty());
        names.insert(coverage_case_name(c));
    }
    REQUIRE(names.size() == kCoverageCaseCount);
    // Toute valeur nommée (un case du switch) figure dans la liste.
    std::size_t named = 0;
    for (unsigned v = 0; v <= 0xFFU; ++v) {
        named += coverage_case_name(static_cast<CoverageCase>(v)).empty() ? 0U : 1U;
    }
    REQUIRE(named == kCoverageCaseCount);
}

TEST_CASE("couverture : comptes exacts sur une population construite à la main", "[fast][population]") {
    Population pop{2020y};

    // Couple M-F, marié, uni le jour des 18 ans de M (née un 29 février) ; F né un
    // 1er janvier. Jumeaux C1 et C2, C3 né le jour de l'union, C4 décédé (de M seule).
    const HouseholdId h0 = add_household(pop);
    const PersonId m = add_person(pop, h0, d(1960y, February, 29), std::nullopt, Sex::Female);
    const PersonId f = add_person(pop, h0, d(1958y, January, 1), std::nullopt, Sex::Male);
    const Date mf_start = add_years(d(1960y, February, 29), years{18});  // 28 février 1978
    add_union(pop, m, f, mf_start, std::nullopt, UnionEndReason::Ongoing, d(1985y, June, 1));
    const PersonId c1 = add_person(pop, add_household(pop), d(1980y, May, 10));
    const PersonId c2 = add_person(pop, add_household(pop), d(1980y, May, 10));
    const PersonId c3 = add_person(pop, add_household(pop), mf_start);
    const PersonId c4 = add_person(pop, h0, d(1990y, March, 1), d(1995y, March, 1));
    for (const PersonId c : {c1, c2, c3}) {
        add_filiation(pop, m, c);
        add_filiation(pop, f, c);
    }
    add_filiation(pop, m, c4);

    // G : séparé de X, remis en couple le même jour avec Y, veuf ; K naît le jour du
    // décès de Y et vit avec G (parent seul).
    const HouseholdId hg = add_household(pop);
    const PersonId g = add_person(pop, hg, d(1950y, June, 15), std::nullopt, Sex::Male);
    const PersonId x = add_person(pop, add_household(pop), d(1952y, March, 3));
    const PersonId y = add_person(pop, hg, d(1955y, April, 4), d(2000y, June, 1));
    add_union(pop, g, x, d(1980y, January, 2), d(1990y, January, 2), UnionEndReason::Separation);
    add_union(pop, g, y, d(1990y, January, 2), d(2000y, June, 1), UnionEndReason::Widowhood);
    const PersonId k = add_person(pop, hg, d(2000y, June, 1));
    add_filiation(pop, g, k);
    add_filiation(pop, y, k);

    // Écarts parent-enfant aux bornes : Q (14 ans, parti) et S (60 ans, chez R, parent seul).
    const PersonId p = add_person(pop, add_household(pop), d(1970y, March, 10));
    const PersonId q = add_person(pop, add_household(pop), add_years(d(1970y, March, 10), years{14}));
    add_filiation(pop, p, q);
    const HouseholdId hr = add_household(pop);
    const PersonId r = add_person(pop, hr, d(1940y, July, 7));
    const PersonId s = add_person(pop, hr, add_years(d(1940y, July, 7), years{60}));
    add_filiation(pop, r, s);

    // W : études, emploi à 17 ans, chômage indemnisé, emploi FP (trois épisodes
    // commencés en 1975), retraite au premier 1er du mois après 62 ans, en cours.
    const PersonId w = add_person(pop, add_household(pop), d(1957y, April, 10));
    add_episode(pop, w, d(1973y, April, 10), d(1975y, January, 6), EpisodeState::Studies, Cents{0});
    add_episode(pop, w, d(1975y, January, 6), d(1975y, March, 3), EpisodeState::EmploymentPrivate, Cents{1});
    add_episode(pop, w, d(1975y, March, 3), d(1975y, June, 2), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, w, d(1975y, June, 2), d(2019y, May, 1), EpisodeState::EmploymentFpSedentaire, Cents{1});
    add_episode(pop, w, d(2019y, May, 1), std::nullopt, EpisodeState::Retirement, Cents{0});

    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());

    const CoverageReport rep = coverage(pop);
    INFO(format(rep));
    const std::vector<std::pair<CoverageCase, std::uint64_t>> expected{
        {CoverageCase::BirthFeb29, 1},
        {CoverageCase::BirthJan1, 1},
        {CoverageCase::Twins, 2},
        {CoverageCase::UnionAtMinAge, 1},
        {CoverageCase::ParentGapAtMin, 1},
        {CoverageCase::ParentGapAtMax, 1},
        {CoverageCase::RepartneringSameDay, 1},
        {CoverageCase::BirthOnUnionStart, 1},
        {CoverageCase::BirthOnPartnerDeath, 1},
        {CoverageCase::RetirementAtMinAge, 1},
        {CoverageCase::SeveralEpisodesInYear, 1},
        {CoverageCase::ThreeEpisodesInYear, 1},
        {CoverageCase::EmploymentPrivate, 1},
        {CoverageCase::EmploymentFpSedentaire, 1},
        {CoverageCase::EmploymentFpActive, 0},
        {CoverageCase::UnemploymentCompensated, 1},
        {CoverageCase::UnemploymentUncompensated, 0},
        {CoverageCase::SicknessDisability, 0},
        {CoverageCase::Studies, 1},
        {CoverageCase::Inactivity, 0},
        {CoverageCase::Retirement, 1},
        {CoverageCase::CareerStartBefore20, 1},
        {CoverageCase::Interruption, 1},
        {CoverageCase::RetiredAtT0, 1},
        {CoverageCase::DeceasedSpouse, 1},
        {CoverageCase::Separation, 1},
        {CoverageCase::Repartnering, 1},
        {CoverageCase::MarriedUnion, 1},
        {CoverageCase::UnmarriedUnion, 2},
        {CoverageCase::DeceasedChild, 1},
        {CoverageCase::ChildLeftHome, 4},  // C1, C2, C3, Q
        {CoverageCase::SingleParent, 2},   // G, R
        {CoverageCase::BlendedFamily, 0},  // cas de famille : test suivant
        {CoverageCase::WidowedWithMinor, 0},
        {CoverageCase::AdultChildAtHome, 2},  // K, S
        {CoverageCase::ChildrenOfSeveralCouples, 0},
        {CoverageCase::FullOrphanMinor, 0},
    };
    REQUIRE(expected.size() == kCoverageCaseCount);
    for (const auto& [c, n] : expected) {
        INFO(coverage_case_name(c));
        CHECK(rep[c] == n);
    }
}

TEST_CASE("couverture : familles et ménages, comptes exacts", "[fast][population]") {
    Population pop{2020y};
    const Date past = d(1975y, June, 1);
    const auto adult = [&](HouseholdId h, std::optional<Date> death = {}) { return add_person(pop, h, past, death); };
    const auto minor = [&](HouseholdId h) { return add_person(pop, h, d(2010y, May, 5)); };

    // A et B en couple. A a une fille d'une première union avec X, séparé, et un
    // fils avec B : famille recomposée, et A a des enfants de deux autres parents.
    const HouseholdId h1 = add_household(pop);
    const PersonId a = adult(h1);
    const PersonId b = adult(h1);
    const PersonId x = adult(add_household(pop));
    add_union(pop, a, x, d(2005y, May, 1), d(2012y, May, 1), UnionEndReason::Separation);
    add_union(pop, a, b, d(2013y, May, 1), std::nullopt, UnionEndReason::Ongoing);
    const PersonId daughter = minor(h1);
    add_filiation(pop, a, daughter);
    add_filiation(pop, x, daughter);
    const PersonId son = add_person(pop, h1, d(2015y, May, 5));
    add_filiation(pop, a, son);
    add_filiation(pop, b, son);
    // Couple dont le seul enfant est commun : pas une famille recomposée.
    const HouseholdId h2 = add_household(pop);
    const PersonId c = adult(h2);
    const PersonId e = adult(h2);
    add_union(pop, c, e, d(2008y, May, 1), std::nullopt, UnionEndReason::Ongoing);
    const PersonId common = minor(h2);
    add_filiation(pop, c, common);
    add_filiation(pop, e, common);
    // Veuf avec un mineur et un enfant majeur chez lui.
    const HouseholdId h3 = add_household(pop);
    const PersonId w = adult(h3);
    const PersonId dead = adult(h3, d(2018y, March, 1));
    add_union(pop, w, dead, d(1998y, May, 1), d(2018y, March, 1), UnionEndReason::Widowhood);
    const PersonId grown = add_person(pop, h3, d(1999y, May, 5));
    const PersonId young = minor(h3);
    for (const PersonId k : {grown, young}) {
        add_filiation(pop, w, k);
        add_filiation(pop, dead, k);
    }
    // Orphelin de son seul parent connu.
    const HouseholdId h4 = add_household(pop);
    add_filiation(pop, adult(h4, d(2019y, March, 1)), minor(h4));

    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());
    const CoverageReport rep = coverage(pop);
    INFO(format(rep));
    CHECK(rep[CoverageCase::BlendedFamily] == 1);
    CHECK(rep[CoverageCase::WidowedWithMinor] == 1);
    CHECK(rep[CoverageCase::AdultChildAtHome] == 1);
    CHECK(rep[CoverageCase::ChildrenOfSeveralCouples] == 1);
    CHECK(rep[CoverageCase::FullOrphanMinor] == 1);
    CHECK(rep[CoverageCase::SingleParent] == 1);  // w
}

TEST_CASE("couverture : un emploi de retraité n'est ni une interruption ni un départ", "[fast][population]") {
    // Départ à 57 ans après un chômage. Emploi, puis retour en retraite le jour où l'âge minimal
    // du générateur serait atteint ; ou emploi toujours en cours à T0.
    const bool de_retour = GENERATE(true, false);
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), d(1957y, April, 10));
    add_episode(pop, p, d(1978y, January, 5), d(2010y, March, 3), EpisodeState::EmploymentPrivate, Cents{1});
    add_episode(pop, p, d(2010y, March, 3), d(2014y, May, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, d(2014y, May, 1), d(2016y, June, 2), EpisodeState::Retirement, Cents{0});
    add_episode(pop, p, d(2016y, June, 2), de_retour ? std::optional<Date>{d(2019y, May, 1)} : std::nullopt,
                EpisodeState::EmploymentPrivate, Cents{1}, Quotite{40});
    if (de_retour) {
        add_episode(pop, p, d(2019y, May, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    }
    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());
    const CoverageReport rep = coverage(pop);
    CHECK(rep[CoverageCase::Interruption] == 0);
    CHECK(rep[CoverageCase::RetirementAtMinAge] == 0);
    CHECK(rep[CoverageCase::RetiredAtT0] == 1);
}

TEST_CASE("couverture : chaque cas limite forcé apparaît", "[fast][population]") {
    // Un cas limite à la fois, probabilité 1, les autres aux valeurs par défaut :
    // vérifie le mécanisme de forçage sans attendre le test lent. Graine fixée.
    struct Forced {
        double SyntheticParams::EdgeCases::*field;
        CoverageCase observed;
    };
    const std::vector<Forced> cases{
        {&SyntheticParams::EdgeCases::birth_feb29, CoverageCase::BirthFeb29},
        {&SyntheticParams::EdgeCases::birth_jan1, CoverageCase::BirthJan1},
        {&SyntheticParams::EdgeCases::union_at_min_age, CoverageCase::UnionAtMinAge},
        {&SyntheticParams::EdgeCases::partner_at_min_age, CoverageCase::UnionAtMinAge},
        {&SyntheticParams::EdgeCases::parent_gap_min, CoverageCase::ParentGapAtMin},
        {&SyntheticParams::EdgeCases::parent_gap_max, CoverageCase::ParentGapAtMax},
        {&SyntheticParams::EdgeCases::repartner_same_day, CoverageCase::RepartneringSameDay},
        {&SyntheticParams::EdgeCases::birth_on_union_start, CoverageCase::BirthOnUnionStart},
        {&SyntheticParams::EdgeCases::birth_on_partner_death, CoverageCase::BirthOnPartnerDeath},
    };
    for (const Forced& fc : cases) {
        SyntheticParams params;
        params.households = 100;
        params.edge = SyntheticParams::EdgeCases{0, 0, 0, 0, 0, 0, 0, 0, 0};
        params.children.p_twins = 0.0;
        params.edge.*fc.field = 1.0;
        const auto pop = generate_synthetic_population(rng::Seed{7}, params);
        REQUIRE(pop.has_value());
        INFO(coverage_case_name(fc.observed));
        CHECK(coverage(pop->population())[fc.observed] > 0);
    }

    SyntheticParams twins;
    twins.households = 100;
    twins.children.p_twins = 1.0;
    const auto pop = generate_synthetic_population(rng::Seed{7}, twins);
    REQUIRE(pop.has_value());
    CHECK(coverage(pop->population())[CoverageCase::Twins] > 0);
}

// --- Test lent : 10⁵ personnes vivantes, plusieurs graines ----------------------

namespace {

template <class Tables>
struct ColumnBytes;
template <class... Ts>
struct ColumnBytes<TypeList<Ts...>> {
    template <class Cols>
    struct Of;
    template <class... Cs>
    struct Of<TypeList<Cs...>> {
        static std::size_t run(const Population& pop) {
            return ((pop.size<typename Cs::table>() * sizeof(typename Cs::value_type)) + ... + std::size_t{0});
        }
    };
    static std::size_t run(const Population& pop) { return (Of<typename Ts::columns>::run(pop) + ... + std::size_t{0}); }
};

/// Octets occupés par les valeurs des colonnes (taille × sizeof), hors capacité réservée.
std::size_t column_bytes(const Population& pop) {
    return ColumnBytes<AllTables>::run(pop);
}

long peak_rss_kib() {
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_maxrss;  // Linux : kibioctets
}

double seconds_since(steady_clock::time_point t) {
    return duration<double>(steady_clock::now() - t).count();
}

}  // namespace

// [omp] : 121 blocs de génération, donc une région OpenMP (voir tests/CMakeLists.txt
// pour TSan avec GCC).
TEST_CASE("synthétique : 10⁵ personnes vivantes, plusieurs graines, valide et couverte",
          "[slow][population][omp]") {
    // 31 000 foyers d'origine donnent environ 104 000 personnes vivantes (3,36 par
    // foyer avec les paramètres par défaut) ; l'assertion le vérifie pour chaque graine.
    //
    // Couverture : avec les paramètres par défaut, chaque cas apparaît des centaines
    // à des centaines de milliers de fois. Les plus rares sont ParentGapAtMax,
    // ParentGapAtMin et BirthOnPartnerDeath : de 234 à 282 occurrences sur les
    // quatre graines (probabilité de forçage 0,02 à 0,05, appliquée aux quelque
    // 85 000 naissances quand la borne est faisable). Pour un compte de Poisson de
    // moyenne 230, P(compte nul) = e^-230 : aucune graine raisonnable n'en produit.
    // Avec les graines fixées ci-dessous, le test est de toute façon déterministe.
    SyntheticParams params;
    // 3 100 foyers sous sanitizers (support/test_scale.hpp) : les cas les plus
    // rares y apparaissent encore 4 à 10 fois par graine (moyenne de Poisson ≈ 6,
    // P(0) ≈ 0,25 %) ; avec les graines fixées, le test reste déterministe.
    params.households = slow_test_size(31'000);
    const CoverageThresholds thresholds{ValidationBounds{}, years{60}, years{20}};

    for (const std::uint32_t seed : {1U, 2U, 3U, 20201U}) {
        DYNAMIC_SECTION("graine " << seed) {
            auto t = steady_clock::now();
            const auto generated = generate_synthetic_population(rng::Seed{seed}, params);
            const double t_generate = seconds_since(t);
            REQUIRE(generated.has_value());
            const Population& pop = generated->population();

            t = steady_clock::now();
            const auto violations = validate(*generated);
            const double t_validate = seconds_since(t);
            INFO(describe(violations));
            REQUIRE(violations.empty());

            std::size_t alive = 0;
            for (const auto& death : pop.get<persons::DeathDate>()) {
                alive += death ? 0U : 1U;
            }
            REQUIRE(alive >= slow_test_size(100'000));

            t = steady_clock::now();
            const CoverageReport rep = coverage(pop, thresholds);
            const double t_coverage = seconds_since(t);

            WARN("graine " << seed << " : " << pop.size<Persons>() << " personnes dont " << alive << " vivantes, "
                           << pop.size<Households>() << " ménages, " << pop.size<Unions>() << " unions, "
                           << pop.size<Filiations>() << " filiations, " << pop.size<Episodes>() << " épisodes\n"
                           << "génération " << t_generate << " s, validate " << t_validate << " s, couverture "
                           << t_coverage << " s ; colonnes " << column_bytes(pop) / 1024 << " Kio, pic RSS "
                           << peak_rss_kib() << " Kio\n"
                           << format(rep));
            for (const CoverageCase c : kAllCoverageCases) {
                INFO(coverage_case_name(c));
                // Le référent est vivant et ses enfants mineurs vivent avec lui :
                // un orphelin sans parent n'apparaît qu'en simulation. Les départs sont tirés par
                // le rejeu (test_replay.cpp).
                const bool absent = c == CoverageCase::FullOrphanMinor || c == CoverageCase::RetirementAtMinAge ||
                                    c == CoverageCase::Retirement || c == CoverageCase::RetiredAtT0;
                CHECK((rep[c] > 0) != absent);
            }
        }
    }
}
