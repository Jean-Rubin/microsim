#pragma once

// Module HouseholdDynamics (étape b3, SPEC.md § 2 et § 3.2) : ménages et éducation
// des enfants pendant l'année ]1er janvier t, 1er janvier t+1]. Il tourne après
// toutes les étapes b : il lit les décès, les unions et les naissances de l'année.
//
// Les événements sont traités un par un, par date ; à date égale, dans l'ordre :
//
// 1. Mise en couple : le couple fonde un ménage. Chacun y vient avec sa
//    descendance vivante du même ménage. Vaut aussi pour une union ajoutée déjà
//    close par veuvage.
// 2. Naissance : l'enfant entre dans le ménage qu'a sa mère ce jour-là (Births
//    l'a ajouté avec celui du 1er janvier).
// 3. Séparation : un des deux garde le logement et les enfants communs (la mère
//    avec la probabilité p_custody_mother ; un tirage à parts égales dans un couple
//    de même sexe). L'autre fonde un ménage avec le reste de sa descendance.
//    Pour chaque enfant commun mineur, Upbringing de l'ex-parent est fixé : élevé
//    avec la probabilité p_raised_by_ex, comme dans le générateur.
// 4. Départ d'un enfant majeur, le jour d'un anniversaire. Âge de départ uniforme
//    sur leave_home_age, comme dans le générateur : à l'âge k, il part avec la
//    probabilité 1 / (max − k + 1). Le risque ne dépend que de l'âge : pas de colonne.
// 5. Décès d'un parent : un enfant mineur de son ménage, sans autre parent vivant
//    dans ce ménage, rejoint son autre parent vivant, qui l'élève désormais. À
//    défaut, il reste où il est (beau-parent, fratrie, ou seul).
//
// L'éducation donnée par un parent ne change plus à partir de l'âge minimal de
// liquidation du modèle (ValidationBounds::min_liquidation_age, 55 ans) : elle compte
// dans sa pension, qui ne doit pas dépendre d'un événement postérieur à son calcul.
// Le critère est l'âge, pas la retraite, que la législation peut déplacer.
//
// « Chez ses parents » : même ménage qu'un de ses parents, vivant ou mort (un
// décédé garde son dernier ménage). Un adulte parti n'y revient jamais, et un couple
// n'habite jamais chez les parents de l'un des deux : le générateur le garantit à
// T0, et chaque couple fonde ensuite son ménage. Déplacer une personne avec sa
// descendance ne peut donc pas séparer un couple.
//
// Invariants établis (validate) : un couple en cours partage un ménage ; un mineur
// qui a un parent vivant vit avec un parent vivant.
// Écart au droit (résidence et éducation effectives des enfants) : EAD-030.
//
// Tables en ajout seul : un ménage quitté par tous reste, vide.
//
// Nombres aléatoires communs : rien de ce que la législation peut changer n'est
// lu. Tirages : flux Menages, entité = l'enfant, ou le plus petit PersonId du
// couple. En série : quelques milliers d'événements par an pour 10⁵ personnes.

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/population/validate.hpp"

namespace microsim {

struct HouseholdDynamics {
    using access = Access<Reads<persons::Sex, persons::BirthDate, persons::DeathDate, unions::PartnerA,
                                unions::PartnerB, unions::Start, unions::End, unions::EndReason, filiations::Parent,
                                filiations::Child>,
                          Writes<persons::Household, filiations::Upbringing>, Appends<Households>>;

    /// `params` doit survivre au module ; check_params(params, bounds) doit réussir.
    explicit HouseholdDynamics(const EngineParams& params, const ValidationBounds& bounds = {}) noexcept
        : params_{&params}, bounds_{bounds} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
    ValidationBounds bounds_;
};

}  // namespace microsim
