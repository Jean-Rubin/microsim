#pragma once

// Module AllocationsAspa (étape Allocations, entre la législation et le départ ; J3,
// tâche 10) : réexamen de l'ASPA au 1er janvier t+1.
//
// Un foyer est une personne seule ou un couple (union en cours, mariage ou non), lu dans
// Unions et jamais dans les ménages : un enfant ou un parent hébergé ne compte pas. Sont
// examinés les foyers dont un membre au moins a kAgeExamenAspa, qu'il ait ou non une
// pension ; l'âge légal et le plafond relèvent du backend.
//
// Le module lit les pensions, déjà revalorisées au 1er janvier t+1 par LegislationRg, et
// n'y écrit rien : aucune pension ne dépend de l'ASPA. Toutes comptent (R. 815-22 CSS), avant la
// réduction d'un cumul ; seule manque la pension publique suspendue en décembre t. Il tient la table Allocations :
//   - allocation en cours dont le droit subsiste : nouveau montant ;
//   - allocation en cours dont le droit cesse : fin au 1er janvier t+1, montant nul ;
//   - droit sans allocation en cours : nouvelle ligne, qui commence au 1er janvier t+1.
// L'allocation d'un défunt reste telle quelle, comme ses pensions. Le droit est ici celui d'une personne
// qui demande : non_recours_aspa.hpp dit qui renonce, si le contexte a ces paramètres.
//
// Rien ne se règle en cours d'année (EAD-035). Un échec du backend est journalisé
// (LegislationLog) et laisse l'allocation du foyer inchangée.
//
// Le rejeu (population/replay.hpp) l'exécute une fois, pour les allocataires de T0 : le
// montant ne dépend que de la situation du jour, pas des allocations antérieures.

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"

namespace microsim::legislation {

struct AllocationsAspa {
    using access =
        Access<Reads<persons::BirthDate, persons::DeathDate, persons::DateDepart, unions::PartnerA, unions::PartnerB, unions::Start,
                     unions::End, episodes::Person, episodes::Start, episodes::End, episodes::State, episodes::Wage,
                     episodes::Quotite,
                     pensions::Person, pensions::Regime, pensions::Kind, pensions::Start, persons::DebutInaptitude,
                     pensions::MonthlyAmount, reductions_cumul::Person, reductions_cumul::Year,
                     reductions_cumul::MoisSuspendus, allocations::Person>,
               ReadsLagged<persons::DepartAnticipe>,
               Writes<allocations::MonthlyAmount, allocations::End>, Appends<Allocations, LegislationLog>>;

    /// Le contexte (backend et indices) doit survivre au module.
    explicit AllocationsAspa(const ContexteRg& ctx) noexcept : ctx_{&ctx} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const ContexteRg* ctx_;
};

}  // namespace microsim::legislation
