#pragma once

// Liquidation d'essai refaite personne par personne, sans rien partager avec les
// modules de départ (src/engine/departure.cpp) hors des lots législatifs : sert de
// référence aux balayages complets des 12 mois.

#include "support/engine_support.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/population.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <optional>

namespace microsim::testing {

struct IssueNaive {
    bool ouvert = false;
    Trimestres decote;
    Trimestres surcote;
};

/// Essais sur une population figée, qui doit survivre à l'objet.
class EssaiNaif {
public:
    explicit EssaiNaif(const Population& pop)
        : pop_{&pop},
          ep_groups_{group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>())},
          dr_groups_{group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>())},
          liens_{familles(pop)} {}

    /// Vivant, non retraité, avec un historique, `age_examen` atteint dans l'année.
    [[nodiscard]] bool candidat(PersonId p, Year annee, std::chrono::years age_examen) const {
        const auto eps = ep_groups_[p];
        return !pop_->get<persons::DeathDate>()[p] && !eps.empty() &&
               pop_->get<episodes::State>()[eps.back()] != EpisodeState::Retirement &&
               add_years(pop_->get<persons::BirthDate>()[p], age_examen) < first_day_of(annee + std::chrono::years{1});
    }
    [[nodiscard]] bool situation_commencee(PersonId p, Date d) const {
        return pop_->get<episodes::Start>()[ep_groups_[p].back()] < d;
    }
    [[nodiscard]] legislation::MajorationsEnfantsRg enfants(const legislation::ContexteRg& ctx, PersonId p,
                                                            Date d) const {
        return majorations_enfants(ctx, liens_, p, d);
    }

    /// Départ de p au 1er du mois m (0 à 11) de `annee`, droits arrêtés au 31
    /// décembre précédent et situation en cours prolongée. Avec `depart` : personne déjà
    /// partie, ou qui part ce jour-là ; rien n'est acquis ensuite.
    [[nodiscard]] IssueNaive essayer(const legislation::ContexteRg& ctx, PersonId p, Year annee, int m,
                                     std::optional<Date> depart = std::nullopt) const {
        const Date debut = first_day_of(annee);
        const Date d = first_of_month_plus(debut, std::chrono::months{m});
        const EpisodeColumns ep{pop_->get<episodes::Start>(), pop_->get<episodes::End>(),
                                pop_->get<episodes::State>(), pop_->get<episodes::Wage>()};
        const legislation::DroitsRgColumns dr{
            pop_->get<droits_rg::Year>(), pop_->get<droits_rg::SalairePorteAuCompte>(),
            pop_->get<droits_rg::TrimestresCotises>(), pop_->get<droits_rg::TrimestresAssimiles>()};
        legislation::LotAcquisitionRg acq;
        acq.commencer(ctx, annee);
        // Compte arrêté au 1er janvier, avril, juillet ou octobre.
        Date arret = first_of_month_plus(debut, std::chrono::months{m / 3 * 3});
        if (depart && *depart < arret) {
            arret = std::max(debut, *depart);
        }
        const BilanAnnuel b = bilan(ep, ep_groups_[p], Fenetre{debut, arret});
        if (arret > debut && b.actif()) {
            acq.ajouter(p, b);
        }
        REQUIRE(acq.executer(ctx).has_value());
        legislation::LotLiquidationRg liq;
        liq.ouvrir(p, pop_->get<persons::BirthDate>()[p], d, enfants(ctx, p, d));
        liq.carriere(dr, dr_groups_[p]);
        if (acq.size() == 1) {
            liq.ligne(annee, acq.salaire_porte_au_compte(0), acq.trimestres_cotises(0), acq.trimestres_assimiles(0));
        }
        liq.fermer();
        REQUIRE(liq.executer(ctx).has_value());
        if (liq.statut(0) != legislation::StatutLiquidation::Liquidee) {
            return {};
        }
        return {true, liq.trimestres_decote(0), liq.trimestres_surcote(0)};
    }

private:
    const Population* pop_;
    GroupIndex<PersonId, EpisodeId> ep_groups_;
    GroupIndex<PersonId, DroitsRgId> dr_groups_;
    legislation::FamillesRg liens_;
};

}  // namespace microsim::testing
