// Barèmes des transitions emploi-retraite (J4 bis, tâche 1) : chargement, erreurs de format,
// lecture à une date, projection. Valeurs attendues : docs/sources-J4bis.md, § 2 à 7. Le barème
// des âges légaux sert de contrôle : D. 351-1-1 CSS définit une partie des âges par l'âge légal.

#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/baremes_transitions.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::hours;
using std::chrono::months;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

constexpr months ans(int a, int m = 0) {
    return months{12 * a + m};
}

constexpr std::array kDebuts{DebutAvant::Ans16, DebutAvant::Ans17, DebutAvant::Ans18, DebutAvant::Ans20,
                             DebutAvant::Ans21};
constexpr Date kLoi2023 = date(2023, 9, 1);
constexpr Date kSuspension = date(2026, 9, 1);

const std::filesystem::path kParams{MICROSIM_PARAMS_DIR};

const BaremesTransitions& baremes() {
    static const BaremesTransitions b = [] {
        auto r = charger_baremes_transitions(kParams);
        if (!r) {
            FAIL("barèmes : " << r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
        }
        return *std::move(r);
    }();
    return b;
}

/// Voies propres à un début d'activité, dans l'ordre du fichier.
std::vector<RegleCarriereLongue> voies(DebutAvant debut, Date naissance, Date effet) {
    std::vector<RegleCarriereLongue> out;
    pour_chaque_voie(baremes().carriere_longue, naissance, effet, [&](DebutAvant d, const RegleCarriereLongue& r) {
        if (d == debut) {
            out.push_back(r);
        }
    });
    return out;
}

/// La seule voie de ce début ; depuis la génération 1958, il n'y en a jamais deux.
std::optional<RegleCarriereLongue> regle(DebutAvant debut, Date naissance, Date effet) {
    const auto v = voies(debut, naissance, effet);
    REQUIRE(v.size() <= 1);
    return v.empty() ? std::nullopt : std::optional{v.front()};
}

/// Âge abaissé sans trimestre en plus.
std::optional<RegleCarriereLongue> a(months age) {
    return RegleCarriereLongue{age, Trimestres{0}};
}

/// Âge légal et durée requise de la génération, communs aux deux régimes.
ParametresFp legal(Date naissance, Date effet) {
    static const auto lignes = charger_parametres_fp(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes" /
                                                     "fp_ages_durees.csv");
    REQUIRE(lignes.has_value());
    const auto p = parametres_fp(*lignes, CategorieFp::Sedentaire, naissance, effet);
    REQUIRE(p.has_value());
    return *p;
}

/// Le premier et le dernier jour de chaque mois de naissance de [premiere, derniere].
template <class F>
void pour_chaque_naissance(int premiere, int derniere, F f) {
    for (std::chrono::year_month m{std::chrono::year{premiere}, std::chrono::January};
         m.year() <= std::chrono::year{derniere}; m += months{1}) {
        f(Date{std::chrono::sys_days{m / 1}});
        f(Date{std::chrono::sys_days{m / std::chrono::last}});
    }
}

/// Copie de params/ où un fichier est remplacé, le temps d'un chargement qui doit échouer.
class DossierModifie {
public:
    DossierModifie() : dossier_{std::filesystem::temp_directory_path() / "microsim_test_baremes_transitions"} {
        std::filesystem::remove_all(dossier_);
        std::filesystem::create_directories(dossier_);
        for (const char* f : {"carriere_longue.csv", "duree_requise_avant_2023.csv", "cumul_emploi_retraite.csv",
                              "retraite_progressive.csv"}) {
            std::filesystem::copy_file(kParams / f, dossier_ / f);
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
        const auto r = charger_baremes_transitions(dossier_);
        std::filesystem::copy_file(kParams / fichier, dossier_ / fichier,
                                   std::filesystem::copy_options::overwrite_existing);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().fichier.filename() == fichier);
        return r.error();
    }

    /// Le fichier publié, où `avant` (présent) devient `apres`.
    BaremeLoadError erreur_en_remplacant(const char* fichier, const std::string& avant,
                                         const std::string& apres) const {
        std::ifstream in{kParams / fichier};
        std::string texte;
        for (std::string ligne; std::getline(in, ligne);) {
            texte += ligne + '\n';
        }
        const auto pos = texte.find(avant);
        REQUIRE(pos != std::string::npos);
        return erreur(fichier, texte.replace(pos, avant.size(), apres));
    }

private:
    std::filesystem::path dossier_;
};

}  // namespace

TEST_CASE("Barèmes des transitions : âges de carrière longue", "[fast][legislation]") {
    using enum DebutAvant;
    SECTION("avant le 01/09/2023 : 60 ans, ou 58 ans avec huit trimestres de plus") {
        const Date effet = date(2020, 1, 1);
        CHECK(regle(Ans16, date(1958, 12, 31), effet) == RegleCarriereLongue{ans(57, 4), Trimestres{8}});
        CHECK(regle(Ans16, date(1959, 1, 1), effet) == RegleCarriereLongue{ans(57, 8), Trimestres{8}});
        CHECK(regle(Ans16, date(1960, 1, 1), date(2023, 8, 31)) == RegleCarriereLongue{ans(58), Trimestres{8}});
        CHECK(regle(Ans20, date(1958, 1, 1), effet) == a(ans(60)));
        CHECK(regle(Ans20, date(1965, 6, 1), date(2023, 8, 31)) == a(ans(60)));
        // Ni voie « 18 ans », ni voie « 21 ans ».
        CHECK_FALSE(regle(Ans18, date(1962, 1, 1), date(2023, 8, 31)).has_value());
        CHECK_FALSE(regle(Ans21, date(1962, 1, 1), date(2023, 8, 31)).has_value());
        // La voie « 20 ans » commence en novembre 2012, pour toutes les générations.
        CHECK_FALSE(regle(Ans20, date(1958, 1, 1), date(2012, 10, 31)).has_value());
        CHECK(regle(Ans20, date(1948, 1, 1), date(2012, 11, 1)) == a(ans(60)));
    }
    SECTION("de 2004 à octobre 2012 : huit trimestres validés de plus") {
        using Voies = std::vector<RegleCarriereLongue>;
        const auto v = [](months age, int cotises) {
            return RegleCarriereLongue{age, Trimestres{cotises}, Trimestres{8}};
        };
        const Date ne = date(1950, 5, 1);
        CHECK(voies(Ans16, ne, date(2003, 12, 31)).empty());
        for (const Date effet : {date(2004, 1, 1), date(2011, 6, 30), date(2011, 7, 1), date(2012, 10, 31)}) {
            CHECK(voies(Ans16, ne, effet) == Voies{v(ans(58), 4), v(ans(56), 8)});
            CHECK(voies(Ans17, ne, effet) == Voies{v(ans(59), 0)});
            CHECK(voies(Ans18, ne, effet).empty());
            CHECK(voies(Ans20, ne, effet).empty());
        }
        // Rédaction de juillet 2011, D. 351-1-1, II à XI : 16 ans + 4, 16 ans + 8, 17 ans, 18 ans.
        struct Generation {
            Date ne;
            Voies seize, dix_sept;
        };
        const Date effet = date(2011, 7, 1);
        for (const Generation& g :
             {Generation{date(1951, 7, 1), {v(ans(58), 4), v(ans(56), 8)}, {v(ans(59), 0)}},
              Generation{date(1952, 1, 1), {v(ans(58), 4), v(ans(56), 8)}, {v(ans(59, 4), 0)}},
              Generation{date(1953, 12, 31), {v(ans(58, 4), 4), v(ans(56), 8)}, {v(ans(59, 8), 0)}},
              Generation{date(1954, 1, 1), {v(ans(58, 8), 4), v(ans(56), 8)}, {}},
              Generation{date(1955, 6, 1), {v(ans(59), 4), v(ans(56, 4), 8)}, {}},
              Generation{date(1956, 6, 1), {v(ans(59, 4), 4), v(ans(56, 8), 8)}, {}},
              Generation{date(1957, 6, 1), {v(ans(59, 8), 4), v(ans(57), 8)}, {}},
              Generation{date(1958, 6, 1), {v(ans(57, 4), 8)}, {}},
              Generation{date(1959, 6, 1), {v(ans(57, 8), 8)}, {}},
              Generation{date(1960, 6, 1), {v(ans(58), 8)}, {}}}) {
            CAPTURE(g.ne.time_since_epoch().count());
            CHECK(voies(Ans16, g.ne, effet) == g.seize);
            CHECK(voies(Ans17, g.ne, effet) == g.dix_sept);
            CHECK(voies(Ans18, g.ne, effet) == Voies{v(ans(60), 0)});
        }
        CHECK(voies(Ans18, date(1951, 6, 30), effet).empty());
    }
    SECTION("novembre 2012 : générations nées avant 1958") {
        using Voies = std::vector<RegleCarriereLongue>;
        const auto v = [](months age, int cotises) { return RegleCarriereLongue{age, Trimestres{cotises}}; };
        const Date effet = date(2012, 11, 1);
        CHECK(voies(Ans16, date(1952, 6, 1), effet).empty());
        CHECK(voies(Ans17, date(1952, 6, 1), effet) == Voies{v(ans(59, 4), 0)});
        CHECK(voies(Ans16, date(1953, 6, 1), effet) == Voies{v(ans(58, 4), 4), v(ans(56), 8)});
        CHECK(voies(Ans17, date(1953, 6, 1), effet) == Voies{v(ans(59, 8), 0)});
        CHECK(voies(Ans16, date(1954, 6, 1), effet) == Voies{v(ans(58, 8), 4), v(ans(56), 8)});
        CHECK(voies(Ans17, date(1954, 6, 1), effet).empty());
        CHECK(voies(Ans16, date(1955, 6, 1), effet) == Voies{v(ans(59), 4), v(ans(56, 4), 8)});
        CHECK(voies(Ans16, date(1956, 6, 1), effet) == Voies{v(ans(59, 4), 4), v(ans(56, 8), 8)});
        CHECK(voies(Ans16, date(1957, 6, 1), effet) == Voies{v(ans(59, 8), 0), v(ans(57), 8)});
    }
    SECTION("début avant 20 ans, deux rédactions") {
        struct Cas {
            Date debut, fin;
            months avant, apres;
        };
        // Bornes de chaque ligne de D. 351-1-1, II : première et dernière naissance.
        for (const Cas& c : {Cas{date(1961, 9, 1), date(1963, 8, 31), ans(60), ans(60)},
                             Cas{date(1963, 9, 1), date(1963, 12, 31), ans(60, 3), ans(60, 3)},
                             Cas{date(1964, 1, 1), date(1964, 12, 31), ans(60, 6), ans(60, 6)},
                             Cas{date(1965, 1, 1), date(1965, 11, 30), ans(60, 9), ans(60, 9)},
                             Cas{date(1965, 12, 1), date(1965, 12, 31), ans(60, 9), ans(60, 8)},
                             Cas{date(1966, 1, 1), date(1966, 12, 31), ans(61), ans(60, 9)},
                             Cas{date(1967, 1, 1), date(1967, 12, 31), ans(61, 3), ans(61)},
                             Cas{date(1968, 1, 1), date(1968, 12, 31), ans(61, 6), ans(61, 3)},
                             Cas{date(1969, 1, 1), date(1969, 12, 31), ans(61, 9), ans(61, 6)},
                             Cas{date(1970, 1, 1), date(1970, 12, 31), ans(62), ans(61, 9)},
                             Cas{date(1971, 1, 1), date(2010, 1, 1), ans(62), ans(62)}}) {
            for (const Date n : {c.debut, c.fin}) {
                CAPTURE(n.time_since_epoch().count());
                CHECK(regle(Ans20, n, kLoi2023) == a(c.avant));
                CHECK(regle(Ans20, n, kSuspension - std::chrono::days{1}) == a(c.avant));
                CHECK(regle(Ans20, n, kSuspension) == a(c.apres));
            }
        }
    }
    SECTION("les trois autres débuts ne dépendent pas de la génération") {
        for (const Date effet : {kLoi2023, date(2026, 1, 1), kSuspension, date(2060, 1, 1)}) {
            for (const Date n : {date(1961, 9, 1), date(1965, 12, 1), date(1990, 1, 1)}) {
                CHECK(regle(Ans16, n, effet) == a(ans(58)));
                CHECK(regle(Ans18, n, effet) == a(ans(60)));
                CHECK(regle(Ans21, n, effet) == a(ans(63)));
            }
            CHECK_FALSE(regle(Ans16, date(1961, 8, 31), effet).has_value());
        }
    }
    CHECK(redaction_carriere_longue({}, kSuspension).empty());
}

TEST_CASE("Barèmes des transitions : carrière longue et âge légal", "[fast][legislation]") {
    // « L'âge prévu à l'article L. 161-17-2 minoré de deux ans et six mois ».
    pour_chaque_naissance(1963, 1969, [](Date n) {
        CAPTURE(n.time_since_epoch().count());
        if (n >= date(1963, 9, 1) && n <= date(1968, 12, 31)) {
            CHECK(regle(DebutAvant::Ans20, n, kLoi2023)->age == legal(n, kLoi2023).age_ouverture - ans(2, 6));
        }
        if ((n >= date(1963, 9, 1) && n <= date(1963, 12, 31)) || n >= date(1966, 1, 1)) {
            CHECK(regle(DebutAvant::Ans20, n, kSuspension)->age == legal(n, kSuspension).age_ouverture - ans(2, 6));
        }
    });
    // Un âge abaissé ne dépasse jamais l'âge légal, sauf 63 ans pour les générations dont l'âge
    // légal est plus bas : la règle est alors sans effet.
    pour_chaque_naissance(1961, 1980, [](Date n) {
        for (const Date effet : {kLoi2023, kSuspension}) {
            for (const DebutAvant d : {DebutAvant::Ans16, DebutAvant::Ans18, DebutAvant::Ans20}) {
                if (const auto r = regle(d, n, effet)) {
                    CHECK(r->age < legal(n, effet).age_ouverture);
                }
            }
        }
    });
}

TEST_CASE("Barèmes des transitions : un changement de rédaction ne ferme jamais un droit", "[fast][legislation]") {
    // Le 01/09/2026 : ni l'âge, ni la durée n'augmentent, pour aucune génération ni aucun début.
    pour_chaque_naissance(1961, 1990, [](Date n) {
        CAPTURE(n.time_since_epoch().count());
        const Date avant = kSuspension - std::chrono::days{1};
        CHECK(legal(n, kSuspension).duree_requise <= legal(n, avant).duree_requise);
        for (const DebutAvant d : kDebuts) {
            const auto r = regle(d, n, avant);
            CHECK(r.has_value() == regle(d, n, kSuspension).has_value());
            if (r) {
                CHECK(regle(d, n, kSuspension)->age <= r->age);
                CHECK(regle(d, n, kSuspension)->trimestres_en_plus <= r->trimestres_en_plus);
            }
        }
    });
    // Le 01/09/2023 : l'âge reste ouvert à qui l'avait atteint avant. La durée requise, elle,
    // augmente : la clause de sauvegarde du décret n° 2023-436, art. 8, garde alors l'ancienne
    // (docs/sources-J4bis.md, § 6).
    pour_chaque_naissance(1958, 1970, [](Date n) {
        CAPTURE(n.time_since_epoch().count());
        const auto anniversaire = [n](months age) {
            return Date{std::chrono::sys_days{std::chrono::year_month_day{n} + age}};
        };
        for (const DebutAvant d : {DebutAvant::Ans16, DebutAvant::Ans20}) {
            const auto r = regle(d, n, kLoi2023 - std::chrono::days{1});
            if (r && anniversaire(r->age) < kLoi2023) {
                const auto suite = regle(d, n, kLoi2023);
                CHECK(anniversaire(suite ? suite->age : legal(n, kLoi2023).age_ouverture) <= kLoi2023);
            }
        }
    });
}

TEST_CASE("Barèmes des transitions : durée requise avant le 01/09/2023", "[fast][legislation]") {
    const auto duree = [](Date n) { return duree_requise_avant_2023(baremes().duree_avant_2023, n); };
    CHECK_FALSE(duree(date(1957, 12, 31)).has_value());
    CHECK(duree(date(1958, 1, 1)) == Trimestres{167});
    CHECK(duree(date(1960, 12, 31)) == Trimestres{167});
    CHECK(duree(date(1961, 1, 1)) == Trimestres{168});
    CHECK(duree(date(1963, 12, 31)) == Trimestres{168});
    CHECK(duree(date(1964, 1, 1)) == Trimestres{169});
    CHECK(duree(date(1967, 1, 1)) == Trimestres{170});
    CHECK(duree(date(1970, 1, 1)) == Trimestres{171});
    CHECK(duree(date(1972, 12, 31)) == Trimestres{171});
    CHECK(duree(date(1973, 1, 1)) == Trimestres{172});
    // Même durée que le barème en vigueur jusqu'à août 1961, plus courte ensuite jusqu'en 1972.
    pour_chaque_naissance(1958, 1975, [&](Date n) {
        CAPTURE(n.time_since_epoch().count());
        const Trimestres apres = legal(n, kLoi2023).duree_requise;
        if (n < date(1961, 9, 1) || n >= date(1973, 1, 1)) {
            CHECK(duree(n) == apres);
        } else {
            CHECK(*duree(n) < apres);
        }
    });
}

TEST_CASE("Barèmes des transitions : cumul et retraite progressive", "[fast][legislation]") {
    const ParametresCumul& c = baremes().cumul;
    CHECK(c.nouvelles_regles_debut == date(2027, 1, 1));
    CHECK(c.seuil_annuel == Cents{700'000});
    CHECK(c.part_avant_age_legal == Taux{100'000});
    CHECK(c.part_apres_age_legal == Taux{50'000});
    CHECK(c.plafond_smic == Taux{160'000});
    CHECK(c.plafond_smic_heures == hours{1'820});
    CHECK(c.part_revenu_csg == Taux{98'250});
    CHECK(c.droits_nouveaux_debut == date(2023, 1, 1));
    CHECK(c.seconde_pension_debut == date(2023, 9, 1));
    CHECK(c.seconde_pension_plafond == Taux{5'000});
    CHECK(c.seconde_pension_plafond_abrogation == date(2027, 1, 1));
    // Service-Public, fiche F13243 : 2 916,85 € par mois en 2026 avec un SMIC de 12,02 €, et un
    // plafond de 2 403 € par an avec un PASS de 48 060 €.
    CHECK(1'202 * c.plafond_smic_heures.count() * c.plafond_smic.value() / (12 * 100'000) == 291'685);
    CHECK(4'806'000 * std::int64_t{c.seconde_pension_plafond.value()} / 100'000 == 240'300);

    const ParametresRetraiteProgressive& p = baremes().progressive;
    CHECK(p.age_minimum == ans(60));
    CHECK(p.age_minimum_debut == date(2025, 9, 1));
    CHECK(p.duree_minimale == Trimestres{150});
    CHECK(p.quotite_minimale == Taux{40'000});
    CHECK(p.quotite_maximale == Taux{80'000});
    CHECK(p.minoration_maximale == Taux{25'000});
}

TEST_CASE("Barèmes des transitions : seuil de cumul projeté (EAD-015)", "[fast][legislation]") {
    const auto h = macro::charger_hypotheses(kParams / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    const macro::IndicesMacro indices{*h, Year{2010}, Year{2070}};
    const auto serie = projeter_seuil_cumul(baremes().cumul.seuil_annuel, indices, Year{2020}, Year{2070});
    REQUIRE(serie.has_value());
    REQUIRE(serie->size() == 44);
    // Aucun seuil avant 2027 ; 7 000 € en 2027, sans l'inflation de 2020 à 2027 ; puis
    // × 1,0175 × 1,0053 en 2028 et la trajectoire du COR ensuite, sans arrondis enchaînés.
    CHECK_FALSE(montant_en_vigueur(*serie, date(2026, 12, 31)).has_value());
    CHECK(montant_en_vigueur(*serie, date(2027, 12, 31)) == Cents{700'000});
    CHECK(montant_en_vigueur(*serie, date(2028, 1, 1)) == Cents{716'025});
    CHECK(montant_en_vigueur(*serie, date(2029, 1, 1)) == Cents{732'927});
    CHECK(montant_en_vigueur(*serie, date(2030, 1, 1)) == Cents{751'644});
    CHECK(montant_en_vigueur(*serie, date(2070, 1, 1)) == Cents{1'997'400});
    // Il suit le PASS du modèle, à un centime près par arrondi.
    auto rg = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    REQUIRE(rg.has_value());
    rg->progressive = baremes().progressive;
    const auto projetes = baremes_depuis_hypotheses(*rg, indices, Year{2020}, Year{2070});
    REQUIRE(projetes.has_value());
    REQUIRE(projetes->progressive.has_value());  // retraite progressive : des paramètres, sans projection
    CHECK(projetes->progressive->duree_minimale == Trimestres{150});
    const double pass_2027 = static_cast<double>(projetes->valeurs(Year{2027})->plafond_annuel.value());
    for (const MontantDateRg& m : *serie) {
        const Year y = std::chrono::year_month_day{m.effet}.year();
        const double attendu = 700'000.0 * static_cast<double>(projetes->valeurs(y)->plafond_annuel.value()) / pass_2027;
        CHECK(std::abs(static_cast<double>(m.montant.value()) - attendu) < 1.0);
    }

    // Une plage qui commence plus tard donne les mêmes valeurs.
    const auto tardive = projeter_seuil_cumul(Cents{700'000}, indices, Year{2030}, Year{2031});
    REQUIRE(tardive.has_value());
    REQUIRE(tardive->size() == 2);
    CHECK(tardive->front() == MontantDateRg{date(2030, 1, 1), Cents{751'644}});
    // Une plage antérieure n'en a aucune.
    CHECK(projeter_seuil_cumul(Cents{700'000}, indices, Year{2020}, Year{2026})->empty());
    // Indices trop courts, à la fin ou au début.
    CHECK_FALSE(projeter_seuil_cumul(Cents{700'000}, indices, Year{2020}, Year{2071}).has_value());
    const macro::IndicesMacro tardifs{*h, Year{2028}, Year{2070}};
    CHECK_FALSE(projeter_seuil_cumul(Cents{700'000}, tardifs, Year{2030}, Year{2040}).has_value());
}

TEST_CASE("Barèmes des transitions : erreurs de format, avec le fichier et la ligne", "[fast][legislation]") {
    const DossierModifie d;
    SECTION("carrières longues") {
        const char* f = "carriere_longue.csv";
        CHECK(d.erreur(f, "2023-09-01;16;1961-09-01;696;0;0;\n").message == "source absente");
        CHECK(d.erreur(f, "2023-09-01;19;1961-09-01;696;0;0;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "2023-09-31;16;1961-09-01;696;0;0;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "2023-09-01;16;1961-09-01;696;-1;0;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "2023-09-01;16;1961-09-01;0;0;0;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "2023-09-01;18;1961-09-01;720;0;0;s\n2023-09-01;16;1961-09-01;696;0;0;s\n").ligne == 2);
        CHECK(d.erreur(f, "2023-09-01;18;1961-09-01;720;0;0;s\n2023-09-01;18;1961-09-01;720;0;0;s\n").ligne == 2);
        CHECK(d.erreur(f, "# vide\n").message == "aucune ligne");
    }
    SECTION("durées d'avant 2023") {
        const char* f = "duree_requise_avant_2023.csv";
        CHECK(d.erreur(f, "1958-01-01;0;s\n").message == "valeur invalide");
        CHECK(d.erreur(f, "1961-01-01;168;s\n1958-01-01;167;s\n").ligne == 2);
    }
    SECTION("cumul") {
        const char* f = "cumul_emploi_retraite.csv";
        CHECK(d.erreur_en_remplacant(f, "seuil_annuel;700000;centimes", "seuil_annuel;7000;euros").message ==
              "valeur ou unité invalide");
        CHECK(d.erreur_en_remplacant(f, "seuil_annuel;700000", "seuil_annuel;-1").message ==
              "valeur ou unité invalide");
        // L'unité est vérifiée pour chaque grandeur.
        for (const char* ligne : {"plafond_smic;160000;taux", "plafond_smic_heures;1820;heures",
                                  "nouvelles_regles_debut;2027-01-01;date"}) {
            const std::string texte{ligne};
            CAPTURE(texte);
            CHECK(d.erreur_en_remplacant(f, texte, texte.substr(0, texte.rfind(';')) + ";centimes").message ==
                  "valeur ou unité invalide");
        }
        CHECK(d.erreur_en_remplacant(f, "\nseuil_annuel;", "\nseuil;").message == "paramètre inconnu : seuil");
        CHECK(d.erreur_en_remplacant(f, "\nplafond_smic;", "\nseuil_annuel;").message ==
              "paramètre déjà lu : seuil_annuel");
        CHECK(d.erreur_en_remplacant(f, "\nseuil_annuel;", "\n#").message == "paramètre absent : seuil_annuel");
        CHECK(d.erreur_en_remplacant(f, "part_apres_age_legal;50000", "part_apres_age_legal;100001").message ==
              "part supérieure à 100 %");
        CHECK(d.erreur_en_remplacant(f, "seconde_pension_debut;2023", "seconde_pension_debut;2022").message ==
              "dates de la seconde pension non croissantes");
    }
    SECTION("retraite progressive") {
        const char* f = "retraite_progressive.csv";
        CHECK(d.erreur_en_remplacant(f, "age_minimum;720;mois", "age_minimum;60;ans").message ==
              "valeur ou unité invalide");
        CHECK(d.erreur_en_remplacant(f, "duree_minimale;150;trimestres", "duree_minimale;150;mois").message ==
              "valeur ou unité invalide");
        CHECK(d.erreur_en_remplacant(f, "quotite_minimale;40000", "quotite_minimale;90000").message ==
              "quotités ou minoration incohérentes");
    }
}
