#pragma once

// Cibles de J5 (tâche 1) : moments publiés que le modèle calé doit reproduire. Fichiers
// params/cibles/moments.csv et params/cibles/population_insee.csv, séparateur `;` :
//
//   <usage>;<moment>;<année>;<sexe>;<âge min>;<âge max>;<unité>;<valeur>;<tolérance>;<source>
//
// Définition de chaque moment sur les sorties du modèle, tolérances et protocole :
// docs/sources-J5.md, § 7. Un même moment ne peut pas servir à la fois au calage et à la
// validation pour la même cellule (année, sexe, âges) : le chargeur le refuse.

#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace microsim {

enum class UsageMoment : std::uint8_t {
    Entree = 1,       ///< imposé au modèle par une source : contrôle d'exécution
    CalagePopulation, ///< générateur et poids (tâches 7 à 9)
    CalageAbc,        ///< comportements (tâche 14)
    CalageDirect,     ///< réglage hors ABC (tâches 12 et 14)
    Validation,       ///< jamais montré au calage
    Projection,       ///< comparaison aux projections du COR (tâche 15)
};

/// Part, montant mensuel, âge ou espérance de vie, durée d'assurance, effectif.
using ValeurMoment = std::variant<Taux, Cents, CentiAnnees, CentiTrimestres, Count>;

struct Moment {
    UsageMoment usage;
    std::string nom;
    Year annee;               ///< flux de l'année, ou situation au 31 décembre (docs/sources-J5.md, § 7)
    std::optional<Sex> sexe;  ///< absent : ensemble
    int age_min;              ///< âges atteints dans l'année, inclus
    int age_max;
    ValeurMoment valeur;
    ValeurMoment tolerance;  ///< même unité que `valeur`, strictement positive
    std::string source;
};

struct MomentsLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

[[nodiscard]] std::expected<std::vector<Moment>, MomentsLoadError> charger_moments(
    const std::filesystem::path& fichier);

}  // namespace microsim
