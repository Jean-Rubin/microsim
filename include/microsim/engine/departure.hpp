#pragma once

// Modules de départ (étape f, SPEC.md § 2 et § 5.3) : ils planifient les départs en
// retraite de l'année t+1 à la fin de l'année t. Le scénario en choisit un
// (departure.module) : TauxPlein ou HasardCale. Candidats, essais de liquidation,
// journal des échecs et colonne écrite sont communs (src/engine/departure.cpp).
//
// === TauxPlein ===
//
// Règle de comportement (pas de droit) : chacun part au taux plein, dès que
// possible. Pour chaque personne vivante, non retraitée, ayant un historique
// d'épisodes, et qui atteint DepartureParams::age_examen au plus tard le 31
// décembre t+1, on cherche la plus petite date d parmi les 1er des mois de t+1
// telle que la liquidation à d est possible (StatutLiquidation::Liquidee) et
// sans décote (trimestres_decote == 0, c'est-à-dire taux plein par la durée ou
// par l'âge d'annulation). Tout le droit reste dans la législation : âge
// d'ouverture par génération, 1er du mois suivant, né un 1er, 29 février, âge
// d'annulation, durée requise ; le module ne fait que proposer des dates.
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
// Recherche, trois lots par date essayée (acquisition projetée, enfants, puis
// liquidation) :
//   1. essai au 1er décembre t+1 pour tous les candidats ; ceux qui n'y ont pas
//      le taux plein ne partent pas en t+1 ;
//   2. pour les autres, mois par mois de janvier à novembre ; le premier mois qui
//      convient est retenu, décembre sinon. Il doit suivre le début de la situation
//      en cours : un épisode ouvert le 1er janvier t+1 (transition tirée le 31
//      décembre t) serait sinon fermé le jour même, donc vide. Départ en février.
// Seule propriété utilisée (P) : qui n'a pas le taux plein au 1er décembre ne
// l'a à aucune date antérieure de la même année. Elle tient parce que, à mesure
// que la date candidate avance dans l'année, la durée projetée ne diminue pas
// (l'arrêt du compte avance par trimestre civil, la fenêtre du bilan s'allonge ; un enfant né, ou un parent mort, avant une date
// l'est aussi avant les suivantes, donc les trimestres pour enfants ne diminuent
// pas non plus), l'âge et la durée requise ne changent que dans
// le sens favorable (bascule du 1er septembre 2026, LFSS 2026), et les leviers de
// réforme (ReformeRg) sont constants dans chaque année civile : le décalage de
// l'âge d'ouverture ne dépend que de la génération et d'une date d'effet, qui est
// un 1er janvier (contrôlé par check_scenario, tâche 11). Le passage du salaire
// annuel moyen à 24 ou 23 ans, au 1er septembre 2026 (R. 173-3-2), change le montant,
// jamais la durée ni la décote : il est sans effet sur P. Aucune monotonie n'est
// supposée entre janvier et novembre. tests/engine/test_departure.cpp compare le
// module à un balayage complet des 12 mois, en 2020, 2026 et 2027, puis sous la
// réforme de la tâche 11 en 2027 et 2028. Sans (1), les candidats
// encore loin de l'âge d'ouverture (55 à 61 ans) coûteraient 12 essais par an.
//
// Le résultat va dans persons::PlannedRetirement (nullopt pour tous les autres),
// que Transitions lit l'année suivante (ReadsLagged) : le départ est un
// événement daté, en concurrence avec le décès et les transitions (censure à d).
// La date de l'année t+1 est donc fixée avec les droits au 31 décembre t ; la
// population initiale la reçoit du rejeu (population/replay.hpp).
//
// Les échecs du backend vont dans LegislationLog (appel Planification) ; la
// personne n'est pas planifiée.
//
// === HasardCale (J3, tâche 4) ===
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
// partir plus tôt.
//
// Recherche : essai au 1er décembre pour tous les candidats, puis mois par mois pour
// ceux qui y ont le droit ouvert. Seule propriété utilisée (O) : qui n'a pas le droit
// ouvert au 1er décembre ne l'a à aucune date antérieure de l'année. Elle tient pour
// les mêmes raisons que l'âge dans P ; P elle-même ne sert pas, puisque les mois avec
// décote comptent. Le nombre d'essais est plus grand que pour TauxPlein : une personne
// qui a ses droits et ne part pas est essayée chaque mois.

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
                 episodes::Wage, droits_rg::Person, droits_rg::Year, droits_rg::SalairePorteAuCompte,
                 droits_rg::TrimestresCotises, droits_rg::TrimestresAssimiles>,
           Writes<persons::PlannedRetirement>, Appends<LegislationLog>>;

struct TauxPlein {
    using access = DepartureAccess;

    /// `params` et `ctx` doivent survivre au module.
    TauxPlein(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept
        : params_{&params}, ctx_{&ctx} {}

    /// Planifie les départs de l'année ctx.year + 1.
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

    /// Planifie les départs de l'année ctx.year + 1. Tire dans la clé (ctx.seed,
    /// Depart, ctx.year + 1, ctx.replication).
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const legislation::ContexteRg* ctx_;
};

/// Emplacement du départ dans le registre (étape f) : une variante par valeur de
/// DepartureModule.
using DepartureSlot = OneOf<TauxPlein, HasardCale>;

/// Variante choisie par `params.module` (departure.module du scénario). Seul endroit
/// où ce choix est lu : le registre et le rejeu à T0 passent par ici, et planifient
/// donc avec le même module. `params` et `ctx` doivent survivre à l'emplacement.
[[nodiscard]] DepartureSlot make_departure(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept;

}  // namespace microsim
