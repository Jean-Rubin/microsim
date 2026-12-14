// Régime général simplifié via l'adaptateur CatalaBackend (tâche 8).
//
// Les cas types sont ceux de legislation/regime_general/tests/*.catala_fr (calculs
// détaillés à la main dans ces fichiers) : on vérifie ici que l'adaptateur donne
// les mêmes résultats que Clerk, au centime, avec les barèmes chargés depuis
// legislation/baremes/.

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::months;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        if (!r) {
            FAIL("barèmes : " << r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
        }
        return *std::move(r);
    }();
    return b;
}

// --- Acquisition --------------------------------------------------------------------

struct LotAcquisition {
    std::vector<PersonId> person;
    std::vector<Cents> salaire;
    std::vector<Jours> jours;
    std::vector<Cents> porte;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;

    void add(Cents s, Jours j) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        salaire.push_back(s);
        jours.push_back(j);
        porte.emplace_back(-1);
        cotises.emplace_back(-1);
        assimiles.emplace_back(-1);
    }

    BatchResult run(const CatalaBackend& backend, Year annee) {
        return backend.acquisition_rg(annee, AcquisitionRgIn{person, salaire, jours},
                                      AcquisitionRgOut{porte, cotises, assimiles});
    }
};

// --- Liquidation --------------------------------------------------------------------

struct Tranche {
    int debut;
    int fin;
    Cents salaire;
    std::int32_t trimestres;
};

struct LotLiquidation {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;

    std::vector<StatutLiquidation> statut;
    std::vector<Date> aod;
    std::vector<Trimestres> requise;
    std::vector<Trimestres> duree;
    std::vector<Cents> sam;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> surcote;
    std::vector<Taux> taux;
    std::vector<Cents> pension;

    /// Ajoute une personne ; renvoie son rang dans le lot.
    std::size_t add(Date n, Date e, const std::vector<Tranche>& carriere) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        naissance.push_back(n);
        effet.push_back(e);
        for (const Tranche& t : carriere) {
            for (int y = t.debut; y <= t.fin; ++y) {
                annee.emplace_back(y);
                salaire.push_back(t.salaire);
                cotises.emplace_back(t.trimestres);
                assimiles.emplace_back(0);
            }
        }
        offsets.push_back(static_cast<std::uint32_t>(annee.size()));
        statut.push_back(StatutLiquidation::DroitNonOuvert);
        aod.emplace_back();
        requise.emplace_back(-1);
        duree.emplace_back(-1);
        sam.emplace_back(-1);
        decote.emplace_back(-1);
        surcote.emplace_back(-1);
        taux.emplace_back(-1);
        pension.emplace_back(-1);
        return person.size() - 1;
    }

    [[nodiscard]] LiquidationRgIn in() const {
        return LiquidationRgIn{person, naissance, effet,
                               CarriereRg{offsets, annee, salaire, cotises, assimiles}};
    }
    [[nodiscard]] LiquidationRgOut out() {
        return LiquidationRgOut{statut, aod, requise, duree, sam, decote, surcote, taux, pension};
    }
    BatchResult run(const CatalaBackend& backend) { return backend.liquidation_rg(in(), out()); }
};

constexpr Cents k20000{2'000'000};

/// Carrière du cas type 1 : 1983 avec 2 trimestres, puis 1984 à 2025 complets.
std::vector<Tranche> carriere_cas1_2() { return {{1983, 1983, k20000, 2}, {1984, 2025, k20000, 4}}; }

}  // namespace

TEST_CASE("Régime général : acquisition, cas types 6 et 7 et chômage", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    LotAcquisition lot;
    lot.add(Cents{6'000'000}, Jours{0});  // cas 6 : au-dessus du PASS 2026 (48 060 €)
    lot.add(Cents{180'300}, Jours{0});    // cas 7 : 150 × 12,02 € = 1 803 €
    lot.add(Cents{180'299}, Jours{0});    // cas 7 : un centime de moins
    lot.add(Cents{540'900}, Jours{120});  // 3 cotisés + 2 assimilés, plafonné à 4
    lot.add(Cents{0}, Jours{120});        // 120 / 50 → 2 assimilés
    lot.add(Cents{0}, Jours{49});         // moins de 50 jours → 0

    REQUIRE(lot.run(backend, Year{2026}).has_value());
    CHECK(lot.porte == std::vector<Cents>{Cents{4'806'000}, Cents{180'300}, Cents{180'299}, Cents{540'900},
                                          Cents{0}, Cents{0}});
    CHECK(lot.cotises ==
          std::vector<Trimestres>{Trimestres{4}, Trimestres{1}, Trimestres{0}, Trimestres{3}, Trimestres{0},
                                  Trimestres{0}});
    CHECK(lot.assimiles ==
          std::vector<Trimestres>{Trimestres{0}, Trimestres{0}, Trimestres{0}, Trimestres{1}, Trimestres{2},
                                  Trimestres{0}});
}

TEST_CASE("Régime général : acquisition sans barème pour l'année", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    LotAcquisition lot;
    lot.add(Cents{2'000'000}, Jours{0});
    lot.add(Cents{1'000'000}, Jours{0});
    // Série PASS/SMIC limitée à 2014-2026 : 2013 n'est pas extrapolée.
    const BatchResult r = lot.run(backend, Year{2013});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{lot.person[0], LegislationError::MissingBareme},
                                                       {lot.person[1], LegislationError::MissingBareme}});
}

TEST_CASE("Régime général : levier de réforme sur l'acquisition", "[fast][legislation]") {
    ReformeRg reforme;
    reforme.heures_smic_par_trimestre = std::chrono::hours{200};  // règle d'avant 2014
    const CatalaBackend backend{baremes(), reforme};
    LotAcquisition lot;
    lot.add(Cents{240'400}, Jours{0});  // 200 × 12,02 € = 2 404 € → 1 trimestre
    lot.add(Cents{240'399}, Jours{0});
    REQUIRE(lot.run(backend, Year{2026}).has_value());
    CHECK(lot.cotises == std::vector<Trimestres>{Trimestres{1}, Trimestres{0}});
}

TEST_CASE("Régime général : liquidation, cas types en un seul lot", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    LotLiquidation lot;
    const std::size_t cas1 = lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
    const std::size_t cas1_manquant =
        lot.add(date(1964, 1, 15), date(2026, 11, 1), {{1983, 1983, k20000, 1}, {1984, 2025, k20000, 4}});
    const std::size_t cas2 = lot.add(date(1964, 1, 15), date(2026, 11, 1), {{1996, 2025, k20000, 4}});
    const std::size_t cas3_tot = lot.add(date(1964, 1, 15), date(2026, 10, 1), carriere_cas1_2());
    const std::size_t cas3_ne_1er_tot = lot.add(date(1964, 1, 1), date(2026, 9, 1), carriere_cas1_2());
    const std::size_t cas3_ne_1er = lot.add(date(1964, 1, 1), date(2026, 10, 1), carriere_cas1_2());
    const std::size_t cas4 = lot.add(date(1958, 6, 20), date(2026, 7, 1), {{1980, 2025, k20000, 4}});
    const std::size_t cas5 = lot.add(date(1964, 1, 15), date(2026, 11, 1),
                                     {{2007, 2007, Cents{100'000}, 0}, {2008, 2025, Cents{2'500'000}, 4}});
    const std::size_t cas8_aout = lot.add(date(1964, 1, 15), date(2026, 8, 1), carriere_cas1_2());
    const std::size_t cas8_sept = lot.add(date(1964, 1, 15), date(2026, 9, 1), carriere_cas1_2());

    REQUIRE(lot.run(backend).has_value());

    SECTION("cas 1 : durée exacte, puis un trimestre manquant") {
        CHECK(lot.statut[cas1] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[cas1] == date(2026, 10, 15));
        CHECK(lot.requise[cas1] == Trimestres{170});
        CHECK(lot.duree[cas1] == Trimestres{170});
        CHECK(lot.decote[cas1] == Trimestres{0});
        CHECK(lot.surcote[cas1] == Trimestres{0});
        CHECK(lot.taux[cas1] == Taux{50'000});
        CHECK(lot.sam[cas1] == Cents{3'240'240});
        CHECK(lot.pension[cas1] == Cents{135'010});

        CHECK(lot.duree[cas1_manquant] == Trimestres{169});
        CHECK(lot.decote[cas1_manquant] == Trimestres{1});
        CHECK(lot.taux[cas1_manquant] == Taux{49'375});
        CHECK(lot.sam[cas1_manquant] == Cents{3'240'240});
        CHECK(lot.pension[cas1_manquant] == Cents{132'538});
    }
    SECTION("cas 2 : décote maximale de la génération 1964") {
        CHECK(lot.duree[cas2] == Trimestres{120});
        CHECK(lot.decote[cas2] == Trimestres{17});
        CHECK(lot.taux[cas2] == Taux{39'375});
        CHECK(lot.sam[cas2] == Cents{2'634'400});
        CHECK(lot.pension[cas2] == Cents{61'017});
    }
    SECTION("cas 3 : départ le 1er du mois suivant l'âge d'ouverture") {
        CHECK(lot.statut[cas3_tot] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.pension[cas3_tot] == Cents{0});
        CHECK(lot.statut[cas3_ne_1er_tot] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.statut[cas3_ne_1er] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[cas3_ne_1er] == date(2026, 10, 1));
        CHECK(lot.pension[cas3_ne_1er] == Cents{135'010});
    }
    SECTION("cas 4 : surcote") {
        CHECK(lot.statut[cas4] == StatutLiquidation::Liquidee);
        CHECK(lot.requise[cas4] == Trimestres{167});
        CHECK(lot.duree[cas4] == Trimestres{184});
        CHECK(lot.taux[cas4] == Taux{50'000});
        CHECK(lot.surcote[cas4] == Trimestres{17});
        CHECK(lot.sam[cas4] == Cents{3'546'960});
        CHECK(lot.pension[cas4] == Cents{179'195});
    }
    SECTION("cas 5 : carrière de moins de 25 ans") {
        CHECK(lot.duree[cas5] == Trimestres{72});
        CHECK(lot.decote[cas5] == Trimestres{17});
        CHECK(lot.sam[cas5] == Cents{2'944'306});
        CHECK(lot.pension[cas5] == Cents{40'917});
    }
    SECTION("cas 8 : génération 1964 de part et d'autre du 1er septembre 2026") {
        CHECK(lot.statut[cas8_aout] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[cas8_aout] == date(2027, 1, 15));
        CHECK(lot.requise[cas8_aout] == Trimestres{171});
        CHECK(lot.pension[cas8_aout] == Cents{0});
        CHECK(lot.statut[cas8_sept] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[cas8_sept] == date(2026, 10, 15));
        CHECK(lot.requise[cas8_sept] == Trimestres{170});
    }
}

TEST_CASE("Régime général : leviers de réforme sur l'âge d'ouverture", "[fast][legislation]") {
    SECTION("âge abaissé de 3 ans : décote au-delà de 20 trimestres (cas 2)") {
        ReformeRg reforme;
        reforme.decalage_age_ouverture_droits = months{-36};
        const CatalaBackend backend{baremes(), reforme};
        LotLiquidation lot;
        lot.add(date(1966, 1, 15), date(2026, 9, 1), {{1991, 2025, k20000, 4}});
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.statut[0] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[0] == date(2026, 4, 15));
        CHECK(lot.requise[0] == Trimestres{172});
        CHECK(lot.decote[0] == Trimestres{26});
        CHECK(lot.taux[0] == Taux{33'750});
        CHECK(lot.sam[0] == Cents{2'811'760});
        CHECK(lot.pension[0] == Cents{64'368});
    }
    SECTION("âge relevé d'un an : droit non ouvert (cas 3)") {
        ReformeRg reforme;
        reforme.decalage_age_ouverture_droits = months{12};
        const CatalaBackend backend{baremes(), reforme};
        LotLiquidation lot;
        lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.statut[0] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[0] == date(2027, 10, 15));
        CHECK(lot.pension[0] == Cents{0});
    }
}

TEST_CASE("Régime général : une ligne en échec n'interrompt pas le lot", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    LotLiquidation lot;
    const std::size_t ok_avant = lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
    // Date d'effet en 2027 : aucune table de coefficients chargée.
    const std::size_t sans_table = lot.add(date(1964, 1, 15), date(2027, 1, 1), carriere_cas1_2());
    // Année de salaire antérieure à la table (1930) : pas de coefficient.
    const std::size_t annee_hors_table =
        lot.add(date(1964, 1, 15), date(2026, 11, 1), {{1920, 1920, k20000, 4}, {1984, 2025, k20000, 4}});
    // Date d'effet hors du 1er du mois : assertion du code Catala (R. 351-37).
    const std::size_t assertion = lot.add(date(1964, 1, 15), date(2026, 11, 2), carriere_cas1_2());
    const std::size_t ok_apres = lot.add(date(1958, 6, 20), date(2026, 7, 1), {{1980, 2025, k20000, 4}});

    const BatchResult r = lot.run(backend);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{
                           {lot.person[sans_table], LegislationError::MissingBareme},
                           {lot.person[annee_hors_table], LegislationError::MissingBareme},
                           {lot.person[assertion], LegislationError::AssertionFailed},
                       });
    // Les autres lignes, avant et après les échecs, sont calculées.
    CHECK(lot.pension[ok_avant] == Cents{135'010});
    CHECK(lot.pension[ok_apres] == Cents{179'195});
}

TEST_CASE("Régime général : lots mal formés", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    const std::vector<LegislationFailure> mismatch{{PersonId::invalid(), LegislationError::SizeMismatch}};

    SECTION("acquisition : colonne de sortie trop courte") {
        LotAcquisition lot;
        lot.add(Cents{0}, Jours{0});
        lot.add(Cents{0}, Jours{0});
        lot.porte.pop_back();
        const BatchResult r = lot.run(backend, Year{2026});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == mismatch);
    }
    SECTION("liquidation : offsets incohérents") {
        LotLiquidation lot;
        lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
        lot.offsets.back() += 1;
        const BatchResult r = lot.run(backend);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == mismatch);
    }
}

TEST_CASE("Régime général : appels concurrents depuis OpenMP", "[fast][legislation][omp]") {
    // Le runtime Catala n'est pas sûr en multi-thread : l'adaptateur sérialise
    // les appels (verrou de processus). Quatre threads calculent le même lot dans
    // leurs propres colonnes de sortie : résultats identiques, TSan muet.
    const CatalaBackend backend{baremes()};
    constexpr int kThreads = 4;
    std::vector<LotLiquidation> lots(kThreads);
    for (LotLiquidation& lot : lots) {
        lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
        lot.add(date(1958, 6, 20), date(2026, 7, 1), {{1980, 2025, k20000, 4}});
        lot.add(date(1964, 1, 15), date(2027, 1, 1), carriere_cas1_2());  // échec MissingBareme
    }
    std::vector<int> ok(kThreads, 0);
#pragma omp parallel for num_threads(kThreads) schedule(static, 1)
    for (int t = 0; t < kThreads; ++t) {
        const BatchResult r = lots[static_cast<std::size_t>(t)].run(backend);
        ok[static_cast<std::size_t>(t)] = !r.has_value() && r.error().size() == 1 ? 1 : 0;
    }
    for (std::size_t t = 0; t < static_cast<std::size_t>(kThreads); ++t) {
        CHECK(ok[t] == 1);
        CHECK(lots[t].pension == std::vector<Cents>{Cents{135'010}, Cents{179'195}, Cents{-1}});
        CHECK(lots[t].sam == lots[0].sam);
        CHECK(lots[t].taux == lots[0].taux);
    }
}

TEST_CASE("Barèmes RG : chargement et erreurs", "[fast][legislation]") {
    SECTION("valeurs sourcées 2026") {
        const ValeursAnnuellesRg* v = baremes().valeurs(Year{2026});
        REQUIRE(v != nullptr);
        CHECK(v->plafond_annuel == Cents{4'806'000});
        CHECK(v->smic_horaire_1er_janvier == Cents{1'202});
        CHECK(baremes().valeurs(Year{2013}) == nullptr);
        const TableCoefficientsRg* t = baremes().table(date(2026, 11, 1));
        REQUIRE(t != nullptr);
        CHECK(coefficient(*t, Year{1930}) == Coefficient{2'592'229});
        CHECK(coefficient(*t, Year{2025}) == Coefficient{1'009});
        CHECK_FALSE(coefficient(*t, Year{2026}).has_value());
        CHECK(baremes().table(date(2027, 1, 1)) == nullptr);
    }
    SECTION("ligne sans source : erreur avec son numéro") {
        const auto dir = std::filesystem::temp_directory_path() / "microsim_test_baremes_rg";
        std::filesystem::create_directories(dir);
        {
            std::ofstream f(dir / "pass_smic.csv");
            f << "# commentaire\n2025;4710000;1188;arrêté;décret\n2026;4806000;1202;arrêté;\n";
        }
        const auto r = charger_baremes_rg(dir);
        std::filesystem::remove_all(dir);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().ligne == 3);
        CHECK(r.error().message == "source absente");
    }
}
