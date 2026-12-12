#pragma once

// Arithmétique calendaire sur les dates du modèle.
//
// Ces fonctions servent aux bornes de validation et aux générateurs. Les âges
// légaux (ouverture des droits, taux plein…) sont calculés par la législation,
// en Catala, jamais ici.

#include "microsim/types.hpp"

#include <chrono>

namespace microsim {

/// Date + n années civiles. Un 29 février tombe au 28 février d'une année non
/// bissextile.
[[nodiscard]] constexpr Date add_years(Date d, std::chrono::years n) noexcept {
    using namespace std::chrono;
    year_month_day ymd = year_month_day{d} + n;
    if (!ymd.ok()) {
        ymd = ymd.year() / ymd.month() / last;
    }
    return sys_days{ymd};
}

/// Année civile d'une date.
[[nodiscard]] constexpr Year year_of(Date d) noexcept {
    return std::chrono::year_month_day{d}.year();
}

/// 1er janvier d'une année.
[[nodiscard]] constexpr Date first_day_of(Year y) noexcept {
    return std::chrono::sys_days{y / std::chrono::January / 1};
}

}  // namespace microsim
