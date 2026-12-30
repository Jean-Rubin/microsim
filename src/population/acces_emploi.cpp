#include "microsim/population/acces_emploi.hpp"

#include "../core/semicolon_csv.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace microsim {

namespace {

constexpr int kPas = 12;  // pas de l'équation avant, par an

/// Répartition d'une génération et d'un sexe : part de chaque (diplôme, état de carrière).
using Repartition = std::array<std::array<double, kCareerStateCount>, 3>;
/// Risques d'une année : [diplôme][origine][destination], à accès neutre.
using Risques = std::array<RateMatrix, 3>;

[[nodiscard]] double part_en_emploi(const Repartition& r) noexcept {
    double e = 0.0;
    for (const auto& d : r) {
        e += d[career_index(EpisodeState::EmploymentPrivate)] + d[career_index(EpisodeState::EmploymentFpSedentaire)] +
             d[career_index(EpisodeState::EmploymentFpActive)];
    }
    return e;
}

[[nodiscard]] bool est_un_acces(std::size_t i, std::size_t j) noexcept {
    return !is_employment(career_state(i)) && is_employment(career_state(j));
}

/// Une année, à l'accès m : schéma d'Euler implicite en sortie, donc stable quel que soit le risque.
[[nodiscard]] Repartition avancer(Repartition r, const Risques& q, double m) noexcept {
    for (int pas = 0; pas < kPas; ++pas) {
        for (std::size_t d = 0; d < r.size(); ++d) {
            std::array<double, kCareerStateCount> suivant{};
            for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                double total = 0.0;
                std::array<double, kCareerStateCount> flux{};
                for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                    if (i != j) {
                        flux[j] = q[d][i][j] * (est_un_acces(i, j) ? m : 1.0) / kPas;
                        total += flux[j];
                    }
                }
                const double reste = r[d][i] / (1.0 + total);
                suivant[i] += reste;
                for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                    suivant[j] += reste * flux[j];
                }
            }
            r[d] = suivant;
        }
    }
    return r;
}

/// Accès qui donne le taux d'emploi `cible` en fin d'année : croissant en m, donc par dichotomie.
[[nodiscard]] double resoudre(const Repartition& r, const Risques& q, double cible) noexcept {
    double bas = 0.0;
    double haut = kAccesMax;
    if (part_en_emploi(avancer(r, q, haut)) <= cible) {
        return haut;
    }
    if (part_en_emploi(avancer(r, q, bas)) >= cible) {
        return bas;
    }
    for (int k = 0; k < 14; ++k) {
        const double m = 0.5 * (bas + haut);
        (part_en_emploi(avancer(r, q, m)) < cible ? bas : haut) = m;
    }
    return 0.5 * (bas + haut);
}

}  // namespace

double TauxEmploi::cible(Sex s, int annee, int age, bool obligation_16_ans) const noexcept {
    const auto& lignes = par_sexe[sex_index(s)];
    const Ligne& l = lignes[static_cast<std::size_t>(std::clamp(annee, premiere_annee, derniere_annee()) - premiere_annee)];
    if (age < kPremierAge + 5) {
        // Montée linéaire depuis la fin de la scolarité obligatoire, de même moyenne de 15 à 19 ans.
        const double pente = obligation_16_ans ? (age - 15) / 2.0 : (age - 13) / 4.0;
        return std::max(0.0, l[0] * pente);
    }
    // Entre les milieux des groupes (17, 22, …, 52 ans), interpolation linéaire ; puis le même décalage à
    // tous les âges d'un groupe, pour retrouver sa moyenne.
    const auto interpole = [&](int a) {
        const double x = std::min((a - kPremierAge - 2) / 5.0, static_cast<double>(kGroupes - 1));
        const auto k = std::min(static_cast<std::size_t>(x), kGroupes - 2);
        const double f = x - static_cast<double>(k);
        return (1.0 - f) * l[k] + f * l[k + 1];
    };
    const int groupe = std::min((age - kPremierAge) / 5, static_cast<int>(kGroupes) - 1);
    double moyenne = 0.0;
    for (int a = 0; a < 5; ++a) {
        moyenne += interpole(kPremierAge + 5 * groupe + a) / 5.0;
    }
    return std::clamp(interpole(age) + l[static_cast<std::size_t>(groupe)] - moyenne, 0.0, 1.0);
}

std::expected<TauxEmploi, TauxEmploiError> charger_taux_emploi(const std::filesystem::path& fichier) {
    TauxEmploi t;
    const auto erreur = [&](std::size_t ligne, std::string m) {
        return std::unexpected(TauxEmploiError{fichier, ligne, std::move(m)});
    };
    // Colonnes : sexe ; année ; huit taux, en cent-millièmes ; source.
    const auto texte = csv::lire(fichier);
    if (!texte) {
        return erreur(0, texte.error().message);
    }
    const auto lignes = csv::lignes(*texte, {3 + TauxEmploi::kGroupes});
    if (!lignes) {
        return erreur(lignes.error().ligne, lignes.error().message);
    }
    for (const auto& [numero, champs] : *lignes) {
        if (champs[0] != "homme" && champs[0] != "femme") {
            return erreur(numero, "sexe inconnu");
        }
        std::array<int, 1 + TauxEmploi::kGroupes> v{};
        for (std::size_t k = 0; k < v.size(); ++k) {
            const auto n = csv::parse_int<int>(champs[k + 1]);
            if (!n || *n < 0 || (k > 0 && *n > 100'000)) {
                return erreur(numero, "nombre illisible ou hors de [0, 100000]");
            }
            v[k] = *n;
        }
        auto& serie = t.par_sexe[champs[0] == "homme" ? 0U : 1U];
        if (t.premiere_annee == 0) {
            t.premiere_annee = v[0];
        }
        if (v[0] != t.premiere_annee + static_cast<int>(serie.size())) {
            return erreur(numero, "années non consécutives, ou de début différent selon le sexe");
        }
        TauxEmploi::Ligne l{};
        for (std::size_t k = 0; k < l.size(); ++k) {
            l[k] = v[k + 1] / 100'000.0;
        }
        serie.push_back(l);
    }
    if (t.par_sexe[0].size() < 5 || t.par_sexe[0].size() != t.par_sexe[1].size()) {
        return erreur(0, "moins de cinq années, ou nombre d'années différent selon le sexe");
    }
    return t;
}

AccesEmploi regler_acces(const TauxEmploi& taux, const LabourParams& base, const DiplomeParams& diplomes) {
    const int premiere = taux.premiere_annee;
    const int derniere = taux.derniere_annee();
    AccesEmploi acces{premiere, derniere + 1};
    LabourParams labour = base;
    labour.acces = {};

    const auto generation = [&](Sex s, int g, bool passe) {
        // `passe` : génération de référence des années d'avant le fichier, toutes à sa première ligne.
        const DiplomeParams::Poids& w = diplomes.de(s, g);
        const double somme = w[0] + w[1] + w[2];
        Repartition r{};
        for (std::size_t d = 0; d < 3; ++d) {
            r[d][career_index(EpisodeState::Studies)] = w[d] / somme;
        }
        const bool seize = g >= labour.generation_seize_ans;
        for (int age = AccesEmploi::kAgeMin; age <= AccesEmploi::kAgeMax; ++age) {
            const int y = passe ? premiere : g + age;
            if (y > derniere) {
                break;
            }
            Risques q{};
            for (std::size_t d = 0; d < 3; ++d) {
                const LabourParams::Profil p{s, static_cast<Diploma>(d), g};
                for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                    for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                        // Avant l'anniversaire, puis après : la moitié de l'année chacun, en moyenne.
                        const auto risque = [&](int a) {
                            return labour.annual_rate(career_state(i), career_state(j), p, y, a, false);
                        };
                        q[d][i][j] = 0.5 * (risque(age - 1) + risque(age));
                    }
                }
            }
            double m = acces(s, y, age);
            if (passe || y > premiere) {
                const double fin = 0.5 * (taux.cible(s, y, age, seize) +
                                          taux.cible(s, passe ? y : y + 1, std::min(age + 1, AccesEmploi::kAgeMax), seize));
                m = resoudre(r, q, fin);
                acces.fixer(s, y, age, m);
            }
            r = avancer(r, q, m);
        }
    };
    for (const Sex s : {Sex::Male, Sex::Female}) {
        generation(s, premiere - AccesEmploi::kAgeMax - 1, true);
        for (int g = premiere + 1 - AccesEmploi::kAgeMax; g <= derniere - AccesEmploi::kAgeMin; ++g) {
            generation(s, g, false);
        }
        for (int age = AccesEmploi::kAgeMin; age <= AccesEmploi::kAgeMax; ++age) {
            double somme = 0.0;
            for (int y = derniere - 4; y <= derniere; ++y) {
                somme += acces(s, y, age);
            }
            acces.fixer(s, derniere + 1, age, somme / 5.0);
        }
    }
    return acces;
}

}  // namespace microsim
