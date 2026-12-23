#pragma once

// Salaire annuel moyen du régime général (R. 351-29 CSS) calculé seul, par lot
// (tâche 12).
//
// Ce n'est pas une famille du backend (backend.hpp) : la liquidation calcule le
// SAM elle-même. Cette entrée sert aux bancs d'essai (bench/) et au test
// différentiel de la borne native (tests/legislation/test_native_bound.cpp), qui
// comparent le champ d'application Catala SamRg à une réécriture en int64.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <span>

namespace microsim::legislation {

struct SamRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_effet;  ///< donne l'année exclue (R. 351-29) et la table de coefficients
    CarriereRg carriere;
    const BaremesRg* baremes;               ///< coefficients de revalorisation
    std::chrono::years nombre_annees_sam;   ///< 25 ans (R. 351-29)
};

struct SamRgOut {
    std::span<Cents> sam;  ///< arrondi au centime, égalité loin de zéro
};

/// Champ d'application Catala SamRg sur chaque ligne du lot. La carrière est
/// convertie par le même code que la liquidation (MissingBareme identiques).
[[nodiscard]] BatchResult sam_rg_catala(const SamRgIn& in, const SamRgOut& out);

}  // namespace microsim::legislation
