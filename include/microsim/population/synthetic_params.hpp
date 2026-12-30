#pragma once

// Paramètres du générateur de population synthétique, phase 1 (SPEC.md § 4.3).
//
// Les lois de ce fichier (foyers, unions, enfants) sont arbitraires et bornées : elles ne visent aucun
// réalisme statistique, seulement le respect des invariants et la variété des cas. Diplômes et carrières
// suivent les lois du moteur (population/carriere.hpp). Les
// valeurs par défaut (initialiseurs de membres) forment le jeu de paramètres par
// défaut. La lecture depuis un fichier TOML viendra à la tâche 10.
//
// Lois disponibles, toutes bornées :
//   - DayRange / YearRange / CentsRange : uniforme sur [min, max] (bornes incluses) ;
//   - probabilité (double dans [0, 1]) : Bernoulli ;
//   - std::array<double, N> : loi catégorielle, poids positifs de somme non nulle.
//
// check_params() vérifie la cohérence interne et l'inclusion dans les bornes de
// validation (ValidationBounds) : un jeu de paramètres accepté produit une
// population valide par construction.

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
    /// Nombre de foyers d'origine (ménages principaux). Le nombre de personnes en
    /// découle : référents, conjoints successifs, enfants.
    std::uint32_t households = 1000;

    struct Ages {
        YearRange reference{std::chrono::years{18}, std::chrono::years{100}};  // âge du référent à T0
        /// Âge maximal d'une personne vivante à T0 (conjoints plus âgés que le référent).
        std::chrono::years max_alive{110};
    } ages;

    struct UnionLaw {
        double p_first = 0.85;    // au moins une union
        double p_repartner = 0.5; // nouvelle union après la fin de la précédente
        std::uint32_t max_unions = 4;
        YearRange first_union_age{std::chrono::years{18}, std::chrono::years{45}};
        DayRange gap_between{std::chrono::days{1}, std::chrono::days{3650}};
        DayRange duration{std::chrono::days{30}, std::chrono::days{365 * 45}};
        double p_widowhood = 0.3;  // fin par décès du conjoint plutôt que séparation
        /// Écart de naissance conjoint − référent, en jours.
        DayRange partner_birth_offset{std::chrono::days{-365 * 12}, std::chrono::days{365 * 12}};
        double p_same_sex = 0.03;
        double p_married = 0.6;
        DayRange marriage_delay{std::chrono::days{0}, std::chrono::days{3650}};
    } unions;

    struct Children {
        std::array<double, 5> per_union_weights{0.25, 0.20, 0.30, 0.15, 0.10};  // 0 à 4 enfants
        std::array<double, 3> outside_union_weights{0.70, 0.20, 0.10};          // 0 à 2 enfants
        YearRange parent_age{std::chrono::years{18}, std::chrono::years{45}};   // tirage courant
        double p_twins = 0.015;
        double p_death = 0.01;  // décès avant T0
        YearRange leave_home_age{std::chrono::years{18}, std::chrono::years{28}};
        double p_raised_by_ex = 0.5;  // enfant élevé par le parent séparé
    } children;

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
        double union_at_min_age = 0.03;    // référent, première union
        double partner_at_min_age = 0.03;  // conjoint
        double parent_gap_min = 0.02;
        double parent_gap_max = 0.02;
        double repartner_same_day = 0.05;
        double birth_on_union_start = 0.02;
        double birth_on_partner_death = 0.05;
    } edge;
};

struct SyntheticParamsError {
    std::string_view field;
    std::string_view reason;
};

/// Nombre maximal de personnes d'un foyer d'origine : référent, conjoints, enfants
/// (jumeaux compris).
[[nodiscard]] std::uint32_t max_persons_per_unit(const SyntheticParams& params) noexcept;

/// Cohérence des paramètres et inclusion dans les bornes de validation.
[[nodiscard]] std::expected<void, SyntheticParamsError> check_params(const SyntheticParams& params,
                                                                     const ValidationBounds& bounds = {});

}  // namespace microsim
