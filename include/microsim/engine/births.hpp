#pragma once

// Module Births (étape b2, SPEC.md § 2) : naissances de l'année [1er janvier t,
// 1er janvier t+1), après les décès de l'étape a et les fins d'union de l'étape b1.
//
//   - Mères : femmes vivantes au 1er janvier (ou mortes dans l'année, jusqu'à
//     leur décès), aux âges féconds (FertilityParams::ages). Risque constant par
//     morceaux, coupé à l'anniversaire, nul pendant min_gap après le dernier
//     accouchement (lu dans les filiations). min_gap >= 183 jours : au plus deux
//     accouchements par an, d'où deux emplacements par mère, alloués avant la boucle.
//   - Tirages : flux Naissances, rang = n-ième accouchement de la mère dans
//     l'année ; risque 0 ; sous-indices : temps, jumeaux, sexe et diplôme de chaque
//     enfant (engine/draws.hpp).
//   - Alignement : quand EngineParams::alignment vise la bande (âge atteint) de
//     la mère, θ est calculé avant les dates (engine/alignment.hpp), sur les seuils
//     d'activation de ses deux accouchements possibles ; une ligne de journal
//     AlignmentLog par bande visée.
//   - Tampon : la passe parallèle ne remplit que des emplacements ; les ajouts à
//     Persons et Filiations se font ensuite en série, dans l'ordre canonique
//     (mère, date, rang de jumeau), après toutes les lectures : aucune vue n'est
//     conservée au-delà d'un ajout. Les identifiants des nouveau-nés ne dépendent
//     donc que de l'ensemble des naissances.
//   - Nouveau-né : ménage de la mère ; filiation à la mère et au partenaire de
//     l'union en cours à la date de naissance si l'écart d'âge respecte
//     ValidationBounds ; élevé par les deux. Ses propres risques (décès) démarrent
//     l'année suivante : pas de décès l'année de naissance (biais assumé en phase 1).

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/population/validate.hpp"

namespace microsim {

struct Births {
    using access = Access<Reads<persons::Sex, persons::BirthDate, persons::DeathDate, persons::Household,
                                unions::PartnerA, unions::PartnerB, unions::Start, unions::End,
                                filiations::Parent, filiations::Child>,
                          Appends<Persons, Filiations, AlignmentLog>>;

    /// `params` doit survivre au module ; check_params(params, bounds) doit réussir.
    explicit Births(const EngineParams& params, const ValidationBounds& bounds = {}) noexcept
        : params_{&params}, bounds_{bounds} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
    ValidationBounds bounds_;
};

}  // namespace microsim
