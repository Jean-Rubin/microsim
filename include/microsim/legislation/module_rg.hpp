#pragma once

// Module LegislationRg (étape e, SPEC.md § 2 et § 7) : les appels au régime général, à
// l'Agirc-Arrco et à la fonction publique de l'année t, dans cet ordre :
//   1. acquisition de t : une ligne DroitsRg par personne qui a passé au moins un
//      jour hors retraite dans l'année (validate_droits), calculée sur son bilan
//      de l'année civile (engine/bilan.hpp) converti par la couche d'adaptation.
//      L'année de l'effet de la pension, le compte est arrêté au trimestre civil
//      (fenetre_acquisition), comme l'année du décès d'une personne sans pension.
//      Puis les points Agirc-Arrco de t : une ligne DroitsAgircArrco par personne qui a
//      eu un emploi privé, ou un chômage indemnisé après un tel emploi (agirc_arrco.hpp).
//      Puis les services publics de t : une ligne DroitsFp par personne qui a eu un emploi
//      public ; la première fixe son versant (fonction_publique.hpp). Rien ne les liquide
//      encore : l'emploi public compte au régime général jusqu'à la tâche 6 de J4 ;
//   2. liquidation des pensions qui prennent effet en t, à la date planifiée à la fin de
//      t − 1 (persons::PlannedEffetRg, engine/departure.hpp) : le jour du départ, ou plus
//      tard. Un décès survenu entre-temps l'empêche. Elle porte sur toutes les lignes
//      DroitsRg de la personne (celle de t, ajoutée en 1, comprise) et les trimestres de ses
//      enfants (DroitsEnfants, un appel par enfant) ; une ligne Pensions (RG,
//      droit propre, Start = date d'effet). Puis, à la même date, la pension
//      Agirc-Arrco de qui a des points : une autre ligne Pensions ; enfin le minimum
//      contributif, ajouté à la pension du régime général (droits_propres.hpp) ;
//   3. réversion (reversion_rg.hpp) : droits nés des décès de t, ouvertures et réexamens
//      de l'année, puis montants au 1er janvier t+1. Elle précède 4, parce que les
//      ressources du bénéficiaire et la pension du défunt se lisent aux montants de t.
//      Puis la réversion Agirc-Arrco (reversion_agirc_arrco.hpp) : ouvertures de t, et
//      extinctions par remariage. Aucune des deux ne lit l'autre ;
//   4. service au 1er janvier t+1 : revalorisation des pensions RG de droit propre
//      entrées en jouissance avant cette date, dont le titulaire est vivant ce jour-là
//      (legislation::vivant_le) ; le montant d'un décédé reste figé. Les pensions
//      Agirc-Arrco sont recalculées à la valeur du point de t+1, sans passer par le
//      montant de t.
//
// Un seul module, parce que 2 relit les lignes que 1 vient d'ajouter, et 3 celles de 1
// et 2 : deux modules de la même étape qui ajoutent à DroitsRg ou à Pensions seraient
// refusés (AppendConflict), et aucun de ces appels ne peut précéder les autres.
//
// Les échecs (backend, ou effet planifié sans droit ouvert) ne s'arrêtent pas
// au module, dont run est noexcept : une ligne de LegislationLog par (appel,
// personne). La personne en échec n'a ni ligne de droits ni pension pour cet
// appel ; simulate() s'arrête sur toute ligne nouvelle du journal.
//
// Le rejeu des droits à T0 (population/replay.hpp) exécute ce même module année
// par année sur le passé : une seule définition de « droits = acquisition(épisodes) ».

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"

namespace microsim::legislation {

struct LegislationRg {
    using access = Access<Reads<persons::Sex, persons::BirthDate, persons::DeathDate, filiations::Parent,
                                filiations::Child, filiations::Upbringing, episodes::Person, episodes::Start,
                                episodes::End, episodes::State, episodes::Wage, droits_rg::Person,
                                droits_rg::Year, droits_rg::SalairePorteAuCompte, droits_rg::TrimestresCotises,
                                droits_rg::TrimestresAssimiles, pensions::Person, pensions::Regime,
                                pensions::Kind, pensions::Origin, pensions::Start, unions::PartnerA,
                                unions::PartnerB, unions::Start, unions::End, unions::MarriageDate,
                                droits_reversion::Person, droits_reversion::Origin,
                                droits_agirc_arrco::Person, droits_agirc_arrco::PointsTranche1,
                                droits_agirc_arrco::PointsTranche2, pensions::Points, pensions::Coefficient,
                                pensions::PointsMajoration>,
                          ReadsLagged<persons::PlannedEffetRg>,
                          Writes<persons::Versant, pensions::MonthlyAmount, pensions::BaseAmount,
                                 pensions::SurcoteAmount,
                                 pensions::BaseAmountTauxPlein, pensions::MinimumAmount, pensions::End, droits_reversion::Etat,
                                 droits_reversion::DateEffet, droits_reversion::DateDefinitive,
                                 droits_reversion::EnfantsEus, droits_reversion::DureeAssurance,
                                 droits_reversion::BaseAmount, droits_reversion::SurcoteAmount,
                                 droits_reversion::BaseAmountTauxPlein, droits_reversion::MontantReduit,
                                 droits_reversion::ServiAnnee>,
                          Appends<DroitsRg, DroitsAgircArrco, DroitsFp, Pensions, DroitsReversion, LegislationLog>>;

    /// Le contexte (backend et indices) doit survivre au module.
    explicit LegislationRg(const ContexteRg& ctx) noexcept : ctx_{&ctx} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const ContexteRg* ctx_;
};

}  // namespace microsim::legislation
