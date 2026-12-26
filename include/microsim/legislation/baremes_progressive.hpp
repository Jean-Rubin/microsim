#pragma once

// Paramètres de la retraite progressive (J4 bis, tâche 1) : données de
// params/retraite_progressive.csv. Règles :
// legislation/regime_general/rg_retraite_progressive.catala_fr ; sources : docs/sources-J4bis.md,
// § 5 à 7.

#include "microsim/types.hpp"

#include <chrono>

namespace microsim::legislation {

struct ParametresRetraiteProgressive {
    std::chrono::months age_minimum;
    Date age_minimum_debut;  ///< première date d'effet où cet âge s'applique
    Trimestres duree_minimale;  ///< tous régimes de base
    Taux quotite_minimale;
    Taux quotite_maximale;
    Taux minoration_maximale;  ///< du taux plein
};

}  // namespace microsim::legislation
