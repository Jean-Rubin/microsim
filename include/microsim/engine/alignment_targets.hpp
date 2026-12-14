#pragma once

// Fichier des cibles d'alignement démographique (tâche 10, scénario
// `alignment.source = "file"`). Une bande par ligne, séparateur `;` :
//
//   <année>;<événement>;<sexe>;<âge min>;<âge max>;<type>;<valeur>;<source>
//
//   événement : deces | naissance ;   sexe : homme | femme ;
//   âges atteints dans l'année, inclus, dans [0, 120] ;
//   type : compte (valeur entière, à l'échelle de la population simulée)
//        | taux (événements par personne vivante au 1er janvier, décimal) ;
//   source obligatoire. Lignes vides et commentaires `#` ignorés.
//
// La cohérence (bandes disjointes…) est contrôlée par check_alignment.

#include "microsim/engine/alignment.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace microsim {

struct TargetsLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

[[nodiscard]] std::expected<std::vector<TargetBand>, TargetsLoadError> charger_cibles(
    const std::filesystem::path& fichier);

}  // namespace microsim
