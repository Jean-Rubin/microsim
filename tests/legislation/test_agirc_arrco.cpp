// Agirc-Arrco (J3, tâche 5) : acquisition des points.
//
// Les cas types sont ceux de legislation/agirc_arrco/tests/test_aa_acquisition.catala_fr
// (calculs détaillés à la main dans ce fichier) : on vérifie ici que l'adaptateur donne
// les mêmes points que Clerk, avec les barèmes chargés depuis legislation/baremes/. Le
// backend natif délègue cette famille à Catala : mêmes valeurs attendues.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"
#include "support/temp_dir.hpp"

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <tuple>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

struct Lot {
    std::vector<PersonId> person;
    std::vector<Cents> salaire;
    std::vector<Jours> jours_emploi;
    std::vector<Cents> reference;
    std::vector<Jours> jours_chomage;
    std::vector<CentiPoints> t1;
    std::vector<CentiPoints> t2;

    void add(Cents s, Jours emploi, Cents ref = Cents{0}, Jours chomage = Jours{0}) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        salaire.push_back(s);
        jours_emploi.push_back(emploi);
        reference.push_back(ref);
        jours_chomage.push_back(chomage);
        t1.emplace_back(-1);
        t2.emplace_back(-1);
    }

    template <class Backend>
    BatchResult run(const Backend& backend, Year annee) {
        return backend.acquisition_agirc_arrco(
            annee, AcquisitionAgircArrcoIn{person, salaire, jours_emploi, reference, jours_chomage},
            AcquisitionAgircArrcoOut{t1, t2});
    }
};

EpisodeColumns columns(const Population& pop) {
    return EpisodeColumns{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                          pop.get<episodes::Wage>()};
}

using LignePoints = std::tuple<Year, CentiPoints, CentiPoints>;

std::vector<LignePoints> points_de(const Population& pop, PersonId p) {
    std::vector<LignePoints> out;
    for (const DroitsAgircArrcoId r : pop.table<DroitsAgircArrco>().row_ids()) {
        if (pop.get<droits_agirc_arrco::Person>()[r] == p) {
            out.emplace_back(pop.get<droits_agirc_arrco::Year>()[r], pop.get<droits_agirc_arrco::PointsTranche1>()[r],
                             pop.get<droits_agirc_arrco::PointsTranche2>()[r]);
        }
    }
    return out;
}

}  // namespace

TEMPLATE_TEST_CASE("Agirc-Arrco : cas types de l'acquisition", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add(Cents{3'000'000}, Jours{365});                                  // 0 : cas 1, sous le plafond
    lot.add(Cents{4'806'000}, Jours{365});                                  // 1 : au plafond
    lot.add(Cents{6'000'000}, Jours{365});                                  // 2 : cas 2, au-dessus
    lot.add(Cents{40'000'000}, Jours{365});                                 // 3 : au-delà de huit plafonds
    lot.add(Cents{2'000'000}, Jours{73});                                   // 4 : cas 3, année incomplète
    lot.add(Cents{600'000}, Jours{73}, Cents{1'200'000}, Jours{146});       // 5 : cas 4, chômage
    lot.add(Cents{2'000'000}, Jours{73}, Cents{4'000'000}, Jours{146});     // 6 : idem, au-dessus du plafond
    lot.add(Cents{0}, Jours{0}, Cents{10'000'000}, Jours{73});              // 7 : référence > 4 plafonds
    lot.add(Cents{0}, Jours{0});                                            // 8 : cas 5, aucun emploi privé
    REQUIRE(lot.run(backend, Year{2026}).has_value());
    CHECK(lot.t1 == std::vector<CentiPoints>{CentiPoints{9'214}, CentiPoints{14'760}, CentiPoints{14'760},
                                             CentiPoints{14'760}, CentiPoints{2'952}, CentiPoints{5'528},
                                             CentiPoints{8'856}, CentiPoints{2'952}, CentiPoints{0}});
    CHECK(lot.t2 == std::vector<CentiPoints>{CentiPoints{0}, CentiPoints{0}, CentiPoints{10'055},
                                             CentiPoints{283'298}, CentiPoints{8'748}, CentiPoints{0},
                                             CentiPoints{26'243}, CentiPoints{24'283}, CentiPoints{0}});
}

TEST_CASE("Agirc-Arrco : arrondi des points et échecs", "[fast][legislation]") {
    BaremesRg b = baremes();
    SECTION("millième égal à 5 : centième supérieur (cas 6)") {
        // Valeur d'achat fictive de 40 € : 100 € × 6,20 % / 40 = 0,155 → 0,16 ; 99 € : 0,15345 → 0,15.
        b.agirc_arrco_valeur_achat = {{date(2026, 1, 1), ValeurPoint{400'000}}};
        const CatalaBackend backend{b};
        Lot lot;
        lot.add(Cents{10'000}, Jours{365});
        lot.add(Cents{9'900}, Jours{365});
        REQUIRE(lot.run(backend, Year{2026}).has_value());
        CHECK(lot.t1 == std::vector<CentiPoints>{CentiPoints{16}, CentiPoints{15}});
    }
    SECTION("année sans valeur d'achat : MissingBareme pour chaque ligne") {
        const CatalaBackend backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{365});
        lot.add(Cents{3'000'000}, Jours{365});
        const BatchResult r = lot.run(backend, Year{2018});  // le régime naît en 2019
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::MissingBareme},
                                                           {PersonId{101}, LegislationError::MissingBareme}});
    }
    SECTION("plus de jours que l'année : la ligne fautive seule échoue") {
        const CatalaBackend backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{300}, Cents{500'000}, Jours{66});  // 366 jours en 2026
        lot.add(Cents{3'000'000}, Jours{365});
        const BatchResult r = lot.run(backend, Year{2026});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{100}, LegislationError::AssertionFailed}});
        CHECK(lot.t1[1] == CentiPoints{9'214});
        // 2024 est bissextile : 366 jours sont acceptés.
        Lot bissextile;
        bissextile.add(Cents{3'000'000}, Jours{366});
        CHECK(bissextile.run(backend, Year{2024}).has_value());
    }
    SECTION("colonnes de longueurs différentes : SizeMismatch") {
        const CatalaBackend backend{b};
        Lot lot;
        lot.add(Cents{3'000'000}, Jours{365});
        lot.jours_chomage.clear();
        const BatchResult r = lot.run(backend, Year{2026});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
}

TEST_CASE("Agirc-Arrco : valeur d'achat du point, publiée et projetée", "[fast][legislation]") {
    const auto valeur = [](const BaremesRg& b, int annee) {
        return valeur_point_en_vigueur(b.agirc_arrco_valeur_achat, date(annee, 1, 1));
    };
    SECTION("série publiée") {
        CHECK(valeur(baremes(), 2020) == ValeurPoint{173'982});
        CHECK(valeur(baremes(), 2026) == ValeurPoint{201'877});
        CHECK_FALSE(valeur_point_en_vigueur(baremes().agirc_arrco_valeur_achat, date(2018, 12, 31)).has_value());
    }
    SECTION("ligne invalide : erreur avec son fichier et son numéro") {
        const TempDir dir;
        std::filesystem::copy(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes", dir.path(),
                              std::filesystem::copy_options::recursive);
        std::ofstream{dir.path() / "agirc_arrco_valeur_achat.csv"} << "2020-01-01;173982;s\n2021-01-01;0;s\n";
        const auto r = charger_baremes_rg(dir.path());
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().fichier.filename() == "agirc_arrco_valeur_achat.csv");
        CHECK(r.error().ligne == 2);
    }
    SECTION("projection : salaire moyen de l'année précédente") {
        // I_w(2021) = 1,02 × 1,01 = 1,0302. Euros de 2020 constants jusqu'en 2021, puis
        // 17,3982 × 1,0302 = 17,92362… → 17,9236 €.
        const macro::HypothesesMacro h{Year{2020}, {macro::Palier{Year{2021}, Taux{2'000}, Taux{1'000}}}};
        const macro::IndicesMacro idx{h, Year{2017}, Year{2024}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2024});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2018) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2021) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2022) == ValeurPoint{179'236});
    }
    SECTION("convention du COR à partir de 2038 : salaire moyen moins 0,86 point") {
        // Croissance nulle : 17,3982 × 0,9914 = 17,24857… ; × 0,9914² = 17,10023…
        const macro::IndicesMacro idx{macro::croissance_nulle(), Year{2017}, Year{2040}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2040});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2037) == ValeurPoint{173'982});
        CHECK(valeur(*b, 2038) == ValeurPoint{172'486});
        CHECK(valeur(*b, 2039) == ValeurPoint{171'002});
    }
    SECTION("hypothèses du COR : valeur de 2026 annoncée dans docs/sources-J3.md, § 6") {
        const macro::IndicesMacro idx{cor_hypotheses(), Year{2017}, Year{2030}};
        const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2030});
        REQUIRE(b.has_value());
        CHECK(valeur(*b, 2026) == ValeurPoint{207'617});
    }
}

TEST_CASE("Agirc-Arrco : du bilan aux entrées, emploi public écarté", "[fast][legislation]") {
    Population pop{Year{2022}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    // 2021 : privé 90 jours, chômage 153 jours, fonction publique 122 jours.
    std::vector<EpisodeId> eps;
    eps.push_back(add_episode(pop, p, date(2020, 6, 1), date(2021, 4, 1), EpisodeState::EmploymentPrivate,
                              Cents{2'400'000}));
    eps.push_back(add_episode(pop, p, date(2021, 4, 1), date(2021, 9, 1), EpisodeState::UnemploymentCompensated,
                              Cents{0}));
    eps.push_back(add_episode(pop, p, date(2021, 9, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire,
                              Cents{3'000'000}));
    const Fenetre f = annee_civile(Year{2021});
    const BilanAnnuel b = bilan(columns(pop), eps, f);
    const ChomageIndemnise c = chomage_apres_emploi(columns(pop), eps, Emploi::Prive, f);
    CHECK(acquiert_agirc_arrco(b, c));
    // Salaire : 24 000 × 90 / 365 = 5 917,81 €. Référence : 24 000 × 153 / 365 = 10 060,27 €.
    CHECK(entree_acquisition_agirc_arrco(b, c, 1.0) ==
          EntreeAcquisitionAgircArrco{Cents{591'781}, Jours{90}, Cents{1'006'027}, Jours{153}});
    // I_w = 1,1 : 6 509,591 → 6 509,59 € ; 11 066,297 → 11 066,30 €.
    CHECK(entree_acquisition_agirc_arrco(b, c, 1.1) ==
          EntreeAcquisitionAgircArrco{Cents{650'959}, Jours{90}, Cents{1'106'630}, Jours{153}});

    // 2022, emploi public seul : aucune ligne.
    const Fenetre g = annee_civile(Year{2022});
    CHECK_FALSE(acquiert_agirc_arrco(bilan(columns(pop), eps, g),
                                     chomage_apres_emploi(columns(pop), eps, Emploi::Prive, g)));
}

TEST_CASE("Agirc-Arrco : rejeu d'une carrière construite à la main", "[fast][legislation]") {
    // Barèmes constants avant 2020 : PASS 41 136 €, valeur d'achat 17,3982 €.
    Population pop{Year{2020}};
    const PersonId p = add_person(pop, add_household(pop), date(1980, 5, 10));
    add_episode(pop, p, date(2010, 1, 1), date(2012, 1, 1), EpisodeState::EmploymentPrivate, Cents{3'000'000});
    add_episode(pop, p, date(2012, 1, 1), date(2013, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2013, 1, 1), date(2014, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{4'000'000});
    add_episode(pop, p, date(2014, 1, 1), date(2015, 1, 1), EpisodeState::UnemploymentCompensated, Cents{0});
    add_episode(pop, p, date(2015, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{8'000'000});
    // Départ au 1er septembre 2019, à 64 ans.
    const PersonId q = add_person(pop, add_household(pop), date(1955, 3, 1));
    add_episode(pop, q, date(2018, 1, 1), date(2019, 9, 1), EpisodeState::EmploymentPrivate, Cents{3'650'000});
    add_episode(pop, q, date(2019, 9, 1), std::nullopt, EpisodeState::Retirement, Cents{0});

    const ContexteRg& ctx = reference_legislation();
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, DepartureParams{}, rng::Seed{0},
                            rng::Replication{0});
    REQUIRE(r.has_value());

    // 30 000 × 6,20 % / 17,3982 = 106,907… ; le chômage de 2012 donne autant, sur le salaire perdu.
    // 2013 (public) et 2014 (chômage après le public) : aucune ligne.
    // 80 000 € : 41 136 × 6,20 % / 17,3982 = 146,592… ; 38 864 × 17 % / 17,3982 = 379,745…
    const CentiPoints bas{10'691};
    const CentiPoints t1{14'659};
    const CentiPoints t2{37'975};
    const CentiPoints zero{0};
    CHECK(points_de(*r, p) == std::vector<LignePoints>{{Year{2010}, bas, zero}, {Year{2011}, bas, zero},
                                                       {Year{2012}, bas, zero}, {Year{2015}, t1, t2},
                                                       {Year{2016}, t1, t2}, {Year{2017}, t1, t2},
                                                       {Year{2018}, t1, t2}, {Year{2019}, t1, t2}});
    // 2018 : 36 500 × 6,20 % / 17,3982 = 130,070… 2019 : du 1er janvier au 31 août, 243
    // jours, donc 24 300 €, et non les 181 jours du compte du régime général (R. 351-1).
    // Plafond réduit : 41 136 × 243 / 365 = 27 386,43 €. 24 300 × 6,20 % / 17,3982 = 86,595…
    CHECK(points_de(*r, q) == std::vector<LignePoints>{{Year{2018}, CentiPoints{13'007}, zero},
                                                       {Year{2019}, CentiPoints{8'660}, zero}});
    CHECK(validate(*r).empty());
    CHECK(validate_droits(*r).empty());
    CHECK(audit_legislation(*r, ctx).empty());
}

TEST_CASE("Agirc-Arrco : lot par tranches, identique avec 1 et 4 threads", "[fast][legislation][omp]") {
    const ContexteRg& ctx = reference_legislation();
    constexpr std::size_t n = 20'000;  // 2 tranches de 16 384 lignes au plus
    const auto acquerir = [&](int threads, std::size_t par_lot) {
        const int saved = omp_get_max_threads();
        omp_set_num_threads(threads);
        std::vector<PointsAgircArrco> out;
        LotAcquisitionAgircArrco lot;
        for (std::size_t debut = 0; debut < n; debut += par_lot) {
            lot.commencer(ctx, Year{2026});
            for (std::size_t i = debut; i < std::min(n, debut + par_lot); ++i) {
                const auto k = static_cast<std::int32_t>(i);
                BilanAnnuel b;
                b.salaire[static_cast<std::size_t>(Emploi::Prive)] = Cents{(std::int64_t{k} * 7'919) % 9'000'000};
                b.jours[state_index(EpisodeState::EmploymentPrivate)] = Jours{365 - k % 200};
                lot.ajouter(PersonId{static_cast<std::uint32_t>(i)}, b,
                            ChomageIndemnise{Jours{k % 200}, Cents{10'000 * (k % 200)}});
            }
            REQUIRE(lot.executer(ctx).has_value());
            for (std::size_t i = 0; i < lot.size(); ++i) {
                out.push_back(lot.points(i));
            }
        }
        omp_set_num_threads(saved);
        return out;
    };
    const auto reference = acquerir(1, 5'000);
    REQUIRE(reference.size() == n);
    CHECK(acquerir(1, n) == reference);
    CHECK(acquerir(4, n) == reference);
    // Une année hors des indices fait échouer tout le lot, sans extrapolation.
    LotAcquisitionAgircArrco lot;
    lot.commencer(ctx, Year{2200});
    lot.ajouter(PersonId{7}, BilanAnnuel{}, ChomageIndemnise{});
    const BatchResult r = lot.executer(ctx);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{7}, LegislationError::MissingBareme}});
}
