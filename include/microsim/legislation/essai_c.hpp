#pragma once

// Adaptateur minimal du module Catala d'essai (legislation/essais/essai_c.catala_fr).
//
// Tâche 1 de docs/plan-J1.md : vérifier qu'on appelle le C généré depuis C++.
// Ce n'est pas encore le concept LegislationBackend (tâche 8), mais il en a la
// forme (SPEC.md § 7.2) : appel par lot sur des colonnes, types du modèle en
// entrée et en sortie, rien de propre à Catala dans cet en-tête.

#include "microsim/types.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace microsim::legislation {

/// Échec d'un appel par lot à la législation.
enum class LegislationError : std::uint8_t {
    SizeMismatch,     ///< colonnes d'entrée et de sortie de longueurs différentes
    AssertionFailed,  ///< une `assertion` du code législatif est fausse
    NoValue,          ///< aucune définition ne s'applique
    Conflict,         ///< plusieurs définitions s'appliquent à la fois
    DivisionByZero,
    Overflow,         ///< un montant calculé ne tient pas dans `Cents`
    Other,
};

/// Variables `contexte` du champ d'application : absentes, le code Catala
/// applique sa valeur par défaut ; présentes, elles la remplacent (SPEC.md § 7.5).
struct EssaiContexte {
    std::optional<Trimestres> duree_requise;
};

/// Calcule `pension[i]` pour chaque ligne `i`. En cas d'échec, `pension` est
/// dans un état indéterminé.
[[nodiscard]] std::expected<void, LegislationError> essai_proratisation(
    std::span<const Cents> sam, std::span<const Trimestres> trimestres,
    const EssaiContexte& contexte, std::span<Cents> pension) noexcept;

}  // namespace microsim::legislation
