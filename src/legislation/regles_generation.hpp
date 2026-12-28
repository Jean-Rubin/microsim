#pragma once

// Âges de la génération (legislation/regime_general/rg_parametres.catala_fr), communs à la
// liquidation (native_liquidation.cpp) et au cumul (native_cumul.cpp). En-tête privé de
// src/legislation/.

#include "arithmetique_native.hpp"

#include <cstdint>

namespace microsim::legislation::detail {

inline constexpr std::int64_t k62Ans = 62 * 12;

/// Âge d'ouverture des droits en mois (L. 161-17-2 CSS) : rédaction LFRSS 2023,
/// et exceptions LFSS 2026 pour les pensions prenant effet à compter du
/// 1er septembre 2026. EAD-011 : générations antérieures à 1958, barème de 1958.
[[nodiscard]] inline std::int64_t age_ouverture_mois(Date naissance, Date effet) {
    if (effet >= jour(2026, 9, 1) && naissance >= jour(1961, 9, 1)) {
        if (naissance < jour(1962, 1, 1)) return k62Ans + 3;
        if (naissance < jour(1963, 1, 1)) return k62Ans + 6;
        if (naissance < jour(1965, 4, 1)) return k62Ans + 9;
        if (naissance < jour(1966, 1, 1)) return k62Ans + 12;
        if (naissance < jour(1967, 1, 1)) return k62Ans + 15;
        if (naissance < jour(1968, 1, 1)) return k62Ans + 18;
        if (naissance < jour(1969, 1, 1)) return k62Ans + 21;
        return k62Ans + 24;
    }
    if (naissance < jour(1961, 9, 1)) return k62Ans;
    if (naissance < jour(1962, 1, 1)) return k62Ans + 3;
    if (naissance < jour(1963, 1, 1)) return k62Ans + 6;
    if (naissance < jour(1964, 1, 1)) return k62Ans + 9;
    if (naissance < jour(1965, 1, 1)) return k62Ans + 12;
    if (naissance < jour(1966, 1, 1)) return k62Ans + 15;
    if (naissance < jour(1967, 1, 1)) return k62Ans + 18;
    if (naissance < jour(1968, 1, 1)) return k62Ans + 21;
    return k62Ans + 24;
}

/// Âge d'annulation de la décote (L. 351-8, 1° CSS) : 67 ans.
inline constexpr std::int64_t kAgeAnnulationMois = 67 * 12;

}  // namespace microsim::legislation::detail
