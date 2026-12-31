#include "microsim/population/acces_emploi.hpp"

#include "../core/semicolon_csv.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace microsim {

namespace {

constexpr int kPas = 12;  // pas de l'équation avant, par an

/// Répartition d'une génération et d'un sexe : part de chaque (diplôme, état de carrière).
using Repartition = std::array<std::array<double, kCareerStateCount>, 3>;
/// Risques d'une année : [diplôme][origine][destination], à accès neutre.
using Risques = std::array<RateMatrix, 3>;
/// Une valeur par situation d'enfants : une seule pour les hommes.
template <class T, std::size_t S>
using ParSituation = std::array<T, S>;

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
    for (std::size_t d = 0; d < r.size(); ++d) {
        RateMatrix flux{};
        std::array<double, kCareerStateCount> total{};
        for (std::size_t i = 0; i < kCareerStateCount; ++i) {
            for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                if (i != j) {
                    flux[i][j] = q[d][i][j] * (est_un_acces(i, j) ? m : 1.0) / kPas;
                    total[i] += flux[i][j];
                }
            }
        }
        for (int pas = 0; pas < kPas; ++pas) {
            std::array<double, kCareerStateCount> suivant{};
            for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                const double reste = r[d][i] / (1.0 + total[i]);
                suivant[i] += reste;
                for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                    suivant[j] += reste * flux[i][j];
                }
            }
            r[d] = suivant;
        }
    }
    return r;
}

template <std::size_t S>
[[nodiscard]] ParSituation<Repartition, S> avancer(ParSituation<Repartition, S> r, const ParSituation<double, S>& part,
                                                   const ParSituation<Risques, S>& q, double m) noexcept {
    for (std::size_t k = 0; k < S; ++k) {
        if (part[k] > 0.0) {
            r[k] = avancer(r[k], q[k], m);
        }
    }
    return r;
}

/// Accès qui donne le taux d'emploi `cible` en fin d'année. L'emploi croît avec m : dichotomie pour les hommes ;
/// pour les femmes, dix situations rendent chaque essai plus long, d'où une fausse position (variante Illinois),
/// arrêtée à un dix-millionième d'écart sur le taux.
template <std::size_t S>
[[nodiscard]] double resoudre(const ParSituation<Repartition, S>& r, const ParSituation<double, S>& part,
                              const ParSituation<Risques, S>& q, double cible) noexcept {
    const auto emploi = [&](double m) {
        double e = 0.0;
        for (std::size_t k = 0; k < S; ++k) {
            if (part[k] > 0.0) {
                e += part_en_emploi(avancer(r[k], q[k], m));
            }
        }
        return e;
    };
    double bas = 0.0;
    double haut = kAccesMax;
    double ecart_haut = emploi(haut) - cible;
    if (ecart_haut <= 0.0) {
        return haut;
    }
    double ecart_bas = emploi(bas) - cible;
    if (ecart_bas >= 0.0) {
        return bas;
    }
    if constexpr (S > 1) {
        double m = bas;
        int cote = 0;  // borne déplacée au tour précédent
        for (int k = 0; k < 30; ++k) {
            m = (bas * ecart_haut - haut * ecart_bas) / (ecart_haut - ecart_bas);
            const double ecart = emploi(m) - cible;
            if (std::abs(ecart) < 1e-7) {
                break;
            }
            if (ecart < 0.0) {
                bas = m;
                ecart_bas = ecart;
                ecart_haut *= cote < 0 ? 0.5 : 1.0;
                cote = -1;
            } else {
                haut = m;
                ecart_haut = ecart;
                ecart_bas *= cote > 0 ? 0.5 : 1.0;
                cote = 1;
            }
        }
        return m;
    }
    for (int k = 0; k < 14; ++k) {
        const double m = 0.5 * (bas + haut);
        (emploi(m) < cible ? bas : haut) = m;
    }
    return 0.5 * (bas + haut);
}

/// Femmes d'une génération selon leurs enfants, d'un 1er janvier au suivant.
class Meres {
public:
    static constexpr std::size_t kSituations = SituationEnfants::kNombre;
    /// Part des femmes de chaque situation qui passe à chaque autre.
    using Passages = std::array<std::array<double, kSituations>, kSituations>;

    explicit Meres(const Maternites& m) noexcept : m_{&m} { femmes_[0][0] = 1.0; }

    [[nodiscard]] ParSituation<double, kSituations> parts() const noexcept {
        ParSituation<double, kSituations> p{};
        for (std::size_t n = 0; n < kRangs; ++n) {
            for (std::size_t a = 0; a < kAges; ++a) {
                p[situation(n, a)] += femmes_[n][a];
            }
        }
        return p;
    }

    /// Naissances de l'année, à l'âge atteint donné, puis vieillissement des enfants.
    [[nodiscard]] Passages avancer(int annee, int age) noexcept {
        double accouchements = 0.0;
        if (!m_->naissances.empty() && age >= TauxFecondite::kAgeMin && age <= TauxFecondite::kAgeMax) {
            const int y = std::clamp(annee - m_->premiere_annee, 0, static_cast<int>(m_->naissances.size()) - 1);
            accouchements = m_->naissances[static_cast<std::size_t>(y)][static_cast<std::size_t>(age - TauxFecondite::kAgeMin)] /
                            (1.0 + m_->jumeaux);
        }
        double exposees = 0.0;
        for (std::size_t n = 0; n < kRangs; ++n) {
            for (const double f : femmes_[n]) {
                exposees += f * m_->rang[n];
            }
        }
        std::array<std::array<double, kAges>, kRangs> suivantes{};
        Passages flux{};
        const auto passer = [&](std::size_t n, std::size_t a, std::size_t vers_n, std::size_t vers_a, double f) {
            suivantes[vers_n][vers_a] += f;
            flux[situation(n, a)][situation(vers_n, vers_a)] += f;
        };
        for (std::size_t n = 0; n < kRangs; ++n) {
            const double p = accouchements > 0.0 ? std::min(1.0, m_->rang[n] * accouchements / exposees) : 0.0;
            for (std::size_t a = 0; a < kAges; ++a) {
                const double f = femmes_[n][a];
                if (f == 0.0) {
                    continue;
                }
                passer(n, a, n, std::min(a + 1, kAges - 1), f * (1.0 - p));
                passer(n, a, std::min(n + 1, kRangs - 1), 0, f * p * (1.0 - m_->jumeaux));
                passer(n, a, std::min(n + 2, kRangs - 1), 0, f * p * m_->jumeaux);
            }
        }
        const auto avant = parts();
        for (std::size_t i = 0; i < kSituations; ++i) {
            for (double& f : flux[i]) {
                f = avant[i] > 0.0 ? f / avant[i] : 0.0;
            }
        }
        femmes_ = suivantes;
        return flux;
    }

private:
    static constexpr std::size_t kRangs = TauxFecondite::kRangs;
    static constexpr std::size_t kAges = 19;  // âge du plus jeune ; le dernier : majeur

    [[nodiscard]] static std::size_t situation(std::size_t n, std::size_t a) noexcept {
        return SituationEnfants{static_cast<int>(n), static_cast<int>(a)}.index();
    }

    const Maternites* m_;
    std::array<std::array<double, kAges>, kRangs> femmes_{};  // [enfants][âge du plus jeune]
};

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

AccesEmploi regler_acces(const TauxEmploi& taux, const LabourParams& base, const DiplomeParams& diplomes,
                         const Maternites& maternites) {
    const int premiere = taux.premiere_annee;
    const int derniere = taux.derniere_annee();
    AccesEmploi acces{premiere, derniere + 1};
    LabourParams labour = base;
    labour.acces = {};

    // S : situations d'enfants suivies ; une seule pour les hommes.
    const auto generation = [&]<std::size_t S>(std::integral_constant<std::size_t, S>, Sex s, int g, bool passe) {
        // `passe` : génération de référence des années d'avant le fichier, toutes à sa première ligne.
        const DiplomeParams::Poids& w = diplomes.de(s, g);
        const double somme = w[0] + w[1] + w[2];
        ParSituation<Repartition, S> r{};
        for (std::size_t d = 0; d < 3; ++d) {
            r[0][d][career_index(EpisodeState::Studies)] = w[d] / somme;
        }
        Meres meres{maternites};
        const bool seize = g >= labour.generation_seize_ans;
        for (int age = AccesEmploi::kAgeMin; age <= AccesEmploi::kAgeMax; ++age) {
            const int y = passe ? premiere : g + age;
            if (y > derniere) {
                break;
            }
            ParSituation<double, S> part{};
            if constexpr (S == 1) {
                part[0] = 1.0;
            } else {
                part = meres.parts();
            }
            ParSituation<Risques, S> q{};
            for (std::size_t d = 0; d < 3; ++d) {
                const LabourParams::Profil p{s, static_cast<Diploma>(d), g};
                for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                    for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                        // Avant l'anniversaire, puis après : la moitié de l'année chacun, en moyenne.
                        const auto risque = [&](int a) {
                            return labour.annual_rate(career_state(i), career_state(j), p, y, a, false);
                        };
                        q[0][d][i][j] = 0.5 * (risque(age - 1) + risque(age));
                    }
                }
            }
            for (std::size_t k = S - 1; k > 0; --k) {
                const FacteurEnfants f = labour.enfants.facteur(s, SituationEnfants::de_index(k), y);
                for (std::size_t d = 0; d < 3; ++d) {
                    for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                        for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                            q[k][d][i][j] = q[0][d][i][j] * LabourParams::effet_enfants(career_state(i), career_state(j), f);
                        }
                    }
                }
            }
            double m = acces(s, y, age);
            if (passe || y > premiere) {
                const double fin = 0.5 * (taux.cible(s, y, age, seize) +
                                          taux.cible(s, passe ? y : y + 1, std::min(age + 1, AccesEmploi::kAgeMax), seize));
                m = resoudre(r, part, q, fin);
                acces.fixer(s, y, age, m);
            }
            r = avancer(r, part, q, m);
            if constexpr (S > 1) {
                // Au 1er janvier suivant : nouvelles naissances, enfants plus âgés.
                const auto passages = meres.avancer(y, age);
                ParSituation<Repartition, S> suivante{};
                for (std::size_t k = 0; k < S; ++k) {
                    for (std::size_t l = 0; l < S; ++l) {
                        if (passages[k][l] > 0.0) {
                            for (std::size_t d = 0; d < 3; ++d) {
                                for (std::size_t i = 0; i < kCareerStateCount; ++i) {
                                    suivante[l][d][i] += passages[k][l] * r[k][d][i];
                                }
                            }
                        }
                    }
                }
                r = suivante;
            }
        }
    };
    const auto sexe = [&](auto situations, Sex s) {
        generation(situations, s, premiere - AccesEmploi::kAgeMax - 1, true);
        for (int g = premiere + 1 - AccesEmploi::kAgeMax; g <= derniere - AccesEmploi::kAgeMin; ++g) {
            generation(situations, s, g, false);
        }
        for (int age = AccesEmploi::kAgeMin; age <= AccesEmploi::kAgeMax; ++age) {
            double somme = 0.0;
            for (int y = derniere - 4; y <= derniere; ++y) {
                somme += acces(s, y, age);
            }
            acces.fixer(s, derniere + 1, age, somme / 5.0);
        }
    };
    sexe(std::integral_constant<std::size_t, 1>{}, Sex::Male);
    sexe(std::integral_constant<std::size_t, SituationEnfants::kNombre>{}, Sex::Female);
    return acces;
}

}  // namespace microsim
