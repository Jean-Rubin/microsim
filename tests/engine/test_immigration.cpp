// Module NetImmigration (J5, tâche 10, engine/immigration.hpp) : volume, arrondi, qui arrive, et la suite de la
// simulation, bilans et droits compris.

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/immigration.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/validate.hpp"
#include "support/engine_support.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using Catch::Approx;

constexpr rng::Seed kSeed{20201};

/// Le même solde chaque année, par sexe et âge, pour `population` habitants à T0.
FluxMigratoires flux(double population, std::initializer_list<std::tuple<Sex, std::size_t, double>> cases) {
    FluxMigratoires::Annee a{};
    for (const auto& [s, age, n] : cases) {
        a[sex_index(s)][age] = n;
    }
    return FluxMigratoires{Year{2020}, population, {a}};
}

/// `n` femmes nées en 1980, chacune dans son ménage, au 1er janvier 2020.
Population habitantes(std::size_t n) {
    Population pop{2020y};
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = add_person(pop, add_household(pop), sys_days{1980y / March / 1}, std::nullopt, Sex::Female);
        add_episode(pop, p, sys_days{1994y / March / 1}, std::nullopt, EpisodeState::Inactivity, Cents{0});
    }
    return pop;
}

void arrivees(Population& pop, const EngineParams& params, rng::Seed graine = kSeed) {
    REQUIRE(check_params(params).has_value());
    NetImmigration{params}.run(View<NetImmigration::access>{pop}, YearContext{pop.first_unsimulated_year(), graine});
}

/// Personnes arrivées, dans l'ordre des identifiants.
std::vector<PersonId> arrivants(const Population& pop) {
    std::vector<PersonId> out;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (pop.get<persons::Arrivee>()[p]) {
            out.push_back(p);
        }
    }
    return out;
}

EngineParams avec(FluxMigratoires f) {
    EngineParams p;
    p.immigration.flux = std::move(f);
    return p;
}

Population simuler(Population pop, const EngineParams& params, Year derniere, const legislation::ContexteRg& droit,
                   bool controles) {
    const AnnualScheduler s = make_annual_scheduler(params, droit);
    const auto r = simulate(pop, s,
                            SimulationOptions{.seed = kSeed,
                                              .last_year = derniere,
                                              .validate = controles ? ValidateEachYear::Yes : ValidateEachYear::No,
                                              .audit = controles ? &droit : nullptr});
    if (!r) {
        INFO("année " << static_cast<int>(r.error().year) << " : " << describe(r.error().violations) << ", audit : "
                      << r.error().audit.size() << ", législation : " << r.error().legislation.size());
        REQUIRE(r.has_value());
    }
    return pop;
}

}  // namespace

TEST_CASE("immigration : l'arrondi garde l'espérance de chaque case, et le total", "[fast][engine][immigration]") {
    // 100 habitantes pour 1 000 : un dixième de 23, 4, 0,5 et 1 personnes, soit 2,85 par an.
    const EngineParams p =
        avec(flux(1000.0, {{Sex::Male, 30, 23.0}, {Sex::Male, 31, 4.0}, {Sex::Female, 30, 0.5}, {Sex::Female, 60, 1.0}}));
    const Population depart = habitantes(100);
    constexpr int kTirages = 4000;
    std::map<std::pair<Sex, int>, int> n;
    for (int g = 0; g < kTirages; ++g) {
        Population pop = depart;
        arrivees(pop, p, rng::Seed{static_cast<std::uint32_t>(g + 1)});
        const auto a = arrivants(pop);
        CHECK((a.size() == 2 || a.size() == 3));
        for (const PersonId q : a) {
            ++n[{pop.get<persons::Sex>()[q], 2020 - static_cast<int>(year_of(pop.get<persons::BirthDate>()[q]))}];
        }
    }
    CHECK(n.size() == 4);  // aucune autre case
    // Écart type d'une case d'espérance m : au plus √m par tirage (moins, l'arrondi étant systématique).
    const auto juste = [&](Sex s, int age, double m) {
        INFO(age << " ans, espérance " << m);
        CHECK(std::abs(n[{s, age}] / static_cast<double>(kTirages) - m) < 4.0 * std::sqrt(m / kTirages));
    };
    juste(Sex::Male, 30, 2.3);
    juste(Sex::Male, 31, 0.4);
    juste(Sex::Female, 30, 0.05);
    juste(Sex::Female, 60, 0.1);
}

TEST_CASE("immigration : aucune arrivée sans solde positif", "[fast][engine][immigration]") {
    const Population depart = habitantes(50);
    for (const EngineParams& p : {EngineParams{}, avec(flux(50.0, {})),
                                  avec(flux(50.0, {{Sex::Male, 30, -10.0}, {Sex::Female, 20, -3.0}}))}) {
        Population pop = depart;
        arrivees(pop, p);
        INFO(first_difference(depart, pop));
        CHECK(first_difference(depart, pop).empty());
    }
    // Avant T0, rien non plus.
    Population avant{2019y};
    arrivees(avant, avec(flux(50.0, {{Sex::Male, 30, 10.0}})));
    CHECK(avant.size<Persons>() == 0);
}

TEST_CASE("immigration : le facteur d'échelle est celui de T0", "[fast][engine][immigration]") {
    // Un quart des habitantes meurent en 2020, puis des arrivants s'ajoutent : 10 personnes par an quand même.
    Population pop = habitantes(100);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (p.value() % 4 == 0) {
            pop.get_mut<persons::DeathDate>()[p] = sys_days{2020y / June / 1};
        }
    }
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        pop.get_mut<episodes::End>()[e] = pop.get<persons::DeathDate>()[pop.get<episodes::Person>()[e]];
    }
    const EngineParams p = avec(flux(1000.0, {{Sex::Male, 30, 60.0}, {Sex::Female, 30, 40.0}}));
    for (std::size_t annees = 1; annees <= 5; ++annees) {
        arrivees(pop, p);
        pop.advance_year();
        CHECK(arrivants(pop).size() == 10 * annees);
    }
    INFO(describe(validate(pop)));
    CHECK(validate(pop).empty());
}

TEST_CASE("immigration : qui arrive", "[fast][engine][immigration]") {
    // 40 personnes par âge, de 1 à 80 ans, moitié de chaque sexe.
    FluxMigratoires::Annee a{};
    for (std::size_t age = 1; age <= 80; ++age) {
        a[0][age] = a[1][age] = 20.0;
    }
    const EngineParams p = avec(FluxMigratoires{2020y, 200.0, {a}});
    Population pop = habitantes(200);
    arrivees(pop, p);
    pop.advance_year();
    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());

    const Date arrivee = pop.as_of();
    const auto qui = arrivants(pop);
    REQUIRE(qui.size() == 3200);
    // Un rang de parent au foyer par arrivant, uniforme : 1 600 de part et d'autre du milieu, écart type 28.
    CHECK(std::abs(std::ranges::count_if(qui, [&](PersonId q) {
              return pop.get<persons::RangAvpf>()[q].value() < 50'000;
          }) - 1'600) < 150);
    const auto birth = pop.get<persons::BirthDate>();
    const auto episodes_de = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::array<double, 3> diplomes{};
    std::array<double, 2> actifs{}, en_emploi{};
    double adultes = 0.0;
    for (const PersonId q : qui) {
        CHECK(pop.get<persons::Arrivee>()[q] == arrivee);
        CHECK_FALSE(pop.get<persons::DateDepart>()[q].has_value());
        const int age = age_on(birth[q], arrivee);
        const auto eps = episodes_de[q];
        if (age < 14) {
            CHECK(eps.empty());
        } else {
            REQUIRE(eps.size() == 1);
            CHECK(pop.get<episodes::Start>()[eps.front()] == arrivee);
            const EpisodeState etat = pop.get<episodes::State>()[eps.front()];
            const bool emploi = etat == EpisodeState::EmploymentPrivate;
            CHECK((emploi || etat == (age >= 23 ? EpisodeState::Inactivity : EpisodeState::Studies)));
            CHECK((pop.get<episodes::Wage>()[eps.front()] > Cents{0}) == emploi);
            if (age >= 23 && age < 60) {
                const std::size_t s = sex_index(pop.get<persons::Sex>()[q]);
                actifs[s] += 1.0;
                en_emploi[s] += emploi ? 1.0 : 0.0;
            } else {
                CHECK_FALSE(emploi);
            }
        }
        if (age >= 25) {
            adultes += 1.0;
            diplomes[static_cast<std::size_t>(pop.get<persons::Diploma>()[q])] += 1.0;
        }
    }
    // 41 % des hommes et 26 % des femmes ; écart type au plus √(0,25 / 740) ≈ 1,8 point.
    CHECK(en_emploi[0] / actifs[0] == Approx(0.41).margin(0.075));
    CHECK(en_emploi[1] / actifs[1] == Approx(0.26).margin(0.075));
    // 22, 26 et 52 % ; écart type au plus √(0,25 / 2 200) ≈ 1,1 point.
    CHECK(diplomes[0] / adultes == Approx(0.22).margin(0.04));
    CHECK(diplomes[1] / adultes == Approx(0.26).margin(0.04));
    CHECK(diplomes[2] / adultes == Approx(0.52).margin(0.04));

    // Couples : entre arrivants, à l'âge permis ; part proche de celle des habitants de même âge.
    double en_couple = 0.0, attendus = 0.0, maries = 0.0, maries_attendus = 0.0;
    std::map<PersonId, PersonId> partenaire;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const PersonId x = pop.get<unions::PartnerA>()[u];
        const PersonId y = pop.get<unions::PartnerB>()[u];
        CHECK(pop.get<persons::Sex>()[x] != pop.get<persons::Sex>()[y]);
        CHECK((pop.get<persons::Arrivee>()[x] && pop.get<persons::Arrivee>()[y]));
        CHECK(pop.get<unions::Start>()[u] < arrivee);
        en_couple += 2.0;
        partenaire[x] = y;
        partenaire[y] = x;
        const auto& e = p.immigration.situation.de(pop.get<persons::Sex>()[x], age_on(birth[x], arrivee));
        maries_attendus += e.maries / e.en_couple();
        maries += pop.get<unions::MarriageDate>()[u] ? 1.0 : 0.0;
    }
    // Un tirage par union, sur 850 environ : écart type au plus √(0,25 × 850) ≈ 15.
    CHECK(maries == Approx(maries_attendus).margin(60.0));
    CHECK(maries < en_couple / 2.0);
    for (const PersonId q : qui) {
        const auto& e = p.immigration.situation.de(pop.get<persons::Sex>()[q], age_on(birth[q], arrivee));
        attendus += e.en_couple() / e.total();
    }
    // Les seuls écarts : l'aléa, et ceux qui restent sans partenaire dans la liste la plus longue.
    CHECK(en_couple == Approx(attendus).epsilon(0.06));

    // Mineurs : tous ont une mère arrivée avec eux, dans son ménage ; deux parents si elle vit en couple.
    std::map<PersonId, std::vector<PersonId>> parents;
    int deux_parents = 0;
    for (const FiliationId f : pop.table<Filiations>().row_ids()) {
        parents[pop.get<filiations::Child>()[f]].push_back(pop.get<filiations::Parent>()[f]);
    }
    for (const PersonId q : qui) {
        if (age_on(birth[q], arrivee) < 18) {
            REQUIRE(parents.contains(q));
            const PersonId mere = parents[q].front();
            CHECK(pop.get<persons::Sex>()[mere] == Sex::Female);
            CHECK(pop.get<persons::Household>()[mere] == pop.get<persons::Household>()[q]);
            // Le partenaire de la mère est l'autre parent, si son âge le permet.
            const auto pere = partenaire.find(mere);
            const ValidationBounds b;
            const bool possible = pere != partenaire.end() &&
                                  add_years(birth[pere->second], b.min_parent_gap) <= birth[q] &&
                                  birth[q] <= add_years(birth[pere->second], b.max_parent_gap);
            REQUIRE(parents[q].size() == (possible ? 2u : 1u));
            if (possible) {
                CHECK(parents[q].back() == pere->second);
                deux_parents += 1;
            }
        } else {
            CHECK_FALSE(parents.contains(q));
        }
    }
    CHECK(deux_parents > 100);
}

TEST_CASE("immigration : couples d'âges voisins quand un sexe domine", "[fast][engine][immigration]") {
    // Quatre hommes pour une femme, de 30 à 49 ans : appariées dans l'ordre des âges sans tenir compte des
    // effectifs, les femmes de 49 ans auraient des partenaires de 35 ans.
    FluxMigratoires::Annee a{};
    for (std::size_t age = 30; age < 50; ++age) {
        a[0][age] = 40.0;
        a[1][age] = 10.0;
    }
    Population pop = habitantes(200);
    arrivees(pop, avec(FluxMigratoires{2020y, 200.0, {a}}));
    pop.advance_year();
    REQUIRE(pop.size<Unions>() > 100);
    const auto birth = pop.get<persons::BirthDate>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const auto ecart = birth[pop.get<unions::PartnerA>()[u]] - birth[pop.get<unions::PartnerB>()[u]];
        // Même quantile de deux lois presque semblables sur vingt ans : quelques années d'écart au plus.
        CHECK(std::chrono::abs(ecart) < days{5 * 365});
    }
}

TEST_CASE("immigration : un mineur ne vit jamais seul s'il y a des adultes", "[fast][engine][immigration]") {
    // Sans adulte parmi les arrivants : chez un habitant de 25 à 54 ans, sans filiation.
    const EngineParams p = avec(flux(20.0, {{Sex::Male, 10, 3.0}, {Sex::Female, 16, 2.0}}));
    Population pop = habitantes(20);
    arrivees(pop, p);
    pop.advance_year();
    CHECK(validate(pop).empty());
    const auto qui = arrivants(pop);
    REQUIRE(qui.size() == 5);
    CHECK(pop.size<Filiations>() == 0);
    CHECK(pop.size<Households>() == 20);
    for (const PersonId q : qui) {
        CHECK(pop.get<persons::Household>()[q].value() < 20);
    }
    // Un père seul arrive avec eux : ils sont ses enfants.
    const EngineParams avec_pere =
        avec(flux(20.0, {{Sex::Male, 10, 3.0}, {Sex::Female, 16, 2.0}, {Sex::Male, 40, 1.0}}));
    Population autre = habitantes(20);
    arrivees(autre, avec_pere);
    autre.advance_year();
    CHECK(validate(autre).empty());
    CHECK(autre.size<Filiations>() == 5);
    CHECK(autre.size<Households>() == 21);
    // Aucun adulte nulle part : un ménage à lui, faute de mieux.
    Population vide{2020y};
    add_person(vide, add_household(vide), sys_days{2015y / March / 1});
    arrivees(vide, avec(flux(1.0, {{Sex::Male, 10, 1.0}})));
    vide.advance_year();
    CHECK(vide.size<Households>() == 2);
}

TEST_CASE("immigration : effectifs des tables annuelles", "[fast][engine][immigration]") {
    // Arrivés au 1er janvier 2021 : dans les vivants de la fin de 2020, pas dans ceux de son début.
    Population pop = habitantes(10);
    const EngineParams p = avec(flux(10.0, {{Sex::Male, 30, 3.0}, {Sex::Female, 5, 1.0}}));
    output::YearlyTables t{output::RunKeys{.scenario = "essai"}, false};
    t.before_year(pop);
    arrivees(pop, p);
    t.add_year(pop, 2020y);
    pop.advance_year();
    t.before_year(pop);
    t.add_year(pop, 2021y);
    std::map<std::pair<std::string, int>, std::int64_t> n;
    const auto& tableau = t.aggregates();
    const auto colonne = [&](std::string_view nom) -> const output::ColumnData& {
        for (const auto& c : tableau.columns) {
            if (c.name == nom) {
                return c;
            }
        }
        FAIL("colonne absente");
        return tableau.columns.front();
    };
    const auto& annee = std::get<output::Int32Data>(colonne("year").values).v;
    for (const std::string nom : {"alive_start", "births", "arrivals", "deaths", "alive_end"}) {
        const auto& x = std::get<output::Int64Data>(colonne(nom).values).v;
        for (std::size_t i = 0; i < x.size(); ++i) {
            n[{nom, annee[i]}] += x[i];
        }
    }
    CHECK(n[{"alive_start", 2020}] == 10);
    CHECK(n[{"arrivals", 2020}] == 4);
    CHECK(n[{"births", 2020}] == 0);
    CHECK(n[{"alive_end", 2020}] == 14);
    CHECK(n[{"alive_start", 2021}] == 14);
    CHECK(n[{"arrivals", 2021}] == 0);
}

TEST_CASE("immigration : invariants et audit de chaque année, 1 et 4 threads, réforme comprise",
          "[fast][long][engine][immigration][omp]") {
    // Volume multiplié par vingt : quelques centaines de personnes en tout, donc des arrivants à tous les âges.
    EngineParams p = parametres_avec_immigration();
    p.immigration.flux = [&] {
        FluxMigratoires::Annee a = p.immigration.flux.de(2030y);
        for (auto& par_age : a) {
            for (std::size_t age = 1; age <= 85; ++age) {
                par_age[age] = 20.0 * par_age[age] + 5'000.0;
            }
        }
        return FluxMigratoires{2020y, p.immigration.flux.population_t0(), {a}};
    }();
    const legislation::ContexteRg& droit = reference_legislation();
    const Population depart = replayed_population(kSeed, 250, p);
    const int avant = omp_get_max_threads();
    omp_set_num_threads(4);
    const Population quatre = simuler(depart, p, 2032y, droit, true);
    omp_set_num_threads(1);
    const Population un = simuler(depart, p, 2032y, droit, false);
    omp_set_num_threads(avant);
    INFO(first_difference(un, quatre));
    CHECK(first_difference(un, quatre).empty());

    // Des arrivants travaillent, partent, et des plus âgés partent sans aucun trimestre.
    const auto qui = arrivants(quatre);
    REQUIRE(qui.size() > 200);
    std::vector<unsigned char> droits(quatre.size<Persons>(), 0);
    for (const DroitsRgId d : quatre.table<DroitsRg>().row_ids()) {
        const PersonId q = quatre.get<droits_rg::Person>()[d];
        // Aucun droit d'une année antérieure à l'arrivée.
        if (const auto a = quatre.get<persons::Arrivee>()[q]) {
            CHECK(quatre.get<droits_rg::Year>()[d] >= year_of(*a));
        }
        if (quatre.get<droits_rg::TrimestresCotises>()[d] > Trimestres{0}) {
            droits[q.value()] = 1;
        }
    }
    std::size_t avec_droits = 0, partis_sans_droit = 0, avec_enfant_ne_ici = 0;
    for (const PersonId q : qui) {
        const auto depart_q = quatre.get<persons::DateDepart>()[q];
        avec_droits += droits[q.value()];
        partis_sans_droit += depart_q && droits[q.value()] == 0 ? 1U : 0U;
        if (depart_q) {
            CHECK(*depart_q >= *quatre.get<persons::Arrivee>()[q]);
        }
    }
    for (const FiliationId f : quatre.table<Filiations>().row_ids()) {
        const PersonId enfant = quatre.get<filiations::Child>()[f];
        avec_enfant_ne_ici += quatre.get<persons::Arrivee>()[quatre.get<filiations::Parent>()[f]] &&
                                      !quatre.get<persons::Arrivee>()[enfant]
                                  ? 1U
                                  : 0U;
    }
    CHECK(avec_droits > 30);
    CHECK(partis_sans_droit > 10);
    CHECK(avec_enfant_ne_ici > 0);

    // Une réforme ne change pas les arrivants, ni leur identifiant.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    reforme.decalage_aod_nes_a_partir_du = sys_days{1960y / January / 1};
    const TestLegislation reformee{reforme};
    const Population contre = simuler(depart, p, 2032y, reformee.context(), false);
    REQUIRE(contre.size<Persons>() == quatre.size<Persons>());
    CHECK(arrivants(contre) == qui);
    CHECK(first_difference(contre, quatre) != "");  // la réforme a bien un effet
    for (const PersonId q : qui) {
        CHECK(contre.get<persons::BirthDate>()[q] == quatre.get<persons::BirthDate>()[q]);
        CHECK(contre.get<persons::Sex>()[q] == quatre.get<persons::Sex>()[q]);
        CHECK(contre.get<persons::Diploma>()[q] == quatre.get<persons::Diploma>()[q]);
        CHECK(contre.get<persons::Household>()[q] == quatre.get<persons::Household>()[q]);
        CHECK(contre.get<persons::EffetSalaire>()[q] == quatre.get<persons::EffetSalaire>()[q]);
    }
}
