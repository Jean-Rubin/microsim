#pragma once

// Couche d'adaptation légale du régime général (SPEC.md § 6) : du bilan annuel,
// constat du moteur, aux entrées de l'acquisition. Rien ici n'est propre à
// Catala ; tout ce qui s'écarte du droit est inscrit au registre :
//   - EAD-015 : le bilan est en euros de l'année de base, converti en euros
//     courants de l'année par l'indice du salaire moyen ;
//   - EAD-016 : l'emploi public valide au régime général jusqu'à J4 ;
//   - EAD-008 : seul le chômage indemnisé donne des trimestres assimilés.

#include "microsim/engine/bilan.hpp"
#include "microsim/types.hpp"

namespace microsim::legislation {

struct EntreeAcquisitionRg {
    Cents salaire_annuel;           ///< euros courants de l'année
    Jours jours_chomage_indemnise;

    friend bool operator==(const EntreeAcquisitionRg&, const EntreeAcquisitionRg&) = default;
};

/// Entrées d'acquisition d'un bilan ; `indice_salaire` = I_w de l'année du bilan.
[[nodiscard]] EntreeAcquisitionRg entree_acquisition_rg(const BilanAnnuel& b, double indice_salaire) noexcept;

}  // namespace microsim::legislation
