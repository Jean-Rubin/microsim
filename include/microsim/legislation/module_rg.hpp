#pragma once

// Module LegislationRg (étape e, SPEC.md § 2 et § 7) : les appels au régime général, à
// l'Agirc-Arrco et à la fonction publique de l'année t, dans cet ordre :
//   1. acquisition de t, dans les trois régimes sur les seuls jours d'avant le départ
//      (persons::DateDepart) : un emploi de retraité ne donne aucun droit. Une ligne DroitsRg
//      par personne qui a au moins un de ces jours dans l'année (validate_droits), calculée sur
//      son bilan (engine/bilan.hpp) converti par la couche d'adaptation.
//      L'année de l'effet de la pension, le compte est arrêté au trimestre civil
//      (fenetre_acquisition), comme l'année du décès d'une personne sans pension. L'emploi
//      public n'y compte pas : une année de fonctionnaire donne une ligne nulle.
//      Puis les points Agirc-Arrco de t : une ligne DroitsAgircArrco par personne qui a
//      eu un emploi privé, ou un chômage indemnisé après un tel emploi (agirc_arrco.hpp).
//      Puis les services publics de t : une ligne DroitsFp par personne qui a eu un emploi
//      public, avec ses points RAFP ; la première fixe son versant (fonction_publique.hpp) ;
//   2. liquidation des pensions qui prennent effet en t (droits_propres.hpp) :
//      - pension publique (SRE ou CNRACL selon le versant) de qui part en t avec un droit
//        ouvert par ses services, le jour du départ. Le droit se vérifie sur les faits de t,
//        avant 1, puisqu'il décide de l'arrêt du compte au régime général ;
//      - régime général, à la date planifiée à la fin de t − 1 (persons::PlannedEffetRg,
//        engine/departure.hpp), le jour du départ ou plus tard. Un décès survenu entre-temps
//        l'empêche. Qui part en t sans droit à pension publique la reçoit ce jour-là, même si
//        le module de départ attendait ce droit : une transition de t a pu le lui faire
//        perdre. Elle porte sur toutes les lignes DroitsRg de la personne (celle de t,
//        ajoutée en 1, comprise), ses services publics et les trimestres de ses enfants
//        (DroitsEnfants, un appel par enfant). Puis, à la même date, la pension Agirc-Arrco de
//        qui a des points ; enfin le minimum contributif, ajouté à la pension du régime
//        général. Son plafond compte aussi la pension publique et la rente RAFP du même mois.
//      Une ligne Pensions par régime (droit propre, Start = date d'effet).
//      Avant elles, les retraites progressives (J4 bis, tâche 9 ; progressive.hpp) : liquidations
//      provisoires de celles qui commencent en t, une ligne de type Progressive par régime, à la
//      fraction servie ; puis date de fin de celles dont l'emploi a cessé, au départ compris. La
//      pension complète du régime général en reçoit le plancher ;
//      Enfin la RAFP (rafp.hpp), à sa propre date : l'âge légal de droit commun, ou le départ
//      s'il est plus tardif. Rien ne la planifie : chaque année, le module la cherche pour qui
//      est parti avec des points et ne l'a pas encore. Rente mensuelle, ou capital. Elle est
//      calculée avant les pensions ci-dessus, et sa ligne ajoutée après elles ;
//   3. cumul d'un emploi et d'une retraite (cumul.hpp) : une ligne ReductionsCumul par retraité
//      qui a travaillé en t après son départ et dont une pension de base a pris effet. Elle suit
//      2, dont elle lit les pensions de t, et précède 5 : une pension suspendue n'est pas une
//      ressource de la réversion. Une réduction ne change aucune ressource (L. 161-22 CSS) ;
//   4. cumul intégral (nouvelle_pension.hpp), dont 3 donne la date : droits de l'emploi de t, une
//      ligne DroitsCumul par personne, puis nouvelles pensions qui prennent effet en t, une ligne
//      Pensions de type NouvellePension au régime général et une à l'Agirc-Arrco. Rien d'autre ne
//      lit DroitsCumul que la réversion de ces pensions. Elles échappent à 3 : elles n'existent
//      qu'en cumul intégral, où rien n'est retenu ;
//   5. réversion. D'abord la fonction publique et la RAFP (reversion_publique.hpp) : droits nés
//      des décès, partage, suspensions et reprises de l'année, montants au 1er janvier t+1.
//      Puis l'Agirc-Arrco (reversion_agirc_arrco.hpp) : ouvertures de t, et extinctions par
//      remariage.
//      Enfin le régime général (reversion_rg.hpp) : droits nés des décès de t, ouvertures et
//      réexamens de l'année, puis montants au 1er janvier t+1. Elle précède 6, parce que les
//      ressources du bénéficiaire et la pension du défunt se lisent aux montants de t. Les
//      réversions publiques et de la RAFP entrent dans ses ressources, toutes dans le plafond de sa
//      majoration de 11,1 % ; les deux autres réversions n'en lisent aucune.
//      Régime général et Agirc-Arrco : une seconde réversion pour la nouvelle pension du défunt, ou
//      ses droits en cumul intégral s'il est mort avant elle ;
//   6. service au 1er janvier t+1 : revalorisation des pensions RG de droit propre, premières et nouvelles,
//      entrées en jouissance avant cette date, dont le titulaire est vivant ce jour-là
//      (legislation::vivant_le) ; le montant d'un décédé reste figé. Les pensions
//      Agirc-Arrco et les rentes RAFP sont recalculées à la valeur du point de t+1, sans
//      passer par le montant de t. Une retraite progressive : son montant entier, puis la
//      fraction, et le plancher de la pension complète.
//
// Un seul module, parce que 2 relit les lignes que 1 vient d'ajouter, et 3 à 5 celles de 1
// à 4 : deux modules de la même étape qui ajoutent à DroitsRg ou à Pensions seraient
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
    using access = Access<Reads<persons::Sex, persons::Diploma, persons::EffetSalaire, persons::BirthDate, persons::DeathDate, persons::DateDepart, filiations::Parent,
                                filiations::Child, filiations::Upbringing, episodes::Person, episodes::Start,
                                episodes::End, episodes::State, episodes::Wage, episodes::Quotite, droits_rg::Person,
                                droits_rg::Year, droits_rg::SalairePorteAuCompte, droits_rg::TrimestresCotises,
                                droits_rg::TrimestresAssimiles, droits_rg::TrimestresAvpf, persons::RangAvpf, persons::Inaptitude, persons::DebutInaptitude, pensions::Person, pensions::Regime,
                                pensions::Kind, pensions::Origin, pensions::Start, unions::PartnerA,
                                unions::PartnerB, unions::Start, unions::End, unions::MarriageDate,
                                droits_reversion::Person, droits_reversion::Origin, droits_reversion::Regime,
                                droits_reversion::Kind, droits_cumul::Person, droits_cumul::Year, droits_cumul::Debut,
                                droits_cumul::SalairePorteAuCompte, droits_cumul::TrimestresCotises,
                                droits_cumul::Jours, droits_cumul::Points, reductions_cumul::Person,
                                reductions_cumul::Year, reductions_cumul::MoisSuspendus,
                                droits_agirc_arrco::Person, droits_agirc_arrco::Year, droits_agirc_arrco::PointsTranche1,
                                droits_agirc_arrco::PointsTranche2, droits_fp::Person, droits_fp::Year,
                                droits_fp::Traitement, droits_fp::JoursSedentaires, droits_fp::JoursActifs,
                                droits_fp::Trimestres, droits_fp::PointsRafp, droits_fp::TraitementTempsPlein,
                                droits_fp::JoursLiquidables, pensions::Points, pensions::Coefficient,
                                pensions::PointsMajoration, pensions::Capital, pensions::AmountAtStart,
                                pensions::TrimestresManquants, pensions::CoefficientTemporaire,
                                pensions::FinCoefficientTemporaire>,
                          ReadsLagged<persons::PlannedEffetRg>,
                          Writes<persons::Versant, persons::DebutActivite, pensions::MonthlyAmount, pensions::BaseAmount,
                                 pensions::SurcoteAmount,
                                 pensions::BaseAmountTauxPlein, pensions::MinimumAmount, pensions::End, pensions::MontantEntier,
                                 pensions::Plancher, pensions::TotalEn2019,
                                 pensions::MajorationExceptionnelle, droits_reversion::Etat,
                                 droits_reversion::DateEffet, droits_reversion::DateDefinitive,
                                 droits_reversion::EnfantsEus, droits_reversion::DureeAssurance,
                                 droits_reversion::BaseAmount, droits_reversion::SurcoteAmount,
                                 droits_reversion::BaseAmountTauxPlein, droits_reversion::MontantReduit,
                                 droits_reversion::ServiAnnee, droits_reversion::MajorationAmount>,
                          Appends<DroitsRg, DroitsAgircArrco, DroitsFp, Pensions, ReductionsCumul, DroitsCumul,
                                  DroitsReversion, LegislationLog>>;

    /// Le contexte (backend et indices) doit survivre au module.
    explicit LegislationRg(const ContexteRg& ctx) noexcept : ctx_{&ctx} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const ContexteRg* ctx_;
};

}  // namespace microsim::legislation
