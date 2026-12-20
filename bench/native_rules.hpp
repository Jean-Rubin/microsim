#pragma once

// Réécritures natives (int64, types du modèle) de règles du régime général
// (tâche 12). Ce n'est PAS un backend : elles servent seulement à borner le gain
// qu'un backend natif pourrait apporter (docs/mesures-catala-J1.md). Elles ne
// sortent pas de bench/ et ne sont liées ni à microsim ni au moteur.
//
// Elles reproduisent exactement le champ d'application Catala correspondant ;
// tests/legislation/test_native_bound.cpp le vérifie (test différentiel).

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/decote_rg.hpp"
#include "microsim/legislation/sam_rg.hpp"

namespace microsim::bench {

/// Décote seule, mêmes entrées et mêmes sorties que decote_rg_catala :
///   - date d'effet qui n'est pas un 1er du mois : AssertionFailed (comme Catala) ;
///   - taux non multiple exact de 1/100 000 : NonRepresentable (comme l'adaptateur).
[[nodiscard]] legislation::BatchResult decote_rg_natif(const legislation::DecoteRgIn& in,
                                                      const legislation::DecoteRgOut& out);

/// SAM seul, mêmes entrées et mêmes sorties que sam_rg_catala :
///   - barème ou coefficient manquant : MissingBareme (comme l'adaptateur) ;
///   - résultat intermédiaire hors d'int64 : Overflow (Catala calcule en précision
///     arbitraire ; ce cas n'arrive pas avec des salaires plafonnés au PASS).
[[nodiscard]] legislation::BatchResult sam_rg_natif(const legislation::SamRgIn& in, const legislation::SamRgOut& out);

}  // namespace microsim::bench
