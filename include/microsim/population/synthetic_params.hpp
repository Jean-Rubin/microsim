#pragma once

// Paramètres du générateur de population synthétique (SPEC.md § 4.3).
//
// La situation conjugale à T0 est celle de l'Insee (SituationConjugale) ; mortalité, fécondité, diplômes et
// carrières suivent les lois du moteur. Restent ici les lois du passé des couples, que la situation observée
// ne donne pas : écart d'âge, âge à la mise en couple, délai avant le mariage, durée avant la séparation
// (EAD-083, docs/sources-J5.md, § 11).
//
// Lois, toutes bornées :
//   - DayRange / YearRange / CentsRange : uniforme sur [min, max] (bornes incluses) ;
//   - probabilité (double dans [0, 1]) : Bernoulli ;
//   - âges et durées en années : poids par année, puis uniforme dans l'année.
//
// check_params() vérifie la cohérence interne et l'inclusion dans les bornes de
// validation (ValidationBounds) : un jeu de paramètres accepté produit une
// population valide par construction.

#include "microsim/population/demographie.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/types.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace microsim {

struct DayRange {
    std::chrono::days min;
    std::chrono::days max;
};

struct YearRange {
    std::chrono::years min;
    std::chrono::years max;
};

struct CentsRange {
    Cents min;
    Cents max;
};

/// États de carrière hors retraite, dans l'ordre des valeurs d'EpisodeState :
/// l'indice d'un état est sa valeur moins 1. La retraite est tirée par le rejeu (population/replay.hpp).
inline constexpr std::size_t kCareerStateCount = 8;
using TransitionRow = std::array<double, kCareerStateCount>;

[[nodiscard]] constexpr std::size_t career_index(EpisodeState s) noexcept {
    return static_cast<std::size_t>(s) - 1U;
}
[[nodiscard]] constexpr EpisodeState career_state(std::size_t i) noexcept {
    return static_cast<EpisodeState>(i + 1U);
}

struct SyntheticParams {
    /// Année T0 : la population est observée au 1er janvier.
    Year t0{2020};
    /// Nombre de foyers d'origine (ménages principaux) : couples, veufs, divorcés avec leur ex-conjoint,
    /// célibataires de 25 ans ou plus, chacun avec ses enfants.
    std::uint32_t households = 1000;
    /// Situation conjugale par sexe et âge à T0 : calculée au chargement.
    SituationConjugale situation;
    /// Âge maximal d'une personne vivante à T0.
    std::chrono::years max_alive{110};

    /// Passé des couples. Une valeur par génération est linéaire entre deux générations de naissance de la
    /// femme, constante en dehors.
    struct UnionLaw {
        double p_same_sex = 0.01;  // part des couples de même sexe à T0
        /// Écart d'âge (homme − femme), en années : loi normale, bornée à ± max_age_gap.
        double age_gap_mean = 2.5;
        double age_gap_sd = 4.3;
        std::chrono::years max_age_gap{15};

        std::array<int, 2> generations{1955, 1980};
        /// Âge de la femme à la mise en couple : loi normale à partir de la majorité, et une part de mises en
        /// couple tardives, à tout âge depuis.
        std::array<double, 2> start_age{22.0, 24.5};
        double start_age_sd = 4.5;
        std::array<double, 2> late_share{0.05, 0.10};
        /// Une union libre en cours est récente : poids exp(−durée / valeur).
        double unmarried_duration = 8.0;

        /// Délai avant le mariage, uniforme depuis 0 : maximum nul pour une mise en couple de
        /// marriage_delay_years[0] ou avant, de max_marriage_delay années à partir de marriage_delay_years[1].
        std::array<int, 2> marriage_delay_years{1970, 1990};
        double max_marriage_delay = 10.0;

        /// Durée d'une union rompue : poids durée × exp(−durée / valeur), réduit avant la loi de 1975.
        double separation_duration = 7.0;
        double separation_before_1975 = 0.3;
        /// Part des hommes célibataires de 25 ans ou plus qui ont déjà vécu en couple.
        std::array<double, 2> past_cohabitation{0.27, 0.50};
    } unions;

    /// Multiplicateur de la fécondité passée, par génération de la mère, linéaire entre deux points : les vies
    /// en couple tirées ici ne sont pas celles que supposent les taux du moteur. Réglé pour que la descendance
    /// des femmes présentes à T0 soit celle que donnent les taux de l'Insee (EAD-085).
    struct PastFertility {
        std::array<int, 5> generations{1935, 1945, 1960, 1975, 1985};
        std::array<double, 5> multiplier{0.95, 1.0, 1.13, 1.13, 1.12};

        [[nodiscard]] double at(int generation) const noexcept {
            std::size_t k = 1;
            while (k + 1 < generations.size() && generation > generations[k]) {
                ++k;
            }
            const double t = static_cast<double>(generation - generations[k - 1]) /
                             static_cast<double>(generations[k] - generations[k - 1]);
            return multiplier[k - 1] + (t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t) * (multiplier[k] - multiplier[k - 1]);
        }
    } past_fertility;

    /// Personnes arrivées dans les régimes français après l'âge des études, surtout des immigrés : aucun
    /// épisode avant l'arrivée. Une arrivée après T0 n'a pas lieu : la personne est déjà là, sa carrière
    /// est ordinaire. DREES, EIC 2017 : cumuls des affiliés et des affiliés avant 23 ans
    /// (docs/sources-J5.md, § 10).
    struct ArriveesTardives {
        std::array<double, 2> part{0.14, 0.14};  // Male, Female
        YearRange age{std::chrono::years{23}, std::chrono::years{55}};  // uniforme, au jour près
    } arrivees;

    /// Cas limites produits volontairement (SPEC.md § 4.3 ; rapport : coverage.hpp).
    /// Chaque probabilité s'applique quand l'occasion se présente et que la date
    /// limite est faisable.
    struct EdgeCases {
        double birth_feb29 = 0.01;
        double birth_jan1 = 0.01;
        double union_at_min_age = 0.01;  // début le jour où le plus jeune devient majeur
        double parent_gap_min = 0.002;   // par mère
        double parent_gap_max = 0.002;   // par mère, écart du père
        double repartner_same_day = 0.05;
        double birth_on_union_start = 0.005;
        double birth_on_partner_death = 0.02;
    } edge;
};

struct SyntheticParamsError {
    std::string_view field;
    std::string_view reason;
};

/// Nombre maximal de personnes d'un foyer d'origine : trois adultes, et les enfants de deux mères.
inline constexpr std::uint32_t kMaxChildrenPerMother = 20;
inline constexpr std::uint32_t kMaxPersonsPerUnit = 3 + 2 * (kMaxChildrenPerMother + 1);
/// Personne locale sur 8 bits dans le compteur Philox du générateur.
static_assert(kMaxPersonsPerUnit <= 0xFFU);

/// Cohérence des paramètres et inclusion dans les bornes de validation.
[[nodiscard]] std::expected<void, SyntheticParamsError> check_params(const SyntheticParams& params,
                                                                     const ValidationBounds& bounds = {});

}  // namespace microsim
