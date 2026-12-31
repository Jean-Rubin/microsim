#pragma once

// Module NetImmigration (étape e ter, SPEC.md § 2) : personnes arrivées pendant l'année t, présentes à
// partir du 1er janvier t+1 (J5, tâche 10). Écarts et hypothèses : EAD-087.
//
//   - Date : tous arrivent le 1er janvier t+1, comme le compte l'Insee dans sa population au 1er janvier.
//     L'année t ne leur donne ni bilan, ni droit, ni risque de décès. Le module passe après la législation de
//     l'année, qui ne les voit pas encore, et avant la décision de départ, qui prépare t+1 pour tous.
//   - Volume : FluxMigratoires (population/immigration.hpp), multiplié par le rapport entre la population
//     simulée et celle de l'Insee, toutes deux à T0. Ce facteur ne change pas d'année en année.
//   - Arrondi : un seul tirage par an, reporté de case en case (sexe, âge atteint). L'espérance de chaque case
//     est exacte à toutes les tailles, et le total est à moins d'une personne du volume visé.
//   - Personnes : naissance uniforme dans l'année ; diplôme des entrants adultes selon l'enquête, celui de la
//     génération avant ; écart de salaire de la loi commune. Un jeune arrive en études, un adulte en emploi
//     privé avec la probabilité que donne l'enquête, inactif sinon ; Transitions fait le reste, avec les risques
//     de tous.
//   - Couples : chacun vit en couple avec la probabilité des habitants de son sexe et de son âge à T0. Les
//     hommes et les femmes ainsi tirés sont appariés entre arrivants, par rang d'âge ; qui reste sans
//     partenaire arrive seul. L'union a commencé à l'étranger.
//   - Mineurs : enfants d'une arrivante de l'année et de son partenaire, à défaut d'un arrivant ; à défaut,
//     hébergés chez un habitant, sans filiation (l'enquête dit que 43 % des enfants rejoignent un parent déjà
//     là, que le modèle ne sait pas désigner).
//
// Nombres aléatoires communs : rien de ce que la législation peut changer n'est lu ; les arrivants sont les
// mêmes dans la référence et dans la réforme, et `compare` les apparie. Tirages : flux Immigration, entité =
// rang de l'arrivant dans l'année. En série : quelques centaines de personnes par an pour 10⁵.

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/population/validate.hpp"

namespace microsim {

struct NetImmigration {
    using access = Access<Reads<persons::BirthDate, persons::DeathDate, persons::Household, persons::Arrivee>,
                          Appends<Persons, Households, Unions, Filiations, Episodes>>;

    /// `params` doit survivre au module ; check_params(params, bounds) doit réussir.
    explicit NetImmigration(const EngineParams& params, const ValidationBounds& bounds = {}) noexcept
        : params_{&params}, bounds_{bounds} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
    ValidationBounds bounds_;
};

}  // namespace microsim
