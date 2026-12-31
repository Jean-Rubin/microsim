#pragma once

// Entrée de liquider_droits_propres (droits_propres.hpp) à partir d'une population de test.

#include "support/engine_support.hpp"

#include "microsim/legislation/droits_propres.hpp"
#include "microsim/population/population.hpp"
#include "microsim/table/group_index.hpp"

namespace microsim::testing {

/// Faits que lisent les liquidations, tirés de toutes les tables d'une population, qui doit survivre.
class FaitsPopulation {
public:
    explicit FaitsPopulation(const Population& pop)
        : ep_de_{group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>())},
          rg_de_{group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>())},
          fp_de_{group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>())},
          points_de_{group_by<droits_agirc_arrco::Person>(pop.table<DroitsAgircArrco>(), pop.size<Persons>())},
          familles_{familles(pop)},
          unions_de_{GroupIndex<PersonId, UnionId>::from_keys(pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(),
                                                              pop.size<Persons>())},
          mariages_{.birth = pop.get<persons::BirthDate>(),
                    .death = pop.get<persons::DeathDate>(),
                    .unions = {pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>(), pop.get<unions::Start>(),
                               pop.get<unions::End>(), pop.get<unions::MarriageDate>()},
                    .unions_de = unions_de_},
          faits{.birth = pop.get<persons::BirthDate>(),
                .debut_activite = pop.get<persons::DebutActivite>(),
                .dr = {pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                       pop.get<droits_rg::TrimestresCotises>(), pop.get<droits_rg::TrimestresAssimiles>(),
                       pop.get<droits_rg::TrimestresAvpf>()},
                .droits_de = rg_de_,
                .aa = {pop.get<droits_agirc_arrco::Year>(), pop.get<droits_agirc_arrco::PointsTranche1>(),
                       pop.get<droits_agirc_arrco::PointsTranche2>()},
                .points_de = points_de_,
                .familles = familles_,
                .publics = {.fp = {pop.get<droits_fp::Year>(), pop.get<droits_fp::Traitement>(),
                                   pop.get<droits_fp::JoursSedentaires>(), pop.get<droits_fp::JoursActifs>(),
                                   pop.get<droits_fp::Trimestres>(),
                                   pop.get<droits_fp::TraitementTempsPlein>(), pop.get<droits_fp::JoursLiquidables>()},
                            .lignes_de = fp_de_,
                            .ep = {pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                                   pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()},
                            .episodes_de = ep_de_,
                            .versant = pop.get<persons::Versant>(),
                            .depart = pop.get<persons::DateDepart>()},
                .mariages = mariages_} {}
    FaitsPopulation(const FaitsPopulation&) = delete;
    FaitsPopulation& operator=(const FaitsPopulation&) = delete;

private:
    GroupIndex<PersonId, EpisodeId> ep_de_;
    GroupIndex<PersonId, DroitsRgId> rg_de_;
    GroupIndex<PersonId, DroitsFpId> fp_de_;
    GroupIndex<PersonId, DroitsAgircArrcoId> points_de_;
    legislation::FamillesRg familles_;
    GroupIndex<PersonId, UnionId> unions_de_;
    legislation::FaitsMariages mariages_;

public:
    legislation::FaitsDroitsPropres faits;
};

}  // namespace microsim::testing
