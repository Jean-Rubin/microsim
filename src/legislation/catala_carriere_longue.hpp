#pragma once

// Départ pour carrière longue, côté Catala (en-tête privé de src/legislation/) : le dossier que
// lisent LiquidationRg et LiquidationFp (rg_carriere_longue.catala_fr).

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include "catala_glue.hpp"

extern "C" {
#include <Rg_carriere_longue.h>
}

#include <cstddef>

namespace microsim::legislation::detail {

/// Dossier de la personne i, dans le tas Catala. À appeler sous catala_do, après
/// bareme_carriere_longue_absent.
/// `ouverte` : faux si le régime ne code pas la règle pour cette génération.
[[nodiscard]] const RgCarriereLongue__DossierCarriereLongue* dossier_carriere_longue(const BaremesRg& baremes,
                                                                                     const CarriereLongueIn& in,
                                                                                     std::size_t i, Date naissance,
                                                                                     Date effet, bool ouverte);

}  // namespace microsim::legislation::detail
