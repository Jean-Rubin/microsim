#pragma once

// Liquidation des pensions de droit propre à leur date d'effet : pension publique, régime
// général, Agirc-Arrco, puis minimum contributif (docs/plan-J4.md, « Ordre des calculs »).
// Une seule définition de
// l'enchaînement, partagée par le module LegislationRg (effets de l'année), l'audit et
// le recalcul de la réversion.
//
// Une date par régime (J4, tâches 4 et 6) : `effet_public` est le jour du départ ;
// `effet_rg`, qui vaut pour le régime général, l'Agirc-Arrco et le minimum contributif, peut
// le suivre de plusieurs années. Une liquidation peut ne demander que l'une des deux. Celle
// du régime général lit les services publics dans les deux cas : durée tous régimes, enfants,
// ou rétablissement (carriere_effective.hpp).
//
// La RAFP n'est pas ici : elle a sa propre date et ne dépend d'aucune de ces pensions
// (rafp.hpp). La pension publique comprend son minimum garanti ; elle n'est pas encore dans le
// plafond du minimum contributif (tâche 8).
//
// Les liquidations d'essai du module de départ (étape f) n'y passent pas : elles ne
// lisent que les pensions de base.

#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Faits lus par la liquidation. Les vues et les index doivent survivre à l'appel.
struct FaitsDroitsPropres {
    ColumnView<const Date, PersonId> birth;
    DroitsRgColumns dr;
    const GroupIndex<PersonId, DroitsRgId>& droits_de;
    DroitsAgircArrcoColumns aa;
    const GroupIndex<PersonId, DroitsAgircArrcoId>& points_de;
    const FamillesRg& familles;
    ServicesPublics publics;
};

/// Au moins une des deux dates.
struct DepartEnRetraite {
    PersonId person;
    /// Pension publique : jour du départ d'une personne qui y a droit (droits_publics).
    std::optional<Date> effet_public;
    std::optional<Date> effet_rg;  ///< régime général et Agirc-Arrco
};

struct PensionPubliqueLiquidee {
    Regime regime;  ///< celui du versant de la personne
    MontantsPensionRg montants;
};

struct PensionAgircArrcoLiquidee {
    PensionAgircArrco pension;
    MontantsAgircArrco montants;  ///< à `effet_rg`
};

struct PensionsLiquidees {
    PersonId person;
    std::optional<Date> effet_public;
    std::optional<Date> effet_rg;
    /// Faux si un appel a échoué ou si un droit n'est pas ouvert : aucune des pensions
    /// demandées n'est alors à retenir.
    bool valide = true;
    std::optional<PensionPubliqueLiquidee> publique;  ///< présente si `effet_public`
    MontantsPensionRg rg{};  ///< à `effet_rg`, minimum contributif compris
    std::optional<PensionAgircArrcoLiquidee> agirc_arrco;  ///< absente sans aucun point
};

/// `echec.error` vaut DroitNonOuvert quand la date d'effet précède l'ouverture du droit, ou
/// quand les services ne donnent pas droit à la pension publique demandée.
struct EchecLiquidation {
    LegislationCall appel;
    LegislationFailure echec;
};

struct ResultatLiquidations {
    std::vector<PensionsLiquidees> pensions;  ///< une par départ, dans leur ordre
    std::vector<EchecLiquidation> echecs;
};

/// Au plus un départ par personne.
[[nodiscard]] ResultatLiquidations liquider_droits_propres(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                                           std::span<const DepartEnRetraite> departs);

}  // namespace microsim::legislation
