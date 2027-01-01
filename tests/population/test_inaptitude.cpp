// État d'inaptitude : tirage, début, et effet sur les risques de carrière (J5, tâche 13 ter ; EAD-006).

#include "microsim/engine/transition_params.hpp"
#include "microsim/population/carriere.hpp"
#include "microsim/population/inaptitude.hpp"

#include "support/engine_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>

using namespace microsim;
using namespace std::chrono_literals;

namespace {

constexpr Date kNaissance{std::chrono::sys_days{1962y / 7 / 14}};
constexpr std::array<double, 3> kPoids{0.264, 0.480, 0.256};

[[nodiscard]] InaptitudeParams simples() {
    InaptitudeParams p;
    p.diplome = {1.0, 1.0, 1.0};
    p.inaptes.part = {0.10, 0.20};
    p.ex_invalides.part = {0.05, 0.10};
    p.inaptes.ages = {45, 50, 58};
    p.inaptes.part_avant = 0.5;
    return p;
}

}  // namespace

TEST_CASE("Inaptitude : état et début tirés par inversion", "[fast][population][inaptitude]") {
    const InaptitudeParams p = simples();
    const auto tirer = [&](double a, double b, double c, Sex s = Sex::Male) {
        return tirer_inaptitude(p, s, Diploma::None, kNaissance, kPoids, {a, b, c});
    };
    CHECK(tirer(0.099, 0.4, 0.0).etat == Inaptitude::Inapte);
    CHECK(tirer(0.101, 0.4, 0.0).etat == Inaptitude::ExInvalide);
    CHECK(tirer(0.151, 0.4, 0.0).etat == Inaptitude::Aucune);
    CHECK_FALSE(tirer(0.151, 0.4, 0.0).debut.has_value());
    CHECK(tirer(0.199, 0.4, 0.0, Sex::Female).etat == Inaptitude::Inapte);
    // Début : 1er janvier de l'année des 45 ans, puis dernier âge de la seconde tranche, 57 ans.
    CHECK(tirer(0.0, 0.4, 0.0).debut == Date{std::chrono::sys_days{2007y / 1 / 1}});
    CHECK(tirer(0.0, 0.4, 0.999).debut == Date{std::chrono::sys_days{2011y / 1 / 1}});
    CHECK(tirer(0.0, 0.6, 0.0).debut == Date{std::chrono::sys_days{2012y / 1 / 1}});
    CHECK(tirer(0.0, 0.6, 0.999).debut == Date{std::chrono::sys_days{2019y / 1 / 1}});

    InaptitudeParams coupe = p;
    coupe.active = false;
    CHECK(tirer_inaptitude(coupe, Sex::Male, Diploma::None, kNaissance, kPoids, {0.0, 0.0, 0.0}).etat ==
          Inaptitude::Aucune);
}

TEST_CASE("Inaptitude : le diplôme déplace la part, sans changer celle de la génération", "[fast][population][inaptitude]") {
    const InaptitudeParams p;
    for (const Sex s : {Sex::Male, Sex::Female}) {
        for (const Inaptitude i : {Inaptitude::Inapte, Inaptitude::ExInvalide}) {
            double ensemble = 0.0;
            for (std::size_t d = 0; d < 3; ++d) {
                ensemble += kPoids[d] * p.part(i, s, d, kPoids);
            }
            CHECK(std::abs(ensemble - p.loi(i).part[sex_index(s)]) < 1e-12);
            CHECK(p.part(i, s, 0, kPoids) > 2.0 * p.part(i, s, 1, kPoids));
        }
        for (const InaptitudeParams::Loi* l : {&p.inaptes, &p.ex_invalides}) {
            double somme = 0.0;
            for (int age = 0; age < 120; ++age) {
                somme += InaptitudeParams::debut_a(*l, age);
            }
            CHECK(std::abs(somme - 1.0) < 1e-12);
        }
    }
}

TEST_CASE("Inaptitude : fréquences de 200 000 tirages", "[fast][population][inaptitude]") {
    // Écart type d'une part de 7 % sur 200 000 : 0,06 point. Seuil : quatre écarts types.
    const InaptitudeParams p;
    std::array<int, 3> n{};
    constexpr std::uint32_t kN = 200'000;
    for (std::uint32_t i = 0; i < kN; ++i) {
        // Diplôme dans les proportions de la génération, indépendant du tirage.
        const double u = (i % 1000) / 1000.0;
        const Diploma d = u < kPoids[0] ? Diploma::None : u < kPoids[0] + kPoids[1] ? Diploma::Secondary : Diploma::Higher;
        const EtatInaptitude e =
            tirer_inaptitude(p, rng::Seed{11}, rng::Replication{0}, PersonId{i}, Sex::Female, d, kNaissance, kPoids);
        REQUIRE(e.debut.has_value() == (e.etat != Inaptitude::Aucune));
        ++n[static_cast<std::size_t>(e.etat)];
    }
    CHECK(std::abs(n[1] / double{kN} - p.inaptes.part[1]) < 0.0024);
    CHECK(std::abs(n[2] / double{kN} - p.ex_invalides.part[1]) < 0.0024);
}

TEST_CASE("Inaptitude : risques de carrière", "[fast][population][inaptitude]") {
    using enum EpisodeState;
    LabourParams l;
    const LabourParams::Profil profil{Sex::Male, Diploma::Secondary, 1962};
    const InaptitudeParams& p = l.inaptitude;
    const auto risque = [&](EpisodeState de, EpisodeState vers, const FacteurInaptitude& f) {
        return l.annual_rate(de, vers, profil, 2014, 52, false, {}, f);
    };
    SECTION("aucun effet avant age_carriere, ni sans inaptitude") {
        for (const bool commence : {false, true}) {
            CHECK(p.facteur(Inaptitude::Aucune, Sex::Male, 60, commence).acces == 1.0);
        }
        CHECK(p.facteur(Inaptitude::Inapte, Sex::Male, p.age_carriere - 1, false).perte == 1.0);
    }
    SECTION("inapte : accès réduit, pertes plus fréquentes, le reste inchangé") {
        const FacteurInaptitude f{.acces = 0.5, .perte = 3.0};
        CHECK(risque(Inactivity, EmploymentPrivate, f) == 0.5 * risque(Inactivity, EmploymentPrivate, {}));
        CHECK(std::abs(risque(EmploymentPrivate, Inactivity, f) / risque(EmploymentPrivate, Inactivity, {}) - 3.0) < 1e-12);
        CHECK(risque(EmploymentPrivate, EmploymentPrivate, f) == risque(EmploymentPrivate, EmploymentPrivate, {}));
        CHECK(risque(Inactivity, SicknessDisability, f) == risque(Inactivity, SicknessDisability, {}));
    }
    SECTION("invalide : emploi privé ou invalidité, rien d'autre") {
        const FacteurInaptitude f = p.facteur(Inaptitude::ExInvalide, Sex::Male, 52, true);
        REQUIRE(f.invalide);
        CHECK(risque(EmploymentPrivate, SicknessDisability, f) == p.cessation);
        CHECK(risque(EmploymentPrivate, Inactivity, f) == 0.0);
        CHECK(risque(EmploymentPrivate, EmploymentPrivate, f) > 0.0);
        CHECK(risque(SicknessDisability, EmploymentPrivate, f) == p.reprise);
        CHECK(risque(SicknessDisability, Inactivity, f) == 0.0);
        CHECK(risque(Inactivity, SicknessDisability, f) == InaptitudeParams::kBascule);
        CHECK(risque(UnemploymentCompensated, EmploymentPrivate, f) == 0.0);
        // Fonctionnaire : hors du régime d'invalidité du modèle.
        CHECK(risque(EmploymentFpSedentaire, Inactivity, f) == risque(EmploymentFpSedentaire, Inactivity, {}));
    }
}

TEST_CASE("Inaptitude : trimestres de la pension d'invalidité", "[fast][population][inaptitude][omp]") {
    // R. 351-12, 3° CSS : un trimestre assimilé par trimestre civil de pension. Hors de la fonction publique, l'année
    // entière d'un invalide en a donc quatre, cotisés et parent au foyer compris.
    EngineParams params;
    const Population pop = testing::replayed_population(rng::Seed{20201}, 1500, params);
    const auto etat = pop.get<persons::Inaptitude>();
    const auto debut = pop.get<persons::DebutInaptitude>();
    const auto depart = pop.get<persons::DateDepart>();
    const auto deces = pop.get<persons::DeathDate>();
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    const auto eps = GroupIndex<PersonId, EpisodeId>::from_keys(pop.get<episodes::Person>(), etat.size());
    const auto familles = testing::familles(pop);
    std::size_t pleines = 0;
    std::size_t publiques = 0;
    std::size_t sans_salaire = 0;
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        const PersonId p = pop.get<droits_rg::Person>()[r];
        const Year y = pop.get<droits_rg::Year>()[r];
        const Fenetre annee = annee_civile(y);
        const Trimestres attendus = legislation::trimestres_invalidite(familles, p, ep, eps[p], annee);
        if (etat[p] != Inaptitude::ExInvalide || *debut[p] > annee.debut) {
            REQUIRE(attendus == Trimestres{0});
            continue;
        }
        if ((depart[p] && *depart[p] < annee.fin) || (deces[p] && *deces[p] < annee.fin)) {
            continue;
        }
        if (attendus == Trimestres{0}) {
            ++publiques;
            continue;
        }
        ++pleines;
        const Trimestres cotises = pop.get<droits_rg::TrimestresCotises>()[r];
        sans_salaire += cotises == Trimestres{0} ? 1U : 0U;
        REQUIRE(cotises + pop.get<droits_rg::TrimestresAvpf>()[r] + pop.get<droits_rg::TrimestresAssimiles>()[r] ==
                Trimestres{4});
    }
    CHECK(pleines > 200);
    CHECK(publiques > 10);
    CHECK(sans_salaire > pleines / 2);
}

TEST_CASE("Inaptitude : paramètres refusés", "[fast][population][inaptitude]") {
    const auto refuse = [](auto&& change) {
        EngineParams p;
        change(p.labour.inaptitude);
        return !check_params(p).has_value();
    };
    CHECK_FALSE(refuse([](InaptitudeParams&) {}));
    CHECK(refuse([](InaptitudeParams& p) { p.inaptes.part[0] = -0.1; }));
    CHECK(refuse([](InaptitudeParams& p) { p.ex_invalides.part[1] = 0.9; }));  // plus de 1 sans diplôme
    CHECK(refuse([](InaptitudeParams& p) { p.inaptes.ages = {45, 45, 58}; }));
    CHECK(refuse([](InaptitudeParams& p) { p.ex_invalides.acces[0][0] = -1.0; }));
    CHECK(refuse([](InaptitudeParams& p) { p.cessation = -0.1; }));
    CHECK(refuse([](InaptitudeParams& p) { p.diplome = {0.0, 0.0, 0.0}; }));
    EngineParams p;
    p.departure.delai_inaptes[0] = 0.9;
    CHECK_FALSE(check_params(p).has_value());
}
