#include "microsim/legislation/adaptation_rg.hpp"

#include "microsim/macro/hypotheses.hpp"

namespace microsim::legislation {

EntreeAcquisitionRg entree_acquisition_rg(const BilanAnnuel& b, double indice_salaire) noexcept {
    // EAD-016 : salariés du privé et agents publics, sédentaires ou actifs,
    // valident tous au régime général en J1.
    const Cents base = b.salaire_de(Emploi::Prive) + b.salaire_de(Emploi::FpSedentaire) +
                       b.salaire_de(Emploi::FpActive);
    return EntreeAcquisitionRg{macro::en_euros_courants(base, indice_salaire),
                               b.jours_en(EpisodeState::UnemploymentCompensated)};
}

}  // namespace microsim::legislation
