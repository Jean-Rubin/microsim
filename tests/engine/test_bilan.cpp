// Bilan annuel (engine/bilan.hpp) et couche d'adaptation du régime général
// (legislation/adaptation_rg.hpp). Valeurs attendues calculées à la main.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"

#include "microsim/table/group_index.hpp"

#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using microsim::testing::add_episode;
using microsim::testing::add_household;
using microsim::testing::add_person;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

EpisodeColumns columns(const Population& pop) {
    return EpisodeColumns{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                          pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
}

std::vector<EpisodeId> all_episodes(const Population& pop) {
    std::vector<EpisodeId> out;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        out.push_back(e);
    }
    return out;
}

}  // namespace

TEST_CASE("Bilan : épisode à cheval sur deux années", "[fast][engine]") {
    Population pop{Year{2021}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    // Emploi à 36 500 € par an du 1er juillet 2019 au 1er mars 2020.
    add_episode(pop, p, date(2019, 7, 1), date(2020, 3, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, p, date(2020, 3, 1), std::nullopt, EpisodeState::Inactivity, Cents{0});
    const auto eps = all_episodes(pop);

    // 2019 : 184 jours ; 36 500 × 184 / 365 = 18 400,00 € (exact).
    const BilanAnnuel b19 = bilan(columns(pop), eps, annee_civile(Year{2019}));
    CHECK(b19.salaire_de(Emploi::Prive) == Cents{1'840'000});
    CHECK(b19.jours_en(EpisodeState::EmploymentPrivate) == Jours{184});
    // 2020, bissextile : 60 jours ; 36 500 × 60 / 366 = 5 983,606… → 5 983,61 €.
    const BilanAnnuel b20 = bilan(columns(pop), eps, annee_civile(Year{2020}));
    CHECK(b20.salaire_de(Emploi::Prive) == Cents{598'361});
    CHECK(b20.jours_en(EpisodeState::EmploymentPrivate) == Jours{60});
    CHECK(b20.jours_en(EpisodeState::Inactivity) == Jours{306});
    // Fenêtre couvrant les deux années : découpage par année civile, même somme.
    const BilanAnnuel deux = bilan(columns(pop), eps, Fenetre{date(2019, 1, 1), date(2021, 1, 1)});
    CHECK(deux.salaire_de(Emploi::Prive) == Cents{1'840'000 + 598'361});
}

TEST_CASE("Bilan : plusieurs épisodes dans l'année, épisode ouvert découpé", "[fast][engine]") {
    Population pop{Year{2022}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    add_episode(pop, p, date(2020, 6, 1), date(2021, 4, 1), EpisodeState::EmploymentPrivate, Cents{2'400'000});
    add_episode(pop, p, date(2021, 4, 1), date(2021, 9, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2021, 9, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{3'000'000});
    const auto eps = all_episodes(pop);

    const BilanAnnuel b = bilan(columns(pop), eps, annee_civile(Year{2021}));
    // Privé : 90 jours, 24 000 × 90 / 365 = 5 917,808… → 5 917,81 €.
    CHECK(b.salaire_de(Emploi::Prive) == Cents{591'781});
    // Chômage indemnisé : 1er avril au 1er septembre, 153 jours.
    CHECK(b.jours_en(EpisodeState::UnemploymentCompensated) == Jours{153});
    // FP, épisode ouvert découpé au 1er janvier 2022 : 122 jours,
    // 30 000 × 122 / 365 = 10 027,397… → 10 027,40 €.
    CHECK(b.salaire_de(Emploi::FpSedentaire) == Cents{1'002'740});
    CHECK(b.jours_en(EpisodeState::EmploymentFpSedentaire) == Jours{122});
    CHECK(b.actif());

    // Couche d'adaptation : au régime général, l'emploi privé seul, euros de base × I_w.
    const auto e = legislation::entree_acquisition_rg(b, 1.0);
    CHECK(e.salaire_annuel == Cents{591'781});
    CHECK(e.jours_chomage_indemnise == Jours{153});
    // I_w = 1,1 : 5 917,81 × 1,1 = 6 509,591 → 6 509,59 €.
    CHECK(legislation::entree_acquisition_rg(b, 1.1).salaire_annuel == Cents{650'959});
    // Revenus d'activité (ressources) : privé et public, 15 945,21 × 1,1 = 17 539,731 → 17 539,73 €.
    CHECK(legislation::revenus_d_activite(b, 1.1) == Cents{1'753'973});
    // De même pour la catégorie active : ni au régime général, ni oubliée dans les ressources.
    const PersonId active = add_person(pop, add_household(pop), date(1980, 5, 10));
    const EpisodeId service =
        add_episode(pop, active, date(2015, 1, 1), std::nullopt, EpisodeState::EmploymentFpActive, Cents{3'000'000});
    const BilanAnnuel a = bilan(columns(pop), std::span{&service, 1}, annee_civile(Year{2021}));
    CHECK(legislation::entree_acquisition_rg(a, 1.0).salaire_annuel == Cents{0});
    CHECK(legislation::revenus_d_activite(a, 1.0) == Cents{3'000'000});

    // Projection : fenêtre [1er janvier 2022, 1er mars 2022), l'épisode ouvert
    // court jusqu'à la fin de la fenêtre : 59 jours, 30 000 × 59 / 365 = 4 849,315… → 4 849,32 €.
    const BilanAnnuel proj = bilan(columns(pop), eps, Fenetre{date(2022, 1, 1), date(2022, 3, 1)});
    CHECK(proj.salaire_de(Emploi::FpSedentaire) == Cents{484'932});
    CHECK(proj.jours_en(EpisodeState::EmploymentFpSedentaire) == Jours{59});
}

TEST_CASE("Bilan : emploi public à temps partiel, ramené au temps complet", "[fast][engine]") {
    Population pop{Year{2027}};
    const PersonId p = add_person(pop, add_household(pop), date(1966, 5, 10));
    // 33 600 € à temps plein, puis 60 % dès le 1er juin 2026 : 20 160 €. Un emploi privé à temps
    // partiel ensuite ne compte pas dans les services.
    add_episode(pop, p, date(2020, 1, 1), date(2026, 6, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'360'000});
    add_episode(pop, p, date(2026, 6, 1), date(2026, 12, 1), EpisodeState::EmploymentFpSedentaire, Cents{2'016'000},
                Quotite{60});
    add_episode(pop, p, date(2026, 12, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{1'500'000},
                Quotite{50});
    const BilanAnnuel b = bilan(columns(pop), all_episodes(pop), annee_civile(Year{2026}));
    // Perçu : 33 600 × 151 / 365 = 13 900,27 € ; 20 160 × 183 / 365 = 10 107,62 €.
    CHECK(b.salaire_de(Emploi::FpSedentaire) == Cents{1'390'027 + 1'010'762});
    // À temps complet : 33 600 × 183 / 365 = 16 846,03 € pour la seconde période.
    CHECK(b.salaire_public_temps_plein == Cents{1'390'027 + 1'684'603});
    // 334 jours entiers ; 151 + 183 × 0,60 = 260,8 jours pondérés.
    CHECK(b.jours_en(EpisodeState::EmploymentFpSedentaire) == Jours{334});
    CHECK(b.jours_publics_ponderes == CentiJours{26'080});
    // Allers et retours entre les deux salaires, au centime le plus proche.
    CHECK(salaire_a_la_quotite(Cents{3'360'000}, Quotite{60}) == Cents{2'016'000});
    CHECK(salaire_au_temps_complet(Cents{2'016'000}, Quotite{60}) == Cents{3'360'000});
    CHECK(salaire_a_la_quotite(Cents{101}, Quotite{50}) == Cents{51});     // 50,5
    CHECK(salaire_au_temps_complet(Cents{100}, Quotite{70}) == Cents{143});  // 142,857…
    CHECK(salaire_au_temps_complet(Cents{12'345}, kTempsPlein) == Cents{12'345});
}

TEST_CASE("Bilan : chômage indemnisé, au salaire de l'emploi précédent", "[fast][engine]") {
    Population pop{Year{2024}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    // Chômage avant tout emploi ; privé ; chômage coupé par une inactivité ; public ; chômage.
    add_episode(pop, p, date(2018, 1, 1), date(2019, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2019, 1, 1), date(2020, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, p, date(2020, 1, 1), date(2021, 1, 31), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2021, 1, 31), date(2021, 7, 1), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, p, date(2021, 7, 1), date(2021, 8, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2021, 8, 1), date(2022, 1, 1), EpisodeState::EmploymentFpActive, Cents{5'000'000});
    add_episode(pop, p, date(2022, 1, 1), std::nullopt, EpisodeState::UnemploymentCompensated, Cents{0});
    const auto eps = all_episodes(pop);
    const auto chomage = [&](int y, Emploi e) { return chomage_apres_emploi(columns(pop), eps, e, annee_civile(Year{y})); };

    // Sans emploi antérieur : rien.
    CHECK(chomage(2018, Emploi::Prive) == ChomageIndemnise{});
    CHECK(chomage(2019, Emploi::Prive) == ChomageIndemnise{});
    // L'emploi perdu est hors de la fenêtre : 366 jours à 36 500 € par an.
    CHECK(chomage(2020, Emploi::Prive) == ChomageIndemnise{Jours{366}, Cents{3'650'000}});
    // 2021 : 30 jours, puis 31 jours après l'inactivité ; 100 € par jour.
    CHECK(chomage(2021, Emploi::Prive) == ChomageIndemnise{Jours{61}, Cents{610'000}});
    CHECK(chomage(2021, Emploi::FpActive) == ChomageIndemnise{});
    // Après un emploi public : au titre de cet emploi seulement ; épisode ouvert découpé.
    CHECK(chomage(2022, Emploi::Prive) == ChomageIndemnise{});
    CHECK(chomage(2022, Emploi::FpActive) == ChomageIndemnise{Jours{365}, Cents{5'000'000}});
    // Fenêtre de deux années : découpage par année civile.
    CHECK(chomage_apres_emploi(columns(pop), eps, Emploi::Prive, Fenetre{date(2020, 12, 31), date(2021, 1, 2)}) ==
          ChomageIndemnise{Jours{2}, Cents{9'973 + 10'000}});  // 36 500 / 366 = 99,726… → 99,73 €
}

TEST_CASE("Bilan : chômage indemnisé, emploi perdu plusieurs épisodes avant la fenêtre", "[fast][engine]") {
    // Entre l'emploi et le chômage de 2022, deux années entières sans emploi.
    Population pop{Year{2023}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    add_episode(pop, p, date(2019, 1, 1), date(2020, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, p, date(2020, 1, 1), date(2021, 1, 1), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, p, date(2021, 1, 1), date(2022, 1, 1), EpisodeState::UnemploymentUncompensated, Cents{0});
    add_episode(pop, p, date(2022, 1, 1), std::nullopt, EpisodeState::UnemploymentCompensated, Cents{0});
    CHECK(chomage_apres_emploi(columns(pop), all_episodes(pop), Emploi::Prive, annee_civile(Year{2022})) ==
          ChomageIndemnise{Jours{365}, Cents{3'650'000}});
}

TEST_CASE("Bilan : chômage par emploi == définition jour par jour", "[fast][engine]") {
    REQUIRE(rc::check("chomage_apres_emploi == parcours naïf", [] {
        // Taille nominale imposée : sinon les premiers essais n'ont que des épisodes et
        // des fenêtres de quelques jours, sans emploi antérieur à la fenêtre.
        const auto tirer = [](int min, int max) {
            return *rc::gen::resize(rc::kNominalSize, rc::gen::inRange(min, max));
        };
        constexpr std::array kStates{EpisodeState::EmploymentPrivate, EpisodeState::EmploymentFpSedentaire,
                                     EpisodeState::UnemploymentCompensated, EpisodeState::Inactivity};
        Population pop{Year{2025}};
        const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
        const Date origine = date(2018, 1, 1);
        // État de chaque jour, et type du dernier emploi à la fin de ce jour.
        std::vector<EpisodeState> etat;
        Date debut = origine;
        for (int k = tirer(3, 12); k > 0; --k) {
            const EpisodeState s = kStates[static_cast<std::size_t>(tirer(0, static_cast<int>(kStates.size())))];
            const int jours = tirer(1, 400);
            const Date fin = debut + std::chrono::days{jours};
            const bool emploi = s == EpisodeState::EmploymentPrivate || s == EpisodeState::EmploymentFpSedentaire;
            add_episode(pop, p, debut, fin, s, Cents{emploi ? 3'650'000 : 0});
            etat.insert(etat.end(), static_cast<std::size_t>(jours), s);
            debut = fin;
        }
        const Date f0 = origine + std::chrono::days{tirer(0, static_cast<int>(etat.size()))};
        const Fenetre f{f0, f0 + std::chrono::days{tirer(1, 800)}};
        Jours attendu{0};
        std::optional<EpisodeState> dernier_emploi;
        for (std::size_t i = 0; i < etat.size(); ++i) {
            const Date jour = origine + std::chrono::days{static_cast<int>(i)};
            if (etat[i] == EpisodeState::EmploymentPrivate || etat[i] == EpisodeState::EmploymentFpSedentaire) {
                dernier_emploi = etat[i];
            }
            if (etat[i] == EpisodeState::UnemploymentCompensated && jour >= f.debut && jour < f.fin &&
                dernier_emploi == EpisodeState::EmploymentPrivate) {
                attendu += Jours{1};
            }
        }
        RC_ASSERT(chomage_apres_emploi(columns(pop), all_episodes(pop), Emploi::Prive, f).jours == attendu);
    }));
}

TEST_CASE("Bilan : 29 février et retraite", "[fast][engine]") {
    Population pop{Year{2025}};
    const PersonId p = add_person(pop, add_household(pop), date(1960, 2, 29));
    // Un seul jour, le 29 février 2024 : 36 600 / 366 = 100,00 € (exact).
    add_episode(pop, p, date(2024, 2, 1), date(2024, 2, 29), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, p, date(2024, 2, 29), date(2024, 3, 1), EpisodeState::EmploymentPrivate, Cents{3'660'000});
    add_episode(pop, p, date(2024, 3, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    const auto eps = all_episodes(pop);
    const BilanAnnuel b = bilan(columns(pop), eps, annee_civile(Year{2024}));
    CHECK(b.salaire_de(Emploi::Prive) == Cents{10'000});
    CHECK(b.jours_en(EpisodeState::Retirement) == Jours{306});
    CHECK(b.actif());
    // L'année suivante, rien que la retraite : aucun jour hors retraite.
    CHECK_FALSE(bilan(columns(pop), eps, annee_civile(Year{2025})).actif());
    // Avant le premier épisode : bilan vide.
    CHECK(bilan(columns(pop), eps, annee_civile(Year{2023})) == BilanAnnuel{});
}

TEST_CASE("Bilan : salaire tout juste au seuil d'un trimestre, jusqu'au backend", "[fast][engine][legislation]") {
    using namespace microsim::legislation;
    auto baremes = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    REQUIRE(baremes.has_value());
    const CatalaBackend backend{*baremes};

    // 2026 : SMIC 12,02 €, un trimestre = 150 × 12,02 = 1 803,00 €. 73 jours d'emploi :
    // 9 015,00 × 73 / 365 = 1 803,00 € (exact) ; 9 014,95 × 73 / 365 = 1 802,99 €.
    Population pop{Year{2027}};
    const PersonId a = add_person(pop, add_household(pop), date(1980, 5, 10));
    const PersonId b = add_person(pop, add_household(pop), date(1980, 5, 10));
    for (const auto& [p, wage] : {std::pair{a, Cents{901'500}}, std::pair{b, Cents{901'495}}}) {
        add_episode(pop, p, date(2025, 1, 1), date(2026, 1, 1), EpisodeState::Inactivity, Cents{0});
        add_episode(pop, p, date(2026, 1, 1), date(2026, 3, 15), EpisodeState::EmploymentPrivate, wage);
        add_episode(pop, p, date(2026, 3, 15), std::nullopt, EpisodeState::Inactivity, Cents{0});
    }
    const auto by_person = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::vector<PersonId> person{a, b};
    std::vector<Cents> salaire;
    std::vector<Jours> jours;
    for (const PersonId p : person) {
        const auto e = entree_acquisition_rg(bilan(columns(pop), by_person[p], annee_civile(Year{2026})), 1.0);
        salaire.push_back(e.salaire_annuel);
        jours.push_back(e.jours_chomage_indemnise);
    }
    CHECK(salaire == std::vector<Cents>{Cents{180'300}, Cents{180'299}});
    std::vector<Cents> porte(2);
    std::vector<Trimestres> cotises(2);
    std::vector<Trimestres> assimiles(2);
    REQUIRE(backend.acquisition_rg(Year{2026}, AcquisitionRgIn{person, salaire, jours, std::vector<Trimestres>(2, Trimestres{4})},
                                   AcquisitionRgOut{porte, cotises, assimiles})
                .has_value());
    CHECK(cotises == std::vector<Trimestres>{Trimestres{1}, Trimestres{0}});
}

TEST_CASE("Arrêt du compte : trimestre civil qui précède la date d'effet (R. 351-1)", "[fast][engine][legislation]") {
    using namespace microsim::legislation;
    // Date d'effet : 1er de chaque mois de 2026.
    for (unsigned m = 1; m <= 12; ++m) {
        INFO("mois " << m);
        const unsigned trimestre = (m - 1) / 3;
        CHECK(arret_du_compte(date(2026, m, 1)) == date(2026, 3 * trimestre + 1, 1));
        CHECK(trimestres_avant_arret(Year{2026}, date(2026, m, 1)) == Trimestres{static_cast<int>(trimestre)});
    }
    CHECK(arret_du_compte(date(2026, 3, 31)) == date(2026, 1, 1));  // décès en cours de mois
    CHECK(trimestres_avant_arret(Year{2026}, std::nullopt) == Trimestres{4});
    CHECK(trimestres_avant_arret(Year{2025}, date(2026, 6, 1)) == Trimestres{4});
    CHECK(trimestres_avant_arret(Year{2027}, date(2026, 6, 1)) == Trimestres{0});

    // Emploi à 36 500 € par an, soit 100 € par jour, puis départ au 1/6/2026.
    Population pop{Year{2027}};
    const PersonId p = add_person(pop, add_household(pop), date(1964, 1, 15));
    add_episode(pop, p, date(2020, 1, 1), date(2026, 6, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, p, date(2026, 6, 1), std::nullopt, EpisodeState::Retirement, Cents{0});
    const auto by_person = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto eps = by_person[p];
    const auto cols = columns(pop);
    const std::optional<Date> depart = date(2026, 6, 1);
    const auto salaire = [&](int annee) {
        return bilan(cols, eps, fenetre_acquisition(Year{annee}, depart, depart)).salaire_de(Emploi::Prive);
    };
    CHECK(salaire(2025) == Cents{3'650'000});  // année civile entière
    CHECK(salaire(2026) == Cents{900'000});    // 90 jours, du 1/1 au 31/3 (et non 151)
}

TEST_CASE("Bilan : profil des salaires par âge", "[fast][engine]") {
    // Née en 1980 : 44 ans en 2024 (profil 0,8), 45 en 2025 (profil 1). Emploi à 36 500 € par an.
    SalaireParams loi;
    loi.profil_ages = {16, 22, 32, 44, 45, 55};
    loi.profil = {0.5, 0.5, 0.5, 0.8, 1.0, 1.0};
    loi.structure.fill(1.0);
    Population pop{Year{2026}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    add_episode(pop, p, date(2020, 1, 1), date(2025, 7, 1), EpisodeState::EmploymentFpSedentaire, Cents{3'650'000});
    add_episode(pop, p, date(2025, 7, 1), std::nullopt, EpisodeState::UnemploymentCompensated, Cents{0});
    const auto eps = all_episodes(pop);
    EpisodeColumns cols = columns(pop);
    CHECK(salaire_annuel(cols, eps[0], Year{2024}) == Cents{3'650'000});  // sans loi : salaire constant
    cols.salarie = SalarieColumns{&loi, pop.get<episodes::Person>(), pop.get<persons::BirthDate>(), {}, {}};
    CHECK(salaire_annuel(cols, eps[0], Year{2024}) == Cents{2'920'000});
    CHECK(salaire_annuel(cols, eps[0], Year{2025}) == Cents{3'650'000});
    // L'âge est celui atteint dans l'année : le profil change au 1er janvier, pas à l'anniversaire.
    const BilanAnnuel b24 = bilan(cols, eps, annee_civile(Year{2024}));
    CHECK(b24.salaire_de(Emploi::FpSedentaire) == Cents{2'920'000});
    CHECK(b24.salaire_public_temps_plein == Cents{2'920'000});
    // Une fenêtre sur deux années : chaque jour au salaire de son année (366 et 365 jours).
    const BilanAnnuel b = bilan(cols, eps, Fenetre{date(2024, 1, 1), date(2025, 7, 1)});
    CHECK(b.salaire_de(Emploi::FpSedentaire) == Cents{2'920'000 + 1'810'000});  // 181 jours à 100 €
    // Correction de structure : × 0,9 en 2024, × 1 en 2025.
    loi.structure_annees = {2000, 2005, 2010, 2015, 2020, 2023, 2024, 2025};
    loi.structure = {0.9, 0.9, 0.9, 0.9, 0.9, 0.9, 0.9, 1.0};
    CHECK(salaire_annuel(cols, eps[0], Year{2024}) == Cents{2'628'000});
    CHECK(salaire_annuel(cols, eps[0], Year{2025}) == Cents{3'650'000});
}
