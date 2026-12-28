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
    std::vector<Cents> porte;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;

    void add(Cents s, Jours j, Trimestres avant = Trimestres{4}) {
        avant_arret.push_back(avant);
        person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
        salaire.push_back(s);
        jours.push_back(j);
        porte.emplace_back(-1);
        cotises.emplace_back(-1);
        assimiles.emplace_back(-1);
    }

    BatchResult run(const CatalaBackend& backend, Year annee) {
        return backend.acquisition_rg(annee, AcquisitionRgIn{person, salaire, jours, avant_arret},
                                      AcquisitionRgOut{porte, cotises, assimiles});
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
                               CarriereRg{offsets, annee, salaire, cotises, assimiles, autres}};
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
    b.coefficients.push_back(TableCoefficientsRg{date(2017, 1, 1), date(2017, 12, 31), Year{1971},
                                                 std::vector<Coefficient>(46, Coefficient{1000})});
    const auto liquide = [&](Cents salaire, const ReformeRg& r = {}) {
        const TestType backend{b, r};
        LotLiquidation lot;
        lot.add(date(1951, 6, 10), date(2017, 10, 1), {{1971, 2016, salaire, 4}, {2017, 2017, salaire, 3}});
        REQUIRE(lot.run(backend).has_value());
        CHECK(lot.requise[0] == Trimestres{167});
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

/// Barèmes des cas 15 à 17 : plafond donné pour l'année d'effet, coefficients de
/// 1960 à l'année précédente égaux à 1.
BaremesRg baremes_fictifs(const std::vector<std::pair<int, Cents>>& plafonds) {
    BaremesRg b;
    for (const auto& [y, plafond] : plafonds) {
        b.annuel.push_back(ValeursAnnuellesRg{Year{y}, plafond, Cents{1'202}});
        b.coefficients.push_back(
            TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1960},
                                std::vector<Coefficient>(static_cast<std::size_t>(y - 1960), Coefficient{1000})});
    }
    return b;
}

}  // namespace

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
              MontantsPensionRg{Cents{53'175}, Cents{48'341}, Cents{0}, Cents{56'048}});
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
    // Cas 1 à 3 de test_rg_enfants.catala_fr.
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
        // Le premier et le dernier jour de chaque trimestre de naissance, de 1958 à 1970. Né
        // le 31 décembre 1957 : barème de 1958 des deux côtés (EAD-011).
        for (int k = 0; k < 13 * 4; ++k) {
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
    SECTION("série datée de la réversion : dates croissantes et montants positifs") {
        const auto publies = std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes";
        const auto dir = std::filesystem::temp_directory_path() / "microsim_test_baremes_reversion";
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        for (const char* f : {"pass_smic.csv", "coefficients_salaires.csv", "reversion_plafond_majoration.csv"}) {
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
    b.revalorisation_pensions = {RevalorisationPensionsRg{Year{2027}, Coefficient{1009}}};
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
    CHECK(b->revalorisation(Year{2021}) == Coefficient{1000});
    CHECK(b->revalorisation(Year{2022}) == Coefficient{1020});
    CHECK(b->revalorisation(Year{2024}) == Coefficient{1010});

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
    CHECK(c->revalorisation(Year{2050}) == Coefficient{1000});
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
    std::filesystem::remove_all(dir);
}

TEST_CASE("hypothèses macroéconomiques : fichier du scénario de référence du COR", "[fast][legislation]") {
    // Classeur du COR de juin 2026 et série INSEE 001763852 (en-tête de params/hypotheses_macro.csv).
    const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    CHECK(h->annee_base == Year{2020});
    CHECK(h->taux(Year{2022}).inflation == Taux{5'345});
    CHECK(h->taux(Year{2025}).inflation == Taux{888});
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
    // 2021-2024 : 1,01554 × 1,05345 × 1,04822 × 1,01849.
    CHECK(std::abs(idx.prix(Year{2024}) - 1.01554 * 1.05345 * 1.04822 * 1.01849) < 1e-12);
    // Salaire moyen du COR, en euros : 36 231 en 2020, 42 110 en 2025, 60 121 en 2040.
    CHECK(std::abs(idx.salaire(Year{2025}) - 42'110.0 / 36'231.0) < 1e-4);
    CHECK(std::abs(idx.salaire(Year{2040}) - 60'121.0 / 36'231.0) < 5e-4);
    auto b = baremes_depuis_hypotheses(baremes(), idx, Year{1901}, Year{2100});
    REQUIRE(b.has_value());
    // Revalorisation au 1/1/2023 = inflation 2022 : 1,05345 → 1,053 (au millième).
    CHECK(b->revalorisation(Year{2023}) == std::optional<Coefficient>{Coefficient{1'053}});
}
