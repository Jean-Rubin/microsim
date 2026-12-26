#pragma once

// Modules de départ (étape f, SPEC.md § 2 et § 5.3) : ils planifient les départs en
// retraite et les dates d'effet au régime général de l'année t+1, à la fin de l'année t.
// Le scénario en choisit un (departure.module) : TauxPlein ou HasardCale. Candidats, essais
// de liquidation, journal des échecs et colonnes écrites sont communs
// (src/engine/departure.cpp).
//
// Deux dates (J4, tâche 4). Le départ (persons::PlannedRetirement) ferme la carrière : la
// retraite est un état absorbant. L'effet au régime général (persons::PlannedEffetRg), qui
// vaut aussi pour l'Agirc-Arrco, peut le suivre de plusieurs années, quand une pension
// publique s'ouvre au départ. Le module fixe d'abord les départs de t+1, puis les effets de
// t+1. Sans pension publique, les deux dates sont confondues.
//
// Quel régime décide du départ (J4, tâche 6) : à chaque date essayée, la pension publique pour
// qui a assez de services à cette date (deux ans), même anciens et suivis d'un emploi privé ;
// celle du régime général pour tous les autres, services rétablis compris
// (carriere_effective.hpp). La pension du régime général d'un polypensionné n'entre donc pas
// dans la décision (EAD-039). Une exception (J4 bis, tâche 3) : l'ancien agent actif qui occupe
// un emploi privé ne demande pas sa pension publique avant l'âge légal (EAD-044).
//
// === TauxPlein : le départ ===
//
// Règle de comportement (pas de droit) : chacun part au taux plein, dès que
// possible. Pour chaque personne vivante, non retraitée, ayant un historique
// d'épisodes, et qui atteint DepartureParams::age_examen au plus tard le 31
// décembre t+1, on cherche la plus petite date d parmi les 1er des mois de t+1
// telle que la liquidation à d est possible (StatutLiquidation::Liquidee) et
// sans décote (trimestres_decote == 0, c'est-à-dire taux plein par la durée ou
// par l'âge d'annulation). Tout le droit reste dans la législation : âge
// d'ouverture par génération et par catégorie, 1er du mois suivant, né un 1er, 29 février,
// âge d'annulation, durée requise ; le module ne fait que proposer des dates.
//
// Durée à la date candidate d : lignes DroitsRg jusqu'au 31 décembre t, plus
// l'acquisition du bilan de t+1 jusqu'à l'arrêt du compte, premier jour du trimestre
// civil de d (R. 351-1 CSS, legislation::arret_du_compte), en prolongeant la
// situation en cours (épisode ouvert, engine/bilan.hpp). Dans un même trimestre
// civil, seuls l'âge et les enfants distinguent donc deux dates. C'est une
// anticipation : si une transition de l'année t+1 fait perdre des trimestres
// avant d, la liquidation effective (étape e de t+1, sur le bilan réel)
// applique la décote exacte. Ces cas ne sont pas une erreur. S'y ajoutent les
// trimestres pour enfants (DroitsEnfants) à la date d, sur les familles connues au
// 31 décembre t.
//
// Services publics à la date d : lignes DroitsFp jusqu'au 31 décembre t, plus ceux de t+1
// jusqu'à la veille de d, même pour l'essai du régime général. Une exception : les jours
// projetés comptent comme sédentaires pour les 17 ans de catégorie active. Ce droit s'ouvre à
// 57 ans, sans rien pour le remplacer si une transition d'ici au départ le referme ; il attend
// donc le 1er janvier qui suit la dix-septième année. Le droit à pension lui-même (deux ans)
// n'a pas ce besoin : s'il se referme, la pension du régime général, ouverte au même âge qu'un
// droit sédentaire, prend effet au départ (module_rg.hpp).
//
// Recherche. À chaque date essayée, l'âge d'ouverture est demandé d'abord, sans lire la carrière
// (ouverture.hpp) : qui ne l'a pas, dans aucun régime, a le droit fermé, et la suite de l'essai
// l'ignore. Les autres passent par trois lots (acquisition projetée, enfants, liquidation) :
//   1. essai au 1er décembre t+1 pour tous les candidats ; ceux qui n'y ont pas
//      le taux plein ne partent pas en t+1, sauf ceux qui atteignent dans l'année les deux ans
//      de services publics (voir P) ;
//   2. pour les autres, mois par mois de janvier à novembre ; le premier mois qui
//      convient est retenu, décembre sinon (s'il convient). Il doit suivre le début de la situation
//      en cours : un épisode ouvert le 1er janvier t+1 (transition tirée le 31
//      décembre t) serait sinon fermé le jour même, donc vide. Départ en février.
// Sans (1), les candidats encore loin de l'âge d'ouverture (55 à 61 ans) coûteraient 12
// essais par an.
//
// Seule propriété utilisée, régime par régime :
//   (P) qui n'a pas le taux plein du régime au 1er décembre ne l'a à aucune date
//       antérieure de la même année, avant comme après son départ.
// Au régime général, elle tient parce que, à mesure que la date d avance dans l'année :
//   - la durée projetée ne diminue pas. Avant le départ, l'arrêt du compte avance par
//     trimestre civil et la fenêtre du bilan s'allonge ; après, la fenêtre s'arrête au
//     départ et la durée est constante. Un enfant né, ou un parent mort, avant une date
//     l'est aussi avant les suivantes : les trimestres pour enfants ne diminuent pas ;
//   - l'âge avance, et la durée requise ne change que dans le sens favorable (bascule du
//     1er septembre 2026, LFSS 2026) ;
//   - les leviers de réforme (ReformeRg) sont constants dans chaque année civile : le
//     décalage de l'âge d'ouverture ne dépend que de la génération et d'une date d'effet,
//     qui est un 1er janvier (contrôlé par check_scenario, J1, tâche 11).
// Le passage du salaire annuel moyen à 24 ou 23 ans, au 1er septembre 2026 (R. 173-3-2),
// change le montant, jamais la durée ni la décote : il est sans effet sur P.
//
// Au régime public, pour les mêmes raisons, et parce que :
//   - les services, projetés jusqu'à la veille de d, et la bonification pour enfants ne
//     diminuent pas avec d ;
//   - la catégorie, active ou sédentaire, est la même toute l'année : elle ne lit que les
//     services acquis au 31 décembre t ;
//   - la bascule du 1er septembre 2026 allonge d'un trimestre la durée requise des actifs nés à
//     partir de 1971, mais aucun n'a alors l'âge d'ouverture (58 ans et 3 mois en 2029).
// P est vraie dans chaque régime, pas d'un régime à l'autre. Qui atteint deux ans de services
// dans l'année passe d'un essai au régime général, où ses services sont rétablis, à un essai
// public, où ses enfants donnent moins de trimestres : le taux plein peut se perdre. Ces
// personnes sont donc essayées tous les mois, quelle que soit l'issue de décembre. Après le
// départ, le régime est fixé.
//
// Aucune monotonie n'est supposée entre janvier et novembre. tests/engine/test_departure.cpp
// compare le module à un balayage complet des 12 mois, en 2020, 2026 et 2027, puis sous la
// réforme de l'âge en 2027 et 2028, personnes qui ont des services publics comprises, et ceux
// qui atteignent deux ans dans l'année ; tests/engine/test_effet_rg.cpp fait de même pour les
// personnes déjà parties.
//
// Le départ va dans persons::PlannedRetirement (nullopt pour tous les autres), que
// Transitions lit l'année suivante (ReadsLagged) : c'est un événement daté, en concurrence
// avec le décès et les transitions (censure à d). La date de l'année t+1 est donc fixée avec
// les droits au 31 décembre t ; la population initiale la reçoit du rejeu
// (population/replay.hpp).
//
// Les échecs du backend vont dans LegislationLog (appel Planification) ; la
// personne n'est pas planifiée.
//
// === HasardCale (J3, tâche 4) : le départ ===
//
// Règle de comportement : chaque 1er du mois où le droit est ouvert, avec ou sans
// décote, la personne part avec la probabilité 1 − exp(−λ). Le risque λ dépend de son
// âge et de son écart au taux plein : trimestres de décote manquants, taux plein, ou
// surcote (HasardCaleParams::risque_mensuel). Il est nul avant l'ouverture des droits
// et infini à HasardCaleParams::age_certain. Dates candidates, durée projetée et
// droit : comme TauxPlein.
//
// Une horloge exponentielle par personne et par année de départ (flux Depart), sur
// les douze mois (hazard::PeriodClock) : départ au premier mois où le risque cumulé
// l'atteint. L'année suivante a sa propre horloge, ce qui est exact (absence de
// mémoire). Une réforme qui abaisse le risque de chaque mois ne fait donc jamais
// partir plus tôt. Cela vaut pour le départ, pas pour l'effet au régime général : partir
// plus tard allonge la carrière, et peut avancer la date du taux plein.
//
// Recherche : essai au 1er décembre pour tous les candidats, puis mois par mois pour
// ceux qui y ont le droit ouvert. Seule propriété utilisée, là encore par régime :
//   (O) qui n'a pas le droit ouvert au 1er décembre ne l'a à aucune date antérieure de
//       l'année.
// Elle tient pour les mêmes raisons que l'âge dans P, dans les deux régimes ; P elle-même ne
// sert pas pour le départ, puisque les mois avec décote comptent. Les deux ans de services
// atteints dans l'année n'y changent rien, un droit sédentaire s'ouvrant au même âge que celui
// du régime général ; ces personnes sont pourtant gardées, comme pour TauxPlein. Le nombre
// d'essais est plus grand que pour TauxPlein : une personne qui a ses droits et ne part pas est
// essayée chaque mois.
//
// === L'effet au régime général, commun aux deux modules ===
//
// Personnes examinées : parties avant la fin de t+1 (épisode Retirement, ou départ planifié
// en (1)), vivantes, sans pension propre du régime général.
//   - Départ en t+1 sans droit à pension publique ce jour-là, d'après les services projetés :
//     effet le jour du départ, sans essai. La décote que HasardCale a acceptée est donc
//     conservée. Si les faits de t+1 démentent ce droit, dans un sens ou dans l'autre,
//     LegislationRg suit les faits : sans pension publique, effet au départ (module_rg.hpp).
//   - Aucune ligne DroitsRg non nulle : jamais d'effet. Un pur fonctionnaire n'a pas de pension
//     du régime général, même avec des enfants que le régime public ne prend pas (EAD-039).
//   - Sinon : premier 1er du mois de t+1, au départ ou après, où la liquidation au régime
//     général est possible et sans décote. Même recherche que TauxPlein (P) ; la projection
//     de t+1 s'arrête au départ. Rien si l'année n'en a pas : la personne est réexaminée l'année
//     suivante. Aucun tirage, même avec HasardCale.
// Propriétés, vérifiées par tests/engine/test_effet_rg.cpp :
//   - l'effet n'est jamais antérieur au départ, et il est unique : une fois la pension
//     liquidée, la personne n'est plus examinée ;
//   - par P appliquée à chaque année, c'est le premier mois au taux plein depuis le départ.
//     L'âge d'annulation de la décote (67 ans) le borne : une dizaine d'années au plus après
//     un départ à 57 ans ;
//   - il ne change ni un épisode, ni un départ : les nombres aléatoires communs ne sont pas
//     touchés. LegislationRg est seule à le lire ;
//   - une date au-delà de l'horizon n'est jamais planifiée : la personne finit la simulation
//     partie, sans pension du régime général. De même si elle meurt avant : ses droits restent
//     en attente pour la réversion (reversion_rg.hpp).

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"

namespace microsim {

/// Accès communs aux modules de départ.
using DepartureAccess =
    Access<Reads<persons::Sex, persons::BirthDate, persons::DeathDate, filiations::Parent, filiations::Child,
                 filiations::Upbringing, episodes::Person, episodes::Start, episodes::End, episodes::State,
                 episodes::Wage, persons::Versant, droits_fp::Person, droits_fp::Year, droits_fp::Traitement,
                 droits_fp::JoursSedentaires, droits_fp::JoursActifs, droits_fp::Trimestres,
                 droits_rg::Person, droits_rg::Year, droits_rg::SalairePorteAuCompte,
                 droits_rg::TrimestresCotises, droits_rg::TrimestresAssimiles, pensions::Person, pensions::Regime,
                 pensions::Kind>,
           Writes<persons::PlannedRetirement, persons::PlannedEffetRg>, Appends<LegislationLog>>;

struct TauxPlein {
    using access = DepartureAccess;

    /// `params` et `ctx` doivent survivre au module.
    TauxPlein(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept
        : params_{&params}, ctx_{&ctx} {}

    /// Planifie les départs et les effets de l'année ctx.year + 1.
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const legislation::ContexteRg* ctx_;
};

struct HasardCale {
    using access = DepartureAccess;

    /// `params` et `ctx` doivent survivre au module.
    HasardCale(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept
        : params_{&params}, ctx_{&ctx} {}

    /// Planifie les départs et les effets de l'année ctx.year + 1. Tire dans la clé
    /// (ctx.seed, Depart, ctx.year + 1, ctx.replication).
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const legislation::ContexteRg* ctx_;
};

/// Dates d'effet au régime général de l'année yctx.year + 1, seules : réécrit toute la colonne
/// PlannedEffetRg d'après les épisodes Retirement et PlannedRetirement, qu'elle ne change pas.
/// Le rejeu s'en sert pour les années passées, dont les départs sont déjà des épisodes.
void planifier_effets_rg(View<DepartureAccess> v, const YearContext& yctx, const legislation::ContexteRg& ctx) noexcept;

/// Emplacement du départ dans le registre (étape f) : une variante par valeur de
/// DepartureModule.
using DepartureSlot = OneOf<TauxPlein, HasardCale>;

/// Variante choisie par `params.module` (departure.module du scénario). Seul endroit
/// où ce choix est lu : le registre et le rejeu à T0 passent par ici, et planifient
/// donc avec le même module. `params` et `ctx` doivent survivre à l'emplacement.
[[nodiscard]] DepartureSlot make_departure(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept;

}  // namespace microsim
