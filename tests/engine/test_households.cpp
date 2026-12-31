// Ménages et éducation des enfants (J2, tâche 5, engine/households.hpp), et
// fécondité selon la vie en couple (engine/births.hpp).
//
// Les cas construits à la main inscrivent les événements de 2020 dans les tables,
// puis appellent le module seul : l'ordre des dates est alors sous contrôle. La
// boucle complète est couverte par test_simulate.cpp (validate chaque année).

#include "microsim/calendar.hpp"
#include "microsim/engine/births.hpp"
#include "microsim/engine/households.hpp"
#include "microsim/engine/matching.hpp"
#include "microsim/engine/matrimonial.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"
#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using enum UnionEndReason;

constexpr rng::Seed kSeed{20201};

constexpr Date day2020(unsigned m, unsigned d) {
    return sys_days{2020y / month{m} / day{d}};
}

/// Aucun départ d'enfant, sauf demande contraire.
EngineParams at_home_params(double custody_mother = 1.0, double raised_by_ex = 1.0) {
    EngineParams p;
    p.households.leave_home_age = {years{120}, years{120}};
    p.households.p_custody_mother = custody_mother;
    p.households.p_raised_by_ex = raised_by_ex;
    return p;
}

template <class Module>
void run_module(Population& pop, const EngineParams& params) {
    REQUIRE(check_params(params).has_value());
    Module{params}.run(View<typename Module::access>{pop}, YearContext{pop.first_unsimulated_year(), kSeed});
}

/// Exécute le module sur 2020, puis contrôle toute la population au 1er janvier 2021.
void run(Population& pop, const EngineParams& params = at_home_params()) {
    run_module<HouseholdDynamics>(pop, params);
    pop.advance_year();
    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());
}

/// Population de 2020 en construction : adultes nés en 1980, enfants par année de naissance.
struct Fixture {
    Population pop{2020y};

    HouseholdId home() { return add_household(pop); }
    PersonId man(HouseholdId h, std::optional<Date> death = {}) {
        return add_person(pop, h, sys_days{1980y / March / 1}, death, Sex::Male);
    }
    PersonId woman(HouseholdId h, std::optional<Date> death = {}) {
        return add_person(pop, h, sys_days{1980y / March / 1}, death, Sex::Female);
    }
    PersonId child(HouseholdId h, int year, std::initializer_list<PersonId> parents) {
        return child_on(h, sys_days{Year{year} / March / 1}, parents);
    }
    PersonId child_on(HouseholdId h, Date birth, std::initializer_list<PersonId> parents) {
        const PersonId c = add_person(pop, h, birth);
        for (const PersonId p : parents) {
            add_filiation(pop, p, c);
        }
        return c;
    }
    [[nodiscard]] HouseholdId of(PersonId p) const { return pop.get<persons::Household>()[p]; }
    [[nodiscard]] Upbringing raised(PersonId parent, PersonId c) const {
        for (const FiliationId f : pop.table<Filiations>().row_ids()) {
            if (pop.get<filiations::Parent>()[f] == parent && pop.get<filiations::Child>()[f] == c) {
                return pop.get<filiations::Upbringing>()[f];
            }
        }
        FAIL("filiation absente");
        return Upbringing::Raised;
    }
};

const Date kUnion = sys_days{2005y / June / 1};

}  // namespace

TEST_CASE("ménages : mise en couple, chacun vient avec sa descendance du même ménage", "[fast][engine][households]") {
    Fixture x;
    // A : séparé de X, deux enfants chez lui (mineur, majeur), un chez X.
    const HouseholdId ha = x.home();
    const PersonId a = x.man(ha);
    const PersonId ex = x.woman(x.home());
    add_union(x.pop, a, ex, kUnion, sys_days{2015y / June / 1}, Separation);
    const PersonId young = x.child(ha, 2010, {a, ex});
    const PersonId grown = x.child(ha, 1999, {a});
    const PersonId away = x.child(x.of(ex), 2008, {a, ex});
    const PersonId late = add_person(x.pop, ha, sys_days{2009y / May / 1}, sys_days{2012y / May / 1});
    add_filiation(x.pop, a, late);
    // B vit chez sa mère, avec son bébé et son frère.
    const HouseholdId hm = x.home();
    const PersonId mother = add_person(x.pop, hm, sys_days{1955y / March / 1});
    const PersonId b = x.woman(hm);
    const PersonId brother = x.child(hm, 1990, {mother});
    add_filiation(x.pop, mother, b);
    const PersonId baby = x.child(hm, 2018, {b});
    add_union(x.pop, b, a, day2020(5, 1), std::nullopt, Ongoing);

    run(x.pop);
    const HouseholdId h = x.of(a);
    CHECK(h != ha);
    CHECK(h != hm);
    for (const PersonId p : {b, young, grown, baby}) {
        CHECK(x.of(p) == h);
    }
    CHECK(x.of(away) == x.of(ex));
    CHECK(x.of(mother) == hm);
    CHECK(x.of(brother) == hm);
    CHECK(x.of(late) == ha);  // un décédé garde son dernier ménage
}

TEST_CASE("ménages : séparation, garde et éducation par l'ex-parent", "[fast][engine][households]") {
    struct Family {
        Fixture x;
        HouseholdId home;
        PersonId father, mother, minor, grown, his, hers;
    };
    const auto make = [] {
        Family f{};
        f.home = f.x.home();
        f.father = f.x.man(f.home);
        f.mother = f.x.woman(f.home);
        f.minor = f.x.child(f.home, 2010, {f.father, f.mother});
        f.grown = f.x.child(f.home, 2000, {f.mother, f.father});
        f.his = f.x.child(f.home, 2003, {f.father});
        f.hers = f.x.child(f.home, 2004, {f.mother});
        add_union(f.x.pop, f.father, f.mother, kUnion, day2020(4, 1), Separation);
        return f;
    };

    Family f = make();
    run(f.x.pop, at_home_params(1.0, 0.0));
    CHECK(f.x.of(f.mother) == f.home);
    CHECK(f.x.of(f.minor) == f.home);
    CHECK(f.x.of(f.grown) == f.home);
    CHECK(f.x.of(f.hers) == f.home);
    CHECK(f.x.of(f.father) != f.home);
    CHECK(f.x.of(f.his) == f.x.of(f.father));
    CHECK(f.x.raised(f.father, f.minor) == Upbringing::NotRaised);
    CHECK(f.x.raised(f.mother, f.minor) == Upbringing::Raised);
    CHECK(f.x.raised(f.father, f.grown) == Upbringing::Raised);  // majeur : déjà élevé
    CHECK(f.x.raised(f.father, f.his) == Upbringing::Raised);

    f = make();
    run(f.x.pop, at_home_params(0.0, 1.0));
    CHECK(f.x.of(f.father) == f.home);
    CHECK(f.x.of(f.minor) == f.home);
    CHECK(f.x.of(f.his) == f.home);
    CHECK(f.x.of(f.mother) != f.home);
    CHECK(f.x.of(f.hers) == f.x.of(f.mother));
    CHECK(f.x.raised(f.mother, f.minor) == Upbringing::Raised);

    // Parts : garde par la mère 80 %, élevé par l'ex-parent 50 % ; couple de même
    // sexe à parts égales. Écart admis : 5 écarts-types.
    constexpr std::uint32_t n = 4'000;
    Fixture many;
    for (std::uint32_t i = 0; i < n; ++i) {
        const HouseholdId h = many.home();
        const PersonId p = many.man(h);
        const PersonId q = i % 2 == 0 ? many.woman(h) : many.man(h);
        many.child(h, 2012, {p, q});
        add_union(many.pop, p, q, kUnion, day2020(4, 1), Separation);
    }
    run(many.pop, at_home_params(0.8, 0.5));
    std::array<double, 2> second_keeps{};  // la mère ; le second homme
    double raised = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        second_keeps[i % 2] += many.of(PersonId{3 * i + 1}) == HouseholdId{i} ? 1.0 : 0.0;
        CHECK(many.of(PersonId{3 * i + 2}) == HouseholdId{i});
        // Filiations dans l'ordre des ajouts : 2i et 2i + 1 pour le couple i.
        const auto up = many.pop.get<filiations::Upbringing>();
        raised += up[FiliationId{2 * i}] == Upbringing::Raised && up[FiliationId{2 * i + 1}] == Upbringing::Raised
                      ? 1.0
                      : 0.0;
    }
    const auto near = [](double count, double trials, double p) {
        return std::abs(count - trials * p) < 5.0 * std::sqrt(trials * p * (1.0 - p));
    };
    INFO("garde : mère " << second_keeps[0] << ", second homme " << second_keeps[1] << " sur " << n / 2
                         << " ; élevés par les deux " << raised << " sur " << n);
    CHECK(near(second_keeps[0], n / 2.0, 0.8));
    CHECK(near(second_keeps[1], n / 2.0, 0.5));
    CHECK(near(raised, n, 0.5));
}

TEST_CASE("ménages : orphelins, décès des deux parents la même année", "[fast][engine][households]") {
    // Mère gardienne et père séparés depuis 2015 ; un beau-père chez la mère.
    struct Family {
        Fixture x;
        HouseholdId hm, hf;
        PersonId mother, father, step, minor, grown, half;
    };
    const auto make = [](std::optional<Date> mother_death, std::optional<Date> father_death) {
        Family f{};
        f.hm = f.x.home();
        f.hf = f.x.home();
        f.mother = f.x.woman(f.hm, mother_death);
        f.father = f.x.man(f.hf, father_death);
        f.step = f.x.man(f.hm);
        f.minor = f.x.child(f.hm, 2006, {f.mother, f.father});
        f.grown = f.x.child(f.hm, 2001, {f.mother, f.father});
        f.half = f.x.child(f.hm, 2017, {f.mother, f.step});
        for (const FiliationId r : f.x.pop.table<Filiations>().row_ids()) {
            if (f.x.pop.get<filiations::Parent>()[r] == f.father) {
                f.x.pop.get_mut<filiations::Upbringing>()[r] = Upbringing::NotRaised;
            }
        }
        add_union(f.x.pop, f.mother, f.father, sys_days{2000y / June / 1}, sys_days{2015y / June / 1}, Separation);
        add_union(f.x.pop, f.mother, f.step, sys_days{2016y / June / 1}, mother_death,
                  mother_death ? Widowhood : Ongoing);
        return f;
    };

    // La mère meurt : le mineur rejoint son père, qui l'élève désormais ; l'aîné,
    // majeur, et le demi-frère restent chez le beau-père.
    Family f = make(day2020(3, 10), {});
    run(f.x.pop);
    CHECK(f.x.of(f.minor) == f.hf);
    CHECK(f.x.raised(f.father, f.minor) == Upbringing::Raised);
    CHECK(f.x.of(f.grown) == f.hm);
    CHECK(f.x.raised(f.father, f.grown) == Upbringing::NotRaised);
    CHECK(f.x.of(f.half) == f.hm);

    // Les deux meurent : selon l'ordre des dates, l'enfant passe chez son père avant
    // de le perdre, ou reste chez sa mère.
    f = make(day2020(3, 10), day2020(9, 1));
    run(f.x.pop);
    CHECK(f.x.of(f.minor) == f.hf);
    f = make(day2020(9, 1), day2020(3, 10));
    run(f.x.pop);
    CHECK(f.x.of(f.minor) == f.hm);
    CHECK(f.x.raised(f.father, f.minor) == Upbringing::NotRaised);
    f = make(day2020(3, 10), day2020(3, 10));
    run(f.x.pop);
    CHECK(f.x.of(f.minor) == f.hm);

    // Le père, non gardien, meurt : rien ne bouge.
    f = make({}, day2020(3, 10));
    run(f.x.pop);
    CHECK(f.x.of(f.minor) == f.hm);

    // 18 ans le 1er mars : majeur si le décès suit, mineur s'il précède ; son bébé le suit.
    for (const bool before : {true, false}) {
        Fixture x;
        const HouseholdId hm = x.home();
        const HouseholdId hf = x.home();
        const PersonId mother = x.woman(hm, before ? day2020(2, 28) : day2020(3, 1));
        const PersonId father = x.man(hf);
        const PersonId teen = x.child(hm, 2002, {mother, father});
        const PersonId baby = x.child(hm, 2019, {teen});
        run(x.pop);
        CHECK(x.of(teen) == (before ? hf : hm));
        CHECK(x.of(baby) == x.of(teen));
    }
}

TEST_CASE("ménages : l'éducation ne change plus à partir de 55 ans", "[fast][engine][households]") {
    // Le père a 55 ans le 1er juin 2020 ; l'événement tombe la veille ou le jour même.
    for (const bool before : {true, false}) {
        const Date d = before ? day2020(5, 31) : day2020(6, 1);
        const Date birth = sys_days{1965y / June / 1};
        {
            // Séparation : l'ex-parent n'élève pas l'enfant, sauf si la valeur est acquise.
            Fixture x;
            const HouseholdId h = x.home();
            const PersonId mother = x.woman(h);
            const PersonId father = add_person(x.pop, h, birth, {}, Sex::Male);
            const PersonId c = x.child(h, 2010, {mother, father});
            add_union(x.pop, mother, father, kUnion, d, Separation);
            run(x.pop, at_home_params(1.0, 0.0));
            CHECK(x.of(c) == x.of(mother));
            CHECK(x.of(father) != x.of(mother));
            CHECK(x.raised(father, c) == (before ? Upbringing::NotRaised : Upbringing::Raised));
        }
        {
            // Décès de la mère : l'enfant rejoint son père dans les deux cas.
            Fixture x;
            const HouseholdId hm = x.home();
            const HouseholdId hf = x.home();
            const PersonId mother = x.woman(hm, d);
            const PersonId father = add_person(x.pop, hf, birth, {}, Sex::Male);
            const PersonId c = x.child(hm, 2010, {mother, father});
            x.pop.get_mut<filiations::Upbringing>()[FiliationId{1}] = Upbringing::NotRaised;
            add_union(x.pop, mother, father, kUnion, sys_days{2015y / June / 1}, Separation);
            run(x.pop);
            CHECK(x.of(c) == hf);
            CHECK(x.raised(father, c) == (before ? Upbringing::Raised : Upbringing::NotRaised));
        }
    }
}

TEST_CASE("ménages : plusieurs événements dans l'année, par ordre de date", "[fast][engine][households]") {
    // Séparation en mars, nouvelle union de la mère en juin. Enfants nés en février
    // (commun : la garde le concerne), en avril (chez sa mère) et en août (nouveau couple).
    for (const bool mother_keeps : {true, false}) {
        Fixture x;
        const HouseholdId h = x.home();
        const PersonId father = x.man(h);
        const PersonId mother = x.woman(h);
        const PersonId other = x.man(x.home());
        add_union(x.pop, father, mother, kUnion, day2020(3, 1), Separation);
        add_union(x.pop, other, mother, day2020(6, 1), std::nullopt, Ongoing);
        const PersonId feb = x.child_on(h, day2020(2, 1), {mother, father});
        const PersonId apr = x.child_on(h, day2020(4, 1), {mother});
        const PersonId aug = x.child_on(h, day2020(8, 1), {mother, other});
        run(x.pop, at_home_params(mother_keeps ? 1.0 : 0.0));
        CHECK(x.of(father) != x.of(mother));
        CHECK(x.of(other) == x.of(mother));
        CHECK(x.of(feb) == x.of(mother_keeps ? mother : father));
        CHECK(x.of(apr) == x.of(mother));
        CHECK(x.of(aug) == x.of(mother));
    }

    // Union formée en mai et close en août par le décès de l'un : ménage commun,
    // que le décédé garde ; son fils, qui a une mère vivante, la rejoint.
    Fixture x;
    const HouseholdId hd = x.home();
    const PersonId dead = x.man(hd, day2020(8, 1));
    const PersonId widow = x.woman(x.home());
    const PersonId first = x.woman(x.home());
    const PersonId son = x.child(hd, 2012, {dead, first});
    add_union(x.pop, dead, widow, day2020(5, 1), day2020(8, 1), Widowhood);
    run(x.pop);
    CHECK(x.of(dead) == x.of(widow));
    CHECK(x.of(dead) != hd);
    CHECK(x.of(son) == x.of(first));

    // Même jour : naissance puis séparation ; l'enfant est commun.
    Fixture y;
    const HouseholdId h = y.home();
    const PersonId father = y.man(h);
    const PersonId mother = y.woman(h);
    add_union(y.pop, father, mother, kUnion, day2020(3, 1), Separation);
    const PersonId born = y.child_on(h, day2020(3, 1), {mother, father});
    run(y.pop, at_home_params(0.0, 0.0));
    CHECK(y.of(born) == y.of(father));
    CHECK(y.raised(mother, born) == Upbringing::NotRaised);
}

TEST_CASE("ménages : âge de départ uniforme entre 18 et 28 ans, comme le générateur", "[fast][engine][households]") {
    // 11 000 enfants de 17 ans chez leur mère, nés tous les jours de 2002. Le
    // module seul, de 2020 à 2031.
    constexpr std::uint32_t n = 11'000;
    Fixture x;
    for (std::uint32_t i = 0; i < n; ++i) {
        const HouseholdId h = x.home();
        const PersonId mother = add_person(x.pop, h, sys_days{1975y / March / 1});
        x.child_on(h, sys_days{2002y / January / 2} + days{static_cast<int>(i % 364)}, {mother});
    }
    const EngineParams params;
    std::array<double, 11> left{};
    std::vector<bool> gone(n, false);
    for (Year y = 2020y; y <= 2031y; y += years{1}) {
        run_module<HouseholdDynamics>(x.pop, params);
        x.pop.advance_year();
        for (std::uint32_t i = 0; i < n; ++i) {
            const bool away = x.of(PersonId{2 * i}) != x.of(PersonId{2 * i + 1});
            CHECK(!(gone[i] && !away));
            if (away && !gone[i]) {
                gone[i] = true;
                const auto age = static_cast<std::size_t>(static_cast<int>(y) - 2002);
                REQUIRE(age >= 18);
                REQUIRE(age <= 28);
                left[age - 18] += 1.0;
            }
        }
    }
    double chi2 = 0.0;
    double total = 0.0;
    for (const double k : left) {
        const double expected = n / 11.0;
        chi2 += (k - expected) * (k - expected) / expected;
        total += k;
    }
    INFO("χ² = " << chi2 << " (10 degrés de liberté)");
    CHECK(total == n);     // tous partis à 28 ans
    CHECK(chi2 < 29.6);    // p = 0,001

    // Un orphelin majeur part aussi du ménage de ses parents décédés, et une mère de
    // 18 ans emmène son enfant. Personne ne quitte un ménage qui n'est pas celui de ses parents.
    Fixture z;
    const HouseholdId h = z.home();
    const PersonId dead = z.woman(h, sys_days{2018y / June / 1});
    const PersonId orphan = z.child(h, 2001, {dead});
    const PersonId baby = z.child(h, 2019, {orphan});
    const HouseholdId hs = z.home();
    const PersonId single = z.woman(hs);
    EngineParams now;
    now.households.leave_home_age = {years{18}, years{18}};
    run(z.pop, now);
    CHECK(z.of(orphan) != h);
    CHECK(z.of(baby) == z.of(orphan));
    CHECK(z.of(dead) == h);
    CHECK(z.of(single) == hs);
}

TEST_CASE("ménages : invariants sur des populations quelconques, risques élevés", "[fast][engine][households]") {
    // Toute la vie des familles, quatre années de suite, avec des risques qui
    // multiplient les événements d'une même année.
    EngineParams p;
    p.mortality.gompertz_a = {4e-3, 3e-3};
    p.fertility.annual_rate = 0.5;
    p.unions.separation_annual_rates = {0.5, 0.5, 0.5, 0.5};
    p.unions.marriage_annual_rates.fill(0.5);
    for (auto& row : p.matching.entry_annual_rates) {
        row.fill(2.0);
    }
    REQUIRE(check_params(p).has_value());
    std::size_t blended = 0;
    std::size_t orphans = 0;
    std::size_t moves = 0;
    const bool ok = rc::check("couples et mineurs restent bien logés", [&] {
        Population pop = *gen_valid_population();
        const rng::Seed seed{*rc::gen::arbitrary<std::uint32_t>()};
        const std::size_t households = pop.size<Households>();
        for (int k = 0; k < 4; ++k) {
            const YearContext yc{pop.first_unsimulated_year(), seed};
            Transitions{p}.run(View<Transitions::access>{pop}, yc);
            MarcheMatrimonial{p}.run(View<MarcheMatrimonial::access>{pop}, yc);
            PartnerMatching{p}.run(View<PartnerMatching::access>{pop}, yc);
            Births{p}.run(View<Births::access>{pop}, yc);
            HouseholdDynamics{p}.run(View<HouseholdDynamics::access>{pop}, yc);
            pop.advance_year();
            const auto violations = validate(pop);
            if (!violations.empty()) {
                RC_FAIL("année " + std::to_string(k) + " : " + describe(violations));
            }
        }
        const CoverageReport rep = coverage(pop);
        blended += rep[CoverageCase::BlendedFamily];
        orphans += rep[CoverageCase::FullOrphanMinor];
        moves += pop.size<Households>() - households;
    });
    REQUIRE(ok);
    CHECK(blended > 0);
    CHECK(orphans > 0);
    CHECK(moves > 0);
}

// --- Fécondité selon la vie en couple ----------------------------------------------

TEST_CASE("fécondité : risque selon la vie en couple, coupé aux dates des unions", "[fast][engine][households]") {
    // Risque nul hors couple, certain le premier jour en couple.
    EngineParams p;
    p.fertility.annual_rate = 1e9;
    p.fertility.in_union_multiplier = 1.0;
    p.fertility.single_multiplier = 0.0;
    p.fertility.min_gap = days{400};
    p.fertility.p_twins = 0.0;
    struct Spell {
        Date start;
        std::optional<Date> end;
    };
    const auto first_birth = [&](std::initializer_list<Spell> spells) -> std::optional<Date> {
        Fixture x;
        const PersonId w = x.woman(x.home());
        for (const Spell& s : spells) {
            const PersonId m = x.man(x.home());
            add_union(x.pop, w, m, s.start, s.end, s.end ? Separation : Ongoing);
        }
        const std::size_t before = x.pop.size<Persons>();
        run_module<Births>(x.pop, p);
        if (x.pop.size<Persons>() == before) {
            return std::nullopt;
        }
        return x.pop.get<persons::BirthDate>()[PersonId{static_cast<std::uint32_t>(before)}];
    };
    CHECK_FALSE(first_birth({}));
    CHECK_FALSE(first_birth({{kUnion, sys_days{2015y / June / 1}}}));
    CHECK_FALSE(first_birth({{kUnion, day2020(1, 1)}}));  // finie le 1er janvier : plus d'exposition
    CHECK(first_birth({{kUnion, std::nullopt}}) == day2020(1, 2));
    CHECK(first_birth({{kUnion, day2020(5, 1)}}) == day2020(1, 2));
    CHECK(first_birth({{day2020(6, 1), std::nullopt}}) == day2020(6, 2));
    p.fertility.in_union_multiplier = 0.0;
    p.fertility.single_multiplier = 1.0;
    CHECK_FALSE(first_birth({{kUnion, std::nullopt}}));
    CHECK(first_birth({{kUnion, day2020(5, 1)}}) == day2020(5, 2));
    CHECK(first_birth({{kUnion, day2020(5, 1)}, {day2020(5, 1), std::nullopt}}) == std::nullopt);
    CHECK(first_birth({{day2020(6, 1), std::nullopt}}) == day2020(1, 2));

}

TEST_CASE("fécondité : niveaux par défaut, en couple et hors couple", "[fast][engine][households][omp]") {
    // 3 000 femmes de 39 ans en couple, 3 000 seules (au-dessus du seuil de
    // parallélisme de Births, d'où [omp]).
    EngineParams d;
    d.fertility.p_twins = 0.0;
    Fixture x;
    constexpr std::uint32_t n = 3'000;
    for (std::uint32_t i = 0; i < n; ++i) {
        const HouseholdId h = x.home();
        const PersonId w = x.woman(h);
        add_union(x.pop, w, x.man(h), kUnion, std::nullopt, Ongoing);
        x.woman(x.home());
    }
    run_module<Births>(x.pop, d);
    const auto parents_of = group_by<filiations::Child>(x.pop.table<Filiations>(), x.pop.size<Persons>());
    double couple = 0.0;
    double alone = 0.0;
    for (std::size_t c = 3 * std::size_t{n}; c < x.pop.size<Persons>(); ++c) {
        (parents_of[PersonId{static_cast<std::uint32_t>(c)}].size() == 2 ? couple : alone) += 1.0;
    }
    const auto expected = [&](double multiplier) { return n * (1.0 - std::exp(-d.fertility.annual_rate * multiplier)); };
    INFO("naissances : en couple " << couple << " (attendu " << expected(1.6) << "), seules " << alone << " (attendu "
                                   << expected(0.3) << ")");
    CHECK(std::abs(couple - expected(1.6)) < 5.0 * std::sqrt(expected(1.6)));
    CHECK(std::abs(alone - expected(0.3)) < 5.0 * std::sqrt(expected(0.3)));
}

TEST_CASE("fécondité : le nombre d'enfants déjà nés change le risque d'une mère", "[fast][long][engine][households]") {
    // Avec les taux de l'Insee : 1 500 femmes de 39 ans sans enfant et 1 500 mères de trois enfants, seules.
    // Risque multiplié par 20 : assez de naissances pour comparer.
    EngineParams p = parametres_de_reference();
    p.fertility.single_multiplier *= 20.0;
    Fixture x;
    constexpr std::uint32_t n = 1'500;
    std::vector<PersonId> femmes;
    for (std::uint32_t i = 0; i < 2 * n; ++i) {
        const HouseholdId h = x.home();
        femmes.push_back(x.woman(h));
        for (int k = 0; i >= n && k < 3; ++k) {
            const PersonId c = add_person(x.pop, h, day2020(1, 1) - days{365 * (3 + 2 * k)});
            add_filiation(x.pop, femmes.back(), c, Upbringing::Raised);
        }
    }
    const std::size_t avant = x.pop.size<Persons>();
    run_module<Births>(x.pop, p);
    double sans = 0.0, trois = 0.0;
    for (const FiliationId f : x.pop.table<Filiations>().row_ids()) {
        if (x.pop.get<filiations::Child>()[f].value() >= avant) {
            const auto i = static_cast<std::uint32_t>(std::ranges::find(femmes, x.pop.get<filiations::Parent>()[f]) - femmes.begin());
            (i < n ? sans : trois) += 1.0;
        }
    }
    // Rapport des multiplicateurs : 1,6 / 0,45 = 3,6 ; un peu moins, le risque saturant.
    INFO("naissances : " << sans << " et " << trois);
    REQUIRE(trois > 50);
    CHECK(sans / trois > 2.4);
    CHECK(sans / trois < 4.6);
}
