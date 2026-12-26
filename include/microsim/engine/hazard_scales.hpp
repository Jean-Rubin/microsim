#pragma once

// Multiplicateurs exogènes de risque par cellule (famille, sexe, âge exact) :
// réformes ou variantes d'un risque, données par le scénario avant l'année.
//
// λ = risque de base × m(famille, sexe, âge). Les multiplicateurs valent 1 par
// défaut. Avec la méthode des temps latents par risque (plan de la tâche 6, D2),
// le multiplicateur d'une famille ne change pas les tirages des autres familles.
//
// L'alignement démographique (tâche 7, engine/alignment.hpp) ne passe pas par ici :
// son multiplicateur θ dépend des tirages de l'année et se calcule à l'intérieur
// des modules, par cellule d'âge atteint, par-dessus le risque λ ci-dessus.
//
// Séparation et mariage n'y passent pas non plus : ce sont les risques d'un couple,
// sans sexe ni âge (UnionParams, engine/transition_params.hpp). L'entrée en
// recherche d'un partenaire non plus : son risque se règle par MatchingParams. Ni la reprise
// et l'arrêt d'un emploi de retraité : CumulEmploiParams.
//
// Passé aux modules en lecture seule par YearContext (engine/schedule.hpp).

#include "microsim/population/enums.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace microsim {

/// Famille de risque : décès, naissance, ou entrée dans un état de carrière.
enum class RiskFamily : std::uint8_t {
    Death = 0,
    Birth = 1,
    // 2 + indice de l'état de destination (EpisodeState − 1), voir labour_family().
};

inline constexpr std::size_t kLabourFamilyCount = 8;  // états de carrière hors retraite
inline constexpr std::size_t kRiskFamilyCount = 2 + kLabourFamilyCount;

/// Famille du risque d'entrée dans un état de carrière (hors retraite).
[[nodiscard]] constexpr RiskFamily labour_family(EpisodeState destination) noexcept {
    assert(destination != EpisodeState::Retirement);
    return static_cast<RiskFamily>(2U + (static_cast<unsigned>(destination) - 1U));
}

class HazardScales {
public:
    /// Âge maximal distinct ; au-delà, l'âge est ramené à cette valeur.
    static constexpr int kMaxAge = 120;
    static constexpr std::size_t kAges = kMaxAge + 1;

    constexpr HazardScales() noexcept { values_.fill(1.0); }

    [[nodiscard]] constexpr double operator()(RiskFamily f, Sex s, int age) const noexcept {
        return values_[index(f, s, age)];
    }

    /// m >= 0 et fini.
    void set(RiskFamily f, Sex s, int age, double m) noexcept {
        assert(m >= 0.0 && std::isfinite(m));
        values_[index(f, s, age)] = m;
    }

    /// Même multiplicateur pour tous les sexes et tous les âges d'une famille.
    void set_family(RiskFamily f, double m) noexcept {
        for (const Sex s : {Sex::Male, Sex::Female}) {
            for (int a = 0; a <= kMaxAge; ++a) {
                set(f, s, a, m);
            }
        }
    }

private:
    [[nodiscard]] static constexpr std::size_t index(RiskFamily f, Sex s, int age) noexcept {
        const auto fam = static_cast<std::size_t>(f);
        assert(fam < kRiskFamilyCount);
        const std::size_t sex = s == Sex::Male ? 0U : 1U;
        const int a = age < 0 ? 0 : (age > kMaxAge ? kMaxAge : age);
        return (fam * 2U + sex) * kAges + static_cast<std::size_t>(a);
    }

    std::array<double, kRiskFamilyCount * 2 * kAges> values_{};
};

/// Multiplicateurs neutres : la valeur par défaut de YearContext.
inline constexpr HazardScales kUnitScales{};

}  // namespace microsim
