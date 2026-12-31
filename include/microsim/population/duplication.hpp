#pragma once

// Duplication des foyers d'origine (SPEC.md § 4.3, phase 2 ; J5, tâche 9).
//
// Le foyer d'origine est l'ensemble des personnes que relient, directement ou de proche en proche, une
// union, une filiation, un ménage ou une réversion : ex-conjoints, conjoints morts et enfants partis
// compris. Aucune ligne d'aucune table ne relie deux foyers. C'est donc la plus petite unité que l'on
// puisse copier ou retirer sans casser un lien. Il se déduit des tables, sans rien demander au générateur.
//
// Chaque copie a ses propres identifiants dans toutes les tables. Elle a le passé de l'original, et son
// avenir diverge dès T0, puisque les tirages sont indexés par identifiant (SPEC.md § 9).
//
// Rangement : la première copie de chaque foyer, dans l'ordre d'origine, puis les deuxièmes, etc. Une copie
// de chaque foyer redonne ainsi la population de départ, ligne pour ligne.

#include "microsim/population/population.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace microsim {

struct FoyersOrigine {
    std::vector<FoyerId> de;  ///< par personne ; numérotés selon leur première personne
    std::size_t nombre = 0;
};

[[nodiscard]] FoyersOrigine foyers_d_origine(const Population& pop);

/// Population où le foyer f figure copies[f] fois ; 0 : il disparaît.
/// Préconditions (assertions) : foyers de cette population, un nombre de copies par foyer, journaux vides.
[[nodiscard]] PopulationPasseRejoue dupliquer(PopulationPasseRejoue&& passe, const FoyersOrigine& foyers,
                                              std::span<const std::uint32_t> copies);

}  // namespace microsim
