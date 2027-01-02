#pragma once

// Coefficients de solidarité et majorants de l'Agirc-Arrco (J5, tâche 5) : ce que la règle
// (legislation/agirc_arrco/aa_coefficients_temporaires.catala_fr) demande sur une pension de droit propre
// qui vient d'être liquidée au taux plein.
//
//   - Report : années entières écoulées depuis que la personne remplit les conditions du taux plein. Le
//     modèle ne garde pas cette date. Il liquide la pension du régime général à des dates plus anciennes, sur
//     les droits arrêtés à chacune (droits_arretes.hpp), avec le droit en vigueur ce jour-là : un an plus tôt,
//     puis deux, trois et quatre ans, tant que l'essai donne le taux plein.
//   - Revenu fiscal de référence du foyer : la population n'en a pas. Il est estimé d'après les revenus
//     d'activité, le chômage indemnisé et le départ des deux époux (EAD-079).
//
// Seules les personnes nées depuis 1957 sont concernées, pour des effets postérieurs au 1er janvier 2019 : les
// autres ne coûtent rien.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/types.hpp"

#include <vector>

namespace microsim::legislation {

/// Donne leur coefficient temporaire aux pensions Agirc-Arrco définitives de `r`, et recalcule alors
/// leurs montants de l'année d'effet. Un échec s'ajoute à `r.echecs` et rend invalide la liquidation de la
/// personne.
void appliquer_coefficients_temporaires(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                        ResultatLiquidations& r);

/// Revenu fiscal de référence estimé du foyer de `p`, pour les revenus de l'année `annee`, à la composition
/// du foyer à la date `effet`, et demi-parts de quotient familial au-delà de la première part.
struct RevenuFiscal {
    Cents revenu;
    DemiParts demi_parts_en_plus;

    friend bool operator==(const RevenuFiscal&, const RevenuFiscal&) = default;
};
[[nodiscard]] RevenuFiscal revenu_fiscal(const ContexteRg& ctx, const FaitsDroitsPropres& faits, PersonId p,
                                         Date effet, Year annee);

}  // namespace microsim::legislation
