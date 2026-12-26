#pragma once

// Retraite progressive, côté Catala (en-tête privé de src/legislation/) : le dossier que lisent
// LiquidationRg et LiquidationFp (rg_retraite_progressive.catala_fr).

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include "catala_glue.hpp"

extern "C" {
#include <Rg_retraite_progressive.h>
}

#include <cstddef>

namespace microsim::legislation::detail {

/// Une liquidation provisoire sans paramètres de retraite progressive : MissingBareme.
[[nodiscard]] bool bareme_progressive_absent(const BaremesRg& baremes, QuotitesProgressives quotites,
                                             std::size_t i) noexcept;

/// Entrée `liquidation_provisoire` de la ligne i, dans le tas Catala. À appeler sous catala_do,
/// après bareme_progressive_absent.
[[nodiscard]] const catala_option* dossier_progressif(const BaremesRg& baremes, QuotitesProgressives quotites,
                                                      std::size_t i);

}  // namespace microsim::legislation::detail
