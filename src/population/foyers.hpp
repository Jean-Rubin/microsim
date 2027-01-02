#pragma once

// Composition des foyers d'origine du générateur (synthetic.cpp) : combien de couples, de veufs, de divorcés
// et de célibataires, à quel âge, pour que la population à T0 ait la situation conjugale de l'Insee
// (SituationConjugale). En-tête privé.
//
// Un foyer est défini par son type et l'âge de sa personne de référence. Une personne qui entre dans un foyer
// sans en être la référence (mari, ex-conjoint) est retirée des foyers dont elle serait la référence.

#include "microsim/engine/transition_params.hpp"
#include "microsim/population/synthetic_params.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace microsim::foyers {

inline constexpr std::size_t kAges = SituationConjugale::kAges;

/// La référence est la première personne nommée ; elle est vivante à T0.
enum class Type : std::uint8_t {
    Couple,             // femme et son mari ou compagnon
    CoupleFemmes,
    CoupleHommes,
    Veuve,              // et son mari décédé
    Veuf,               // et sa femme décédée
    Divorce,            // homme divorcé, et son ex-femme, vivante et seule, ou décédée
    DivorceeExDecede,   // femme divorcée, et son ex-mari décédé
    CelibataireHomme,   // de 25 ans ou plus, avec parfois une ancienne compagne, elle aussi célibataire
    CelibataireFemme,   // de 25 ans ou plus
};

/// Âge à partir duquel un célibataire est la référence d'un foyer ; avant, il est l'enfant d'un autre.
inline constexpr int kAgeCelibataire = 25;
/// Âge minimal d'une personne qui a déjà vécu une rupture ou un veuvage.
inline constexpr int kAgeRupture = 23;

class Composition {
public:
    Composition(const SyntheticParams& params, const EngineParams& engine);

    struct Foyer {
        Type type;
        int age;      // âge révolu de la référence à T0
        double rang;  // position dans l'année d'âge, dans [0, 1[
    };
    /// Foyer à la position u, dans [0, 1[, de la répartition cumulée.
    [[nodiscard]] Foyer foyer(double u) const noexcept;
    /// Nombre de foyers, à l'échelle de la situation observée.
    [[nodiscard]] double total() const noexcept { return cumul_.back(); }

    /// Âge révolu du mari d'une femme de cet âge.
    [[nodiscard]] int age_mari(int age_femme, double u) const noexcept;
    /// Probabilité qu'un homme en couple ait une ex-femme divorcée, vivante et seule.
    [[nodiscard]] double p_ex_femme(int age_homme) const noexcept {
        return p_ex_femme_[static_cast<std::size_t>(age_homme)];
    }
    /// Probabilité que l'ex-conjoint, de sexe `s`, d'une personne divorcée soit décédé.
    [[nodiscard]] double p_ex_decede(Sex s, int age) const noexcept {
        return p_decede_[sex_index(s)][static_cast<std::size_t>(age)];
    }

private:
    void ajouter(Type t, int age, double poids);

    std::vector<double> cumul_;
    std::vector<Foyer> cases_;
    std::array<std::array<double, kAges>, kAges> maris_{};  // [femme][mari], cumulés
    std::array<double, kAges> p_ex_femme_{};
    std::array<std::array<double, kAges>, 2> p_decede_{};
};

/// Densité normale, à un facteur près.
[[nodiscard]] double cloche(double x, double moyenne, double ecart_type) noexcept;
/// Valeur d'une loi donnée pour deux générations (ou deux années), linéaire entre elles.
[[nodiscard]] double entre(const std::array<int, 2>& points, const std::array<double, 2>& valeurs, int x) noexcept;

}  // namespace microsim::foyers
