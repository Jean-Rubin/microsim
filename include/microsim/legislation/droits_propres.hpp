#pragma once

// Liquidation des pensions de droit propre à la date d'effet : régime général, puis
// Agirc-Arrco, puis minimum contributif (docs/plan-J3.md, « Ordre des calculs »). Une seule définition de
// l'enchaînement, partagée par le module LegislationRg (départs de l'année), l'audit et
// le recalcul de la réversion.
//
// Les liquidations d'essai du module de départ (étape f) n'y passent pas : elles ne
// lisent que le régime général, qui décide seul du départ.

#include "microsim/legislation/agirc_arrco.hpp"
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
};

struct DepartEnRetraite {
    PersonId person;
    Date effet;
};

struct PensionAgircArrcoLiquidee {
    PensionAgircArrco pension;
    MontantsAgircArrco montants;  ///< à la date d'effet
};

struct PensionsLiquidees {
    PersonId person;
    Date effet;
    bool valide = true;  ///< faux si un appel a échoué ou si le droit n'est pas ouvert
    MontantsPensionRg rg{};  ///< minimum contributif compris
    std::optional<PensionAgircArrcoLiquidee> agirc_arrco;  ///< absente sans aucun point
};

/// `echec.error` vaut DroitNonOuvert quand la date d'effet précède l'ouverture du droit.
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
