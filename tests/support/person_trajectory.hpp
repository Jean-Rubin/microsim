#pragma once

// Trajectoire complète d'une personne, extraite de toutes les tables (tâche 11).
//
// Deux populations simulées sous deux législations n'ont pas les mêmes indices
// de lignes : les tables ne font que croître, et une personne qui diverge décale
// les identifiants d'épisodes, de droits et de pensions de toutes les suivantes.
// La comparaison « bit à bit » se fait donc personne par personne, sur ces
// extraits sans identifiants de lignes, dans l'ordre chronologique.

#include "microsim/population/population.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"

#include <optional>
#include <tuple>
#include <vector>

namespace microsim::testing {

struct PersonRecord {
    std::tuple<Sex, Diploma, Date, std::optional<Date>, HouseholdId, std::optional<Date>, std::optional<Date>,
               std::optional<Date>, std::optional<VersantFp>, std::optional<DebutAvant>, std::optional<DepartAnticipe>,
               std::optional<Date>, std::optional<Date>, MilliLog, std::optional<Date>, Taux, Inaptitude, std::optional<Date>>
        person;
    std::vector<std::tuple<Date, std::optional<Date>, EpisodeState, Cents, Quotite>> episodes;
    std::vector<std::tuple<Year, Cents, Trimestres, Trimestres, Trimestres>> droits;
    std::vector<std::tuple<Year, CentiPoints, CentiPoints>> points;
    std::vector<std::tuple<Year, Cents, Jours, Jours, Trimestres, CentiPoints, Cents, CentiJours>> services_fp;
    std::vector<std::tuple<Regime, PensionKind, PersonId, Date, Cents, Cents, Cents, Cents, Cents, Cents, CentiPoints,
                           Taux, CentiPoints, Cents, Trimestres, std::optional<Date>, Cents, Cents, Taux, Date>>
        pensions;
    std::vector<std::tuple<PersonId, Regime, PensionKind, EtatDroitReversion, std::optional<Date>, std::optional<Date>,
                           NombreEnfants, Trimestres, Cents, Cents, Cents, Cents, Cents, Cents>>
        droits_reversion;
    std::vector<std::tuple<Date, std::optional<Date>, Cents>> allocations;
    std::vector<std::tuple<Year, RegleCumul, Cents, Cents, Cents, Cents, MoisCivils>> reductions_cumul;
    std::vector<std::tuple<Year, Date, Cents, Trimestres, Jours, CentiPoints>> droits_cumul;
    std::vector<std::tuple<Year, LegislationCall, legislation::LegislationError>> legislation_log;

    friend bool operator==(const PersonRecord&, const PersonRecord&) = default;
};

/// Extraits de toutes les personnes, indexés par PersonId.
inline std::vector<PersonRecord> person_records(const Population& pop) {
    const std::size_t n = pop.size<Persons>();
    std::vector<PersonRecord> out(n);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        out[p.value()].person = {pop.get<persons::Sex>()[p],       pop.get<persons::Diploma>()[p],
                                 pop.get<persons::BirthDate>()[p], pop.get<persons::DeathDate>()[p],
                                 pop.get<persons::Household>()[p], pop.get<persons::PlannedRetirement>()[p],
                                 pop.get<persons::PlannedEffetRg>()[p], pop.get<persons::SearchSince>()[p],
                                 pop.get<persons::Versant>()[p], pop.get<persons::DebutActivite>()[p],
                                 pop.get<persons::DepartAnticipe>()[p], pop.get<persons::DateDepart>()[p],
                                 pop.get<persons::PlannedProgressive>()[p], pop.get<persons::EffetSalaire>()[p],
                                 pop.get<persons::Arrivee>()[p], pop.get<persons::RangAvpf>()[p],
                                 pop.get<persons::Inaptitude>()[p], pop.get<persons::DebutInaptitude>()[p]};
    }
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        out[pop.get<episodes::Person>()[e].value()].episodes.emplace_back(
            pop.get<episodes::Start>()[e], pop.get<episodes::End>()[e], pop.get<episodes::State>()[e],
            pop.get<episodes::Wage>()[e], pop.get<episodes::Quotite>()[e]);
    }
    for (const DroitsRgId d : pop.table<DroitsRg>().row_ids()) {
        out[pop.get<droits_rg::Person>()[d].value()].droits.emplace_back(
            pop.get<droits_rg::Year>()[d], pop.get<droits_rg::SalairePorteAuCompte>()[d],
            pop.get<droits_rg::TrimestresCotises>()[d], pop.get<droits_rg::TrimestresAssimiles>()[d],
            pop.get<droits_rg::TrimestresAvpf>()[d]);
    }
    for (const DroitsAgircArrcoId d : pop.table<DroitsAgircArrco>().row_ids()) {
        namespace aa = microsim::droits_agirc_arrco;
        out[pop.get<aa::Person>()[d].value()].points.emplace_back(
            pop.get<aa::Year>()[d], pop.get<aa::PointsTranche1>()[d], pop.get<aa::PointsTranche2>()[d]);
    }
    for (const DroitsFpId d : pop.table<DroitsFp>().row_ids()) {
        namespace fp = microsim::droits_fp;
        out[pop.get<fp::Person>()[d].value()].services_fp.emplace_back(
            pop.get<fp::Year>()[d], pop.get<fp::Traitement>()[d], pop.get<fp::JoursSedentaires>()[d],
            pop.get<fp::JoursActifs>()[d], pop.get<fp::Trimestres>()[d],
            pop.get<fp::PointsRafp>()[d], pop.get<fp::TraitementTempsPlein>()[d], pop.get<fp::JoursLiquidables>()[d]);
    }
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        out[pop.get<pensions::Person>()[r].value()].pensions.emplace_back(
            pop.get<pensions::Regime>()[r], pop.get<pensions::Kind>()[r], pop.get<pensions::Origin>()[r],
            pop.get<pensions::Start>()[r],
            pop.get<pensions::AmountAtStart>()[r], pop.get<pensions::MonthlyAmount>()[r], pop.get<pensions::BaseAmount>()[r],
            pop.get<pensions::SurcoteAmount>()[r], pop.get<pensions::BaseAmountTauxPlein>()[r],
            pop.get<pensions::MinimumAmount>()[r],
            pop.get<pensions::Points>()[r], pop.get<pensions::Coefficient>()[r], pop.get<pensions::PointsMajoration>()[r],
            pop.get<pensions::Capital>()[r], pop.get<pensions::TrimestresManquants>()[r],
            pop.get<pensions::End>()[r], pop.get<pensions::MontantEntier>()[r], pop.get<pensions::Plancher>()[r],
            pop.get<pensions::CoefficientTemporaire>()[r], pop.get<pensions::FinCoefficientTemporaire>()[r]);
    }
    for (const DroitsReversionId r : pop.table<DroitsReversion>().row_ids()) {
        namespace dv = microsim::droits_reversion;
        out[pop.get<dv::Person>()[r].value()].droits_reversion.emplace_back(
            pop.get<dv::Origin>()[r], pop.get<dv::Regime>()[r], pop.get<dv::Kind>()[r], pop.get<dv::Etat>()[r],
            pop.get<dv::DateEffet>()[r],
            pop.get<dv::DateDefinitive>()[r], pop.get<dv::EnfantsEus>()[r], pop.get<dv::DureeAssurance>()[r],
            pop.get<dv::BaseAmount>()[r], pop.get<dv::SurcoteAmount>()[r], pop.get<dv::BaseAmountTauxPlein>()[r],
            pop.get<dv::MontantReduit>()[r], pop.get<dv::ServiAnnee>()[r], pop.get<dv::MajorationAmount>()[r]);
    }
    for (const AllocationId r : pop.table<Allocations>().row_ids()) {
        namespace al = microsim::allocations;
        out[pop.get<al::Person>()[r].value()].allocations.emplace_back(pop.get<al::Start>()[r], pop.get<al::End>()[r],
                                                                       pop.get<al::MonthlyAmount>()[r]);
    }
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        namespace rc = microsim::reductions_cumul;
        out[pop.get<rc::Person>()[r].value()].reductions_cumul.emplace_back(
            pop.get<rc::Year>()[r], pop.get<rc::Regle>()[r], pop.get<rc::Revenu>()[r], pop.get<rc::ReductionBase>()[r],
            pop.get<rc::ReductionComplementaire>()[r], pop.get<rc::SuspensionBase>()[r],
            pop.get<rc::MoisSuspendus>()[r]);
    }
    for (const DroitsCumulId r : pop.table<DroitsCumul>().row_ids()) {
        namespace dc = microsim::droits_cumul;
        out[pop.get<dc::Person>()[r].value()].droits_cumul.emplace_back(
            pop.get<dc::Year>()[r], pop.get<dc::Debut>()[r], pop.get<dc::SalairePorteAuCompte>()[r],
            pop.get<dc::TrimestresCotises>()[r], pop.get<dc::Jours>()[r], pop.get<dc::Points>()[r]);
    }
    for (const LegislationLogId l : pop.table<LegislationLog>().row_ids()) {
        out[pop.get<legislation_log::Person>()[l].value()].legislation_log.emplace_back(
            pop.get<legislation_log::Year>()[l], pop.get<legislation_log::Call>()[l],
            pop.get<legislation_log::Error>()[l]);
    }
    return out;
}

}  // namespace microsim::testing
