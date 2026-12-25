#pragma once

// Outils communs aux liquidations natives (native_liquidation.cpp, native_liquidation_fp.cpp) :
// dates et entiers de 128 bits, calqués sur le runtime Catala. En-tête privé de
// src/legislation/.

#include "microsim/types.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>

namespace microsim::legislation::detail {

__extension__ using i128 = __int128;  // extension de GCC et Clang (-Wpedantic)

[[nodiscard]] constexpr Date jour(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

/// Date + durée en mois, « date arrondi inférieur » : les mois s'ajoutent, puis un
/// jour qui n'existe pas dans le mois d'arrivée devient le dernier jour du mois
/// (runtime Catala, dates_calc.c, dc_add_dates).
[[nodiscard]] inline Date ajoute_mois(Date d, std::int64_t mois) {
    using namespace std::chrono;
    const year_month_day ymd{d};
    const std::int64_t total =
        std::int64_t{static_cast<int>(ymd.year())} * 12 + std::int64_t{static_cast<unsigned>(ymd.month())} - 1 + mois;
    std::int64_t a = total / 12;
    std::int64_t m = total % 12;
    if (m < 0) {
        m += 12;
        --a;
    }
    const year y{static_cast<int>(a)};
    const month mo{static_cast<unsigned>(m + 1)};
    const day dernier = year_month_day_last{y, month_day_last{mo}}.day();
    return sys_days{y / mo / std::min(ymd.day(), dernier)};
}

/// Quotient arrondi au plus proche, égalité loin de zéro (opérateur
/// argent × décimal de Catala). den > 0, |num| loin de la limite.
[[nodiscard]] inline i128 arrondi(i128 num, i128 den) {
    i128 q = num / den;
    const i128 r = num % den;  // même signe que num
    if (2 * (r < 0 ? -r : r) >= den) {
        q += num < 0 ? -1 : 1;
    }
    return q;
}

template <class T>
[[nodiscard]] bool tient_dans(i128 v) {
    return v >= std::numeric_limits<T>::min() && v <= std::numeric_limits<T>::max();
}

/// Mois entamés de `effet`, un 1er du mois, à `annulation`, qui le suit ; puis trimestres,
/// arrondis par excès.
[[nodiscard]] inline std::int64_t trimestres_jusqu_a(Date effet, Date annulation) {
    const std::chrono::year_month_day e{effet};
    const std::chrono::year_month_day a{annulation};
    const std::int64_t mois = (std::int64_t{static_cast<int>(a.year())} - static_cast<int>(e.year())) * 12 +
                              std::int64_t{static_cast<unsigned>(a.month())} - static_cast<unsigned>(e.month()) +
                              (a.day() > std::chrono::day{1} ? 1 : 0);
    return (mois + 2) / 3;  // mois ≥ 1
}

/// Nombre de trimestres civils de `annee` entièrement compris entre la date où la
/// surcote commence à courir (exclue) et celle où elle s'arrête (EAD-010) :
/// trimestres_civils_apres_ouverture de Rg_liquidation, trimestres_civils_entiers de
/// Fp_liquidation.
[[nodiscard]] inline std::int64_t trimestres_civils_entiers(Year annee, Date debut_surcote, Date fin) {
    std::int64_t n = 0;
    for (const unsigned m : {1U, 4U, 7U, 10U}) {
        const Date debut = std::chrono::sys_days{annee / std::chrono::month{m} / std::chrono::day{1}};
        if (debut > debut_surcote && ajoute_mois(debut, 3) <= fin) {
            ++n;
        }
    }
    return n;
}

}  // namespace microsim::legislation::detail
