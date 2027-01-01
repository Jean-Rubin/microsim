#pragma once
// Double natif de Rg_inaptitude (legislation/regime_general/rg_inaptitude.catala_fr). Toute modification
// de l'un est reportée dans l'autre (.claude/rules/legislation.md) ; test_native_backend.cpp les compare.

#include "arithmetique_native.hpp"

#include "microsim/types.hpp"

#include <algorithm>

namespace microsim::legislation::detail {

/// Date d'ouverture du droit d'un inapte au travail ou d'un invalide : l'âge légal jusqu'au 31 août 2023,
/// 62 ans ensuite s'ils viennent avant (L. 351-1-5 et D. 351-1-14 CSS). Le taux plein est acquis dès cette
/// date (L. 351-8, 2°).
[[nodiscard]] inline Date ouverture_inaptitude(Date naissance, Date effet, Date age_legal) noexcept {
    constexpr std::int64_t kAgeAbaisseMois = 62 * 12;
    return effet >= jour(2023, 9, 1) ? std::min(age_legal, ajoute_mois(naissance, kAgeAbaisseMois)) : age_legal;
}

}  // namespace microsim::legislation::detail
