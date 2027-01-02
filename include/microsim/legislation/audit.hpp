#pragma once

// Audit législatif : recalcule les droits et les pensions d'une population et
// les compare à ce qui est stocké (invariant « droits = acquisition(épisodes) »).
//
// validate et validate_droits disent quelles lignes doivent exister, sans
// backend ; l'audit dit si leurs VALEURS sont justes, avec le backend :
//   - chaque ligne DroitsRg = acquisition(bilan(épisodes, année civile, ou jusqu'à
//     l'arrêt du compte l'année de l'effet de la pension RG ou du décès)) ;
//   - chaque ligne DroitsFp = acquisition(bilan(épisodes, année civile)), avec le versant
//     inscrit pour la personne : le tirage du versant lui-même n'est pas refait ;
//   - chaque début d'activité (persons::DebutActivite) = règle appliquée aux lignes DroitsRg et
//     DroitsFp de la personne, dès la fin de l'année de son 21e anniversaire ; absent avant ;
//   - chaque pension RG de droit propre = liquidation à sa date d'effet, sur les
//     lignes DroitsRg de la personne et les trimestres de ses enfants, puis revalorisation à
//     chaque 1er janvier postérieur, jusqu'à la date d'observation, tant que le titulaire est vivant
//     (legislation::vivant_le). Même recalcul pour les montants conservés pour la
//     réversion : pension de base, surcote, pension de base au taux plein ;
//   - une pension RG qui prend effet après l'année du départ l'a fait au taux plein, et
//     aucun retraité vivant n'attend la sienne alors qu'il avait déjà le taux plein le 1er
//     janvier de la dernière année passée (J4, tâche 4 ; engine/departure.hpp) ;
//   - chaque pension publique de droit propre (J4, tâche 6) = liquidation au jour du départ, sur
//     les services et la carrière tous régimes, dans le régime du versant inscrit pour la
//     personne ; mêmes revalorisations et mêmes montants conservés que pour le régime général.
//     Aucune en moins : tout départ dont les services ouvrent le droit en a une ;
//   - chaque pension Agirc-Arrco de droit propre (J3, tâche 6) = liquidation des points de la
//     personne à la même date, puis montant à la valeur du point de la dernière année servie ;
//     aucune en trop ni en moins ;
//   - chaque prestation de la RAFP (J4, tâche 7) : date d'effet retrouvée année par année depuis
//     les départs, liquidation des points de DroitsFp, puis rente à la valeur du point de la
//     dernière année servie ; aucune en trop ni en moins ;
//   - chaque réversion publique ou de la RAFP (J4, tâche 9) = cycle rejoué année par année
//     (reversion_publique.hpp) : ouvertures, partages, suspensions et reprises ; aucune ligne en
//     trop ni en moins. Les pensions des défunts sont celles des tables, contrôlées à part ;
//   - chaque droit à réversion du régime général et sa pension = cycle rejoué année par
//     année depuis le décès de l'assuré (reversion_rg.hpp), sur des droits propres
//     eux-mêmes recalculés ; aucune ligne en trop ni en moins ;
//   - chaque ligne ReductionsCumul (J4 bis, tâche 6) = règle du cumul appliquée aux salaires de
//     l'année et aux pensions propres recalculées, revalorisées jusqu'à cette année ; aucune en
//     trop ni en moins ;
//   - chaque ligne DroitsCumul (J4 bis, tâche 7) = droits de l'emploi à partir du cumul intégral,
//     redaté la première année par le recalcul de la règle du cumul ; aucune en trop ni en moins ;
//   - chaque nouvelle pension, au régime général et à l'Agirc-Arrco = liquidation des lignes
//     DroitsCumul à la fin de l'emploi, puis revalorisations ; aucune en trop ni en moins. Sa
//     réversion est rejouée avec les autres ;
//   - chaque retraite progressive (J4 bis, tâche 9) = liquidation provisoire à la date où l'emploi
//     passe à temps partiel, sur les droits recalculés jusqu'à cette date, puis montant entier
//     revalorisé et fraction de l'année ; date de fin ; aucune en trop ni en moins. Le plancher de la
//     pension complète est recalculé de même, pour elle et pour la ligne qui l'attend ;
//   - chaque allocation en cours au 1er janvier de la date d'observation (J3, tâche 10) =
//     ASPA recalculée pour chaque personne sur les pensions stockées (elles-mêmes auditées),
//     l'union en cours et les salaires de l'année écoulée ; aucune en trop ni en moins. Les
//     périodes closes ne sont vérifiées que par l'audit de l'année où elles ont été servies ;
//   - aucune de ces liquidations ne renvoie « droit non ouvert » : c'est le
//     contrôle de l'âge minimal légal par génération, que validate ne peut pas
//     faire sans la législation.
//
// Le recalcul suit une autre traversée que la production (par personne, avec un
// lot par année de droits, au lieu d'une année à la fois sur toute la
// population) ; il partage le bilan, la couche d'adaptation et le backend.
//
// Portée :
//   - Full : tout l'historique ;
//   - Year(t) : les lignes DroitsRg, DroitsAgircArrco et DroitsFp de l'année t, les débuts
//     d'activité de la génération qui a 21 ans en t et les pensions, progressives comprises, entrées en jouissance en t ; pour la réversion, tout l'historique des personnes qui ont
//     perdu un conjoint ou un ex-conjoint en t ; pour la réversion publique et celle de la
//     RAFP, toutes les lignes ; pour le cumul et ses droits, les lignes de t. Après chaque année simulée, cela suffit pour les droits :
//     DroitsRg n'est qu'ajoutée (colonnes WriteOnce) et les épisodes passés ne
//     changent plus (Start, State, Wage WriteOnce ou jamais réécrits ; seule la
//     fin de l'épisode ouvert bouge, et la fenêtre de l'année la découpe). La
//     revalorisation des pensions plus anciennes n'est vérifiée que par Full.
//
// Trimestres pour enfants : DroitsEnfants ne retient que les faits antérieurs à la
// date d'effet (naissance de l'enfant, décès de l'autre parent). Le recalcul est
// donc le même des années plus tard, à une condition : filiations::Upbringing
// d'un enfant ne change pas après la liquidation d'un de ses parents.

#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/non_recours_aspa.hpp"
#include "microsim/population/population.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace microsim::legislation {

enum class AuditKind : std::uint8_t {
    DroitsRgMismatch,    ///< ligne DroitsRg différente du recalcul
    DroitsAgircArrcoMismatch,  ///< points d'une année différents du recalcul (J3, tâche 5)
    DroitsFpMismatch,    ///< services publics d'une année différents du recalcul (J4, tâche 3)
    DebutActiviteMismatch,  ///< début d'activité différent du recalcul, ou connu trop tôt (J4 bis, tâche 2)
    PensionMismatch,     ///< montant différent du recalcul, régime général ou public
    PensionAtStartMismatch,  ///< montant ou trimestres manquants à la date d'effet différents de la liquidation recalculée (tâche 11)
    PensionComponentsMismatch,  ///< montants pour la réversion différents du recalcul (J2, tâche 7)
    ReversionMismatch,   ///< droit ou pension de réversion différent du recalcul, en trop ou absent (J2, tâche 9)
    PensionAgircArrcoMismatch,  ///< pension Agirc-Arrco différente du recalcul, en trop ou absente (J3, tâche 6)
    ReversionAgircArrcoMismatch,  ///< réversion Agirc-Arrco différente du recalcul, en trop ou absente (J3, tâche 8)
    AllocationMismatch,  ///< ASPA différente du recalcul, en trop ou absente (J3, tâche 10)
    /// Pension RG différée avec une décote, ou absente alors qu'elle aurait dû prendre effet
    /// (J4, tâche 4).
    EffetRgMismatch,
    /// Pension publique absente au départ d'une personne qui y a droit, à une autre date, dans
    /// un autre régime que celui de son versant (J4, tâche 6).
    PensionPubliqueMismatch,
    PensionRafpMismatch,  ///< rente ou capital RAFP différent du recalcul, en trop ou absent (J4, tâche 7)
    ReversionPubliqueMismatch,  ///< réversion publique différente du recalcul, en trop ou absente (J4, tâche 9)
    ReversionRafpMismatch,      ///< réversion de la RAFP différente du recalcul, en trop ou absente (J4, tâche 9)
    ReductionCumulMismatch,     ///< réduction de cumul différente du recalcul, en trop ou absente (J4 bis, tâche 6)
    DroitsCumulMismatch,        ///< droits en cumul intégral différents du recalcul, en trop ou absents (J4 bis, tâche 7)
    NouvellePensionMismatch,    ///< nouvelle pension différente du recalcul, en trop ou absente (J4 bis, tâche 7)
    PensionProgressiveMismatch,  ///< retraite progressive différente du recalcul, en trop ou absente (J4 bis, tâche 9)
    LiquidationRefusee,  ///< droit non ouvert à la date d'effet d'une pension
    Echec,               ///< le backend a échoué sur le recalcul
};

struct AuditFinding {
    AuditKind kind;
    PersonId person;
    Year year;  ///< année de la ligne de droits, du 21e anniversaire pour un début d'activité, de la
              ///< date d'effet de la pension, ou du décès de l'assuré ;
              ///< pour une réduction de cumul ou les droits du cumul intégral, leur année ;
              ///< pour une allocation, année du 1er janvier où elle est due

    friend bool operator==(const AuditFinding&, const AuditFinding&) = default;
};

struct AuditScope {
    std::optional<Year> year;  ///< absent : tout l'historique

    [[nodiscard]] static AuditScope full() noexcept { return {}; }
    [[nodiscard]] static AuditScope only(Year t) noexcept { return {t}; }
};

/// Écarts trouvés, par personne puis par type ; vide si tout est juste. `cle` : graine et réplication de la
/// simulation, pour refaire les tirages du non-recours à l'ASPA ; obligatoire si `ctx` en a un.
[[nodiscard]] std::vector<AuditFinding> audit_legislation(const Population& pop, const ContexteRg& ctx,
                                                          AuditScope scope = AuditScope::full(),
                                                          const std::optional<CleNonRecours>& cle = std::nullopt);

}  // namespace microsim::legislation
