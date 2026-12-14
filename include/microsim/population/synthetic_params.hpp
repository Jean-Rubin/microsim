#pragma once

// Paramètres du générateur de population synthétique, phase 1 (SPEC.md § 4.3).
//
// Les lois sont arbitraires et bornées : la phase 1 ne vise aucun réalisme
// statistique, seulement le respect des invariants et la variété des cas. Les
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
/// l'indice d'un état est sa valeur moins 1. La retraite est tirée à part.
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
        std::chrono::years career_start{16};  // début des études et de l'historique d'épisodes
        std::array<double, 3> diploma_weights{0.30, 0.45, 0.25};  // None, Secondary, Higher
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

    struct Careers {
        /// Âge de fin d'études par diplôme (None, Secondary, Higher).
        std::array<YearRange, 3> studies_end{{{std::chrono::years{16}, std::chrono::years{18}},
                                              {std::chrono::years{18}, std::chrono::years{21}},
                                              {std::chrono::years{21}, std::chrono::years{26}}}};
        /// transitions[i][j] : poids de l'état j après l'état i (indices career_index).
        /// Le chômage indemnisé ne suit qu'un emploi : sa colonne est nulle hors emploi.
        std::array<TransitionRow, kCareerStateCount> transitions{{
            // Priv  FpSed FpAct UnCmp UnUnc Sick  Stud  Inact
            {0.30, 0.05, 0.02, 0.30, 0.08, 0.08, 0.02, 0.15},  // EmploymentPrivate
            {0.15, 0.40, 0.05, 0.15, 0.05, 0.10, 0.00, 0.10},  // EmploymentFpSedentaire
            {0.15, 0.10, 0.35, 0.15, 0.05, 0.10, 0.00, 0.10},  // EmploymentFpActive
            {0.45, 0.08, 0.04, 0.00, 0.30, 0.05, 0.03, 0.05},  // UnemploymentCompensated
            {0.45, 0.08, 0.04, 0.00, 0.10, 0.08, 0.05, 0.20},  // UnemploymentUncompensated
            {0.40, 0.10, 0.05, 0.00, 0.15, 0.00, 0.00, 0.30},  // SicknessDisability
            {0.55, 0.12, 0.05, 0.00, 0.15, 0.00, 0.00, 0.13},  // Studies
            {0.40, 0.08, 0.04, 0.00, 0.18, 0.10, 0.05, 0.15},  // Inactivity
        }};
        /// Durée d'un épisode par état (indices career_index).
        std::array<DayRange, kCareerStateCount> duration{{
            {std::chrono::days{180}, std::chrono::days{7300}},
            {std::chrono::days{365}, std::chrono::days{7300}},
            {std::chrono::days{365}, std::chrono::days{7300}},
            {std::chrono::days{30}, std::chrono::days{730}},
            {std::chrono::days{30}, std::chrono::days{1095}},
            {std::chrono::days{15}, std::chrono::days{730}},
            {std::chrono::days{180}, std::chrono::days{1460}},
            {std::chrono::days{30}, std::chrono::days{1825}},
        }};
        /// Épisode court, d'où plusieurs épisodes dans une même année.
        double p_short = 0.15;
        DayRange short_duration{std::chrono::days{1}, std::chrono::days{120}};
        /// Au-delà, le dernier épisode s'étend jusqu'à la retraite ou à la date de fin.
        std::uint32_t max_spells = 400;
        /// Salaire annuel d'un emploi par diplôme (None, Secondary, Higher).
        std::array<CentsRange, 3> annual_wage{{{Cents{1'200'000}, Cents{3'000'000}},
                                               {Cents{1'500'000}, Cents{4'500'000}},
                                               {Cents{2'500'000}, Cents{9'000'000}}}};
    } careers;

    struct Retirement {
        /// Âge minimal de départ du générateur. 62 ans majore l'âge légal de toutes
        /// les générations parties avant 2020 : les dates sont légales sans coder la
        /// législation. Contrôlé par le rejeu (population/replay.hpp), qui refuse
        /// tout départ sans droit ouvert : tests/population/test_replay.cpp
        /// (retraités forcés à l'âge minimal) et tests/engine/test_simulate_full.cpp
        /// (10⁵ personnes, 4 graines, aucun refus).
        std::chrono::years min_age{62};
        std::chrono::years max_age{70};  // départ obligatoire au plus tard à cet âge
        double p_retired = 0.85;         // retraité si éligible, avant max_age
    } retirement;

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
        double retirement_at_min_age = 0.05;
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
