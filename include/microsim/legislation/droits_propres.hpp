#pragma once

// Liquidation des pensions de droit propre à leur date d'effet : pension publique, régime
// général, Agirc-Arrco, puis minimum contributif (docs/plan-J4.md, « Ordre des calculs »).
// Une seule définition de l'enchaînement, partagée par le module LegislationRg (effets de l'année), l'audit et
// le recalcul de la réversion.
//
// Une date par régime (J4, tâches 4 et 6) : `effet_public` est le jour du départ ;
// `effet_rg`, qui vaut pour le régime général, l'Agirc-Arrco et le minimum contributif, peut
// le suivre de plusieurs années. Une liquidation peut ne demander que l'une des deux. Celle
// du régime général lit les services publics dans les deux cas : durée tous régimes, enfants,
// ou rétablissement (carriere_effective.hpp).
//
// La RAFP n'est pas ici : elle a sa propre date et ne dépend d'aucune de ces pensions
// (rafp.hpp).
//
// Le plafond du minimum contributif compte toutes les pensions personnelles, pour leur montant
// du mois de `effet_rg` (R. 173-7 CSS). La pension publique, minimum garanti compris, peut être
// servie depuis des années : l'appelant donne alors son montant revalorisé
// (`publique_servie`). Il donne aussi la rente RAFP, si elle est déjà due à `effet_rg`. Après un
// départ pour carrière longue, elle attend l'âge légal : elle devrait alors faire réviser le
// minimum, ce que le modèle ne fait pas (EAD-033).
//
// Retraite progressive (J4 bis, tâche 8). Avec `progressive`, la liquidation est **provisoire** :
// mêmes étapes, à la date d'effet unique des deux régimes de base, mais les conditions d'ouverture
// sont celles de rg_retraite_progressive.catala_fr, la minoration du régime général est limitée à
// 25 %, et le coefficient Agirc-Arrco à 0,78. Les montants rendus restent entiers ; `servies` en
// donne les fractions. La RAFP n'en a pas. La pension complète est ensuite une liquidation
// ordinaire, avec `plancher_rg` au régime général.
//
// Coefficient de solidarité ou majorant de l'Agirc-Arrco (J5, tâche 5 ; coefficient_temporaire.hpp) :
// calculé en dernier. Le plafond du minimum contributif compte donc la pension complémentaire sans lui
// (EAD-079).
//
// Les liquidations d'essai du module de départ (étape f) n'y passent pas : elles ne
// lisent que les pensions de base.

#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/carriere_longue.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/unions.hpp"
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
    ColumnView<const std::optional<DebutAvant>, PersonId> debut_activite;
    DroitsRgColumns dr;
    const GroupIndex<PersonId, DroitsRgId>& droits_de;
    DroitsAgircArrcoColumns aa;
    const GroupIndex<PersonId, DroitsAgircArrcoId>& points_de;
    const FamillesRg& familles;
    ServicesPublics publics;
    const FaitsMariages& mariages;  ///< foyer fiscal du coefficient de solidarité

    /// Faits de carrière longue des mêmes personnes ; `*this` doit leur survivre.
    [[nodiscard]] CarrieresLongues carrieres_longues() const noexcept {
        return {birth, debut_activite, dr, droits_de, familles, publics};
    }
};

/// Au moins une des deux dates.
struct DepartEnRetraite {
    PersonId person;
    /// Pension publique : jour du départ d'une personne qui y a droit (droits_publics).
    std::optional<Date> effet_public;
    std::optional<Date> effet_rg;  ///< régime général et Agirc-Arrco
    /// Avec `effet_rg` : pension publique servie ce mois-là, si elle a pris effet une année
    /// antérieure. Sans elle, celle de `effet_public` compte pour son montant d'origine.
    std::optional<MontantsPensionRg> publique_servie = std::nullopt;
    Cents rente_rafp{0};  ///< avec `effet_rg` : rente mensuelle servie ce mois-là
    /// Présente : liquidation provisoire d'une retraite progressive, et quotité travaillée. La même
    /// date vaut alors pour tous les régimes (L. 161-22-1-5 CSS) : `effet_rg` toujours, et
    /// `effet_public` à la même date si la personne a droit à une pension publique. Personne n'a encore
    /// de pension personnelle : ni `publique_servie`, ni `rente_rafp`, ni `plancher_rg`. Une demande
    /// qui ne le respecte pas échoue (InvalidInput).
    std::optional<Quotite> progressive = std::nullopt;
    /// Avec `effet_rg`, après une retraite progressive : `rg_sans_majoration` de sa liquidation
    /// provisoire, revalorisé jusqu'à cette date (D. 161-2-24-7 CSS).
    std::optional<Cents> plancher_rg = std::nullopt;
};

struct PensionPubliqueLiquidee {
    Regime regime;  ///< celui du versant de la personne
    MontantsPensionRg montants;
    Trimestres manquants;  ///< pensions::TrimestresManquants
};

struct PensionAgircArrcoLiquidee {
    PensionAgircArrco pension;
    MontantsAgircArrco montants;  ///< à `effet_rg`
};

/// Parts versées d'une retraite progressive, par mois, tout compris ; nulles sans pension.
struct FractionsServies {
    Cents publique{0};
    Cents rg{0};
    Cents agirc_arrco{0};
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
    Trimestres rg_decote{0};     ///< trimestres de décote du régime général
    Trimestres rg_manquants{0};  ///< pensions::TrimestresManquants, à `effet_rg`
    std::optional<PensionAgircArrcoLiquidee> agirc_arrco;  ///< absente sans aucun point
    std::optional<FractionsServies> servies;  ///< présentes si la liquidation est provisoire
    /// Liquidation provisoire : pension du régime général sans minimum contributif ni majoration
    /// pour enfants. À conserver et à revaloriser : c'est le plancher de la pension complète.
    Cents rg_sans_majoration{0};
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

/// Dernière année servie sans la majoration exceptionnelle de septembre 2023 : le modèle l'ajoute au
/// 1er janvier suivant (EAD-070).
inline constexpr Year kMajorationExceptionnelle{2023};

/// Pension du régime général de droit propre servie en 2023, et autres pensions personnelles de son
/// titulaire, aux montants de cette année.
struct PensionsDe2023 {
    PersonId person;
    Date effet_rg;
    MontantsPensionRg rg;
    Cents agirc_arrco{0};
    MontantsPensionRg publique{};
    Cents rente_rafp{0};
};

/// Majorations exceptionnelles mensuelles, dans l'ordre des demandes ; nulles sans barème. Les faits de
/// la liquidation sont recalculés à la date d'effet, comme pour une liquidation.
[[nodiscard]] std::vector<Cents> majorations_exceptionnelles(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                                             std::span<const PensionsDe2023> pensions,
                                                             std::vector<EchecLiquidation>& echecs);

/// La majoration rejoint le complément du minimum contributif, qu'elle remplace pour les pensions
/// antérieures : hors de la base et de la surcote, seules transmises à la réversion.
[[nodiscard]] constexpr MontantsPensionRg majorer(MontantsPensionRg m, Cents majoration) noexcept {
    m.total += majoration;
    m.minimum += majoration;
    return m;
}

}  // namespace microsim::legislation
