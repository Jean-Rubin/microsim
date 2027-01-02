// Régime général simplifié via l'adaptateur CatalaBackend (tâche 8).
//
// Les cas types sont ceux de legislation/regime_general/tests/*.catala_fr (calculs
// détaillés à la main dans ces fichiers) : on vérifie ici que l'adaptateur donne
// les mêmes résultats que Clerk, au centime, avec les barèmes chargés depuis
// legislation/baremes/. Les cas types de la liquidation passent aussi par le
// backend natif (décision de la tâche 12) : mêmes valeurs attendues.

#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/macro/hypotheses.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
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
    std::vector<Trimestres> avant_arret;
    std::vector<months> mois_avpf;
    std::vector<Trimestres> avpf;
    std::vector<Cents> porte;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;

    void add(Cents s, Jours j, Trimestres avant = Trimestres{4}, months parent = months{0}) {
        mois_avpf.push_back(parent);
        avpf.emplace_back(-1);
        avant_arret.push_back(avant);
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        salaire.push_back(s);
        jours.push_back(j);
        porte.emplace_back(-1);
        cotises.emplace_back(-1);
        assimiles.emplace_back(-1);
    }

    BatchResult run(const CatalaBackend& backend, Year annee) {
        return backend.acquisition_rg(annee, AcquisitionRgIn{person, salaire, jours, avant_arret, mois_avpf},
                                      AcquisitionRgOut{porte, cotises, assimiles, avpf});
    }
};

// --- Liquidation --------------------------------------------------------------------

struct Tranche {
    int debut;
    int fin;
    Cents salaire;
    std::int32_t trimestres;
    std::int32_t assimiles = 0;
    std::int32_t autres = 0;  ///< par an, dans les autres régimes de base
    std::int32_t avpf = 0;    ///< par an, comme parent au foyer
};

struct LotLiquidation {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<Trimestres> trimestres_enfants;
    std::vector<NombreEnfants> nombre_enfants;
    std::vector<NombreEnfants> enfants_eus;
    std::vector<Trimestres> enfants_autres_regimes;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut_activite;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> autres;
    std::vector<Trimestres> avpf;

    std::vector<StatutLiquidation> statut;
    std::vector<Date> aod;
    std::vector<Trimestres> requise;
    std::vector<Trimestres> duree;
    std::vector<Trimestres> duree_tous_regimes;
    std::vector<Trimestres> cotises_tous_regimes;
    std::vector<Cents> sam;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> surcote;
    std::vector<Taux> taux;
    std::vector<Cents> pension;
    std::vector<Cents> base;
    std::vector<Cents> montant_surcote;
    std::vector<Cents> base_taux_plein;

    /// Ajoute une personne ; renvoie son rang dans le lot.
    std::size_t add(Date n, Date e, const std::vector<Tranche>& carriere, Trimestres enfants = Trimestres{0},
                    NombreEnfants nombre = NombreEnfants{0}, NombreEnfants eus = NombreEnfants{0},
                    std::optional<Date> mort = std::nullopt, Trimestres publics = Trimestres{0}) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        naissance.push_back(n);
        effet.push_back(e);
        trimestres_enfants.push_back(enfants);
        nombre_enfants.push_back(nombre);
        enfants_eus.push_back(eus);
        enfants_autres_regimes.push_back(publics);
        deces.push_back(mort);
        debut_activite.push_back(std::nullopt);
        annee_2023.push_back(std::nullopt);
        for (const Tranche& t : carriere) {
            for (int y = t.debut; y <= t.fin; ++y) {
                annee.emplace_back(y);
                salaire.push_back(t.salaire);
                cotises.emplace_back(t.trimestres);
                assimiles.emplace_back(t.assimiles);
                autres.emplace_back(t.autres);
                avpf.emplace_back(t.avpf);
            }
        }
        offsets.push_back(static_cast<std::uint32_t>(annee.size()));
        statut.push_back(StatutLiquidation::DroitNonOuvert);
        aod.emplace_back();
        requise.emplace_back(-1);
        duree.emplace_back(-1);
        duree_tous_regimes.emplace_back(-1);
        cotises_tous_regimes.emplace_back(-1);
        sam.emplace_back(-1);
        decote.emplace_back(-1);
        surcote.emplace_back(-1);
        taux.emplace_back(-1);
        pension.emplace_back(-1);
        base.emplace_back(-1);
        montant_surcote.emplace_back(-1);
        base_taux_plein.emplace_back(-1);
        return person.size() - 1;
    }

    [[nodiscard]] LiquidationRgIn in() const {
        return LiquidationRgIn{person, naissance, effet, trimestres_enfants, nombre_enfants, enfants_eus,
                               enfants_autres_regimes, deces, CarriereLongueIn{debut_activite, annee_2023},
                               CarriereRg{offsets, annee, salaire, cotises, assimiles, autres, avpf}};
    }
    [[nodiscard]] LiquidationRgOut out() {
        return LiquidationRgOut{statut, aod, requise, duree, duree_tous_regimes, cotises_tous_regimes, sam,
                                decote, surcote, taux, pension, base, montant_surcote, base_taux_plein};
    }
    template <class B>
    BatchResult run(const B& backend) {
        return backend.liquidation_rg(in(), out());
    }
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

TEST_CASE("Régime général : acquisition, année de l'arrêt du compte", "[fast][legislation]") {
    // Mêmes cas que TestArretDuCompte (test_rg_acquisition.catala_fr) : circulaire CNAV n° 2018-04,
    // § 3.2, un compte arrêté au 30 juin ne reçoit que deux trimestres.
    const CatalaBackend backend{baremes()};
    LotAcquisition lot;
    lot.add(Cents{1'500'000}, Jours{0}, Trimestres{2});   // 8 trimestres de salaire → 2
    lot.add(Cents{200'000}, Jours{120}, Trimestres{2});   // 1 cotisé + 2 assimilés → 1 + 1
    lot.add(Cents{190'000}, Jours{0}, Trimestres{2});     // 1, sous la limite
    lot.add(Cents{0}, Jours{0}, Trimestres{0});           // effet de janvier à mars
    lot.add(Cents{1'500'000}, Jours{0}, Trimestres{4});   // compte ouvert

    REQUIRE(lot.run(backend, Year{2026}).has_value());
    CHECK(lot.porte[0] == Cents{1'500'000});
    CHECK(lot.cotises ==
          std::vector<Trimestres>{Trimestres{2}, Trimestres{1}, Trimestres{1}, Trimestres{0}, Trimestres{4}});
    CHECK(lot.assimiles ==
          std::vector<Trimestres>{Trimestres{0}, Trimestres{1}, Trimestres{0}, Trimestres{0}, Trimestres{0}});
}

TEST_CASE("Régime général : acquisition, assurance vieillesse des parents au foyer", "[fast][legislation]") {
    // Mêmes cas que TestParentsAuFoyer (test_rg_acquisition.catala_fr), avec les barèmes publiés.
    struct Cas {
        int annee;
        std::int64_t salaire;
        std::int32_t chomage;
        int mois;
        std::int32_t avant_arret;
        std::array<std::int32_t, 3> attendu;  ///< cotisés, de parent au foyer, assimilés
        std::int64_t compte;
    };
    const std::vector<Cas> cas{
        {1975, 0, 0, 12, 4, {0, 4, 0}, 202'944},
        {1975, 0, 0, 3, 4, {0, 2, 0}, 50'736},
        {1980, 100'000, 0, 6, 4, {2, 2, 0}, 292'636},
        {1990, 0, 0, 4, 4, {0, 3, 0}, 308'240},
        {1990, 1'800'000, 0, 4, 4, {4, 0, 0}, 1'997'692},  // au plafond
        {2005, 80'000, 0, 2, 4, {0, 2, 0}, 337'218},
        {2005, 0, 200, 2, 4, {0, 1, 3}, 257'218},
        {2016, 0, 0, 3, 4, {0, 3, 0}, 487'227},
        {2016, 0, 0, 4, 4, {0, 4, 0}, 649'636},
        {2024, 0, 0, 6, 2, {0, 2, 0}, 1'168'128},
    };
    const CatalaBackend backend{baremes()};
    for (const Cas& c : cas) {
        INFO(c.annee << ", " << c.mois << " mois, salaire " << c.salaire);
        LotAcquisition lot;
        lot.add(Cents{c.salaire}, Jours{c.chomage}, Trimestres{c.avant_arret}, months{c.mois});
        REQUIRE(lot.run(backend, Year{c.annee}).has_value());
        CHECK(std::array{lot.cotises[0].value(), lot.avpf[0].value(), lot.assimiles[0].value()} == c.attendu);
        CHECK(lot.porte[0] == Cents{c.compte});
    }
    // L'assiette n'existe pas avant 1972.
    LotAcquisition avant;
    avant.add(Cents{0}, Jours{0}, Trimestres{4}, months{12});
    const BatchResult r = avant.run(backend, Year{1971});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{avant.person[0], LegislationError::MissingBareme}});
}

TEST_CASE("Régime général : acquisition sans barème pour l'année", "[fast][legislation]") {
    const CatalaBackend backend{baremes()};
    LotAcquisition lot;
    lot.add(Cents{2'000'000}, Jours{0});
    lot.add(Cents{1'000'000}, Jours{0});
    // Série du PASS limitée à 1930-2026 : 2027 n'est pas extrapolée ici.
    const BatchResult r = lot.run(backend, Year{2027});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{lot.person[0], LegislationError::MissingBareme},
                                                       {lot.person[1], LegislationError::MissingBareme}});
}

TEST_CASE("Régime général : salaire validant un trimestre avant 2014", "[fast][legislation]") {
    // Mêmes cas que TestSalaireValidantPublie (test_rg_acquisition.catala_fr).
    const auto trimestres = [](const CatalaBackend& backend, int annee, std::int64_t salaire) {
        LotAcquisition lot;
        lot.add(Cents{salaire}, Jours{0});
        REQUIRE(lot.run(backend, Year{annee}).has_value());
        return lot.cotises[0].value();
    };
    const CatalaBackend backend{baremes()};
    CHECK(baremes().valeurs(Year{2013})->salaire_validant_un_trimestre == Cents{188'600});
    CHECK(baremes().valeurs(Year{1971})->salaire_validant_un_trimestre == Cents{6'670});
    CHECK_FALSE(baremes().valeurs(Year{2014})->salaire_validant_un_trimestre.has_value());
    CHECK(trimestres(backend, 2013, 377'199) == 1);
    CHECK(trimestres(backend, 2013, 377'200) == 2);
    CHECK(trimestres(backend, 1971, 20'000) == 2);
    CHECK(trimestres(backend, 1971, 20'010) == 3);
    // 2014 : 150 × 9,53 € = 1 429,50 €.
    CHECK(trimestres(backend, 2014, 142'949) == 0);
    CHECK(trimestres(backend, 2014, 142'950) == 1);
    // Le levier n'agit que depuis 2014.
    ReformeRg reforme;
    reforme.heures_smic_par_trimestre = std::chrono::hours{100};
    const CatalaBackend releve{baremes(), reforme};
    CHECK(trimestres(releve, 2013, 377'199) == 1);
    CHECK(trimestres(releve, 2014, 142'949) == 1);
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

TEMPLATE_TEST_CASE("Régime général : salaire annuel moyen d'une carrière de 1975 à 2015", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Cas 25 de test_rg_liquidation.catala_fr, avec les barèmes publiés, de l'acquisition à la
    // liquidation. Jusqu'en 1989, le salaire dépasse de 5 000 € le plafond de l'année ; ensuite,
    // il en vaut 60 %. Les 25 meilleures années sont 1975 à 1989 et 2006 à 2015.
    const std::vector<Cents> salaires{
        Cents{1003082}, Cents{1078087}, Cents{1160409}, Cents{1231755}, Cents{1317737}, Cents{1416523},
        Cents{1548239}, Cents{1750387}, Cents{1897653}, Cents{2018392}, Cents{2127241}, Cents{2210478},
        Cents{2280909}, Cents{2334876}, Cents{2409881}, Cents{1198615}, Cents{1260083}, Cents{1318257},
        Cents{1370395}, Cents{1400579}, Cents{1426374}, Cents{1474670}, Cents{1505953}, Cents{1546565},
        Cents{1588275}, Cents{1613521}, Cents{1640961}, Cents{1693440}, Cents{1751040}, Cents{1782720},
        Cents{1811520}, Cents{1864080}, Cents{1931040}, Cents{1996560}, Cents{2058480}, Cents{2077200},
        Cents{2121120}, Cents{2182320}, Cents{2221920}, Cents{2252880}, Cents{2282400}};
    const CatalaBackend acquisition{baremes()};  // sans double natif
    const TestType backend{baremes()};
    LotLiquidation lot;
    std::vector<Tranche> carriere;
    for (std::size_t k = 0; k < salaires.size(); ++k) {
        const int y = 1975 + static_cast<int>(k);
        LotAcquisition acquis;
        acquis.add(salaires[k], Jours{0});
        REQUIRE(acquis.run(acquisition, Year{y}).has_value());
        CHECK(acquis.cotises[0] == Trimestres{4});
        CHECK(acquis.porte[0] == (y < 1990 ? salaires[k] - Cents{500'000} : salaires[k]));
        carriere.push_back({y, y, acquis.porte[0], acquis.cotises[0].value()});
    }
    const std::size_t p = lot.add(date(1953, 12, 15), date(2016, 1, 1), carriere);
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.sam[p] == Cents{2'377'176});
    CHECK(lot.duree[p] == Trimestres{164});
    CHECK(lot.decote[p] == Trimestres{1});
    CHECK(lot.taux[p] == Taux{49'375});
    CHECK(lot.pension[p] == Cents{97'218});
}

TEMPLATE_TEST_CASE("Régime général : liquidation, cas types en un seul lot", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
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

TEMPLATE_TEST_CASE("Régime général : liquidation avec enfants (cas 12 et 13)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Mère née le 15/1/1962 ; calculs dans test_rg_liquidation.catala_fr.
    const Date naissance = date(1962, 1, 15);
    const auto huit = [](std::int32_t enfants) { return Trimestres{8 * enfants}; };
    SECTION("cas 12 : 0, 1, 2 et 3 enfants, effets au 1/8/2026 et au 1/9/2026") {
        struct Attendu {
            Date effet;
            std::int32_t enfants;
            Trimestres duree;
            Trimestres decote;
            Taux taux;
            Cents sam;
            Cents pension;
        };
        const Date aout = date(2026, 8, 1);
        const Date septembre = date(2026, 9, 1);
        const std::vector<Attendu> attendus{
            {aout, 0, Trimestres{144}, Trimestres{10}, Taux{43'750}, Cents{2'852'800}, Cents{88'622}},
            {aout, 1, Trimestres{152}, Trimestres{10}, Taux{43'750}, Cents{2'852'800}, Cents{93'546}},
            {aout, 2, Trimestres{160}, Trimestres{9}, Taux{44'375}, Cents{2'852'800}, Cents{99'876}},
            {aout, 3, Trimestres{168}, Trimestres{1}, Taux{49'375}, Cents{2'852'800}, Cents{116'686}},
            {septembre, 0, Trimestres{144}, Trimestres{10}, Taux{43'750}, Cents{2'852'800}, Cents{88'622}},
            {septembre, 1, Trimestres{152}, Trimestres{10}, Taux{43'750}, Cents{2'872'417}, Cents{94'189}},
            {septembre, 2, Trimestres{160}, Trimestres{9}, Taux{44'375}, Cents{2'892'522}, Cents{101'267}},
            {septembre, 3, Trimestres{168}, Trimestres{1}, Taux{49'375}, Cents{2'892'522}, Cents{118'311}}};
        const TestType backend{baremes()};
        LotLiquidation lot;
        for (const Attendu& a : attendus) {
            lot.add(naissance, a.effet, {{1990, 2025, k20000, 4}}, huit(a.enfants), NombreEnfants{a.enfants});
        }
        REQUIRE(lot.run(backend).has_value());
        for (std::size_t i = 0; i < attendus.size(); ++i) {
            const Attendu& a = attendus[i];
            INFO("enfants " << a.enfants << (a.effet == aout ? ", août" : ", septembre"));
            CHECK(lot.statut[i] == StatutLiquidation::Liquidee);
            CHECK(lot.requise[i] == Trimestres{169});
            CHECK(lot.duree[i] == a.duree);
            CHECK(lot.decote[i] == a.decote);
            CHECK(lot.surcote[i] == Trimestres{0});
            CHECK(lot.taux[i] == a.taux);
            CHECK(lot.sam[i] == a.sam);
            CHECK(lot.pension[i] == a.pension);
        }
    }
    SECTION("cas 13 : les trimestres pour enfants ouvrent la surcote sans en donner") {
        const TestType backend{baremes()};
        LotLiquidation lot;
        lot.add(naissance, date(2026, 9, 1), {{1984, 2025, k20000, 4}}, Trimestres{8}, NombreEnfants{1});
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.duree[0] == Trimestres{176});
        CHECK(lot.decote[0] == Trimestres{0});
        CHECK(lot.surcote[0] == Trimestres{5});
        CHECK(lot.sam[0] == Cents{3'194'167});
        CHECK(lot.pension[0] == Cents{141'408});
    }
    SECTION("cas 13 : leviers sur le nombre d'années") {
        const auto pension = [&](const ReformeRg& r) {
            const TestType backend{baremes(), r};
            LotLiquidation lot;
            lot.add(naissance, date(2026, 9, 1), {{1990, 2025, k20000, 4}}, Trimestres{8}, NombreEnfants{1});
            REQUIRE(lot.run(backend).has_value());
            return lot.pension[0];
        };
        ReformeRg vingt_ans;
        vingt_ans.nombre_annees_sam = std::chrono::years{20};
        CHECK(pension(vingt_ans) == Cents{97'444});
        ReformeRg sans_reduction;
        sans_reduction.reduction_annees_sam_un_enfant = std::chrono::years{0};
        CHECK(pension(sans_reduction) == Cents{93'546});
    }
}

TEMPLATE_TEST_CASE("Régime général : maximum de la pension (cas 14)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Exemple de la circulaire CNAV n° 2018-04, § 3.6 ; calculs dans
    // test_rg_liquidation.catala_fr. Plafond publié de 2017, coefficients égaux à 1.
    BaremesRg b = baremes();
    REQUIRE(b.valeurs(Year{2017})->plafond_annuel == Cents{3'922'800});
    b.coefficients = {TableCoefficientsRg{date(2017, 1, 1), date(2017, 12, 31), Year{1971},
                                          std::vector<Coefficient>(46, Coefficient{1000})}};
    const auto liquide = [&](Cents salaire, const ReformeRg& r = {}) {
        const TestType backend{b, r};
        LotLiquidation lot;
        lot.add(date(1952, 8, 10), date(2017, 10, 1), {{1971, 2016, salaire, 4}, {2017, 2017, salaire, 3}});
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.requise[0] == Trimestres{164});
        CHECK(lot.duree[0] == Trimestres{187});
        CHECK(lot.surcote[0] == Trimestres{17});
        CHECK(lot.sam[0] == salaire);
        // Pour la réversion : avant maximum, et surcote sur la pension ramenée au maximum.
        if (salaire == Cents{4'080'000}) {
            CHECK(lot.base[0] == Cents{170'000});
            CHECK(lot.base_taux_plein[0] == Cents{170'000});
            CHECK(lot.montant_surcote[0] == (r.taux_maximum_pension ? Cents{36'125} : Cents{34'733}));
        }
        return lot.pension[0];
    };
    CHECK(liquide(Cents{4'080'000}) == Cents{198'183});  // 1 700 € ramenés à 1 634,50 €
    CHECK(liquide(Cents{3'922'800}) == Cents{198'183});  // égale au maximum
    CHECK(liquide(Cents{3'900'000}) == Cents{197'031});  // sous le maximum
    ReformeRg r;
    r.taux_maximum_pension = Taux{100'000};
    CHECK(liquide(Cents{4'080'000}, r) == Cents{206'125});
}

namespace {

/// Barèmes des cas 15 à 17 et des cas types historiques : plafond donné pour l'année d'effet,
/// coefficients de 1948 à l'année précédente égaux à 1.
BaremesRg baremes_fictifs(const std::vector<std::pair<int, Cents>>& plafonds) {
    BaremesRg b;
    for (const auto& [y, plafond] : plafonds) {
        b.annuel.push_back(ValeursAnnuellesRg{Year{y}, plafond, Cents{1'202}});
        b.coefficients.push_back(
            TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1948},
                                std::vector<Coefficient>(static_cast<std::size_t>(y - 1948), Coefficient{1000})});
    }
    return b;
}

}  // namespace

TEMPLATE_TEST_CASE("Régime général : inapte au travail ou ex-invalide (L. 351-8, 2° et L. 351-1-5)",
                   "[fast][legislation][inaptitude]", CatalaBackend, NativeBackend) {
    // Calculs détaillés : tests/test_rg_liquidation.catala_fr, cas 15 (inaptitude). SAM de 26 344 €, 120 trimestres.
    const TestType backend{baremes()};
    LotLiquidation lot;
    const std::vector<Tranche> carriere{{1996, 2025, k20000, 4}};
    lot.add(date(1964, 1, 15), date(2026, 2, 1), carriere);   // 62 ans, inapte
    lot.add(date(1964, 1, 15), date(2026, 2, 1), carriere);   // le même jour, sans inaptitude
    lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere);  // après l'âge légal, inapte
    lot.add(date(1964, 1, 15), date(2026, 1, 1), carriere);   // un mois trop tôt, inapte
    const std::vector<std::optional<bool>> inapte{true, std::nullopt, true, true};
    LiquidationRgIn in = lot.in();
    in.inapte_ou_invalide = inapte;
    REQUIRE(backend.liquidation_rg(in, lot.out()).has_value());
    CHECK(lot.statut[0] == StatutLiquidation::Liquidee);
    CHECK(lot.aod[0] == date(2026, 1, 15));
    CHECK(lot.requise[0] == Trimestres{171});
    CHECK(lot.decote[0] == Trimestres{0});
    CHECK(lot.taux[0] == Taux{50'000});
    CHECK(lot.pension[0] == Cents{77'029});
    CHECK(lot.statut[1] == StatutLiquidation::DroitNonOuvert);
    CHECK(lot.statut[2] == StatutLiquidation::Liquidee);
    CHECK(lot.requise[2] == Trimestres{170});
    CHECK(lot.pension[2] == Cents{77'482});
    CHECK(lot.statut[3] == StatutLiquidation::DroitNonOuvert);

    in.inapte_ou_invalide = std::span{inapte}.first(2);  // ni vide, ni d'une ligne par personne
    CHECK_FALSE(backend.liquidation_rg(in, lot.out()).has_value());
}

TEMPLATE_TEST_CASE("Régime général : trimestres de parent au foyer (cas 26)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Calculs dans test_rg_liquidation.catala_fr. Coefficients égaux à 1.
    const TestType backend{baremes_fictifs({{2023, Cents{4'806'000}}})};
    const std::vector<Tranche> carriere{{1985, 1994, Cents{1'000'000}, 0, 0, 0, 4}, {1995, 2014, k20000, 4}};
    LotLiquidation lot;
    const std::size_t aout = lot.add(date(1961, 3, 10), date(2023, 8, 1), carriere);
    const std::size_t septembre = lot.add(date(1961, 3, 10), date(2023, 9, 1), carriere);
    const std::size_t partagee =
        lot.add(date(1961, 3, 10), date(2023, 9, 1), {{1990, 1990, Cents{1'000'000}, 2, 0, 1, 2}});
    const std::size_t sans_surcote = lot.add(date(1958, 2, 10), date(2023, 1, 1),
                                             {{1976, 2019, k20000, 4}, {2021, 2022, Cents{1'000'000}, 0, 0, 0, 4}});
    const std::size_t avec_surcote =
        lot.add(date(1958, 2, 10), date(2023, 1, 1), {{1976, 2019, k20000, 4}, {2021, 2022, k20000, 4}});
    REQUIRE(lot.run(backend).has_value());
    for (const std::size_t i : {aout, septembre}) {
        CHECK(lot.duree[i] == Trimestres{120});
        CHECK(lot.duree_tous_regimes[i] == Trimestres{120});
        CHECK(lot.sam[i] == Cents{1'800'000});
        CHECK(lot.decote[i] == Trimestres{19});
        CHECK(lot.taux[i] == Taux{38'125});
        CHECK(lot.pension[i] == Cents{40'848});
    }
    CHECK(lot.cotises_tous_regimes[aout] == Trimestres{80});
    CHECK(lot.cotises_tous_regimes[septembre] == Trimestres{104});
    CHECK(lot.duree_tous_regimes[partagee] == Trimestres{4});
    CHECK(lot.cotises_tous_regimes[partagee] == Trimestres{4});
    CHECK(lot.duree[sans_surcote] == Trimestres{184});
    CHECK(lot.surcote[sans_surcote] == Trimestres{0});
    CHECK(lot.duree[avec_surcote] == Trimestres{184});
    CHECK(lot.surcote[avec_surcote] == Trimestres{8});
}

TEMPLATE_TEST_CASE("Régime général : surcote parentale (cas 15)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Calculs dans test_rg_liquidation.catala_fr.
    const BaremesRg b = baremes_fictifs({{2028, Cents{4'806'000}}, {2029, Cents{4'806'000}}});
    struct Attendu {
        Date ouverture;
        Trimestres surcote;
        Cents pension;
    };
    const auto verifie = [&](Date naissance, Date effet, std::int32_t trimestres_2028, MajorationsEnfantsRg e,
                             const Attendu& a, const ReformeRg& r = {}) {
        const TestType backend{b, r};
        LotLiquidation lot;
        lot.add(naissance, effet, {{1985, 2027, k20000, 4}, {2028, 2028, k20000, trimestres_2028}}, e.trimestres,
                e.nombre, e.eus);
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.aod[0] == a.ouverture);
        CHECK(lot.surcote[0] == a.surcote);
        CHECK(lot.pension[0] == a.pension);
        CHECK(lot.base[0] == Cents{83'333});
        CHECK(lot.base_taux_plein[0] == Cents{83'333});
    };
    const MajorationsEnfantsRg mere{Trimestres{8}, NombreEnfants{1}, NombreEnfants{1}};
    const MajorationsEnfantsRg pere{Trimestres{0}, NombreEnfants{0}, NombreEnfants{3}};
    const Date juin = date(1965, 6, 15);  // âge d'ouverture : 63 ans
    const Date mars = date(1965, 3, 15);  // 62 ans et 9 mois
    verifie(juin, date(2028, 7, 1), 2, mere, {date(2028, 6, 15), Trimestres{4}, Cents{87'500}});
    verifie(juin, date(2028, 7, 1), 2, pere, {date(2028, 6, 15), Trimestres{0}, Cents{91'667}});
    verifie(juin, date(2029, 1, 1), 4, mere, {date(2028, 6, 15), Trimestres{6}, Cents{89'583}});
    verifie(mars, date(2028, 1, 1), 0, mere, {date(2027, 12, 15), Trimestres{0}, Cents{83'333}});
    // « Âge + 1 an » : la condition des 63 ans porte sur l'âge, pas sur la génération.
    ReformeRg un_an;
    un_an.decalage_age_ouverture_droits = months{12};
    verifie(mars, date(2029, 1, 1), 4, mere, {date(2028, 12, 15), Trimestres{4}, Cents{87'500}}, un_an);
    ReformeRg sans_anticipation;
    sans_anticipation.anticipation_surcote_parentale = months{0};
    verifie(juin, date(2028, 7, 1), 2, mere, {date(2028, 6, 15), Trimestres{0}, Cents{83'333}}, sans_anticipation);
    ReformeRg seuil_64;
    seuil_64.age_ouverture_surcote_parentale = months{64 * 12};
    verifie(juin, date(2028, 7, 1), 2, mere, {date(2028, 6, 15), Trimestres{0}, Cents{83'333}}, seuil_64);
}

TEMPLATE_TEST_CASE("Régime général : durée tous régimes d'un polypensionné (cas 19 à 24)", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Calculs dans test_rg_liquidation.catala_fr. Coefficients égaux à 1.
    constexpr Cents k30000{3'000'000};
    constexpr Cents kPlafond{4'806'000};
    const BaremesRg b = baremes_fictifs({{2026, kPlafond}, {2027, kPlafond}, {2028, kPlafond}, {2032, kPlafond},
                                         {2036, kPlafond}});
    const TestType backend{b};
    // Années de services publics, `trimestres` par an.
    const auto services = [](int debut, int fin, std::int32_t trimestres) {
        return Tranche{debut, fin, Cents{0}, 0, 0, trimestres};
    };
    const MajorationsEnfantsRg aucun{};
    struct Attendu {
        Trimestres duree;
        Trimestres tous_regimes;
        Trimestres decote;
        Trimestres surcote;
        Cents sam;
        Cents pension;
    };
    const auto verifie = [&](Date naissance, Date effet, const std::vector<Tranche>& carriere,
                             const MajorationsEnfantsRg& e, const Attendu& a) {
        LotLiquidation lot;
        lot.add(naissance, effet, carriere, e.trimestres, e.nombre, e.eus, std::nullopt, e.autres_regimes);
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.duree[0] == a.duree);
        CHECK(lot.duree_tous_regimes[0] == a.tous_regimes);
        CHECK(lot.decote[0] == a.decote);
        CHECK(lot.surcote[0] == a.surcote);
        CHECK(lot.sam[0] == a.sam);
        CHECK(lot.pension[0] == a.pension);
    };
    const auto trimestres = [](std::int32_t n) { return Trimestres{n}; };

    SECTION("cas 19 : P1, taux tous régimes et prorata au régime général") {
        const Date ne = date(1963, 11, 20);
        const Date effet = date(2026, 9, 1);
        verifie(ne, effet,
                {{1983, 1993, k30000, 4}, services(1994, 1994, 1), services(1995, 2025, 4), services(2026, 2026, 3)},
                aucun, {trimestres(44), trimestres(172), trimestres(0), trimestres(0), k30000, Cents{32'353}});
        verifie(ne, effet, {{1983, 1993, k30000, 4}}, aucun,
                {trimestres(44), trimestres(44), trimestres(17), trimestres(0), k30000, Cents{25'478}});
    }
    SECTION("cas 20 : P2, décote sur la durée tous régimes") {
        const Date nee = date(1968, 12, 15);
        const std::vector<Tranche> c{{1987, 1990, k30000, 4}, services(1991, 1991, 1), services(1992, 2029, 4),
                                     services(2030, 2030, 1)};
        verifie(nee, date(2032, 10, 1), c, aucun,
                {trimestres(16), trimestres(170), trimestres(2), trimestres(0), k30000, Cents{11'337}});
        verifie(nee, date(2036, 1, 1), c, aucun,
                {trimestres(16), trimestres(170), trimestres(0), trimestres(0), k30000, Cents{11'628}});
    }
    SECTION("cas 21 : quatre trimestres par an, tous régimes") {
        const std::vector<Tranche> c{{2016, 2016, k20000, 3, 0, 3},
                                     {2017, 2017, k20000, 2, 2, 4},
                                     {2018, 2018, k20000, 0, 0, 4},
                                     {2019, 2019, k20000, 1, 0, 1},
                                     {2020, 2020, k20000, 4, 0, 0}};
        const MajorationsEnfantsRg e{Trimestres{8}, NombreEnfants{1}, NombreEnfants{3}, Trimestres{6}};
        const auto durees = [&](const ReformeRg& r) {
            const TestType reforme{b, r};
            LotLiquidation lot;
            lot.add(date(1963, 11, 20), date(2026, 9, 1), c, e.trimestres, e.nombre, e.eus, std::nullopt,
                    e.autres_regimes);
            REQUIRE(lot.run(reforme).has_value());
            return std::vector{lot.duree[0], lot.duree_tous_regimes[0], lot.cotises_tous_regimes[0]};
        };
        CHECK(durees({}) == std::vector{Trimestres{20}, Trimestres{32}, Trimestres{18}});
        ReformeRg trois;
        trois.trimestres_max_par_annee = Trimestres{3};
        CHECK(durees(trois) == std::vector{Trimestres{20}, Trimestres{30}, Trimestres{15}});
    }
    SECTION("cas 22 : surcote, trimestres cotisés après l'âge dans la fonction publique") {
        const Date ne = date(1961, 1, 10);
        const Date effet = date(2027, 1, 1);
        verifie(ne, effet, {{1981, 2000, k30000, 4}, services(2001, 2026, 4)}, aucun,
                {trimestres(80), trimestres(184), trimestres(0), trimestres(15), k30000, Cents{70'685}});
        verifie(ne, effet, {{1981, 2000, k30000, 4}, services(2003, 2026, 4)}, aucun,
                {trimestres(80), trimestres(176), trimestres(0), trimestres(8), k30000, Cents{65'476}});
    }
    SECTION("cas 23 : enfants au régime public, surcote parentale et salaire annuel moyen") {
        const MajorationsEnfantsRg un_public{Trimestres{0}, NombreEnfants{0}, NombreEnfants{1}, Trimestres{4}};
        verifie(date(1965, 4, 10), date(2028, 7, 1),
                {{1986, 1995, k30000, 4}, services(1996, 2027, 4), services(2028, 2028, 2)}, un_public,
                {trimestres(40), trimestres(174), trimestres(0), trimestres(3), k30000, Cents{30'336}});
        const auto sam = [&](const MajorationsEnfantsRg& e) {
            LotLiquidation lot;
            lot.add(date(1963, 11, 20), date(2026, 9, 1),
                    {{1980, 2002, k30000, 4}, {2003, 2005, Cents{500'000}, 4}}, e.trimestres, e.nombre, e.eus,
                    std::nullopt, e.autres_regimes);
            REQUIRE(lot.run(backend).has_value());
            return lot.sam[0];
        };
        CHECK(sam({Trimestres{0}, NombreEnfants{0}, NombreEnfants{2}, Trimestres{8}}) == Cents{2'800'000});
        CHECK(sam({Trimestres{16}, NombreEnfants{2}, NombreEnfants{2}, Trimestres{0}}) == k30000);
        CHECK(sam({Trimestres{8}, NombreEnfants{1}, NombreEnfants{2}, Trimestres{4}}) == Cents{2'895'833});
    }
    SECTION("cas 24 : P3 et P11, à partir de la carrière effective") {
        verifie(date(1959, 9, 15), date(2026, 10, 1),
                {{1988, 1988, Cents{2'280'000}, 4}, {1989, 1989, Cents{1'140'000}, 2}, {1990, 2012, k30000, 4}}, aucun,
                {trimestres(98), trimestres(98), trimestres(0), trimestres(0), Cents{2'896'800}, Cents{70'830}});
        verifie(date(1964, 3, 15), date(2027, 1, 1), {{1990, 1999, k30000, 4}, services(2000, 2026, 4)},
                {Trimestres{0}, NombreEnfants{0}, NombreEnfants{2}, Trimestres{6}},
                {trimestres(40), trimestres(154), trimestres(16), trimestres(0), k30000, Cents{23'529}});
    }
}

// Cas types par période : calculs dans legislation/regime_general/tests/test_rg_historique.catala_fr.
namespace {

/// Quatre trimestres par an, salaire qui augmente de `pas` centimes chaque année.
std::vector<Tranche> carriere_historique(int debut, int fin, std::int64_t salaire = 1'000'000,
                                         std::int64_t pas = 10'000) {
    std::vector<Tranche> c;
    for (int a = debut; a <= fin; ++a) {
        c.push_back({a, a, Cents{salaire + pas * (a - debut)}, 4});
    }
    return c;
}

}  // namespace

TEMPLATE_TEST_CASE("Régime général historique, cas 1 : années du salaire annuel moyen", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{
        baremes_fictifs(
            {{1993, Cents{2'283'991}}, {1994, Cents{2'334'299}}, {1999, Cents{2'647'125}}, {2008, Cents{3'327'600}}})};
    LotLiquidation lot;
    lot.add(date(1930, 2, 10), date(1993, 3, 1), carriere_historique(1955, 1992));
    lot.add(date(1934, 2, 10), date(1994, 3, 1), carriere_historique(1954, 1993));
    lot.add(date(1936, 2, 10), date(1999, 3, 1), carriere_historique(1959, 1998));
    lot.add(date(1947, 12, 10), date(2008, 1, 1), carriere_historique(1968, 2007));
    lot.add(date(1948, 1, 10), date(2008, 2, 1), carriere_historique(1968, 2007));
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.sam == std::vector{Cents{1'325'000}, Cents{1'340'000}, Cents{1'330'000}, Cents{1'275'000}, Cents{1'270'000}});
    CHECK(lot.base == std::vector{Cents{55'208}, Cents{55'833}, Cents{55'417}, Cents{53'125}, Cents{52'917}});
}

TEMPLATE_TEST_CASE("Régime général historique, cas 2 : une pension avec décote par période",
                   "[fast][legislation][historique]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes_fictifs({{1992, Cents{2'197'095}},
                                            {2000, Cents{2'689'201}},
                                            {2007, Cents{3'218'400}},
                                            {2008, Cents{3'327'600}},
                                            {2013, Cents{3'703'200}}})};
    LotLiquidation lot;
    lot.add(date(1930, 3, 15), date(1992, 4, 1), carriere_historique(1957, 1991));
    lot.add(date(1938, 3, 15), date(2000, 4, 1), carriere_historique(1965, 1999));
    lot.add(date(1946, 3, 15), date(2007, 4, 1), carriere_historique(1970, 2006));
    lot.add(date(1944, 3, 15), date(2008, 7, 1), carriere_historique(1972, 2007));
    lot.add(date(1951, 3, 15), date(2013, 4, 1), carriere_historique(1973, 2012));
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.decote == std::vector{Trimestres{10}, Trimestres{12}, Trimestres{12}, Trimestres{3}, Trimestres{3}});
    CHECK(lot.taux == std::vector{Taux{37'500}, Taux{35'000}, Taux{37'250}, Taux{46'438}, Taux{47'750}});
    CHECK(lot.pension == std::vector{Cents{37'771}, Cents{34'572}, Cents{36'812}, Cents{45'826}, Cents{49'605}});
}

TEMPLATE_TEST_CASE("Régime général historique, cas 3 : surcote selon la période", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes_fictifs({{2003, Cents{2'918'400}},
                                            {2006, Cents{3'106'800}},
                                            {2008, Cents{3'327'600}},
                                            {2011, Cents{3'535'200}}})};
    LotLiquidation lot;
    lot.add(date(1941, 1, 10), date(2003, 12, 1), carriere_historique(1960, 2002));
    lot.add(date(1943, 1, 10), date(2006, 1, 1), carriere_historique(1963, 2005));
    lot.add(date(1943, 1, 10), date(2008, 1, 1), carriere_historique(1963, 2007));
    lot.add(date(1943, 1, 10), date(2011, 1, 1), carriere_historique(1963, 2010));
    lot.add(date(1943, 1, 10), date(2011, 1, 1), carriere_historique(1969, 2010));
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.surcote == std::vector{Trimestres{0}, Trimestres{8}, Trimestres{16}, Trimestres{28}, Trimestres{8}});
    CHECK(lot.montant_surcote == std::vector{Cents{0}, Cents{3'313}, Cents{8'406}, Cents{17'044}, Cents{5'479}});
    CHECK(lot.pension == std::vector{Cents{55'625}, Cents{58'521}, Cents{64'448}, Cents{74'336}, Cents{60'271}});
}

TEMPLATE_TEST_CASE("Régime général : majoration de 10 % et montants pour la réversion (cas 16 et 17)",
                   "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Exemples de la circulaire CNAV n° 2022-26, § 3.2 et 3.4 ; calculs dans
    // test_rg_liquidation.catala_fr.
    const BaremesRg b = baremes_fictifs({{2017, Cents{3'922'800}}, {2018, Cents{3'973'200}}});
    const auto liquide = [&](Date naissance, Date effet, const Tranche& carriere, std::int32_t eus,
                             const ReformeRg& r = {}) {
        const TestType backend{b, r};
        LotLiquidation lot;
        lot.add(naissance, effet, {carriere}, Trimestres{0}, NombreEnfants{0}, NombreEnfants{eus});
        REQUIRE(lot.run(backend).has_value());
        return MontantsPensionRg{lot.pension[0], lot.base[0], lot.montant_surcote[0], lot.base_taux_plein[0]};
    };
    SECTION("§ 3.2 : 600 + 22,50 + 62,25 €") {
        const Tranche c{1975, 2017, Cents{1'440'000}, 4};
        const auto pension = [&](std::int32_t eus, const ReformeRg& r = {}) {
            return liquide(date(1955, 1, 15), date(2018, 1, 1), c, eus, r);
        };
        CHECK(pension(3) == MontantsPensionRg{Cents{60'000 + 2'250 + 6'225}, Cents{60'000}, Cents{2'250}, Cents{60'000}});
        CHECK(pension(2) == MontantsPensionRg{Cents{62'250}, Cents{60'000}, Cents{2'250}, Cents{60'000}});
        ReformeRg deux;
        deux.nombre_enfants_majoration_pension = NombreEnfants{2};
        CHECK(pension(2, deux).total == Cents{68'475});
        ReformeRg vingt;
        vingt.taux_majoration_enfants = Taux{20'000};
        CHECK(pension(3, vingt).total == Cents{74'700});
    }
    SECTION("§ 3.4 : 10 % après le maximum") {
        CHECK(liquide(date(1956, 2, 15), date(2018, 3, 1), {1975, 2017, Cents{4'080'000}, 4}, 3) ==
              MontantsPensionRg{Cents{182'105}, Cents{170'000}, Cents{0}, Cents{170'000}});
    }
    SECTION("cas 17 : pension avec décote, puis droit non ouvert") {
        const Tranche c{1978, 2016, Cents{1'440'000}, 4};
        CHECK(liquide(date(1955, 1, 15), date(2017, 2, 1), c, 3) ==
              MontantsPensionRg{Cents{54'271}, Cents{49'337}, Cents{0}, Cents{56'386}});
        CHECK(liquide(date(1955, 1, 15), date(2017, 1, 1), c, 3) == MontantsPensionRg{});
    }
}

TEMPLATE_TEST_CASE("Régime général : assuré mort sans pension (cas 18)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};
    LotLiquidation lot;
    const std::vector<Tranche> carriere{{1996, 2025, k20000, 4}};
    const std::size_t mort = lot.add(date(1964, 1, 15), date(2026, 6, 1), carriere, Trimestres{0}, NombreEnfants{0},
                                     NombreEnfants{0}, date(2026, 5, 20));
    const std::size_t vivant = lot.add(date(1964, 1, 15), date(2026, 6, 1), carriere);
    const std::size_t en_surcote = lot.add(date(1958, 6, 20), date(2026, 7, 1), {{1980, 2022, k20000, 4}},
                                           Trimestres{16}, NombreEnfants{0}, NombreEnfants{0}, date(2022, 11, 10));
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.statut[mort] == StatutLiquidation::Liquidee);
    CHECK(lot.aod[mort] == date(2027, 1, 15));
    CHECK(lot.requise[mort] == Trimestres{171});
    CHECK(lot.decote[mort] == Trimestres{0});
    CHECK(lot.taux[mort] == Taux{50'000});
    CHECK(lot.pension[mort] == Cents{77'029});
    CHECK(lot.base[mort] == Cents{77'029});
    CHECK(lot.base_taux_plein[mort] == Cents{77'029});
    CHECK(lot.statut[vivant] == StatutLiquidation::DroitNonOuvert);
    CHECK(lot.pension[vivant] == Cents{0});
    CHECK(lot.duree[en_surcote] == Trimestres{188});
    CHECK(lot.surcote[en_surcote] == Trimestres{9});
    CHECK(lot.base[en_surcote] == Cents{147'790});
    CHECK(lot.montant_surcote[en_surcote] == Cents{16'626});
    CHECK(lot.pension[en_surcote] == Cents{164'416});
}

TEMPLATE_TEST_CASE("Régime général : trimestres pour enfants, cas types", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Cas 1 à 4 de test_rg_enfants.catala_fr.
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<Date> naissance;
    std::vector<QualiteParent> qualite;
    std::vector<Upbringing> upbringing;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut_activite;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<Trimestres> attendus;
    std::vector<NombreEnfants> eus_attendus;
    const auto cas = [&](Date e, Date n, QualiteParent q, Upbringing u, std::optional<Date> d, std::int32_t attendu) {
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size())});
        effet.push_back(e);
        naissance.push_back(n);
        qualite.push_back(q);
        upbringing.push_back(u);
        deces.push_back(d);
        attendus.emplace_back(attendu);
        eus_attendus.emplace_back(n < e ? 1 : 0);  // élevé ou non, mère ou père
    };
    using enum QualiteParent;
    using enum Upbringing;
    const Date e2040 = date(2040, 9, 1);
    // Cas 1 : couple de sexes différents.
    cas(e2040, date(2009, 12, 31), Mere, Raised, std::nullopt, 8);
    cas(e2040, date(2010, 1, 1), Mere, Raised, std::nullopt, 8);
    cas(e2040, date(2010, 1, 1), Pere, Raised, std::nullopt, 0);
    cas(e2040, date(2010, 1, 1), Mere, NotRaised, std::nullopt, 4);
    // Cas 2 : père survivant.
    cas(e2040, date(2012, 6, 15), Pere, Raised, date(2030, 6, 14), 4);
    cas(e2040, date(2012, 6, 15), Pere, Raised, date(2030, 6, 15), 0);
    cas(e2040, date(2009, 12, 31), Pere, Raised, date(2020, 6, 14), 0);
    cas(e2040, date(2012, 6, 15), Pere, NotRaised, date(2030, 6, 14), 0);
    cas(date(2025, 3, 1), date(2012, 6, 15), Pere, Raised, date(2025, 3, 1), 0);
    cas(date(2025, 3, 1), date(2012, 6, 15), Pere, Raised, date(2025, 2, 28), 4);
    // Cas 3 : parents de même sexe, enfant né le jour de l'effet.
    cas(e2040, date(2015, 6, 15), MereCoupleMemeSexe, Raised, std::nullopt, 6);
    cas(e2040, date(2015, 6, 15), AutreParentMemeSexe, Raised, std::nullopt, 2);
    // Cas 4 : pensions prenant effet avant avril 2010.
    const Date ne_1970 = date(1970, 6, 15);
    cas(date(2003, 8, 1), ne_1970, Mere, Raised, std::nullopt, 8);
    cas(date(2003, 8, 1), ne_1970, Mere, NotRaised, std::nullopt, 0);
    cas(date(2003, 8, 1), ne_1970, Pere, Raised, std::nullopt, 0);
    cas(date(2010, 3, 1), ne_1970, Mere, Raised, std::nullopt, 8);
    cas(date(2010, 3, 1), date(2006, 6, 15), Mere, Raised, std::nullopt, 4);
    cas(date(2010, 3, 1), ne_1970, Mere, NotRaised, std::nullopt, 0);
    cas(date(2010, 4, 1), ne_1970, Mere, NotRaised, std::nullopt, 4);
    cas(date(2015, 6, 1), date(2015, 6, 1), Mere, Raised, std::nullopt, 0);

    const EnfantsRgIn in{person, effet, naissance, qualite, upbringing, deces};
    std::vector<Trimestres> trimestres(person.size(), Trimestres{-1});
    std::vector<NombreEnfants> eus(person.size(), NombreEnfants{-1});
    REQUIRE(TestType{baremes()}.enfants_rg(in, EnfantsRgOut{trimestres, eus}).has_value());
    CHECK(trimestres == attendus);
    CHECK(eus == eus_attendus);
    CHECK(eus.back() == NombreEnfants{0});  // né le jour de l'effet

    SECTION("leviers : 6 trimestres de maternité, 5 d'éducation") {
        ReformeRg r;
        r.trimestres_maternite = Trimestres{6};
        r.trimestres_education = Trimestres{5};
        REQUIRE(TestType{baremes(), r}.enfants_rg(in, EnfantsRgOut{trimestres, eus}).has_value());
        CHECK(trimestres[0] == Trimestres{11});
        CHECK(trimestres[10] == Trimestres{8});  // 6 + partie entière de 5 / 2
    }
    SECTION("colonne trop courte : SizeMismatch") {
        const std::size_t court = person.size() - 1;
        for (const EnfantsRgOut& out : {EnfantsRgOut{std::span{trimestres}.first(court), eus},
                                        EnfantsRgOut{trimestres, std::span{eus}.first(court)}}) {
            const BatchResult r = TestType{baremes()}.enfants_rg(in, out);
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error() ==
                  std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
        }
    }
}

TEMPLATE_TEST_CASE("Régime général : leviers de réforme sur l'âge d'ouverture", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    SECTION("âge abaissé de 3 ans : décote au-delà de 20 trimestres (cas 2)") {
        ReformeRg reforme;
        reforme.decalage_age_ouverture_droits = months{-36};
        const TestType backend{baremes(), reforme};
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
        const TestType backend{baremes(), reforme};
        LotLiquidation lot;
        lot.add(date(1964, 1, 15), date(2026, 11, 1), carriere_cas1_2());
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.statut[0] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[0] == date(2027, 10, 15));
        CHECK(lot.pension[0] == Cents{0});
    }
}

namespace {

/// Carrière des cas 9 et 9 bis : 4 trimestres par an, 10 000 € + 500 € × (année − 1985).
std::vector<Tranche> carriere_croissante(int debut, int fin) {
    std::vector<Tranche> c;
    for (int a = debut; a <= fin; ++a) {
        c.push_back({a, a, Cents{1'000'000 + 50'000 * static_cast<std::int64_t>(a - 1985)}, 4});
    }
    return c;
}

/// Réforme fictive de la tâche 11 (scenarios/aod_plus_1an.toml).
ReformeRg reforme_aod_plus_12_mois() {
    ReformeRg r;
    r.decalage_age_ouverture_droits = months{12};
    r.decalage_aod_nes_a_partir_du = date(1965, 1, 1);
    r.decalage_aod_effet_a_partir_du = date(2028, 1, 1);
    return r;
}

/// Barèmes à croissance nulle : coefficients de revalorisation égaux à 1, comme
/// les coefficients fictifs des cas 9 et 9 bis.
BaremesRg baremes_croissance_nulle() {
    const macro::IndicesMacro zero{macro::croissance_nulle(), Year{1930}, Year{2070}};
    auto b = baremes_depuis_hypotheses(baremes(), zero, Year{1931}, Year{2070});
    REQUIRE(b.has_value());
    return *std::move(b);
}

}  // namespace

TEMPLATE_TEST_CASE("Régime général : durée requise allongée à compter d'une date (cas 9 ter)", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Carrière du cas 9 : né le 15/6/1965, effet le 1/7/2028, 172 trimestres pour 171 requis,
    // salaire annuel moyen de 25 000 €. Quatre trimestres de plus : 175 requis, trois manquent
    // (20 jusqu'à 67 ans) ; 25 000 × (50 % − 3 × 0,625 %) × 172/175 / 12
    // = 25 000 × 48,125 % × 0,982857 / 12 = 985,42 €.
    ReformeRg r;
    r.decalage_duree_requise = Trimestres{4};
    const auto liquide = [&](Date a_partir_du) {
        r.decalage_duree_effet_a_partir_du = a_partir_du;
        LotLiquidation lot;
        lot.add(date(1965, 6, 15), date(2028, 7, 1), carriere_croissante(1985, 2027));
        REQUIRE(lot.run(TestType{baremes_croissance_nulle(), r}).has_value());
        return std::tuple{lot.requise[0], lot.decote[0], lot.pension[0]};
    };
    CHECK((liquide(date(2028, 7, 1)) == std::tuple{Trimestres{175}, Trimestres{3}, Cents{98'542}}));
    CHECK((liquide(date(2028, 8, 1)) == std::tuple{Trimestres{171}, Trimestres{0}, Cents{104'167}}));
}

TEMPLATE_TEST_CASE("Régime général : réforme fictive AOD + 12 mois (cas 9 et 9 bis)", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    SECTION("cas 9 : départ décalé de 12 mois, pension recalculée à la main") {
        const TestType reference{baremes_croissance_nulle()};
        const TestType reforme{baremes_croissance_nulle(), reforme_aod_plus_12_mois()};
        LotLiquidation ref;
        ref.add(date(1965, 6, 15), date(2028, 7, 1), carriere_croissante(1985, 2027));
        REQUIRE(ref.run(reference).has_value());
        CHECK(ref.statut[0] == StatutLiquidation::Liquidee);
        CHECK(ref.aod[0] == date(2028, 6, 15));
        CHECK(ref.requise[0] == Trimestres{171});
        CHECK(ref.duree[0] == Trimestres{172});
        CHECK(ref.decote[0] == Trimestres{0});
        CHECK(ref.surcote[0] == Trimestres{0});
        CHECK(ref.taux[0] == Taux{50'000});
        CHECK(ref.sam[0] == Cents{2'500'000});
        CHECK(ref.pension[0] == Cents{104'167});

        LotLiquidation lot;
        const std::size_t meme_date = lot.add(date(1965, 6, 15), date(2028, 7, 1), carriere_croissante(1985, 2027));
        const std::size_t decale = lot.add(date(1965, 6, 15), date(2029, 7, 1), carriere_croissante(1985, 2028));
        REQUIRE(lot.run(reforme).has_value());
        CHECK(lot.statut[meme_date] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[meme_date] == date(2029, 6, 15));
        CHECK(lot.pension[meme_date] == Cents{0});
        CHECK(lot.statut[decale] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[decale] == date(2029, 6, 15));
        CHECK(lot.requise[decale] == Trimestres{171});
        CHECK(lot.duree[decale] == Trimestres{176});
        CHECK(lot.decote[decale] == Trimestres{0});
        CHECK(lot.surcote[decale] == Trimestres{0});
        CHECK(lot.taux[decale] == Taux{50'000});
        CHECK(lot.sam[decale] == Cents{2'550'000});
        CHECK(lot.pension[decale] == Cents{106'250});
    }
    SECTION("cas 9 bis : bornes de la génération et de la date d'effet") {
        const TestType reforme{baremes_croissance_nulle(), reforme_aod_plus_12_mois()};
        LotLiquidation lot;
        const std::size_t fin_1964 = lot.add(date(1964, 12, 31), date(2028, 1, 1), carriere_croissante(1985, 2026));
        const std::size_t debut_1965 = lot.add(date(1965, 1, 1), date(2028, 1, 1), carriere_croissante(1985, 2026));
        const std::size_t effet_avant = lot.add(date(1965, 1, 1), date(2027, 12, 1), carriere_croissante(1985, 2026));
        REQUIRE(lot.run(reforme).has_value());
        CHECK(lot.statut[fin_1964] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[fin_1964] == date(2027, 9, 30));
        CHECK(lot.statut[debut_1965] == StatutLiquidation::DroitNonOuvert);
        CHECK(lot.aod[debut_1965] == date(2028, 10, 1));
        CHECK(lot.statut[effet_avant] == StatutLiquidation::Liquidee);
        CHECK(lot.aod[effet_avant] == date(2027, 10, 1));
    }
}

TEST_CASE("Barèmes FP : les sédentaires ont le barème du régime général", "[fast][legislation]") {
    // L. 13 et L. 24 CPCMR renvoient à L. 161-17-2 et L. 161-17-3 CSS : fp_ages_durees.csv et
    // rg_parametres.catala_fr transcrivent le même texte, et doivent donner le même résultat.
    const auto fp = charger_baremes_fp(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    REQUIRE(fp.has_value());
    const CatalaBackend backend{baremes_croissance_nulle()};
    LotLiquidation lot;
    std::vector<ParametresFp> attendus;
    for (const Date effet : {date(2026, 8, 1), date(2026, 9, 1), date(2032, 1, 1)}) {
        // Le premier et le dernier jour de chaque trimestre de naissance, d'avril 1958 à 1970. Avant
        // 1958, la décote publique dépend de l'année d'ouverture (test_baremes_fp.cpp).
        for (int k = 1; k < 13 * 4; ++k) {
            const Date debut = date(1958 + k / 4, 1 + 3 * static_cast<unsigned>(k % 4), 1);
            for (const Date naissance : {debut, debut - std::chrono::days{1}, debut + std::chrono::days{61}}) {
                const auto p = parametres_fp(fp->parametres, CategorieFp::Sedentaire, naissance, effet);
                REQUIRE(p.has_value());
                attendus.push_back(*p);
                lot.add(naissance, effet, {{1990, 2020, k20000, 4}});
            }
        }
    }
    REQUIRE(lot.run(backend).has_value());
    for (std::size_t i = 0; i < attendus.size(); ++i) {
        const std::chrono::year_month_day n{lot.naissance[i]};
        CAPTURE(i);
        const std::chrono::year_month_day aod{lot.aod[i]};
        CHECK((aod.year() / aod.month() - n.year() / n.month()) == attendus[i].age_ouverture);
        CHECK(lot.requise[i] == attendus[i].duree_requise);
        CHECK(attendus[i].age_annulation_decote == months{67 * 12});
        CHECK(attendus[i].age_surcote == attendus[i].age_ouverture);
    }
}

TEMPLATE_TEST_CASE("Régime général : une ligne en échec n'interrompt pas le lot", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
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
        CHECK(baremes().valeurs(Year{1929}) == nullptr);
        CHECK(baremes().valeurs(Year{2027}) == nullptr);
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
            f << "# commentaire\n2025;4710000;1188;;arrêté;décret\n2026;4806000;1202;;arrêté;\n";
        }
        const auto r = charger_baremes_rg(dir);
        std::filesystem::remove_all(dir);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().ligne == 3);
        CHECK(r.error().message == "source absente");
    }
    SECTION("série datée de la réversion : dates croissantes et montants positifs") {
        const auto publies = std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes";
        const auto dir = std::filesystem::temp_directory_path() / "microsim_test_baremes_reversion";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        for (const char* f : {"pass_smic.csv", "coefficients_salaires.csv", "revalorisations.csv", "revalorisations_fp.csv", "revalorisation_2020.csv",
                              "majoration_exceptionnelle.csv", "avpf.csv",
                              "reversion_plafond_majoration.csv"}) {
            std::filesystem::copy_file(publies / f, dir / f);
        }
        const auto ligne_en_erreur = [&](const char* texte) {
            std::ofstream{dir / "reversion_minimum.csv"} << texte;
            const auto r = charger_baremes_rg(dir);
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error().fichier.filename() == "reversion_minimum.csv");
            return r.error().ligne;
        };
        CHECK(ligne_en_erreur("2020-01-01;347846;s\n2020-01-01;349237;s\n") == 2);
        CHECK(ligne_en_erreur("2020-01-01;0;s\n") == 1);
        CHECK(ligne_en_erreur("2020-02-30;347846;s\n") == 1);
        CHECK(ligne_en_erreur("# vide\n") == 0);
        std::filesystem::remove_all(dir);
    }
    SECTION("assiette des parents au foyer : années consécutives, jusqu'à la dernière") {
        const auto publies = std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes";
        const auto dir = std::filesystem::temp_directory_path() / "microsim_test_baremes_avpf";
        std::filesystem::remove_all(dir);
        std::filesystem::copy(publies, dir, std::filesystem::copy_options::recursive);
        const auto ligne_en_erreur = [&](const char* texte) {
            std::ofstream{dir / "avpf.csv"} << texte;
            const auto r = charger_baremes_rg(dir);
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error().fichier.filename() == "avpf.csv");
            return r.error().ligne;
        };
        CHECK(ligne_en_erreur("2024;1;s;169;s\n2026;1;s;169;s\n") == 2);  // 2025 manque
        CHECK(ligne_en_erreur("2025;1;s;169;s\n2026;0;s;169;s\n") == 2);
        CHECK(ligne_en_erreur("2024;1;s;169;s\n2025;1;s;169;s\n") == 0);  // 2026 manque
        std::filesystem::remove_all(dir);
    }
}

TEMPLATE_TEST_CASE("Régime général : salaires de l'année de la date d'effet (cas 1 bis)",
                   "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    LotLiquidation lot;
    // Cas 1, variante à 169 trimestres, plus une ligne 2026 : 100 000 €, 2 trimestres.
    // 2026 n'a pas de coefficient pour un effet en 2026 : la ligne doit passer.
    const std::size_t i = lot.add(date(1964, 1, 15), date(2026, 11, 1),
                                  {{1983, 1983, k20000, 1}, {1984, 2025, k20000, 4}, {2026, 2026, Cents{10'000'000}, 2}});
    REQUIRE(lot.run(backend).has_value());
    CHECK(lot.statut[i] == StatutLiquidation::Liquidee);
    CHECK(lot.duree[i] == Trimestres{171});
    CHECK(lot.decote[i] == Trimestres{0});
    CHECK(lot.surcote[i] == Trimestres{0});
    CHECK(lot.taux[i] == Taux{50'000});
    CHECK(lot.sam[i] == Cents{3'240'240});
    CHECK(lot.pension[i] == Cents{135'010});
}

TEST_CASE("Régime général : revalorisation au 1er janvier (cas types de Rg_service)", "[fast][legislation]") {
    // Coefficient de test 1,009 pour le 1er janvier 2027 (test_rg_service.catala_fr).
    BaremesRg b = baremes();
    b.revalorisation_pensions = {{date(2027, 1, 1), Taux{100'900}}};
    const CatalaBackend backend{b};

    std::vector<PersonId> person{PersonId{1}, PersonId{2}, PersonId{3}, PersonId{4}};
    std::vector<Cents> avant{Cents{100'000}, Cents{123'456}, Cents{100'050}, Cents{100'000}};
    std::vector<Date> effet{date(2026, 11, 1), date(2026, 11, 1), date(2026, 11, 1), date(2027, 1, 1)};
    std::vector<Cents> apres(4, Cents{-1});
    REQUIRE(backend.service_rg(Year{2027}, ServiceRgIn{person, avant, effet}, ServiceRgOut{apres}).has_value());
    CHECK(apres[0] == Cents{100'900});
    CHECK(apres[1] == Cents{124'567});
    CHECK(apres[2] == Cents{100'950});
    CHECK(apres[3] == Cents{100'000});

    ReformeRg reforme;
    reforme.sous_indexation = Taux{500};  // 0,5 point
    const CatalaBackend sous_indexe{b, reforme};
    REQUIRE(sous_indexe.service_rg(Year{2027}, ServiceRgIn{person, avant, effet}, ServiceRgOut{apres}).has_value());
    CHECK(apres[0] == Cents{100'400});

    // Année sans coefficient : MissingBareme pour tout le lot.
    const BatchResult r = backend.service_rg(Year{2028}, ServiceRgIn{person, avant, effet}, ServiceRgOut{apres});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().size() == 4);
    CHECK(r.error().front().error == LegislationError::MissingBareme);
}

TEMPLATE_TEST_CASE("Revalorisation de janvier 2020 : selon la pension totale", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    // Circulaire CNAV n° 2020-9, § 11.1 : chaque tranche comprend son plafond. Pension de 1 000 €.
    const TestType backend{baremes()};
    const std::vector<std::pair<Cents, Cents>> cas{
        {Cents{0}, Cents{101'000}},       {Cents{200'000}, Cents{101'000}}, {Cents{200'001}, Cents{100'800}},
        {Cents{200'800}, Cents{100'800}}, {Cents{200'801}, Cents{100'600}}, {Cents{201'200}, Cents{100'600}},
        {Cents{201'201}, Cents{100'400}}, {Cents{201'400}, Cents{100'400}}, {Cents{201'401}, Cents{100'300}}};
    for (const auto& [total, attendu] : cas) {
        INFO("pension totale de " << total.value() << " centimes");
        const std::vector<Cents> totaux{total};
        const auto servie = [&](Year annee, Date effet) {
            const std::vector<PersonId> person{PersonId{1}};
            const std::vector<Cents> avant{Cents{100'000}};
            const std::vector<Date> effets{effet};
            std::vector<Cents> apres{Cents{-1}};
            REQUIRE(backend.service_rg(annee, ServiceRgIn{person, avant, effets, totaux}, ServiceRgOut{apres}).has_value());
            return apres.front();
        };
        CHECK(servie(Year{2020}, date(2010, 6, 1)) == attendu);
        CHECK(servie(Year{2020}, date(2020, 1, 1)) == Cents{100'000});  // liquidée à ce niveau
        CHECK(servie(Year{2021}, date(2010, 6, 1)) == Cents{100'400});  // le total ne compte qu'en 2020
    }
}

TEST_CASE("Barèmes construits à partir des hypothèses macro (EAD-015)", "[fast][legislation]") {
    using std::chrono::years;
    // Base 2020 ; inflation 2 % et croissance réelle 1 % à partir de 2021, puis
    // inflation 1 % à partir de 2023.
    macro::HypothesesMacro h{Year{2020},
                             {macro::Palier{Year{2021}, Taux{2'000}, Taux{1'000}},
                              macro::Palier{Year{2023}, Taux{1'000}, Taux{1'000}}}};
    const macro::IndicesMacro idx{h, Year{2017}, Year{2026}};
    CHECK(idx.prix(Year{2019}) == 1.0);
    CHECK(idx.prix(Year{2020}) == 1.0);
    // Indices calculés à la main : I_p(2022) = 1,02² = 1,0404 ; I_p(2023) = 1,0404 × 1,01.
    CHECK(std::abs(idx.prix(Year{2022}) - 1.0404) < 1e-12);
    CHECK(std::abs(idx.prix(Year{2023}) - 1.050804) < 1e-12);
    CHECK(std::abs(idx.salaire(Year{2021}) - 1.0302) < 1e-12);

    auto b = baremes_depuis_hypotheses(baremes(), idx, Year{2018}, Year{2024});
    REQUIRE(b.has_value());
    // PASS 2020 publié : 41 136 € ; SMIC 2020 : 10,15 €.
    CHECK(b->valeurs(Year{2018})->plafond_annuel == Cents{4'113'600});  // euros 2020 constants
    CHECK(b->valeurs(Year{2020})->smic_horaire_1er_janvier == Cents{1015});
    // 2021 : 41 136 × 1,0302 = 42 378,3072 → 42 378,31 € ; 10,15 × 1,0302 = 10,45653 → 10,46 €.
    CHECK(b->valeurs(Year{2021})->plafond_annuel == Cents{4'237'831});
    CHECK(b->valeurs(Year{2021})->smic_horaire_1er_janvier == Cents{1046});
    // Coefficients pour un effet en 2023 : salaires de y revalorisés par
    // I_p(2022) / I_p(y − 1) : 2022 → 1,0404 / 1,02 = 1,02 ; 2021 → 1,0404 ; 2019 → 1,0404.
    const TableCoefficientsRg* t = b->table(date(2023, 6, 1));
    REQUIRE(t != nullptr);
    CHECK(coefficient(*t, Year{2022}) == Coefficient{1020});
    CHECK(coefficient(*t, Year{2021}) == Coefficient{1040});
    CHECK(coefficient(*t, Year{2019}) == Coefficient{1040});
    CHECK_FALSE(coefficient(*t, Year{2023}).has_value());
    // Effet en 2021 : tout le passé à 1,000 (euros constants jusqu'en 2020).
    CHECK(coefficient(*b->table(date(2021, 1, 1)), Year{2018}) == Coefficient{1000});
    // Revalorisation des pensions : 1er janvier 2022 → inflation 2021 = 2 % ;
    // 1er janvier 2024 → inflation 2023 = 1 % ; 1er janvier 2021 → 1,000.
    CHECK(b->revalorisation(Year{2021})->pour(date(2018, 1, 1)) == Taux{100'000});
    CHECK(b->revalorisation(Year{2022})->pour(date(2018, 1, 1)) == Taux{102'000});
    CHECK(b->revalorisation(Year{2024})->pour(date(2023, 12, 1)) == Taux{101'000});

    // Séries de la réversion : 3 478,46 € et 2 613,81 € en 2020, puis +2 % aux 1ers
    // janvier 2022 et 2023, +1 % en 2024, tronqués : 3 548,0292 → 3 548,02 € ;
    // 3 618,9804 → 3 618,98 € ; 3 655,1698 → 3 655,16 €. 2 666,0862 → 2 666,08 €.
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2017, 12, 31)) == std::nullopt);
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2018, 1, 1)) == Cents{347'846});
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2021, 12, 1)) == Cents{347'846});
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2022, 1, 1)) == Cents{354'802});
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2023, 7, 1)) == Cents{361'898});
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2024, 1, 1)) == Cents{365'516});
    CHECK(montant_en_vigueur(b->reversion_plafond_majoration, date(2022, 1, 1)) == Cents{266'608});

    // Croissance nulle : euros de 2020 constants partout.
    const macro::IndicesMacro zero{macro::croissance_nulle(), Year{1930}, Year{2070}};
    auto c = baremes_depuis_hypotheses(baremes(), zero, Year{1931}, Year{2070});
    REQUIRE(c.has_value());
    CHECK(c->valeurs(Year{2070})->plafond_annuel == Cents{4'113'600});
    CHECK(coefficient(*c->table(date(2070, 3, 1)), Year{1931}) == Coefficient{1000});
    CHECK(c->revalorisation(Year{2050})->pour(date(2018, 1, 1)) == Taux{100'000});
    CHECK(montant_en_vigueur(c->reversion_minimum, date(2070, 12, 1)) == Cents{347'846});

    // Année de base antérieure aux séries de la réversion : erreur.
    BaremesRg tardif = baremes();
    tardif.reversion_minimum = {MontantDateRg{date(2020, 1, 2), Cents{347'846}}};
    CHECK_FALSE(baremes_depuis_hypotheses(tardif, idx, Year{2018}, Year{2024}).has_value());

    // Indices trop courts : erreur, pas d'extrapolation.
    CHECK_FALSE(baremes_depuis_hypotheses(baremes(), idx, Year{2017}, Year{2024}).has_value());
}

TEST_CASE("hypothèses macroéconomiques : chargement d'un fichier de paliers", "[fast][legislation]") {
    // Fichiers écrits dans un répertoire temporaire propre au test. Valeurs de
    // test, pas celles du COR.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "microsim_test_hypotheses";
    std::filesystem::create_directories(dir);
    const auto write = [&](const char* name, const char* text) {
        const std::filesystem::path p = dir / name;
        std::ofstream{p} << text;
        return p;
    };

    const auto ok = macro::charger_hypotheses(write("ok.csv",
                                                    "# commentaire\n"
                                                    "annee_base;2020;source de test\n"
                                                    "\n"
                                                    "2021;1500;700;source de test\n"
                                                    "2030;1750;-200;source de test\n"));
    REQUIRE(ok.has_value());
    CHECK(ok->annee_base == Year{2020});
    REQUIRE(ok->paliers.size() == 2);
    CHECK(ok->taux(Year{2029}).inflation == Taux{1'500});
    CHECK(ok->taux(Year{2045}).croissance_salaire_reel == Taux{-200});

    const auto ligne_en_erreur = [&](const char* name, const char* text) {
        const auto r = macro::charger_hypotheses(write(name, text));
        REQUIRE_FALSE(r.has_value());
        return r.error().ligne;
    };
    CHECK(ligne_en_erreur("sans_source.csv", "annee_base;2020;s\n2021;1500;700;\n") == 2);
    CHECK(ligne_en_erreur("non_croissant.csv", "annee_base;2020;s\n2025;0;0;s\n2024;0;0;s\n") == 3);
    CHECK(ligne_en_erreur("avant_base.csv", "annee_base;2020;s\n2020;0;0;s\n") == 2);
    CHECK(ligne_en_erreur("base_apres.csv", "2021;0;0;s\nannee_base;2020;s\n") == 1);
    CHECK(ligne_en_erreur("taux_absurde.csv", "annee_base;2020;s\n2021;-100000;0;s\n") == 2);
    CHECK(ligne_en_erreur("sans_base.csv", "# vide\n") == 0);

    // Années observées : prix 80 puis 100, salaire absent la première année.
    const auto observe = macro::charger_hypotheses(write("observe.csv",
                                                         "annee_base;2020;s\n"
                                                         "observe;2018;80;;s\n"
                                                         "observe;2019;90;1800;s\n"
                                                         "observe;2020;100;2500;s\n"
                                                         "observe;2021;110;3000;s\n"
                                                         "2022;1000;0;s\n"));
    REQUIRE(observe.has_value());
    const macro::IndicesMacro i{*observe, Year{2016}, Year{2023}};
    CHECK(std::abs(i.prix(Year{2018}) - 0.8) < 1e-12);
    CHECK(std::abs(i.salaire(Year{2019}) - 0.72) < 1e-12);
    CHECK(std::abs(i.salaire(Year{2018}) - 0.64) < 1e-12);  // 0,72 × 80 / 90
    CHECK(std::abs(i.salaire(Year{2016}) - 0.64) < 1e-12);
    CHECK(i.salaire(Year{2020}) == 1.0);
    CHECK(std::abs(i.salaire(Year{2023}) - 1.2 * 1.01 * 1.01) < 1e-12);
    CHECK(std::abs(i.prix(Year{2022}) - 1.1 * 1.01) < 1e-12);
    CHECK(ligne_en_erreur("observe_trou.csv", "annee_base;2020;s\nobserve;2018;80;1;s\nobserve;2020;100;1;s\n") == 3);
    CHECK(ligne_en_erreur("observe_apres.csv", "annee_base;2020;s\n2021;0;0;s\nobserve;2022;80;1;s\n") == 3);
    CHECK(ligne_en_erreur("observe_salaire.csv", "annee_base;2020;s\nobserve;2019;80;1;s\nobserve;2020;100;;s\n") == 3);
    CHECK(ligne_en_erreur("observe_nul.csv", "annee_base;2020;s\nobserve;2020;0;1;s\n") == 2);
    CHECK(ligne_en_erreur("observe_puis_trou.csv", "annee_base;2020;s\nobserve;2020;100;1;s\n2022;0;0;s\n") == 3);
    CHECK(ligne_en_erreur("observe_sans_base.csv", "annee_base;2020;s\nobserve;2019;100;1;s\n") == 0);
    std::filesystem::remove_all(dir);
}

TEST_CASE("hypothèses macroéconomiques : fichier du scénario de référence du COR", "[fast][legislation]") {
    // Classeur du COR de juin 2026 et séries INSEE 001763852 et 010605954 (en-tête de
    // params/hypotheses_macro.csv).
    const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    CHECK(h->annee_base == Year{2020});
    REQUIRE(h->observations.size() == 125);  // 1901-2025
    CHECK(h->observations.front().annee == Year{1901});
    CHECK(h->observations.back().annee == Year{2025});
    CHECK(h->paliers.front().debut == Year{2026});
    CHECK(h->taux(Year{2026}).inflation == Taux{1'870});
    CHECK(h->taux(Year{2027}).inflation == Taux{1'610});
    CHECK(h->taux(Year{2028}).inflation == Taux{1'750});
    CHECK(h->taux(Year{2070}).inflation == Taux{1'750});
    CHECK(h->taux(Year{2026}).croissance_salaire_reel == Taux{-200});
    CHECK(h->taux(Year{2028}).croissance_salaire_reel == Taux{530});
    CHECK(h->taux(Year{2040}).croissance_salaire_reel == Taux{700});

    // Les barèmes se construisent sur tout l'horizon des tests (1901-2100).
    const macro::IndicesMacro idx{*h, Year{1900}, Year{2100}};
    CHECK(idx.prix(Year{2020}) == 1.0);
    CHECK(idx.salaire(Year{2020}) == 1.0);
    CHECK(idx.derniere_observee() == Year{2025});
    // Moyennes annuelles, base 2015 : 103,9833 en 2020 ; inflation de 2021 à 2024 : 1,55 %, 5,35 %,
    // 4,82 %, 1,85 %.
    CHECK(std::abs(idx.prix(Year{2024}) - 1.01554 * 1.05345 * 1.04822 * 1.01849) < 1e-4);
    // Prix de 1975 : 22,843 / 103,9833 ; salaire moyen : 5 508,66 € pour 36 231,10 € en 2020.
    CHECK(std::abs(idx.prix(Year{1975}) - 0.219680) < 1e-6);
    CHECK(std::abs(idx.salaire(Year{1975}) - 0.152042) < 1e-6);
    // Avant 1949, les salaires suivent les prix ; avant 1901, tout est constant.
    CHECK(std::abs(idx.salaire(Year{1938}) / idx.salaire(Year{1949}) - idx.prix(Year{1938}) / idx.prix(Year{1949})) <
          1e-12);
    CHECK(idx.prix(Year{1900}) == idx.prix(Year{1901}));
    CHECK(idx.salaire(Year{1900}) == idx.salaire(Year{1901}));
    // Une plage qui commence après les observations donne les mêmes indices.
    const macro::IndicesMacro tardifs{*h, Year{2030}, Year{2040}};
    CHECK(tardifs.prix(Year{2030}) == idx.prix(Year{2030}));
    CHECK(tardifs.salaire(Year{2040}) == idx.salaire(Year{2040}));
    // Salaire moyen du COR, en euros : 36 231 en 2020, 42 110 en 2025, 60 121 en 2040.
    CHECK(std::abs(idx.salaire(Year{2025}) - 42'110.0 / 36'231.0) < 1e-4);
    CHECK(std::abs(idx.salaire(Year{2040}) - 60'121.0 / 36'231.0) < 5e-4);
    auto b = baremes_depuis_hypotheses(baremes(), idx, Year{1901}, Year{2100});
    REQUIRE(b.has_value());
    // Publiée jusqu'en 2026, projetée ensuite : inflation de 2026, 1,87 %, au millième.
    CHECK(b->revalorisation(Year{2026})->pour(date(2018, 1, 1)) == Taux{100'900});
    CHECK(b->revalorisation(Year{2027})->pour(date(2018, 1, 1)) == Taux{101'900});
}

TEST_CASE("Tables de coefficients calculées de 1994 à 2025 : celles que publie la CNAV", "[fast][legislation]") {
    // Valeurs relevées dans les barèmes de la CNAV lus le 28/12/2026 (docs/sources-J5.md, § 1), en
    // millièmes. scripts/series-historiques.py compare toutes les années de toutes les tables ; ici,
    // la règle du C++ est comparée à huit d'entre elles.
    struct Publie {
        Date effet;
        std::vector<std::pair<int, int>> coefficients;
    };
    const std::vector<Publie> publies{
        {date(1994, 1, 1), {{1950, 54'823}, {1965, 9'551}, {1975, 3'443}, {1985, 1'238}, {1993, 1'020}}},
        {date(1995, 7, 1), {{1950, 55'757}, {1965, 9'713}, {1975, 3'501}, {1985, 1'258}, {1994, 1'017}}},
        {date(2009, 4, 1), {{1950, 69'415}, {1965, 12'084}, {1975, 4'351}, {1994, 1'258}, {2008, 1'018}}},
        {date(2015, 10, 1), {{1950, 74'032}, {1965, 12'886}, {1975, 4'639}, {1994, 1'340}, {2014, 1'001}}},
        // 2019 : 1,015 pour les salaires, alors que les pensions n'ont eu que 1,003.
        {date(2020, 1, 1), {{1950, 76'500}, {1975, 4'793}, {1994, 1'383}, {2018, 1'025}, {2019, 1'010}}},
        // 1er juillet 2022 : les salaires de 2022 sont revalorisés aussi.
        {date(2022, 7, 1), {{1950, 80'756}, {1975, 5'058}, {2018, 1'081}, {2021, 1'051}, {2022, 1'040}}},
        {date(2023, 1, 1), {{1950, 81'402}, {1975, 5'098}, {2018, 1'089}, {2021, 1'059}, {2022, 1'048}}},
        {date(2025, 1, 1), {{1950, 87'601}, {1975, 5'486}, {2018, 1'171}, {2022, 1'127}, {2024, 1'022}}},
    };
    for (const Publie& p : publies) {
        const TableCoefficientsRg* t = baremes().table(p.effet);
        REQUIRE(t != nullptr);
        CHECK(t->effet_debut == p.effet);
        for (const auto& [y, c] : p.coefficients) {
            CAPTURE(y, c);
            CHECK(coefficient(*t, Year{y}) == Coefficient{c});
        }
    }
    // La veille d'une revalorisation, la table précédente ; aucune date sans table depuis 1949.
    CHECK(baremes().table(date(2022, 6, 30))->effet_debut == date(2022, 1, 1));
    CHECK(baremes().table(date(2018, 5, 1))->effet_debut == date(2017, 10, 1));
    CHECK(baremes().table(date(1948, 12, 31)) == nullptr);
    const auto& tables = baremes().coefficients;
    REQUIRE(tables.front().effet_debut == date(1949, 1, 1));
    REQUIRE(tables.back().effet_fin == date(2026, 12, 31));
    for (std::size_t i = 0; i < tables.size(); ++i) {
        CHECK((i == 0 || tables[i].effet_debut == tables[i - 1].effet_fin + std::chrono::days{1}));
        // Tous les salaires que lit la liquidation, à partir de 1930.
        const Year derniere = std::chrono::year_month_day{tables[i].effet_fin}.year() - std::chrono::years{1};
        CHECK(coefficient(tables[i], Year{1930}).has_value());
        CHECK(coefficient(tables[i], derniere).has_value());
    }

    // La même règle, prolongée au 1er janvier 2026, redonne la table publiée pour 2026, pour tous
    // les salaires depuis 1947.
    std::vector<TableCoefficientsRg> depuis_2025{*baremes().table(date(2025, 1, 1))};
    const auto suite = tables_suivantes(depuis_2025.front(), baremes().revalorisation_salaires, date(2026, 12, 31));
    REQUIRE(suite.size() == 1);
    for (int y = 1947; y <= 2025; ++y) {
        CAPTURE(y);
        CHECK(coefficient(suite.front(), Year{y}) == coefficient(tables.back(), Year{y}));
    }
}

TEST_CASE("Revalorisation des pensions : dates publiées, selon la date d'effet", "[fast][legislation]") {
    const auto coefficient_de = [](int annee, Date effet) { return baremes().revalorisation(Year{annee})->pour(effet); };
    // 2022 : 1,011 au 1er janvier, 1,040 au 1er juillet, puis 1,008 au 1er janvier 2023. Le service
    // de 2023 applique les deux dernières : 1,04 × 1,008 = 1,04832.
    CHECK(coefficient_de(2022, date(2010, 1, 1)) == Taux{101'100});
    CHECK(coefficient_de(2023, date(2010, 1, 1)) == Taux{104'832});
    CHECK(coefficient_de(2023, date(2022, 1, 1)) == Taux{104'832});
    CHECK(coefficient_de(2023, date(2022, 6, 1)) == Taux{104'832});
    // Une pension qui prend effet le 1er juillet est liquidée sur des salaires déjà revalorisés.
    CHECK(coefficient_de(2023, date(2022, 7, 1)) == Taux{100'800});
    CHECK(coefficient_de(2023, date(2023, 1, 1)) == Taux{100'000});
    // 1er avril 2009 et 1er avril 2010 : un an d'écart, une seule revalorisation par service.
    CHECK(coefficient_de(2010, date(2000, 1, 1)) == Taux{101'000});
    CHECK(coefficient_de(2011, date(2000, 1, 1)) == Taux{100'900});
    // Rien en 2014, ni au 1er janvier 2015 ; 1,003 en 2019 pour les pensions.
    CHECK(coefficient_de(2015, date(2000, 1, 1)) == Taux{100'000});
    CHECK(coefficient_de(2019, date(2000, 1, 1)) == Taux{100'300});
    // Hors de la série : barème manquant.
    // Fonction publique : la valeur du point avant 2004 ; 1,5 % au 1er janvier
    // 2004, contre 1,7 % ; puis la même série.
    const auto publique = [](int annee, Date effet) {
        return baremes().revalorisation(Year{annee}, SerieRevalorisation::FonctionPublique)->pour(effet);
    };
    CHECK(publique(2003, date(2000, 1, 1)) == Taux{101'304});  // 1,006 en mars 2002 et 1,007 en décembre
    CHECK(publique(2004, date(2000, 1, 1)) == Taux{101'500});
    CHECK(coefficient_de(2004, date(2000, 1, 1)) == Taux{101'700});
    for (int y = 2005; y <= 2026; ++y) {
        CHECK(publique(y, date(2000, 1, 1)) == coefficient_de(y, date(2000, 1, 1)));
    }
    CHECK_FALSE(baremes().revalorisation(Year{1948}).has_value());
    CHECK_FALSE(baremes().revalorisation(Year{2027}).has_value());
}

TEST_CASE("Barèmes de simulation : valeurs publiées jusqu'en 2026, projetées ensuite", "[fast][legislation]") {
    const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    const macro::IndicesMacro idx{*h, Year{1900}, Year{2071}};
    const auto b = baremes_depuis_hypotheses(baremes(), idx, Year{1901}, Year{2071});
    REQUIRE(b.has_value());
    const auto annuel = [&](int y) {
        const ValeursAnnuellesRg* v = b->valeurs(Year{y});
        REQUIRE(v != nullptr);
        return std::pair{v->plafond_annuel, v->smic_horaire_1er_janvier};
    };
    // PASS et SMIC horaire au 1er janvier. 1975 : 33 000 F et 6,75 F ; 2005 : 30 192 € et 7,61 €.
    CHECK((annuel(1975) == std::pair{Cents{503'082}, Cents{103}}));
    CHECK((annuel(2005) == std::pair{Cents{3'019'200}, Cents{761}}));
    CHECK((annuel(2021) == std::pair{Cents{4'113'600}, Cents{1'025}}));
    CHECK((annuel(2026) == std::pair{Cents{4'806'000}, Cents{1'202}}));
    // 2027 : salaire moyen + 1,0161 × 1,0048 = + 2,0977 % ; 48 060 € → 49 068,17 € ; 12,02 € → 12,27 €.
    CHECK((annuel(2027) == std::pair{Cents{4'906'817}, Cents{1'227}}));
    // Assiette mensuelle des parents au foyer (R. 381-3) : 169 heures au SMIC de l'année précédente.
    // 2026 publiée : 169 × 11,88 € ; 2027 : 169 × 12,02 € ; 2028 : 169 × 12,27 €. Aucune avant 1972.
    CHECK(b->valeurs(Year{2026})->assiette_avpf_mensuelle == Cents{200'772});
    CHECK(b->valeurs(Year{2027})->assiette_avpf_mensuelle == Cents{203'138});
    CHECK(b->valeurs(Year{2028})->assiette_avpf_mensuelle == Cents{207'363});
    CHECK(b->valeurs(Year{1971})->assiette_avpf_mensuelle == Cents{0});
    // Avant 1930, le premier plafond suit les salaires, donc les prix ; le SMIC n'est jamais nul.
    CHECK(annuel(1920).first ==
          Cents{std::llround(1'646 * idx.prix(Year{1920}) / idx.prix(Year{1930}))});
    for (int y = 1901; y <= 2071; ++y) {
        CHECK(annuel(y).second >= Cents{1});
    }

    // Salaire validant un trimestre : publié jusqu'en 2013, celui de 1930 avant.
    CHECK(b->valeurs(Year{1910})->salaire_validant_un_trimestre == b->valeurs(Year{1930})->salaire_validant_un_trimestre);
    CHECK(b->valeurs(Year{1960})->salaire_validant_un_trimestre == Cents{2'759});
    CHECK_FALSE(b->valeurs(Year{2027})->salaire_validant_un_trimestre.has_value());

    // Coefficients des salaires : tables publiées, puis troncature. 1er janvier 2027, + 1,9 % :
    // 1975 : 5 535 × 1,019 = 5 640,165 → 5 640 ; 2025 : 1 009 × 1,019 = 1 028,171 → 1 028.
    CHECK(coefficient(*b->table(date(2015, 10, 1)), Year{1975}) == Coefficient{4'639});
    REQUIRE(coefficient(*b->table(date(2026, 3, 1)), Year{1975}) == Coefficient{5'535});
    CHECK(coefficient(*b->table(date(2027, 3, 1)), Year{1975}) == Coefficient{5'640});
    CHECK(coefficient(*b->table(date(2027, 3, 1)), Year{2025}) == Coefficient{1'028});
    CHECK(coefficient(*b->table(date(2027, 3, 1)), Year{2026}) == Coefficient{1'019});
    CHECK(b->table(date(2071, 12, 31)) != nullptr);
    // Salaires d'avant 1930 : coefficient de 1930, aucun n'entre dans le salaire annuel moyen.
    CHECK(coefficient(*b->table(date(1975, 1, 1)), Year{1926}) == coefficient(*b->table(date(1975, 1, 1)), Year{1930}));

    // Avant 1949 : coefficients neutres, sans barème manquant.
    CHECK(coefficient(*b->table(date(1940, 6, 1)), Year{1935}) == Coefficient{1000});
    CHECK(b->revalorisation(Year{1941})->pour(date(1930, 1, 1)) == Taux{100'000});
    CHECK(b->revalorisation(Year{1949})->pour(date(1930, 1, 1)) == Taux{117'000});

    // Séries datées : à leur date publiée, même en cours d'année.
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2022, 6, 30)) != montant_en_vigueur(b->reversion_minimum, date(2022, 7, 1)));
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2026, 1, 1)) == Cents{401'913});
    // 4 019,13 × 1,019 = 4 095,4934… → 4 095,49 € (tronqué).
    CHECK(montant_en_vigueur(b->reversion_minimum, date(2027, 1, 1)) == Cents{409'549});
    CHECK(minimum_en_vigueur(b->minimum_contributif, date(2023, 8, 31)) != minimum_en_vigueur(b->minimum_contributif, date(2023, 9, 1)));
    // Plafond des pensions : 1 468,00 € depuis décembre 2026 ; 1 410,89 × 1,020977 = 1 440,49 € en
    // 2027, au-dessous : il ne baisse pas.
    CHECK(montant_en_vigueur(b->minimum_contributif_plafond, date(2027, 1, 1)) == Cents{146'800});
    // Point Agirc-Arrco : 1,4587 € au 1er novembre 2026, encore en 2027 ; achat, 20,1877 € en 2026.
    CHECK(valeur_point_en_vigueur(b->agirc_arrco_valeur_service, date(2027, 6, 1)) == ValeurPoint{14'587});
    CHECK(valeur_point_en_vigueur(b->agirc_arrco_valeur_service, date(2020, 1, 1)) == ValeurPoint{12'714});
    CHECK(valeur_point_en_vigueur(b->agirc_arrco_valeur_achat, date(2026, 1, 1)) == ValeurPoint{201'877});
    // Avant 2019, salaires de référence de l'Arrco et de l'Agirc : publiés depuis 1957. Avant, ils suivent
    // le salaire moyen : un même salaire relatif donne autant de points.
    CHECK(valeur_point_en_vigueur(b->agirc_arrco_valeur_achat, date(1990, 1, 1)) == ValeurPoint{75'456});
    CHECK(valeur_point_en_vigueur(b->agirc_valeur_achat, date(1990, 1, 1)) == ValeurPoint{27'761});
    const auto en_1950 = [&](double valeur_1957) {
        return ValeurPoint{static_cast<ValeurPoint::rep>(
            std::llround(valeur_1957 * idx.salaire(Year{1950}) / idx.salaire(Year{1957})))};
    };
    CHECK(valeur_point_en_vigueur(b->agirc_arrco_valeur_achat, date(1950, 1, 1)) == en_1950(4'105));
    CHECK(valeur_point_en_vigueur(b->agirc_valeur_achat, date(1950, 1, 1)) == en_1950(1'768));
    // ASPA, minimum garanti, RAFP : publiés, puis prix de l'année précédente (+ 1,87 % en 2026).
    CHECK(aspa_en_vigueur(b->aspa, date(2020, 1, 1))->seul == Cents{1'083'840});
    CHECK(aspa_en_vigueur(b->aspa, date(2027, 1, 1))->seul == Cents{1'275'732});
    CHECK(valeurs_rafp_en_vigueur(b->rafp.valeurs, date(2005, 1, 1))->acquisition == ValeurPointRafp{100'000});
    CHECK(montant_en_vigueur(b->minimum_garanti, date(2027, 1, 1)) == Cents{1'670'280});

    // Une série qui ne va pas jusqu'en 2026 : erreur, pas d'extrapolation silencieuse.
    BaremesRg courte = baremes();
    courte.aspa.pop_back();
    CHECK_FALSE(baremes_depuis_hypotheses(courte, idx, Year{1901}, Year{2071}).has_value());
}
