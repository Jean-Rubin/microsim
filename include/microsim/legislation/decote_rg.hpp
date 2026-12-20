#pragma once

// Décote du régime général (R. 351-27 CSS) calculée seule, par lot (tâche 12).
//
// Ce n'est pas une famille du backend (backend.hpp) : la liquidation calcule la
// décote elle-même. Cette entrée sert aux bancs d'essai (bench/) et au test
// différentiel de la borne native (tests/legislation/test_native_bound.cpp), qui
// comparent le champ d'application Catala DecoteRg à une réécriture en int64.

#include "microsim/legislation/backend.hpp"
#include "microsim/types.hpp"

#include <span>

namespace microsim::legislation {

struct DecoteRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_effet;              ///< 1er jour d'un mois
    std::span<const Date> date_annulation_decote;  ///< date de naissance + âge d'annulation
    std::span<const Trimestres> duree_assurance;
    std::span<const Trimestres> duree_requise;
    Taux taux_plein;                        ///< 50 %
    Taux coefficient_minoration_par_trimestre;  ///< 1,25 %
};

struct DecoteRgOut {
    std::span<Trimestres> trimestres_decote;
    std::span<Taux> taux;
};

/// Champ d'application Catala DecoteRg sur chaque ligne du lot.
[[nodiscard]] BatchResult decote_rg_catala(const DecoteRgIn& in, const DecoteRgOut& out);

}  // namespace microsim::legislation
