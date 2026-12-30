// Fonction publique : acquisition des services (J4, tâche 3).
//
// Trimestres d'une année : cas types de legislation/fonction_publique/tests/, calculés à la
// main dans ce fichier, par l'adaptateur C++. Puis la couche d'adaptation (versant, part
// des primes, traitement), le lot, et les lignes DroitsFp écrites par le module LegislationRg
// au rejeu et dans la simulation.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;

constexpr rng::Seed kSeed{20201};
constexpr rng::Replication kRep{0};

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

/// Trimestres d'une année, un par nombre de jours.
struct Appel {
    std::vector<PersonId> person;
    std::vector<Jours> jours;
    std::vector<Trimestres> trimestres;

    explicit Appel(std::vector<Jours> j) : jours{std::move(j)}, trimestres(jours.size(), Trimestres{-1}) {
        for (std::size_t i = 0; i < jours.size(); ++i) {
            person.push_back(PersonId{static_cast<std::uint32_t>(i + 100)});
        }
    }
    [[nodiscard]] BatchResult run(LegislationBackendRef backend, Year y) {
        return backend.acquisition_fp(y, AcquisitionFpIn{person, jours}, AcquisitionFpOut{trimestres});
    }
};

/// Contexte de référence où tous les fonctionnaires relèvent du même versant.
ContexteRg contexte(VersantFp versant) {
    ContexteRg ctx = reference_legislation();
    ctx.parts_fp.sre.fill(versant == VersantFp::Etat ? Taux{100'000} : Taux{0});
    return ctx;
}

using LigneFp = std::tuple<Year, Cents, Jours, Jours, Trimestres, CentiPoints>;

/// Lignes d'une carrière à temps plein : le traitement ramené au temps complet est le traitement
/// perçu, et les jours pondérés, cent fois les jours.
std::vector<LigneFp> services_de(const Population& pop, PersonId p) {
    const PersonRecord r = person_records(pop)[p.value()];
    std::vector<LigneFp> out;
    for (const auto& [annee, traitement, sedentaires, actifs, trimestres, points, temps_plein, liquidables] :
         r.services_fp) {
        CHECK(temps_plein.value() == traitement.value());
        CHECK(liquidables.value() == std::int64_t{(sedentaires + actifs).value()} * 100);
        out.emplace_back(annee, traitement, sedentaires, actifs, trimestres, points);
    }
    return out;
}

Population rejouer(Population pop, const ContexteRg& ctx, rng::Seed seed = kSeed, rng::Replication rep = kRep) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, seed, rep);
    REQUIRE(r.has_value());
    return std::move(*r);
}

void simuler(Population& pop, const EngineParams& params, const ContexteRg& ctx, Year last) {
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    // Audit des droits de chaque année, juste après son calcul.
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = last, .audit = &ctx});
    REQUIRE(r.has_value());
}

}  // namespace

TEMPLATE_TEST_CASE("fonction publique : trimestres de services, cas types", "[fast][legislation][fonction_publique]",
                   TestLegislation, NativeTestLegislation) {
    static const TestType legislation;
    const LegislationBackendRef backend = legislation.context().backend;
    SECTION("cas types de Clerk") {
        // 365 = 4 × 90 + 5 ; 122 = 90 + 32 ; 243 = 2 × 90 + 63 ; 184 = 2 × 90 + 4 ; puis le
        // seuil de 45 jours : 44, 45, 134 = 90 + 44, 135 = 90 + 45, 314 = 3 × 90 + 44, 315.
        Appel a{{Jours{365}, Jours{122}, Jours{243}, Jours{184}, Jours{44}, Jours{45}, Jours{134}, Jours{135},
                 Jours{314}, Jours{315}, Jours{0}}};
        REQUIRE(a.run(backend, Year{2021}).has_value());
        CHECK(a.trimestres == std::vector<Trimestres>{Trimestres{4}, Trimestres{1}, Trimestres{3}, Trimestres{2},
                                                      Trimestres{0}, Trimestres{1}, Trimestres{1}, Trimestres{2},
                                                      Trimestres{3}, Trimestres{4}, Trimestres{0}});
    }
    SECTION("année bissextile") {
        Appel a{{Jours{366}}};
        REQUIRE(a.run(backend, Year{2020}).has_value());
        CHECK(a.trimestres.front() == Trimestres{4});
    }
    SECTION("plus de jours que l'année : la ligne fautive seule échoue") {
        Appel a{{Jours{366}, Jours{90}}};
        const BatchResult r = a.run(backend, Year{2021});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::AssertionFailed}});
        CHECK(a.trimestres[1] == Trimestres{1});
    }
    SECTION("colonnes de longueurs différentes : SizeMismatch") {
        Appel a{{Jours{90}, Jours{90}}};
        a.trimestres.pop_back();
        const BatchResult r = a.run(backend, Year{2021});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
}

TEST_CASE("fonction publique : traitement compris dans le salaire", "[fast][legislation][fonction_publique]") {
    CHECK(traitement_du_salaire(Cents{2'400'000}, Taux{25'000}) == Cents{1'800'000});
    CHECK(traitement_du_salaire(Cents{2'400'000}, Taux{0}) == Cents{2'400'000});
    CHECK(traitement_du_salaire(Cents{2'400'000}, Taux{100'000}) == Cents{0});
    // 0,75 × 1,02 € = 0,765 → 0,77 ; 0,75 × 1,01 = 0,7575 → 0,76 ; 0,75 × 1,03 = 0,7725 → 0,77.
    CHECK(traitement_du_salaire(Cents{102}, Taux{25'000}) == Cents{77});
    CHECK(traitement_du_salaire(Cents{101}, Taux{25'000}) == Cents{76});
    CHECK(traitement_du_salaire(Cents{103}, Taux{25'000}) == Cents{77});
    const PartsFp parts = test_parts_fp();
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Secondary, 0.5) == Taux{25'000});
    CHECK(part_des_primes(parts, VersantFp::TerritorialHospitalier, Diploma::Higher, 0.5) == Taux{20'000});
}

TEST_CASE("fonction publique : tirage du versant", "[fast][legislation][fonction_publique]") {
    constexpr std::uint32_t kN = 200'000;
    PartsFp parts = test_parts_fp();  // 40 % au SRE
    std::size_t etat = 0;
    std::size_t meme_replication = 0;
    std::size_t meme_graine = 0;
    std::size_t recul = 0;
    PartsFp plus = parts;
    plus.sre.fill(Taux{50'000});
    for (std::uint32_t i = 0; i < kN; ++i) {
        const PersonId p{i};
        const VersantFp v = tirer_versant(kSeed, kRep, p, parts, Diploma::Secondary, 1970);
        etat += v == VersantFp::Etat ? 1U : 0U;
        meme_replication += v == tirer_versant(kSeed, rng::Replication{1}, p, parts, Diploma::Secondary, 1970) ? 1U : 0U;
        meme_graine += v == tirer_versant(rng::Seed{1}, kRep, p, parts, Diploma::Secondary, 1970) ? 1U : 0U;
        // Nombres aléatoires communs : une part plus grande ne fait changer que dans un sens.
        recul += v == VersantFp::Etat && tirer_versant(kSeed, kRep, p, plus, Diploma::Secondary, 1970) != VersantFp::Etat ? 1U : 0U;
    }
    // Écart-type d'une fréquence : √(0,24 / 200 000) = 0,0011 ; bornes à 4 écarts-types.
    const auto part = [](std::size_t k) { return static_cast<double>(k) / static_cast<double>(kN); };
    CHECK(std::abs(part(etat) - 0.40) < 0.0045);
    // Tirages indépendants d'une réplication ou d'une graine à l'autre : 0,4² + 0,6² = 0,52.
    CHECK(std::abs(part(meme_replication) - 0.52) < 0.0045);
    CHECK(std::abs(part(meme_graine) - 0.52) < 0.0045);
    CHECK(recul == 0);
    // Bornes : personne, ou tout le monde.
    parts.sre.fill(Taux{0});
    CHECK(tirer_versant(kSeed, kRep, PersonId{7}, parts, Diploma::Secondary, 1970) == VersantFp::TerritorialHospitalier);
    parts.sre.fill(Taux{100'000});
    CHECK(tirer_versant(kSeed, kRep, PersonId{7}, parts, Diploma::Secondary, 1970) == VersantFp::Etat);
    // La part dépend du diplôme, avec le même tirage.
    parts.sre = {Taux{0}, Taux{100'000}};
    CHECK(tirer_versant(kSeed, kRep, PersonId{7}, parts, Diploma::None, 1970) == VersantFp::TerritorialHospitalier);
    CHECK(tirer_versant(kSeed, kRep, PersonId{7}, parts, Diploma::Secondary, 1970) == VersantFp::TerritorialHospitalier);
    CHECK(tirer_versant(kSeed, kRep, PersonId{7}, parts, Diploma::Higher, 1970) == VersantFp::Etat);
}

TEST_CASE("fonction publique : part des primes d'une personne", "[fast][legislation][fonction_publique]") {
    PartsFp parts = test_parts_fp();
    const std::size_t etat = PartsFp::versant_index(VersantFp::Etat);
    parts.groupes[etat][PartsFp::diplome_index(Diploma::Higher)] = {
        PartsFp::Groupe{Taux{75'000}, Taux{19'600}}, PartsFp::Groupe{Taux{25'000}, Taux{33'900}}};
    // Les trois quarts les moins payés, puis le quart le mieux payé.
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Higher, 0.0) == Taux{19'600});
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Higher, 0.7499) == Taux{19'600});
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Higher, 0.7501) == Taux{33'900});
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Higher, 1.0) == Taux{33'900});
    CHECK(part_des_primes(parts, VersantFp::Etat, Diploma::Secondary, 0.9) == Taux{25'000});
    CHECK(part_des_primes(parts, VersantFp::TerritorialHospitalier, Diploma::Higher, 0.9) == Taux{20'000});

    // Le rang est celui de l'écart permanent de salaire : quantile 0,75 à 0,6745 écart type.
    Population pop{Year{2020}};
    const SalaireParams loi;
    ContexteRg ctx = reference_legislation();
    ctx.parts_fp = parts;
    ctx.salaires = &loi;
    const PersonId bas = add_person(pop, add_household(pop), date(1980, 1, 1));
    const PersonId haut = add_person(pop, add_household(pop), date(1980, 1, 1));
    pop.get_mut<persons::Diploma>()[bas] = Diploma::Higher;
    pop.get_mut<persons::Diploma>()[haut] = Diploma::Higher;
    pop.get_mut<persons::EffetSalaire>()[bas] = loi.effet(0.66);
    pop.get_mut<persons::EffetSalaire>()[haut] = loi.effet(0.69);
    EpisodeColumns ep{};
    ep.salarie = SalarieColumns{&loi, pop.get<episodes::Person>(), pop.get<persons::BirthDate>(),
                                pop.get<persons::Diploma>(), pop.get<persons::EffetSalaire>()};
    CHECK(part_des_primes(ctx, ep, bas, VersantFp::Etat) == Taux{19'600});
    CHECK(part_des_primes(ctx, ep, haut, VersantFp::Etat) == Taux{33'900});
}

TEST_CASE("fonction publique : lot d'acquisition", "[fast][legislation][fonction_publique]") {
    const ContexteRg& ctx = reference_legislation();
    const auto annee = [](int sedentaires, int actifs, std::int64_t salaire) {
        BilanAnnuel b;
        b.jours[state_index(EpisodeState::EmploymentFpSedentaire)] = Jours{sedentaires};
        b.jours[state_index(EpisodeState::EmploymentFpActive)] = Jours{actifs};
        b.salaire[static_cast<std::size_t>(Emploi::FpSedentaire)] = Cents{sedentaires > 0 ? salaire : 0};
        b.salaire[static_cast<std::size_t>(Emploi::FpActive)] = Cents{sedentaires > 0 ? 0 : salaire};
        b.salaire_public_temps_plein = Cents{salaire};
        b.jours_publics_ponderes = CentiJours{std::int64_t{sedentaires + actifs} * 100};
        return b;
    };
    LotAcquisitionFp lot;
    SECTION("euros courants, versants et nombres de jours mêlés") {
        // I_w(2021) = 1,015 × 1,007 = 1,022105 : 20 000 € → 20 442,10 €, × 0,75 = 15 331,575 →
        // 15 331,58 € au SRE, × 0,80 = 16 353,68 € à la CNRACL.
        // Points de la RAFP, à 1,35489 € l'un : 2 % du traitement, les primes dépassant 20 %.
        lot.commencer(ctx, Year{2021});
        lot.ajouter(PersonId{4}, VersantFp::Etat, Taux{25'000}, annee(365, 0, 2'000'000));
        lot.ajouter(PersonId{5}, VersantFp::TerritorialHospitalier, Taux{20'000}, annee(0, 135, 2'000'000));
        lot.ajouter(PersonId{6}, VersantFp::TerritorialHospitalier, Taux{20'000}, annee(45, 90, 2'000'000));
        lot.ajouter(PersonId{7}, VersantFp::Etat, Taux{25'000}, annee(0, 365, 2'000'000));
        REQUIRE(lot.executer(ctx).has_value());
        REQUIRE(lot.size() == 4);
        CHECK(lot.person(2) == PersonId{6});
        CHECK(lot.versant(2) == VersantFp::TerritorialHospitalier);
        CHECK(lot.services(0) == ServicesFp{Cents{1'533'158}, Jours{365}, Jours{0}, Trimestres{4}, CentiPoints{22'631},
                                             Cents{1'533'158}, CentiJours{36500}});
        CHECK(lot.services(1) == ServicesFp{Cents{1'635'368}, Jours{0}, Jours{135}, Trimestres{2}, CentiPoints{24'140},
                                             Cents{1'635'368}, CentiJours{13500}});
        CHECK(lot.services(2) == ServicesFp{Cents{1'635'368}, Jours{45}, Jours{90}, Trimestres{2}, CentiPoints{24'140},
                                             Cents{1'635'368}, CentiJours{13500}});
        CHECK(lot.services(3) == ServicesFp{Cents{1'533'158}, Jours{0}, Jours{365}, Trimestres{4}, CentiPoints{22'631},
                                             Cents{1'533'158}, CentiJours{36500}});
        // Réemploi du lot : rien ne reste de l'année précédente.
        lot.commencer(ctx, Year{2020});
        lot.ajouter(PersonId{9}, VersantFp::Etat, Taux{25'000}, annee(0, 44, 100'000));
        REQUIRE(lot.executer(ctx).has_value());
        REQUIRE(lot.size() == 1);
        CHECK(lot.services(0) == ServicesFp{Cents{75'000}, Jours{0}, Jours{44}, Trimestres{0}, CentiPoints{1'107},
                                             Cents{75'000}, CentiJours{4400}});
    }
    SECTION("temps partiel : traitement ramené au temps complet, jours pondérés") {
        // L'année du bilan « à temps partiel » de test_bilan.cpp : 24 007,89 € perçus, 30 746,30 € à
        // temps complet, 334 jours, 260,8 pondérés. I_w(2021) = 1,022105, primes de 25 %.
        BilanAnnuel b = annee(334, 0, 2'400'789);
        b.salaire_public_temps_plein = Cents{3'074'630};
        b.jours_publics_ponderes = CentiJours{26'080};
        lot.commencer(ctx, Year{2021});
        lot.ajouter(PersonId{4}, VersantFp::Etat, Taux{25'000}, b);
        REQUIRE(lot.executer(ctx).has_value());
        const ServicesFp s = lot.services(0);
        // 24 538,58 × 0,75 = 18 403,935 → 18 403,94 € ; 31 425,95 × 0,75 = 23 569,46 €.
        CHECK(s.traitement == Cents{1'840'394});
        CHECK(s.traitement_temps_plein == Cents{2'356'946});
        // Jours entiers et trimestres de l'année : 334 = 3 × 90 + 64, soit 4.
        CHECK(s.sedentaires == Jours{334});
        CHECK(s.trimestres == Trimestres{4});
        CHECK(s.liquidables == CentiJours{26'080});
    }
    SECTION("RAFP : des primes sous le plafond sont l'assiette, pas le salaire") {
        // 10 % de primes : traitement 18 000 €, primes 2 000 €, plafond 3 600 €. Cotisation 200 €,
        // à 1,35489 € le point : 147,61 points.
        lot.commencer(ctx, Year{2020});
        lot.ajouter(PersonId{4}, VersantFp::Etat, Taux{10'000}, annee(366, 0, 2'000'000));
        REQUIRE(lot.executer(ctx).has_value());
        CHECK(lot.services(0).traitement == Cents{1'800'000});
        CHECK(lot.services(0).points_rafp == CentiPoints{14'761});
    }
    SECTION("un nombre de jours refusé vaut pour toutes les personnes qui l'ont") {
        lot.commencer(ctx, Year{2021});
        lot.ajouter(PersonId{4}, VersantFp::Etat, Taux{25'000}, annee(366, 0, 2'000'000));
        lot.ajouter(PersonId{5}, VersantFp::Etat, Taux{25'000}, annee(365, 0, 2'000'000));
        lot.ajouter(PersonId{6}, VersantFp::Etat, Taux{25'000}, annee(300, 66, 2'000'000));
        const BatchResult r = lot.executer(ctx);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{4}, LegislationError::AssertionFailed},
                                                           {PersonId{6}, LegislationError::AssertionFailed}});
        CHECK(lot.services(1).trimestres == Trimestres{4});
    }
    SECTION("année sans indice : MissingBareme pour chacun") {
        lot.commencer(ctx, Year{2150});
        lot.ajouter(PersonId{4}, VersantFp::Etat, Taux{25'000}, annee(365, 0, 2'000'000));
        lot.ajouter(PersonId{5}, VersantFp::Etat, Taux{25'000}, annee(365, 0, 2'000'000));
        const BatchResult r = lot.executer(ctx);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{4}, LegislationError::MissingBareme},
                                                           {PersonId{5}, LegislationError::MissingBareme}});
    }
    SECTION("lot vide") {
        lot.commencer(ctx, Year{2021});
        CHECK(lot.executer(ctx).has_value());
    }
}

TEST_CASE("fonction publique : rejeu de carrières construites à la main", "[fast][legislation][fonction_publique]") {
    // Avant 2020, les indices valent 1 : euros courants = euros de 2020.
    Population pop{Year{2020}};
    // Recrutée le 1er septembre 1998, sédentaire à 24 000 €, active à 30 000 € à partir du
    // 1er avril 2001 ; dans le privé en 2003 ; de nouveau sédentaire en 2004.
    const PersonId p = add_person(pop, add_household(pop), date(1975, 5, 10));
    add_episode(pop, p, date(1998, 1, 1), date(1998, 9, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, p, date(1998, 9, 1), date(2001, 4, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'400'000});
    add_episode(pop, p, date(2001, 4, 1), date(2003, 1, 1), EpisodeState::EmploymentFpActive, Cents{3'000'000});
    add_episode(pop, p, date(2003, 1, 1), date(2004, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, p, date(2004, 1, 1), date(2005, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'400'000});
    add_episode(pop, p, date(2005, 1, 1), std::nullopt, EpisodeState::Inactivity, Cents{0});
    // Départ au 1er septembre 2019 ; l'année compte jusque-là : 243 jours.
    const PersonId q = add_person(pop, add_household(pop), date(1955, 3, 1));
    add_episode(pop, q, date(2018, 1, 1), date(2019, 9, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'650'000});
    add_episode(pop, q, date(2019, 9, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    // Décès le 15 mars 2018 : 73 jours dans l'année, moins d'un trimestre et demi.
    const PersonId m = add_person(pop, add_household(pop), date(1970, 1, 1), date(2018, 3, 15));
    add_episode(pop, m, date(2017, 1, 1), date(2018, 3, 15), EpisodeState::EmploymentFpActive, Cents{3'650'000});
    // Aucun emploi public.
    const PersonId prive = add_person(pop, add_household(pop), date(1980, 1, 1));
    add_episode(pop, prive, date(2010, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});

    SECTION("État : primes de 25 %") {
        const ContexteRg ctx = contexte(VersantFp::Etat);
        const Population r = rejouer(std::move(pop), ctx);
        // 1998 : 122 jours, 24 000 × 122 / 365 = 8 021,92 € ; × 0,75 = 6 016,44 €.
        // 2001 : 90 jours à 24 000 € = 5 917,81 € et 275 jours à 30 000 € = 22 602,74 €, soit
        // 28 520,55 €, × 0,75 = 21 390,4125 → 21 390,41 €.
        CHECK(services_de(r, p) ==
              std::vector<LigneFp>{{Year{1998}, Cents{601'644}, Jours{122}, Jours{0}, Trimestres{1}, CentiPoints{0}},
                                   {Year{1999}, Cents{1'800'000}, Jours{365}, Jours{0}, Trimestres{4}, CentiPoints{0}},
                                   {Year{2000}, Cents{1'800'000}, Jours{366}, Jours{0}, Trimestres{4}, CentiPoints{0}},
                                   {Year{2001}, Cents{2'139'041}, Jours{90}, Jours{275}, Trimestres{4}, CentiPoints{0}},
                                   {Year{2002}, Cents{2'250'000}, Jours{0}, Jours{365}, Trimestres{4}, CentiPoints{0}},
                                   {Year{2004}, Cents{1'800'000}, Jours{366}, Jours{0}, Trimestres{4}, CentiPoints{0}}});
        // 36 500 × 243 / 365 = 24 300 € ; × 0,75 = 18 225 €. 243 = 2 × 90 + 63 : 3 trimestres.
        // RAFP, dernière colonne : rien avant 2005 ; ensuite 2 % du traitement à 1,35489 € le
        // point : 547,50 € → 404,09 points ; 364,50 € → 269,03 ; 109,50 € → 80,82.
        CHECK(services_de(r, q) ==
              std::vector<LigneFp>{{Year{2018}, Cents{2'737'500}, Jours{365}, Jours{0}, Trimestres{4}, CentiPoints{40'409}},
                                   {Year{2019}, Cents{1'822'500}, Jours{243}, Jours{0}, Trimestres{3}, CentiPoints{26'903}}});
        // 73 jours : 7 300 € × 0,75 = 5 475 € ; reste 73 ≥ 45 : 1 trimestre.
        CHECK(services_de(r, m) ==
              std::vector<LigneFp>{{Year{2017}, Cents{2'737'500}, Jours{0}, Jours{365}, Trimestres{4}, CentiPoints{40'409}},
                                   {Year{2018}, Cents{547'500}, Jours{0}, Jours{73}, Trimestres{1}, CentiPoints{8'082}}});
        CHECK(services_de(r, prive).empty());
        CHECK(r.get<persons::Versant>()[p] == VersantFp::Etat);
        CHECK_FALSE(r.get<persons::Versant>()[prive].has_value());
        CHECK(describe(validate(r)) == describe({}));
        CHECK(describe(validate_droits(r)) == describe({}));
        CHECK(audit_legislation(r, ctx).empty());
        CHECK(r.size<LegislationLog>() == 0);
        // q part avec 608 jours de services, moins de deux ans : ils sont rétablis au régime
        // général, qui verse la seule pension de base. La RAFP s'y ajoute.
        REQUIRE(r.size<Pensions>() == 2);
        CHECK(r.get<pensions::Regime>()[PensionId{1}] == Regime::Rafp);
        CHECK(r.get<pensions::Regime>()[PensionId{0}] == Regime::Rg);
    }
    SECTION("territoriale et hospitalière : primes de 20 %") {
        const Population r = rejouer(std::move(pop), contexte(VersantFp::TerritorialHospitalier));
        // 8 021,92 × 0,80 = 6 417,536 → 6 417,54 € ; 28 520,55 × 0,80 = 22 816,44 €.
        const auto lignes = services_de(r, p);
        REQUIRE(lignes.size() == 6);
        CHECK(std::get<1>(lignes[0]) == Cents{641'754});
        CHECK(std::get<1>(lignes[1]) == Cents{1'920'000});
        CHECK(std::get<1>(lignes[3]) == Cents{2'281'644});
        CHECK(r.get<persons::Versant>()[p] == VersantFp::TerritorialHospitalier);
    }
}

TEST_CASE("fonction publique : le versant suit la graine et la réplication, et ne change plus",
          "[fast][legislation][fonction_publique]") {
    const auto population = [] {
        Population pop{Year{2020}};
        for (int i = 0; i < 40; ++i) {
            // Premier emploi public en 2010, 2011, 2012… : l'année n'entre pas dans le tirage.
            const PersonId p = add_person(pop, add_household(pop), date(1985, 1, 1));
            const Date debut = date(2010 + i % 8, 1, 1);
            add_episode(pop, p, date(2008, 1, 1), debut, EpisodeState::EmploymentPrivate, Cents{2'000'000});
            add_episode(pop, p, debut, std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
        }
        return pop;
    };
    const ContexteRg& ctx = reference_legislation();
    for (const rng::Replication rep : {kRep, rng::Replication{3}}) {
        const Population r = rejouer(population(), ctx, kSeed, rep);
        for (const PersonId p : r.table<Persons>().row_ids()) {
            CHECK(r.get<persons::Versant>()[p] == tirer_versant(kSeed, rep, p, ctx.parts_fp, r.get<persons::Diploma>()[p],
                                                                  static_cast<int>(year_of(r.get<persons::BirthDate>()[p]))));
        }
    }
    // Rejouée à l'État, puis simulée avec une part nulle : personne ne change de versant.
    Population pop = rejouer(population(), contexte(VersantFp::Etat));
    simuler(pop, quiet_params(), contexte(VersantFp::TerritorialHospitalier), Year{2022});
    CHECK(std::ranges::all_of(pop.get<persons::Versant>(), [](const auto& v) { return v == VersantFp::Etat; }));
    CHECK(services_de(pop, PersonId{0}).size() == 13);  // de 2010 à 2022
}

TEST_CASE("fonction publique : simulation auditée chaque année, versants communs à deux scénarios",
          "[fast][long][legislation][fonction_publique][omp]") {
    ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = std::chrono::months{12};
    reforme.decalage_aod_effet_a_partir_du = date(2021, 1, 1);
    const TestLegislation recul{reforme};
    const Population initiale = replayed_population(kSeed, 400);
    REQUIRE(initiale.size<DroitsFp>() > 0);
    const EngineParams params{};

    Population a = initiale;
    Population b = initiale;
    simuler(a, params, reference_legislation(), Year{2032});
    simuler(b, params, recul.context(), Year{2032});
    for (const Population* pop : {&a, &b}) {
        CHECK(describe(validate(*pop)) == describe({}));
        CHECK(describe(validate_droits(*pop)) == describe({}));
    }
    // La réforme déplace des départs : les services diffèrent, le versant jamais.
    CHECK(a.size<DroitsFp>() != b.size<DroitsFp>());
    std::size_t nouveaux = 0;
    const std::size_t communs = std::min(a.size<Persons>(), b.size<Persons>());
    for (std::uint32_t i = 0; i < communs; ++i) {
        const PersonId p{i};
        const std::optional<VersantFp> va = a.get<persons::Versant>()[p];
        const std::optional<VersantFp> vb = b.get<persons::Versant>()[p];
        CHECK((!va || !vb || va == vb));
        nouveaux += va && (i >= initiale.size<Persons>() || !initiale.get<persons::Versant>()[p]) ? 1U : 0U;
    }
    CHECK(nouveaux > 0);  // des premiers emplois publics pendant la simulation
}
