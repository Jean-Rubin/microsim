#pragma once

// Loi de carrière (J5, tâche 7) : diplôme, transitions du marché du travail. Une seule loi pour le
// passé, que tire le générateur (population/synthetic.hpp), et pour la simulation (module
// Transitions, engine/transitions.hpp).
//
// Risques proportionnels, annuels :
//
//   risque(i → j) = annual_rates[i][j] × âge × diplôme × sexe × ancienneté × accès(sexe, année, âge)
//
// Le dernier facteur ne porte que sur l'accès à l'emploi. Il est calculé au chargement
// (population/acces_emploi.hpp) pour que les taux d'emploi suivent ceux de l'enquête Emploi, par sexe
// et par âge, jusqu'en 2019 ; il est constant ensuite.

#include "microsim/population/enums.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <vector>

namespace microsim {

[[nodiscard]] constexpr std::size_t sex_index(Sex s) noexcept { return s == Sex::Male ? 0U : 1U; }

/// Diplôme le plus élevé, par sexe et génération : poids de None (aucun, brevet), Secondary (CAP, BEP,
/// baccalauréat) et Higher (bac + 2 et au-delà). Insee, enquête Emploi 2020, et recensement de 2021 pour
/// les 65 ans et plus (docs/sources-J5.md, § 10).
struct DiplomeParams {
    static constexpr std::size_t kCuts = 4;
    using Poids = std::array<double, 3>;

    /// Première génération de chaque tranche, à partir de la deuxième.
    std::array<int, kCuts> generation_cuts{1956, 1966, 1976, 1986};
    std::array<std::array<Poids, kCuts + 1>, 2> poids{{
        {{{0.389, 0.403, 0.208}, {0.264, 0.480, 0.256}, {0.201, 0.458, 0.341}, {0.149, 0.427, 0.424}, {0.131, 0.411, 0.458}}},
        {{{0.530, 0.319, 0.151}, {0.301, 0.428, 0.271}, {0.179, 0.413, 0.408}, {0.137, 0.354, 0.509}, {0.109, 0.363, 0.528}}},
    }};

    [[nodiscard]] const Poids& de(Sex s, int generation) const noexcept {
        std::size_t k = 0;
        while (k < kCuts && generation >= generation_cuts[k]) {
            ++k;
        }
        return poids[sex_index(s)][k];
    }
};

/// Diplôme de poids `w`, par inversion de u, dans [0, 1).
[[nodiscard]] constexpr Diploma tirer_diplome(const DiplomeParams::Poids& w, double u) noexcept {
    const double cible = u * (w[0] + w[1] + w[2]);
    if (cible < w[0]) {
        return Diploma::None;
    }
    return cible < w[0] + w[1] || w[2] <= 0.0 ? Diploma::Secondary : Diploma::Higher;
}

/// Multiplicateur de l'accès à l'emploi par sexe, année et âge atteint dans l'année. Vide : 1 partout.
class AccesEmploi {
public:
    static constexpr int kAgeMin = 14;
    static constexpr int kAgeMax = 54;  // au-delà, valeur de cet âge : les départs brouillent les taux
    static constexpr std::size_t kAges = kAgeMax - kAgeMin + 1;

    AccesEmploi() = default;
    AccesEmploi(int premiere, int derniere)
        : premiere_{premiere},
          derniere_{derniere},
          valeurs_(2 * kAges * static_cast<std::size_t>(derniere - premiere + 1), 1.0) {}

    [[nodiscard]] double operator()(Sex s, int annee, int age) const noexcept {
        return valeurs_.empty() ? 1.0 : valeurs_[indice(s, annee, age)];
    }
    void fixer(Sex s, int annee, int age, double m) noexcept { valeurs_[indice(s, annee, age)] = m; }
    [[nodiscard]] bool vide() const noexcept { return valeurs_.empty(); }

private:
    [[nodiscard]] std::size_t indice(Sex s, int annee, int age) const noexcept {
        const auto y = static_cast<std::size_t>(std::clamp(annee, premiere_, derniere_) - premiere_);
        const auto a = static_cast<std::size_t>(std::clamp(age, kAgeMin, kAgeMax) - kAgeMin);
        return (y * 2U + sex_index(s)) * kAges + a;
    }

    int premiere_ = 0;
    int derniere_ = 0;
    std::vector<double> valeurs_;
};

/// Une ligne par état d'origine, une colonne par état de destination (indices career_index). La
/// retraite est hors matrice : on n'en revient pas par ce marché.
using RateMatrix = std::array<TransitionRow, kCareerStateCount>;

struct LabourParams {
    /// Risque annuel de base de l'état i vers l'état j. La diagonale est un
    /// changement d'emploi (nouvel épisode, nouveau salaire) : nulle hors emploi.
    /// Le chômage indemnisé ne suit qu'un emploi (colonne nulle hors emploi).
    /// Un fonctionnaire quitte rarement son emploi, et ne change pas de catégorie.
    RateMatrix annual_rates{{
        // Priv  FpSed  FpAct  UnCmp  UnUnc  Sick   Stud   Inact
        {0.080, 0.0016, 0.0004, 0.050, 0.010, 0.010, 0.000, 0.020},  // EmploymentPrivate
        {0.003, 0.030, 0.000, 0.002, 0.001, 0.002, 0.000, 0.006},    // EmploymentFpSedentaire
        {0.003, 0.000, 0.030, 0.002, 0.001, 0.002, 0.000, 0.006},    // EmploymentFpActive
        {0.900, 0.080, 0.020, 0.000, 0.050, 0.020, 0.010, 0.050},    // UnemploymentCompensated
        {0.600, 0.080, 0.020, 0.000, 0.000, 0.020, 0.010, 0.150},    // UnemploymentUncompensated
        {0.800, 0.080, 0.020, 0.000, 0.100, 0.000, 0.000, 0.200},    // SicknessDisability
        {0.500, 0.080, 0.020, 0.000, 0.080, 0.000, 0.000, 0.030},    // Studies
        {0.120, 0.016, 0.004, 0.000, 0.030, 0.005, 0.005, 0.000},    // Inactivity
    }};

    /// Multiplicateur par tranche d'âge : [.., cut0), [cut0, cut1), [cut1, cut2), [cut2, ..).
    std::array<int, 3> age_cuts{25, 50, 60};
    std::array<double, 4> age_multiplier{1.3, 1.0, 0.8, 0.6};

    /// Multiplicateurs par diplôme (None, Secondary, Higher) : accès à l'emploi privé, sauf au sortir des
    /// études, et perte d'emploi.
    std::array<double, 3> acces_prive_diplome{0.7, 1.0, 1.3};
    std::array<double, 3> perte_diplome{1.4, 1.0, 0.7};
    /// Accès à l'emploi public, par sexe et diplôme ; multiplicateur à partir de `age_public`.
    std::array<std::array<double, 3>, 2> acces_public{{{0.7, 0.7, 1.4}, {1.2, 1.2, 2.4}}};
    int age_public = 35;
    double acces_public_tardif = 0.3;
    /// Sortie de l'emploi vers l'inactivité, par sexe.
    std::array<double, 2> inactivite_sexe{0.5, 1.5};
    /// Accès à l'emploi par sexe, année et âge (calculé, population/acces_emploi.hpp).
    AccesEmploi acces;

    /// Seuil d'ancienneté dans l'état d'origine (0 : aucun) et multiplicateur par
    /// destination au-delà. Par défaut : fin d'indemnisation du chômage à 730 jours
    /// (EAD-002), le passage au chômage non indemnisé devient 20 fois plus probable.
    std::array<std::chrono::days, kCareerStateCount> duration_threshold{
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{730},
        std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}, std::chrono::days{0}};
    RateMatrix after_threshold{{
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 20, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
        {1, 1, 1, 1, 1, 1, 1, 1},
    }};

    /// Âge minimal de sortie des études, par diplôme, et au plus tôt à la fin de la scolarité
    /// obligatoire : 14 ans, puis 16 ans pour les nés depuis 1953.
    std::array<int, 3> age_min_fin_etudes{14, 17, 20};
    int generation_seize_ans = 1953;

    /// Salaire annuel tiré à l'entrée en emploi, uniforme, par diplôme.
    std::array<CentsRange, 3> annual_wage{{{Cents{1'200'000}, Cents{3'000'000}},
                                           {Cents{1'500'000}, Cents{4'500'000}},
                                           {Cents{2'500'000}, Cents{9'000'000}}}};

    /// Ce qui ne change pas pendant la vie d'une personne.
    struct Profil {
        Sex sex;
        Diploma diploma;
        int generation;
    };

    [[nodiscard]] int age_fin_etudes(const Profil& p) const noexcept {
        return std::max(p.generation < generation_seize_ans ? 14 : 16,
                        age_min_fin_etudes[static_cast<std::size_t>(p.diploma)]);
    }

    /// Risque annuel de i vers j, à l'âge, à l'année et à l'ancienneté donnés (hors multiplicateurs du
    /// scénario). Constant entre deux anniversaires d'une même année.
    [[nodiscard]] double annual_rate(EpisodeState from, EpisodeState to, const Profil& p, int annee, int age,
                                     bool after_duration_threshold) const noexcept {
        const std::size_t i = career_index(from);
        const std::size_t j = career_index(to);
        double r = annual_rates[i][j];
        if (r == 0.0 || (from == EpisodeState::Studies && age < age_fin_etudes(p))) {
            return 0.0;
        }
        std::size_t band = 0;
        while (band < age_cuts.size() && age >= age_cuts[band]) {
            ++band;
        }
        r *= age_multiplier[band];
        const auto d = static_cast<std::size_t>(p.diploma);
        const bool public_ = to == EpisodeState::EmploymentFpSedentaire || to == EpisodeState::EmploymentFpActive;
        if (public_ && from != to) {
            r *= acces_public[sex_index(p.sex)][d] * (age >= age_public ? acces_public_tardif : 1.0);
        }
        if (!is_employment(from)) {
            if (is_employment(to)) {
                r *= acces(p.sex, annee, annee - p.generation);
                if (!public_ && from != EpisodeState::Studies) {
                    r *= acces_prive_diplome[d];
                }
            }
        } else if (!is_employment(to)) {
            r *= perte_diplome[d] * (to == EpisodeState::Inactivity ? inactivite_sexe[sex_index(p.sex)] : 1.0);
        }
        return after_duration_threshold ? r * after_threshold[i][j] : r;
    }
};

}  // namespace microsim
