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

/// Âge en années révolues à la date d : le plus grand n tel que
/// add_years(birth, n) <= d. Précondition : d >= birth. Un 29 février prend
/// un an le 28 février des années non bissextiles, comme add_years.
[[nodiscard]] constexpr int age_on(Date birth, Date d) noexcept {
    const int diff = static_cast<int>(year_of(d)) - static_cast<int>(year_of(birth));
    return add_years(birth, std::chrono::years{diff}) > d ? diff - 1 : diff;
}

/// Premier anniversaire strictement postérieur à d. Précondition : d >= birth.
[[nodiscard]] constexpr Date next_birthday_after(Date birth, Date d) noexcept {
    return add_years(birth, std::chrono::years{age_on(birth, d) + 1});
}

/// Premier 1er du mois postérieur ou égal à d (d lui-même si c'est un 1er).
[[nodiscard]] constexpr Date first_of_month_on_or_after(Date d) noexcept {
    using namespace std::chrono;
    const year_month_day ymd{d};
    if (ymd.day() == day{1}) {
        return d;
    }
    const year_month next = year_month{ymd.year(), ymd.month()} + months{1};
    return sys_days{next / 1};
}

/// 1er du mois situé n mois après le mois de d (n peut être négatif).
[[nodiscard]] constexpr Date first_of_month_plus(Date d, std::chrono::months n) noexcept {
    using namespace std::chrono;
    const year_month_day ymd{d};
    return sys_days{(year_month{ymd.year(), ymd.month()} + n) / 1};
}

/// Premier jour du trimestre civil de d : 1er janvier, avril, juillet ou octobre.
[[nodiscard]] constexpr Date first_of_quarter(Date d) noexcept {
    using namespace std::chrono;
    const year_month_day ymd{d};
    const unsigned m = static_cast<unsigned>(ymd.month());
    return sys_days{ymd.year() / month{m - (m - 1) % 3} / 1};
}

}  // namespace microsim
