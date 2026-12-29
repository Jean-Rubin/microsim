#pragma once

// Âges et durées de la génération (legislation/regime_general/rg_parametres.catala_fr), communs à la
// liquidation (native_liquidation.cpp) et au cumul (native_cumul.cpp). En-tête privé de
// src/legislation/.

#include "arithmetique_native.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace microsim::legislation::detail {

inline constexpr std::int64_t k60Ans = 60 * 12;
inline constexpr std::int64_t k62Ans = 62 * 12;

[[nodiscard]] inline std::int64_t annee_de(Date d) {
    return static_cast<int>(std::chrono::year_month_day{d}.year());
}

/// Âge d'ouverture des droits en mois (L. 161-17-2 CSS) : 60 ans jusqu'aux nés de juin 1951,
/// montée jusqu'à 62 ans (1955), rédaction LFRSS 2023, et exceptions LFSS 2026 pour les
/// pensions prenant effet à compter du 1er septembre 2026.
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
    if (naissance < jour(1951, 7, 1)) return k60Ans;
    if (naissance < jour(1952, 1, 1)) return k60Ans + 4;
    if (naissance < jour(1953, 1, 1)) return k60Ans + 9;
    if (naissance < jour(1954, 1, 1)) return k60Ans + 14;
    if (naissance < jour(1955, 1, 1)) return k60Ans + 19;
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

/// Âge d'annulation de la décote en mois (L. 351-8, 1° CSS) : cinq ans après l'âge d'ouverture
/// jusqu'aux nés de 1954 (65 ans et plus), 67 ans ensuite.
[[nodiscard]] inline std::int64_t age_annulation_mois(Date naissance, Date effet) {
    return naissance < jour(1955, 1, 1) ? age_ouverture_mois(naissance, effet) + 60 : 67 * 12;
}

/// Durée d'assurance requise pour le taux plein. Avant 2009, R. 351-27 et R. 351-45 CSS : selon
/// la date d'effet, puis la génération. Ensuite, par génération : loi n° 2003-775, article 5,
/// jusqu'à 1957, puis L. 161-17-3, rédaction LFRSS 2023 et exceptions LFSS 2026.
[[nodiscard]] inline std::int64_t duree_requise_bareme(Date naissance, Date effet) {
    if (effet < jour(1994, 1, 1)) return 150;
    if (effet < jour(2003, 1, 1)) return 150 + std::clamp<std::int64_t>(annee_de(naissance) - 1933, 0, 10);
    if (effet < jour(2009, 1, 1)) {
        return effet == jour(2003, 1, 1) && naissance >= jour(1942, 12, 1) && naissance < jour(1943, 1, 1) ? 159 : 160;
    }
    if (effet >= jour(2026, 9, 1)) {
        if (naissance >= jour(1963, 1, 1) && naissance < jour(1965, 4, 1)) return 170;
        if (naissance >= jour(1965, 4, 1) && naissance < jour(1966, 1, 1)) return 171;
        if (naissance >= jour(1966, 1, 1)) return 172;
    }
    if (naissance < jour(1949, 1, 1)) return 160;
    if (naissance < jour(1950, 1, 1)) return 161;
    if (naissance < jour(1951, 1, 1)) return 162;
    if (naissance < jour(1952, 1, 1)) return 163;
    if (naissance < jour(1953, 1, 1)) return 164;
    if (naissance < jour(1955, 1, 1)) return 165;
    if (naissance < jour(1958, 1, 1)) return 166;
    if (naissance < jour(1961, 1, 1)) return 167;
    if (naissance < jour(1961, 9, 1)) return 168;
    if (naissance < jour(1963, 1, 1)) return 169;
    if (naissance < jour(1964, 1, 1)) return 170;
    if (naissance < jour(1965, 1, 1)) return 171;
    return 172;
}

/// Durée de référence de la proratisation (R. 351-6 CSS), quand elle n'est pas la durée requise,
/// que l'appelant donne : pensions prenant effet avant 2004, et nés avant 1948.
[[nodiscard]] inline std::int64_t duree_proratisation(Date naissance, Date effet, std::int64_t duree_requise,
                                                      std::int64_t decalage) {
    if (effet < jour(2004, 1, 1) || naissance < jour(1944, 1, 1)) return 150 + decalage;
    if (naissance < jour(1948, 1, 1)) return 150 + 2 * (annee_de(naissance) - 1943) + decalage;
    return duree_requise;
}

/// Années du salaire annuel moyen (R. 351-29 et R. 351-29-1 CSS) : dix pour un effet antérieur
/// à 1994, puis dix à vingt-cinq selon la génération.
[[nodiscard]] inline std::int64_t annees_sam_bareme(Date naissance, Date effet) {
    return effet < jour(1994, 1, 1) ? 10 : 10 + std::clamp<std::int64_t>(annee_de(naissance) - 1933, 0, 15);
}

/// Coefficient de minoration par trimestre manquant (R. 351-27 CSS), en 1e-5 : 2,5 % pour un effet
/// antérieur à 2004 ou un assuré né avant 1944, puis 0,125 point de moins par génération.
[[nodiscard]] inline std::int64_t coefficient_minoration_bareme(Date naissance, Date effet) {
    return effet < jour(2004, 1, 1) ? 2'500 : 2'500 - 125 * std::clamp<std::int64_t>(annee_de(naissance) - 1943, 0, 10);
}

}  // namespace microsim::legislation::detail
