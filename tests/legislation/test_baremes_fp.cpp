// Barèmes de la fonction publique (J4, tâche 2) : chargement, erreurs de format, lecture à une
// date et à un âge. Valeurs attendues : docs/sources-J4.md, § 2 à 4 et 7. L'égalité du barème
// des sédentaires et de celui du régime général est vérifiée dans test_regime_general.cpp.

#include "microsim/legislation/baremes_fp.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::months;
using std::chrono::years;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const std::filesystem::path kBaremes = std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes";
const std::filesystem::path kParts = std::filesystem::path{MICROSIM_PARAMS_DIR} / "fonction_publique.csv";

const BaremesFp& baremes() {
    static const BaremesFp b = [] {
        auto r = charger_baremes_fp(kBaremes);
        if (!r) {
            FAIL("barèmes : " << r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
        }
        return *std::move(r);
    }();
    return b;
}

ParametresFp active(Date naissance, Date effet) {
    const auto p = parametres_fp(baremes().parametres, CategorieFp::Active, naissance, effet);
    REQUIRE(p.has_value());
    return *p;
}

ParametresFp sedentaire(Date naissance, Date effet) {
    const auto p = parametres_fp(baremes().parametres, CategorieFp::Sedentaire, naissance, effet);
    REQUIRE(p.has_value());
    return *p;
}

constexpr ParametresFp parametres(months ouverture, int duree, months annulation, months surcote,
                                  int minoration = 1'250) {
    return ParametresFp{ouverture, Trimestres{duree}, annulation, surcote, Taux{minoration}};
}

constexpr months ans(int a, int m = 0) {
    return months{12 * a + m};
}

/// Copie des barèmes où un fichier est remplacé, le temps d'un chargement qui doit échouer.
class DossierModifie {
public:
    DossierModifie() : dossier_{std::filesystem::temp_directory_path() / "microsim_test_baremes_fp"} {
        std::filesystem::remove_all(dossier_);
        std::filesystem::create_directories(dossier_);
        for (const char* f : {"fp_ages_durees.csv", "minimum_garanti.csv", "point_indice.csv",
                              "rafp_valeurs_point.csv", "rafp_coefficients.csv"}) {
            std::filesystem::copy_file(kBaremes / f, dossier_ / f);
        }
    }
    DossierModifie(const DossierModifie&) = delete;
    DossierModifie& operator=(const DossierModifie&) = delete;
    ~DossierModifie() {
        std::error_code ec;
        std::filesystem::remove_all(dossier_, ec);
    }

    BaremeLoadError erreur(const char* fichier, const std::string& texte) const {
        std::ofstream{dossier_ / fichier} << texte;
        const auto r = charger_baremes_fp(dossier_);
        std::filesystem::copy_file(kBaremes / fichier, dossier_ / fichier,
                                   std::filesystem::copy_options::overwrite_existing);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().fichier.filename() == fichier);
        return r.error();
    }

private:
    std::filesystem::path dossier_;
};

}  // namespace

TEST_CASE("Barèmes FP : âges et durée d'un actif, avant et après la suspension", "[fast][legislation]") {
    const Date avant = date(2026, 8, 1);
    const Date apres = date(2026, 9, 1);

    // Effet à partir du 01/09/2026 : loi 2023-270, art. 10, XXIV, B et F ; décret 2023-435, art. 13, II, D.
    CHECK(active(date(1966, 8, 31), apres) == parametres(ans(57), 168, ans(62), ans(62)));
    CHECK(active(date(1966, 9, 1), apres) == parametres(ans(57, 3), 169, ans(62), ans(62, 3)));
    CHECK(active(date(1967, 12, 31), apres) == parametres(ans(57, 6), 169, ans(62), ans(62, 6)));
    CHECK(active(date(1968, 1, 1), apres) == parametres(ans(57, 9), 170, ans(62), ans(62, 9)));
    CHECK(active(date(1970, 3, 31), apres) == parametres(ans(57, 9), 170, ans(62), ans(62, 9)));
    CHECK(active(date(1970, 4, 1), apres) == parametres(ans(58), 171, ans(62), ans(63)));
    CHECK(active(date(1971, 6, 1), apres) == parametres(ans(58, 3), 172, ans(62), ans(63, 3)));
    CHECK(active(date(1972, 6, 1), apres) == parametres(ans(58, 6), 172, ans(62), ans(63, 6)));
    CHECK(active(date(1973, 12, 31), apres) == parametres(ans(58, 9), 172, ans(62), ans(63, 9)));
    CHECK(active(date(2000, 1, 1), apres) == parametres(ans(59), 172, ans(62), ans(64)));

    // Rédaction de 2023 : trois mois de plus par génération, sans interruption.
    CHECK(active(date(1969, 6, 1), avant) == parametres(ans(58), 171, ans(62), ans(63)));
    CHECK(active(date(1969, 6, 1), apres) == parametres(ans(57, 9), 170, ans(62), ans(62, 9)));
    CHECK(active(date(1973, 1, 1), avant) == parametres(ans(59), 171, ans(62), ans(64)));

    // Générations d'avant 09/1966 : même barème dans les deux rédactions, et avant 2023.
    // Annulation de la décote : limite d'âge moins 2 puis 1 trimestre (loi 2003-775, art. 66, III).
    for (const Date effet : {date(2020, 1, 1), avant, apres}) {
        CHECK(active(date(1961, 1, 1), effet) == parametres(ans(57), 167, ans(61, 6), ans(62)));
        CHECK(active(date(1962, 1, 1), effet) == parametres(ans(57), 167, ans(61, 9), ans(62)));
        CHECK(active(date(1963, 1, 1), effet) == parametres(ans(57), 167, ans(62), ans(62)));
        CHECK(active(date(1964, 1, 1), effet) == parametres(ans(57), 168, ans(62), ans(62)));
    }

    // Rédaction de 2014, effets d'avant le 01/09/2023 : 57 ans pour tous, et la durée des assurés
    // qui ont 60 ans l'année de ces 57 ans (loi 2003-775, art. 5, VI), donc nés trois ans plus tôt :
    // 1963, 168 ; 1964, 169 ; 1967, 170 ; 1970, 171 ; 1973, 172 (L. 161-17-3, rédaction de 2014).
    const Date veille = date(2023, 8, 1);
    CHECK(active(date(1966, 12, 31), veille) == parametres(ans(57), 168, ans(62), ans(62)));
    CHECK(active(date(1967, 1, 1), veille) == parametres(ans(57), 169, ans(62), ans(62)));
    CHECK(active(date(1969, 12, 31), veille) == parametres(ans(57), 169, ans(62), ans(62)));
    CHECK(active(date(1970, 1, 1), veille) == parametres(ans(57), 170, ans(62), ans(62)));
    CHECK(active(date(1972, 12, 31), veille) == parametres(ans(57), 170, ans(62), ans(62)));
    CHECK(active(date(1973, 1, 1), veille) == parametres(ans(57), 171, ans(62), ans(62)));
    CHECK(active(date(1976, 1, 1), veille) == parametres(ans(57), 172, ans(62), ans(62)));
    CHECK(active(date(1969, 6, 1), date(2020, 1, 1)) == active(date(1969, 6, 1), veille));
    // La réforme de 2023 commence le 1er septembre.
    CHECK(active(date(1969, 6, 1), date(2023, 9, 1)) == parametres(ans(58), 171, ans(62), ans(63)));

    // Une génération antérieure à la première ligne d'une rédaction garde la rédaction précédente.
    CHECK(active(date(1960, 12, 31), apres) == parametres(ans(57), 166, ans(61, 3), ans(62)));
    CHECK(active(date(1960, 12, 31), apres) == active(date(1960, 12, 31), date(2020, 1, 1)));
    CHECK(sedentaire(date(1957, 12, 31), apres) == parametres(ans(62), 166, ans(66, 9), ans(62)));
    // Sans aucune ligne, rien n'est inventé.
    CHECK_FALSE(parametres_fp({}, CategorieFp::Active, date(1961, 1, 1), apres).has_value());
}

TEST_CASE("Barèmes FP : montée en charge de 2003 et relèvement des âges de 2010, recalculés", "[fast][legislation]") {
    // Avant 2004 : 60 ou 55 ans, 150 trimestres, aucune décote, quelle que soit la génération.
    for (const int ne : {1925, 1948, 1953, 1970}) {
        CHECK(sedentaire(date(ne, 5, 3), date(2003, 12, 1)) == parametres(ans(60), 150, ans(60), ans(60), 0));
        CHECK(active(date(ne, 5, 3), date(2003, 12, 1)) == parametres(ans(55), 150, ans(55), ans(60), 0));
    }
    // Ensuite, chaque jour de naissance est rapporté à son année d'ouverture, puis aux règles de cette
    // année : loi n° 2003-775, art. 5 et 66, II et III ; décret n° 2011-2103, art. 1 et 2.
    const auto releve = [](int an, int mois) {
        return an < 1951 || (an == 1951 && mois < 7) ? 0 : an == 1951 ? 4 : an == 1952 ? 9 : an == 1953 ? 14 : an == 1954 ? 19 : 24;
    };
    const auto duree_de_la_generation = [](int ne) {
        return ne <= 1948 ? 160 : ne <= 1953 ? 160 + (ne - 1948) : ne <= 1954 ? 165 : ne <= 1957 ? 166 : 167 + (ne - 1958) / 3;
    };
    // Trimestres retirés à la limite d'âge, ouverture en 2006 à 2019 ; minoration : 0,125 % de plus par an.
    constexpr std::array<int, 14> kAvantLaLimite{16, 14, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
    int lignes = 0;
    const auto attendu = [&](int an, int mois, bool actif) {
        const int ouverture = (actif ? 55 : 60) * 12 + releve(actif ? an - 5 : an, mois);
        const int annee = (12 * an + mois - 1 + ouverture) / 12;
        const int duree = annee <= 2003   ? 150
                          : annee <= 2008 ? 152 + 2 * (annee - 2004)
                                          : duree_de_la_generation(actif ? annee - 60 : an);
        const int avant = annee >= 2006 && annee <= 2019 ? kAvantLaLimite.at(static_cast<std::size_t>(annee - 2006)) : 0;
        const int minoration = annee < 2006 ? 0 : std::min(1'250, 125 * (annee - 2005));
        ++lignes;
        return parametres(months{ouverture}, duree, months{minoration == 0 ? ouverture : ouverture + 60 - 3 * avant},
                          months{720 + releve(an, mois)}, minoration);
    };
    for (int an = 1920; an <= 1975; ++an) {
        for (int mois = 1; mois <= 12; ++mois) {
            for (const unsigned jour : {1U, 28U}) {
                const Date naissance = date(an, static_cast<unsigned>(mois), jour);
                CAPTURE(an, mois);
                for (const Date effet : {date(2004, 1, 1), date(2023, 8, 1)}) {
                    CHECK(sedentaire(naissance, effet) == attendu(an, mois, false));
                    CHECK(active(naissance, effet) == attendu(an, mois, true));
                }
            }
        }
    }
    CHECK(lignes == 56 * 12 * 2 * 2 * 2);
    // Quelques lignes, à la main.
    const Date effet = date(2016, 1, 1);
    CHECK(sedentaire(date(1948, 6, 1), effet) == parametres(ans(60), 160, ans(62), ans(60), 375));
    CHECK(sedentaire(date(1951, 8, 31), effet) == parametres(ans(60, 4), 163, ans(63, 1), ans(60, 4), 750));
    CHECK(sedentaire(date(1951, 9, 1), effet) == parametres(ans(60, 4), 163, ans(63, 4), ans(60, 4), 875));
    CHECK(active(date(1954, 6, 1), effet) == parametres(ans(55), 161, ans(57, 3), ans(61, 7), 500));
    CHECK(active(date(1958, 11, 1), effet) == parametres(ans(56, 2), 166, ans(59, 11), ans(62), 1'250));
}

TEST_CASE("Barèmes FP : minimum garanti et point d'indice", "[fast][legislation]") {
    const auto& b = baremes();
    CHECK(montant_en_vigueur(b.minimum_garanti, date(2026, 9, 1)) == Cents{1'639'619});
    // 227 points : 11 975,57 € au 01/01/2004, revalorisés ensuite ; à la valeur du jour avant.
    CHECK(montant_en_vigueur(b.minimum_garanti, date(2013, 3, 31)) == Cents{1'370'464});
    CHECK(montant_en_vigueur(b.minimum_garanti, date(2004, 12, 31)) == Cents{1'197'557});
    CHECK(montant_en_vigueur(b.minimum_garanti, date(2003, 12, 31)) == Cents{1'191'598});
    for (const int y : {1960, 1975, 1990, 2001, 2002, 2003}) {
        const std::int64_t point = montant_en_vigueur(b.point_indice, date(y, 12, 31)).value().value();
        const std::int64_t garanti = montant_en_vigueur(b.minimum_garanti, date(y, 12, 31)).value().value();
        CHECK(std::abs(100 * garanti - 227 * point) <= 50 + 227 / 2);  // deux arrondis au centime
    }
    CHECK_FALSE(montant_en_vigueur(b.minimum_garanti, date(1951, 8, 31)).has_value());
    // Contrôle des valeurs calculées par deux montants mensuels publiés, à un centime près :
    // 1 354,16 € en 2025 (DREES), 1 248,33 € au 01/07/2022 (COR).
    const auto ecart_mensuel = [&](Date d, std::int64_t publie) {
        const auto annuel = montant_en_vigueur(b.minimum_garanti, d);
        REQUIRE(annuel.has_value());
        return annuel->value() - 12 * publie;
    };
    CHECK(ecart_mensuel(date(2025, 6, 1), 135'416) >= 0);
    CHECK(ecart_mensuel(date(2025, 6, 1), 135'416) < 12);
    CHECK(ecart_mensuel(date(2022, 7, 1), 124'833) >= 0);
    CHECK(ecart_mensuel(date(2022, 7, 1), 124'833) <= 14);

    CHECK(montant_en_vigueur(b.point_indice, date(2004, 1, 1)) == Cents{527'558});
    CHECK(montant_en_vigueur(b.point_indice, date(2022, 6, 30)) == Cents{562'323});
    CHECK(montant_en_vigueur(b.point_indice, date(2022, 7, 1)) == Cents{582'004});
    CHECK(montant_en_vigueur(b.point_indice, date(2026, 12, 24)) == Cents{590'734});
}

TEST_CASE("Barèmes FP : valeurs du point de la RAFP", "[fast][legislation]") {
    const auto& v = baremes().rafp.valeurs;
    const auto valeurs = [&](Date d) { return valeurs_rafp_en_vigueur(v, d); };
    CHECK(valeurs(date(2005, 1, 1)) ==
          ValeursRafpDatees{date(2005, 1, 1), ValeurPointRafp{100'000}, ValeurPointRafp{4'000}});
    CHECK(valeurs(date(2007, 12, 31)) ==
          ValeursRafpDatees{date(2007, 1, 1), ValeurPointRafp{103'022}, ValeurPointRafp{4'153}});
    CHECK(valeurs(date(2016, 3, 31)) ==
          ValeursRafpDatees{date(2016, 1, 1), ValeurPointRafp{119'670}, ValeurPointRafp{4'465}});
    CHECK(valeurs(date(2016, 4, 1)) ==
          ValeursRafpDatees{date(2016, 4, 1), ValeurPointRafp{119'670}, ValeurPointRafp{4'474}});
    CHECK(valeurs(date(2026, 12, 1)) ==
          ValeursRafpDatees{date(2026, 1, 1), ValeurPointRafp{145'960}, ValeurPointRafp{5'671}});
    CHECK_FALSE(valeurs(date(2004, 12, 31)).has_value());
    REQUIRE(v.size() == 23);  // 22 années, et le 01/04/2016

    // Chaque valeur, contrôlée par la variation que l'ERAFP publie à côté, en dixièmes de point.
    // Ordre des lignes : 2006 à 2016, 01/04/2016, 2017 à 2026.
    constexpr std::array<int, 22> kAcquisition{17, 13, 5, 10, 5,  5,  17, 10, 10, 45, 45,
                                               0,  3,  10, 16, 11, 4, 19, 57, 48, 20, 14};
    constexpr std::array<int, 22> kService{20, 18, 16, 10, 5,  5,  17, 10, 10, 0,  0,
                                           2,  3,  10, 16, 11, 4,  19, 57, 68, 40, 14};
    const auto variation = [](ValeurPointRafp avant, ValeurPointRafp apres) {
        return 1000.0 * static_cast<double>((apres - avant).value()) / static_cast<double>(avant.value());
    };
    for (std::size_t i = 0; i < kService.size(); ++i) {
        CAPTURE(i);
        CHECK(std::abs(variation(v[i].acquisition, v[i + 1].acquisition) - kAcquisition[i]) <= 0.51);
        CHECK(std::abs(variation(v[i].service, v[i + 1].service) - kService[i]) <= 0.51);
    }
}

TEST_CASE("Barèmes FP : coefficients de la RAFP selon l'âge", "[fast][legislation]") {
    const auto& b = baremes();
    SECTION("majoration : interpolée au mois, bornée à 62 et 75 ans") {
        CHECK(coefficient_rafp(b.rafp.majoration, ans(60)) == Coefficient{1'000});
        CHECK(coefficient_rafp(b.rafp.majoration, ans(62, 9)) == Coefficient{1'030});  // exemple de l'ERAFP
        CHECK(coefficient_rafp(b.rafp.majoration, ans(63)) == Coefficient{1'040});
        // Arrondi au plus proche : 1 + 0,04 / 12 = 1,0033 ; 1,22 + 0,06 × 5 / 12 = 1,245.
        CHECK(coefficient_rafp(b.rafp.majoration, ans(62, 1)) == Coefficient{1'000});
        CHECK(coefficient_rafp(b.rafp.majoration, ans(67, 5)) == Coefficient{1'250});
        CHECK(coefficient_rafp(b.rafp.majoration, ans(80)) == Coefficient{1'800});
    }
    SECTION("capital : exemples de l'ERAFP, interpolés au mois") {
        CHECK(coefficient_rafp(b.rafp.capital, ans(62)) == Coefficient{27'110});
        CHECK(coefficient_rafp(b.rafp.capital, ans(62, 9)) == Coefficient{26'530});
        CHECK(coefficient_rafp(b.rafp.capital, ans(64)) == Coefficient{25'570});
        // Arrondi au plus proche : 27,11 − 0,77 / 12 = 27,0458 ; (26,34 + 25,57) / 2 = 25,955.
        CHECK(coefficient_rafp(b.rafp.capital, ans(62, 1)) == Coefficient{27'050});
        CHECK(coefficient_rafp(b.rafp.capital, ans(63, 6)) == Coefficient{25'960});
        CHECK(coefficient_rafp(b.rafp.capital, ans(76, 3)) == Coefficient{17'070});
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(41, 1)) == Coefficient{40'160});
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(25)) == Coefficient{46'710});
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(112)) == Coefficient{1'420});
    }
    SECTION("tables régulières : une faute de frappe d'un dixième se verrait") {
        for (const auto* table : {&b.rafp.majoration, &b.rafp.capital, &b.rafp.capital_conjoint}) {
            for (std::size_t i = 1; i + 1 < table->size(); ++i) {
                const CoefficientAge &avant = (*table)[i - 1], &ici = (*table)[i], &apres = (*table)[i + 1];
                if (apres.age - avant.age == years{2}) {
                    CAPTURE(ici.age.count());
                    CHECK(std::abs(2 * ici.coefficient.value() - avant.coefficient.value() -
                                   apres.coefficient.value()) <= 50);
                }
            }
        }
    }
    SECTION("85 ans, non publié : interpolé entre 84 et 86 ans") {
        CHECK(b.rafp.capital_conjoint.size() == 79);  // 31 à 110 ans, sauf 85
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(84)) == Coefficient{8'960});
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(85)) == Coefficient{8'370});
        CHECK(coefficient_rafp(b.rafp.capital_conjoint, ans(86)) == Coefficient{7'780});
    }
}

TEST_CASE("Barèmes FP : parts des versants et des primes", "[fast][legislation]") {
    const auto parts = charger_parts_fp(kParts);
    REQUIRE(parts.has_value());
    // État : 317 / (317 + 1 547) sans diplôme du supérieur, 1 186 / (1 186 + 697) avec.
    CHECK(parts->sre == std::array{Taux{17'006}, Taux{62'985}});
    using G = PartsFp::Groupe;
    CHECK(parts->groupes[PartsFp::versant_index(VersantFp::Etat)][1] ==
          std::array{G{Taux{74'030}, Taux{19'600}}, G{Taux{25'970}, Taux{33'900}}});
    CHECK(parts->groupes[PartsFp::versant_index(VersantFp::Etat)][0] ==
          std::array{G{Taux{35'016}, Taux{27'000}}, G{Taux{64'984}, Taux{36'100}}});
    CHECK(parts->groupes[PartsFp::versant_index(VersantFp::TerritorialHospitalier)][1] ==
          std::array{G{Taux{100'000}, Taux{27'400}}, G{}});
    CHECK(parts->groupes[PartsFp::versant_index(VersantFp::TerritorialHospitalier)][0] ==
          std::array{G{Taux{74'984}, Taux{22'000}}, G{Taux{25'016}, Taux{25'000}}});

    // Génération : la cote 0,63 / 0,37 = 1,7015 est multipliée par 7 avant 1945 ; 3,6 en 1953, à mi-chemin de 1950 et 1956.
    CHECK(parts->part_sre(Diploma::Higher, 1965) == Catch::Approx(0.62985));
    CHECK(parts->part_sre(Diploma::Higher, 2000) == Catch::Approx(0.62985));
    CHECK(parts->part_sre(Diploma::Higher, 1930) == Catch::Approx(0.92255).epsilon(1e-4));
    CHECK(parts->part_sre(Diploma::None, 1953) == Catch::Approx(0.42451).epsilon(1e-4));  // cote × 3,6
    CHECK(PartsFp::uniformes(Taux{40'000}, Taux{0}, Taux{0}).part_sre(Diploma::None, 1930) == Catch::Approx(0.4));  // sans multiplicateur

    const auto fichier = std::filesystem::temp_directory_path() / "microsim_test_parts_fp.csv";
    const auto erreur = [&](const char* texte) {
        std::ofstream{fichier} << texte;
        const auto r = charger_parts_fp(fichier);
        REQUIRE_FALSE(r.has_value());
        return r.error();
    };
    CHECK(erreur("sre;autre;10;20000;s\nsre;superieur;10;20000;s\ncnracl;autre;10;20000;s\n").message ==
          "régime ou diplôme absent");
    const auto trois = erreur("sre;autre;10;20000;s\nsre;autre;10;20000;s\nsre;autre;10;20000;s\n");
    CHECK(trois.message == "plus de deux groupes pour ce régime et ce diplôme");
    CHECK(trois.ligne == 3);
    CHECK(erreur("sre;autre;10;100000;s\n").message == "valeur invalide");  // rien que des primes
    CHECK(erreur("sre;autre;0;20000;s\n").message == "valeur invalide");
    CHECK(erreur("fpe;autre;10;20000;s\n").message == "valeur invalide");
    CHECK(erreur("sre;bac;10;20000;s\n").message == "valeur invalide");
    CHECK(erreur("cote_sre;1950;0;0;s\n").message == "valeur invalide");
    CHECK(erreur("cote_sre;1950;1000;0;s\ncote_sre;1950;1000;0;s\n").message == "générations non croissantes");
    std::filesystem::remove(fichier);
}

TEST_CASE("Barèmes FP : erreurs de format, avec le fichier et la ligne", "[fast][legislation]") {
    const DossierModifie d;
    SECTION("âges et durées") {
        const char* f = "fp_ages_durees.csv";
        CHECK(d.erreur(f, "active;2023-09-01;1961-01-01;684;167;738;744;1250;\n").message == "source absente");
        CHECK(d.erreur(f, "mixte;2023-09-01;1961-01-01;684;167;738;744;1250;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "active;2023-09-01;1961-01-01;684;167;600;744;1250;s\n").message ==
              "âge d'annulation ou de surcote inférieur à l'âge d'ouverture");
        CHECK(d.erreur(f, "active;2023-09-01;1962-01-01;684;167;738;744;1250;s\n"
                          "active;2023-09-01;1961-01-01;684;167;738;744;1250;s\n").ligne == 2);
        CHECK(d.erreur(f, "active;2023-09-01;1961-01-01;684;167;738;744;5001;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "# vide\n").message == "aucune ligne");
    }
    SECTION("RAFP") {
        CHECK(d.erreur("rafp_valeurs_point.csv", "2005-01-01;4000;100000;s\n").message == "valeur invalide");
        CHECK(d.erreur("rafp_valeurs_point.csv", "2005-01-01;100000;4000;s\n2005-01-01;100000;4000;s\n").ligne == 2);
        CHECK(d.erreur("rafp_coefficients.csv", "majoration;63;1040;s\nmajoration;62;1000;s\n").ligne == 2);
        CHECK(d.erreur("rafp_coefficients.csv", "majoration;62;1000;s\n").message == "table absente");
    }
    SECTION("montants datés") {
        CHECK(d.erreur("minimum_garanti.csv", "2026-01-01;-5;s\n").ligne == 1);
        CHECK(d.erreur("point_indice.csv", "2026-13-01;5;s\n").ligne == 1);
    }
}
