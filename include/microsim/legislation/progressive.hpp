#pragma once

// Retraite progressive d'une personne en simulation (J4 bis, tâche 9) : de ses emplois à ses
// pensions provisoires. Une seule définition, partagée par le module LegislationRg et l'audit.
//
// Rien n'est mémorisé : la période se lit dans les épisodes. C'est le premier emploi à temps partiel
// d'avant le départ (emploi_progressif, engine/bilan.hpp) ; il commence à la date d'effet et porte la
// quotité.
//
//   - À l'effet, chaque régime de base et l'Agirc-Arrco liquident les droits acquis jusque-là
//     (L. 161-22-1-5 CSS). L'emploi continue : les lignes de droits de l'année la couvrent en entier,
//     et servent à la pension complète. La liquidation provisoire lit donc, pour cette année, des
//     lignes à part, arrêtées comme pour un départ : trimestre civil au régime général, veille de
//     l'effet pour les points et les services publics.
//   - Chaque 1er janvier, le montant entier est revalorisé, puis la fraction s'applique.
//   - La fraction prend fin avec l'emploi (EAD-065) : le jour du départ, ou le premier jour du mois
//     qui suit. Un décès ne lui donne pas de date de fin, comme pour toute pension.
//   - La pension complète du régime général a un plancher, revalorisé jusqu'à son effet même quand la
//     fraction n'est plus servie (D. 161-2-24-7 CSS).

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <span>

namespace microsim::legislation {

struct PeriodeProgressive {
    PersonId person;
    Date effet;
    Quotite quotite;
    std::optional<Date> fin_emploi;  ///< premier jour sans cet emploi ; absente : il dure
};

/// `eps` : épisodes de la personne, dans l'ordre chronologique ; ceux d'avant la période peuvent
/// manquer. `depart` : persons::DateDepart. Sans allocation.
[[nodiscard]] std::optional<PeriodeProgressive> periode_progressive(const EpisodeColumns& ep, PersonId p,
                                                                    std::span<const EpisodeId> eps,
                                                                    std::optional<Date> depart) noexcept;

/// Premier jour où la fraction n'est plus due : premier du mois qui suit le dernier jour de l'emploi,
/// ou ce premier du mois s'il est le premier jour sans emploi. Absente tant que l'emploi dure, et si la
/// personne meurt avant.
[[nodiscard]] std::optional<Date> fin_de_la_fraction(const PeriodeProgressive& x,
                                                     const std::optional<Date>& deces) noexcept;

/// Un montant suivi seul au fil des revalorisations.
[[nodiscard]] constexpr MontantsPensionRg montant_seul(Cents m) noexcept {
    return {.total = m, .base = m, .surcote = Cents{0}, .base_taux_plein = m, .minimum = Cents{0}};
}

/// Liquidations provisoires de retraites progressives qui prennent toutes effet dans l'année `t`.
/// `faits` : droits de ces personnes, dont seules les années d'avant `t` sont lues ; `annee_points` :
/// droits_agirc_arrco::Year. Dans le résultat, `effet_rg` est absent si la personne n'a jamais
/// relevé du régime général : elle n'y a pas de pension.
[[nodiscard]] ResultatLiquidations liquider_progressives(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                                         ColumnView<const Year, DroitsAgircArrcoId> annee_points, Year t,
                                                         std::span<const PeriodeProgressive> periodes);

}  // namespace microsim::legislation
