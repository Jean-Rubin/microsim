// Nouvelle pension d'un retraité en cumul intégral, la règle (J4 bis, tâche 7).
//
// Les cas types S1 à S3 sont ceux de legislation/regime_general/tests/
// test_rg_nouvelle_pension.catala_fr (calculs détaillés à la main dans ce fichier et dans
// docs/sources-J4bis.md, § 9). Ils passent ici par les deux backends, avec les barèmes chargés
// depuis legislation/baremes/ et params/.

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}
constexpr Cents euros(std::int64_t e, std::int64_t centimes = 0) { return Cents{e * 100 + centimes}; }

/// Barèmes publiés. Après 2026, faute de valeurs publiées : PASS de 2026, coefficients de 1.
const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        const ValeursAnnuellesRg* de_2026 = r->valeurs(Year{2026});
        REQUIRE(de_2026 != nullptr);
        ValeursAnnuellesRg v = *de_2026;
        CHECK(v.plafond_annuel == euros(48'060));
        for (int y = 2027; y <= 2030; ++y) {
            v.annee = Year{y};
            r->annuel.push_back(v);
        }
        r->coefficients.push_back(TableCoefficientsRg{date(2027, 1, 1), date(2030, 12, 31), Year{1980},
                                                      std::vector<Coefficient>(50, Coefficient{1000})});
        const auto cumul = charger_cumul(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cumul_emploi_retraite.csv");
        REQUIRE(cumul.has_value());
        r->cumul = *cumul;
        return *std::move(r);
    }();
    return b;
}

struct Annee {
    int annee;
    Cents salaire;
    Trimestres trimestres{4};
    Jours jours{360};
};

/// Situation commune des cas types : celle de S1.
struct Cas {
    Date naissance = date(1959, 2, 10);
    Date effet = date(2026, 7, 1);
    std::optional<Date> deces{};
    std::vector<Annee> annees{{2023, euros(30'000)}, {2024, euros(30'000)}, {2025, euros(30'000)},
                              {2026, euros(15'000), Trimestres{4}, Jours{180}}};
    std::optional<Date> premiere = date(2023, 1, 1);
    Trimestres trimestres_premiere{0};
};

struct Resultat {
    Trimestres trimestres;
    Cents salaire;
    Cents pension;

    friend bool operator==(const Resultat&, const Resultat&) = default;
};
std::ostream& operator<<(std::ostream& os, const Resultat& r) {
    return os << r.trimestres.value() << " trimestres, " << r.salaire.value() << " et " << r.pension.value() << " centimes";
}

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, effet;
    std::vector<std::optional<Date>> deces, premiere;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> valides, trimestres_premiere;
    std::vector<Jours> jours;
    std::vector<Trimestres> trimestres;
    std::vector<Cents> moyen, pension;

    explicit Lot(const std::vector<Cas>& cas) {
        for (const Cas& c : cas) {
            person.emplace_back(static_cast<PersonId::rep>(person.size() + 7));
            naissance.push_back(c.naissance);
            effet.push_back(c.effet);
            deces.push_back(c.deces);
            premiere.push_back(c.premiere);
            trimestres_premiere.push_back(c.trimestres_premiere);
            for (const Annee& a : c.annees) {
                annee.emplace_back(a.annee);
                salaire.push_back(a.salaire);
                valides.push_back(a.trimestres);
                jours.push_back(a.jours);
            }
            offsets.push_back(static_cast<std::uint32_t>(annee.size()));
        }
        trimestres.assign(cas.size(), Trimestres{-1});
        moyen.assign(cas.size(), Cents{-1});
        pension.assign(cas.size(), Cents{-1});
    }
    template <class B>
    [[nodiscard]] BatchResult run(const B& backend) {
        return backend.nouvelle_pension_rg({.person = person,
                                            .date_naissance = naissance,
                                            .date_effet = effet,
                                            .date_deces = deces,
                                            .carriere = {offsets, annee, salaire, valides, jours},
                                            .effet_premiere_pension = premiere,
                                            .trimestres_premiere_pension = trimestres_premiere},
                                           {trimestres, moyen, pension});
    }
    [[nodiscard]] Resultat resultat(std::size_t i) const { return {trimestres[i], moyen[i], pension[i]}; }
};

template <class B>
Resultat calculer(const B& backend, const Cas& c) {
    Lot lot{{c}};
    REQUIRE(lot.run(backend).has_value());
    return lot.resultat(0);
}

/// S2, avec les plafonds réels : six années à 41 000 €, jusqu'à `derniere` comprise. Sans limite,
/// 41 000 × 50 % × 24 / 167 / 12 = 245,51 € par mois.
Cas s2(Date effet, int derniere) {
    Cas c{.effet = effet, .annees = {}};
    for (int y = derniere - 5; y <= derniere; ++y) {
        c.annees.push_back({y, euros(41'000)});
    }
    return c;
}

}  // namespace

TEMPLATE_TEST_CASE("nouvelle pension : cas types", "[fast][legislation][seconde_pension]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};

    SECTION("S1 : effet en 2026") {
        CHECK(calculer(backend, Cas{}) == Resultat{Trimestres{14}, euros(31'071, 43), euros(108, 53)});
    }
    SECTION("S2 : plafond de 5 % jusqu'aux effets de 2026") {
        CHECK(calculer(backend, s2(date(2026, 12, 1), 2025)).pension == euros(200, 25));
        CHECK(calculer(backend, s2(date(2027, 1, 1), 2026)) ==
              Resultat{Trimestres{24}, euros(41'000), euros(245, 51)});
        CHECK(calculer(backend, s2(date(2028, 1, 1), 2027)) ==
              Resultat{Trimestres{24}, euros(41'000), euros(245, 51)});
    }
    SECTION("S2 bis : première pension après 2027") {
        Cas c{.naissance = date(1960, 2, 10),
              .effet = date(2028, 7, 1),
              .annees = {{2027, euros(22'500), Trimestres{4}, Jours{270}},
                         {2028, euros(15'000), Trimestres{4}, Jours{180}}},
              .premiere = date(2027, 3, 1),
              .trimestres_premiere = Trimestres{3}};
        CHECK(calculer(backend, c) == Resultat{Trimestres{6}, euros(30'000), euros(44, 91)});
        // Quatre trimestres par an, les deux pensions comprises.
        c.premiere = date(2027, 7, 1);
        c.trimestres_premiere = Trimestres{4};
        CHECK(calculer(backend, c) == Resultat{Trimestres{4}, euros(30'000), euros(29, 94)});
        // Sans première pension du régime général, rien à déduire.
        c.premiere = std::nullopt;
        CHECK(calculer(backend, c).trimestres == Trimestres{6});
    }
    SECTION("S3 : décès pendant l'emploi") {
        Cas c{.effet = date(2026, 6, 1), .deces = date(2026, 5, 15)};
        c.annees.back() = {2026, euros(8'333, 33), Trimestres{4}, Jours{90}};
        const Resultat attendu{Trimestres{13}, euros(31'410, 26), euros(101, 88)};
        CHECK(calculer(backend, c) == attendu);
        c.effet = date(2026, 7, 1);
        c.deces = date(2026, 6, 20);
        CHECK(calculer(backend, c) == attendu);
    }
    SECTION("sans droit") {
        CHECK(calculer(backend, Cas{.annees = {}}) == Resultat{Trimestres{0}, Cents{0}, Cents{0}});
        // Un salaire trop faible pour un trimestre ne compte ni par son montant, ni par ses mois.
        Cas c{};
        c.annees.back().trimestres = Trimestres{0};
        CHECK(calculer(backend, c) == Resultat{Trimestres{12}, euros(31'250), euros(93, 56)});
    }
}

TEMPLATE_TEST_CASE("nouvelle pension : leviers de réforme", "[fast][legislation][seconde_pension]", CatalaBackend,
                   NativeBackend) {
    ReformeRg r;
    r.decalage_duree_requise = Trimestres{2};
    CHECK(calculer(TestType{baremes(), r}, Cas{}).pension == euros(107, 25));
    // Effet le 1er juillet 2026 : le décalage le vise s'il vaut dès cette date, pas après.
    r.decalage_duree_effet_a_partir_du = date(2026, 7, 1);
    CHECK(calculer(TestType{baremes(), r}, Cas{}).pension == euros(107, 25));
    r.decalage_duree_effet_a_partir_du = date(2026, 8, 1);
    CHECK(calculer(TestType{baremes(), r}, Cas{}).pension == euros(108, 53));
    r = {};
    r.taux_plein = Taux{40'000};
    CHECK(calculer(TestType{baremes(), r}, Cas{}).pension == euros(86, 83));
    r = {};
    r.trimestres_max_par_annee = Trimestres{2};
    // Deux par an au plus, dont les deux de 2026 : 8 trimestres. 108,5329 × 8 / 14 = 62,0188.
    CHECK(calculer(TestType{baremes(), r}, Cas{}).pension == euros(62, 2));
}

TEMPLATE_TEST_CASE("nouvelle pension : lignes refusées et barèmes absents", "[fast][legislation][seconde_pension]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    Cas milieu_du_mois;
    milieu_du_mois.effet = date(2026, 7, 15);
    Cas annee_future;
    annee_future.annees.push_back({2027, euros(30'000)});
    Cas sans_pass;
    sans_pass.effet = date(2031, 7, 1);
    Lot lot{{Cas{}, milieu_du_mois, annee_future, sans_pass, Cas{}}};
    const BatchResult r = lot.run(backend);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector{LegislationFailure{PersonId{8}, LegislationError::AssertionFailed},
                                   LegislationFailure{PersonId{9}, LegislationError::AssertionFailed},
                                   LegislationFailure{PersonId{10}, LegislationError::MissingBareme}});
    CHECK(lot.resultat(0).pension == euros(108, 53));
    CHECK(lot.resultat(4).pension == euros(108, 53));

    // Avant le 1er septembre 2023, aucune seconde pension n'existe.
    BaremesRg b = baremes();
    b.coefficients.push_back(
        TableCoefficientsRg{date(2023, 1, 1), date(2023, 12, 31), Year{1980}, std::vector<Coefficient>(44, Coefficient{1000})});
    Cas trop_tot{.effet = date(2023, 8, 1), .annees = {{2023, euros(17'500), Trimestres{4}, Jours{210}}}};
    Lot lot2{{trop_tot}};
    const BatchResult r2 = lot2.run(TestType{b});
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().front().error == LegislationError::AssertionFailed);
    trop_tot.effet = date(2023, 9, 1);
    CHECK(calculer(TestType{b}, trop_tot).trimestres == Trimestres{2});

    b.cumul.reset();
    Lot lot3{{Cas{}}};
    const BatchResult r3 = lot3.run(TestType{b});
    REQUIRE_FALSE(r3.has_value());
    CHECK(r3.error().front().error == LegislationError::MissingBareme);

    Lot mal_forme{{Cas{}}};
    mal_forme.offsets.back() = 9;
    const BatchResult r4 = mal_forme.run(backend);
    REQUIRE_FALSE(r4.has_value());
    CHECK(r4.error() == std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEMPLATE_TEST_CASE("nouvelle pension : points Agirc-Arrco de S1", "[fast][legislation][seconde_pension]",
                   CatalaBackend, NativeBackend) {
    // Tranche 1 seulement, sans coefficient ni majoration (ANI, art. 91) : les règles ordinaires
    // d'acquisition et de service suffisent. 99,11 + 94,74 + 92,14 + 46,07 = 332,06 points ;
    // 332,06 × 1,4386 / 12 = 39,81 €.
    const TestType backend{baremes()};
    const auto points = [&](int annee, Cents salaire, Jours jours) {
        const std::vector<PersonId> p{PersonId{1}};
        const std::vector<Cents> s{salaire}, sjr{Cents{0}};
        const std::vector<Jours> j{jours}, zero{Jours{0}};
        std::vector<CentiPoints> t1(1), t2(1);
        REQUIRE(backend.acquisition_agirc_arrco(Year{annee}, {p, s, j, sjr, zero}, {t1, t2}).has_value());
        return std::pair{t1[0], t2[0]};
    };
    const CentiPoints total = points(2023, euros(30'000), Jours{365}).first + points(2024, euros(30'000), Jours{366}).first +
                              points(2025, euros(30'000), Jours{365}).first + points(2026, euros(15'000), Jours{181}).first;
    CHECK(total == CentiPoints{33'206});
    // Au-delà du plafond de 46 368 €, la tranche 2 existe et ne compte pas.
    const auto [t1, t2] = points(2024, euros(60'000), Jours{366});
    CHECK(t1 == CentiPoints{14'643});
    CHECK(t2 > CentiPoints{0});

    const std::vector<PersonId> p{PersonId{1}};
    const std::vector<CentiPoints> pts{total}, majoration{CentiPoints{0}};
    const std::vector<Taux> un{Taux{100'000}};
    std::vector<Cents> servie(1), sans(1), sans_rien(1);
    REQUIRE(backend.service_agirc_arrco(Year{2026}, {p, pts, un, majoration}, {servie, sans, sans_rien}).has_value());
    CHECK(servie[0] == euros(39, 81));
}
