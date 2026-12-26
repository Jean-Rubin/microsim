#pragma once

// Paramètres du cumul d'un emploi et d'une retraite (J4 bis, tâche 1) : données de
// params/cumul_emploi_retraite.csv. Règles : legislation/commun/cumul.catala_fr ; sources :
// docs/sources-J4bis.md, § 3, 4 et 7.

#include "microsim/types.hpp"

#include <chrono>

namespace microsim::legislation {

/// Année de la valeur publiée du seuil de cumul (D. 161-2-8 CSS).
inline constexpr Year kReferenceSeuilCumul{2027};

struct ParametresCumul {
    Date nouvelles_regles_debut;  ///< date d'effet de la première pension de base, à partir de laquelle elles valent
    Cents seuil_annuel;           ///< en kReferenceSeuilCumul
    Taux part_avant_age_legal;    ///< du revenu, sans seuil
    Taux part_apres_age_legal;    ///< du revenu au-delà du seuil
    // Anciennes règles.
    Taux plafond_smic;                       ///< du SMIC mensuel, plancher du plafond de cumul
    std::chrono::hours plafond_smic_heures;  ///< par an, pour convertir le SMIC horaire
    Taux part_revenu_csg;                    ///< part du salaire brut comparée au plafond
    // Seconde pension.
    Date droits_nouveaux_debut;               ///< premiers emplois de cumul intégral qui ouvrent des droits
    Date seconde_pension_debut;               ///< première date d'effet possible au régime de base
    Taux seconde_pension_plafond;             ///< du PASS annuel, par pension de base
    Date seconde_pension_plafond_abrogation;  ///< pas de plafond pour un effet à cette date ou après
};

}  // namespace microsim::legislation
