#pragma once

// Tranche d'un lot de cumul (CumulIn, CumulOut). En-tête privé de src/legislation/, partagé par
// cumul.cpp, qui répartit un lot entre les threads, et native_cumul.cpp, qui confie des lignes
// à Catala.

#include "microsim/legislation/backend.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace microsim::legislation::detail {

/// Lignes [debut, fin) de `in`. `offsets` : ceux de la tranche, ramenés à 0 (fin − debut + 1).
[[nodiscard]] inline CumulIn tranche(const CumulIn& in, std::size_t debut, std::size_t fin,
                                     std::span<const std::uint32_t> offsets) {
    const auto t = [&](auto colonne) { return colonne.subspan(debut, fin - debut); };
    CumulIn out{.person = t(in.person),
                .date_naissance = t(in.date_naissance),
                .date_deces = t(in.date_deces),
                .pensions = {},
                .emplois = {.offsets = offsets,
                            .debut = in.emplois.debut.subspan(in.emplois.offsets[debut], offsets.back()),
                            .fin = in.emplois.fin.subspan(in.emplois.offsets[debut], offsets.back())},
                .revenus = t(in.revenus),
                .trimestres_manquants = t(in.trimestres_manquants),
                .dernier_salaire = t(in.dernier_salaire),
                .coefficient_dernier_salaire = t(in.coefficient_dernier_salaire),
                .effet_retraite_progressive = t(in.effet_retraite_progressive)};
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        const PensionsCumul& x = in.pensions.valeurs[p];
        out.pensions.valeurs[p] = {t(x.etat), t(x.effet), t(x.montant)};
    }
    return out;
}

[[nodiscard]] inline CumulOut tranche(const CumulOut& out, std::size_t debut, std::size_t fin) {
    const auto t = [&](auto colonne) { return colonne.subspan(debut, fin - debut); };
    CumulOut r{.regle = t(out.regle),
               .date_cumul_integral = t(out.date_cumul_integral),
               .reductions = {},
               .suspensions = {},
               .mois_suspendus = t(out.mois_suspendus)};
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        r.reductions.valeurs[p] = t(out.reductions.valeurs[p]);
        r.suspensions.valeurs[p] = t(out.suspensions.valeurs[p]);
    }
    return r;
}

}  // namespace microsim::legislation::detail
