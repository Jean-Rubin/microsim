#pragma once

// Liquidation d'essai refaite personne par personne, sans rien partager avec les
// modules de départ (src/engine/departure.cpp) hors des lots législatifs : sert de
// référence aux balayages complets des 12 mois.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/pension_publique.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace microsim::testing {

/// Population rejouée à T0 = 2020 où l'emploi public est fréquent.
///   - Population générée, où une personne sur deux voit ses emplois privés de rang pair, dans
///     sa carrière, devenir publics ; une fois sur trois en catégorie active.
///   - Femmes proches du taux plein, salariées depuis 41 à 45 ans, zéro à trois enfants, et
///     passées à la fonction publique en 2018 : selon le jour, elles atteignent deux ans de
///     services au fil de l'année planifiée. Une sur deux n'y est passée qu'en 2019, mais avait
///     déjà fait une année de services en 1985, où est né son premier enfant : il donne huit
///     trimestres au régime général, et quatre seulement avec une pension publique.
inline Population population_avec_agents(rng::Seed seed, std::uint32_t households) {
    using namespace std::chrono;
    SyntheticParams sp;
    sp.households = households;
    auto genere = generate_synthetic_population(seed, sp);
    REQUIRE(genere.has_value());
    Population pop = std::move(*genere).into_population_for_replay();
    std::vector<int> rang(pop.size<Persons>(), 0);
    {
        const auto state = pop.get_mut<episodes::State>();
        const auto person = pop.get<episodes::Person>();
        for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
            const std::uint32_t p = person[e].value();
            if (p % 2 == 0 && state[e] == EpisodeState::EmploymentPrivate && rang[p]++ % 2 == 0) {
                state[e] = p % 6 == 0 ? EpisodeState::EmploymentFpActive : EpisodeState::EmploymentFpSedentaire;
            }
        }
    }
    for (int k = 0; k < 240; ++k) {
        constexpr std::array kNaissances{1957, 1958, 1962, 1963, 1964, 1965};
        const auto jour = [](int y, int m, unsigned d) { return sys_days{year{y} / month{static_cast<unsigned>(m)} / day{d}}; };
        const Date naissance = jour(kNaissances.at(static_cast<std::size_t>(k) % 6), 1 + k % 11, 10);
        const PersonId p = add_person(pop, add_household(pop), naissance);
        const bool retour = k / 6 % 2 == 1;
        const Date recrutement = jour(retour ? 2019 : 2018, 1 + k % 12, 1U + static_cast<unsigned>(k % 28));
        Date debut = jour(1973 + k / 12 % 7, 1 + k / 5 % 4 * 3, 1);
        if (retour) {
            add_episode(pop, p, debut, jour(1985, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
            add_episode(pop, p, jour(1985, 1, 1), jour(1986, 1, 1), EpisodeState::EmploymentFpSedentaire,
                        Cents{2'000'000});
            debut = jour(1986, 1, 1);
        }
        if (const int enfants = k % 4; enfants > 0) {  // deux ans d'arrêt chacun : proches du taux plein
            const Date reprise = jour(1990 + 2 * enfants, 1, 1);
            add_episode(pop, p, debut, jour(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
            add_episode(pop, p, jour(1990, 1, 1), reprise, EpisodeState::Inactivity, Cents{0});
            debut = reprise;
        }
        add_episode(pop, p, debut, recrutement, EpisodeState::EmploymentPrivate, Cents{2'000'000});
        add_episode(pop, p, recrutement, std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
        for (int e = 0; e < k % 4; ++e) {
            add_filiation(pop, p, add_person(pop, add_household(pop), jour(1985 + 4 * e, 5, 10)));
        }
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{}, seed,
                            rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

struct IssueNaive {
    bool ouvert = false;
    Trimestres decote;
    Trimestres surcote;
    bool publique = false;  ///< essai du régime public
};

/// Essais sur une population figée, qui doit survivre à l'objet.
class EssaiNaif {
public:
    explicit EssaiNaif(const Population& pop)
        : pop_{&pop},
          ep_groups_{group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>())},
          dr_groups_{group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>())},
          fp_groups_{group_by<droits_fp::Person>(pop.table<DroitsFp>(), pop.size<Persons>())},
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
    /// décembre précédent et situation en cours prolongée. Régime public pour qui a 730 jours
    /// de services avant cette date, régime général sinon. Avec `depart` : personne déjà
    /// partie, ou qui part ce jour-là ; rien n'est acquis ensuite, et l'essai est toujours celui
    /// du régime général.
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
        legislation::LotCarrieresRg carriere{liens_, dr};
        carriere.ouvrir(p, d, dr_groups_[p]);
        if (acq.size() == 1) {
            carriere.ligne_rg(annee, acq.salaire_porte_au_compte(0), acq.trimestres_cotises(0),
                              acq.trimestres_assimiles(0));
        }
        const Date fin = std::min(d, depart.value_or(d));
        const Jours jours = ajouter_services(ctx, p, annee, fin, carriere);
        REQUIRE(carriere.executer(ctx).has_value());
        const bool droit_public = jours >= Jours{730};
        REQUIRE((carriere.sort_des_services(0) == legislation::SortDesServices::PensionPublique) == droit_public);
        const auto issue = [&](const auto& liq, bool publique) {
            return liq.statut(0) == legislation::StatutLiquidation::Liquidee
                       ? IssueNaive{true, liq.trimestres_decote(0), liq.trimestres_surcote(0), publique}
                       : IssueNaive{false, Trimestres{0}, Trimestres{0}, publique};
        };
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        if (droit_public && !depart) {
            // En emploi privé, pas de demande avant l'âge légal : celui du régime général.
            if (pop_->get<episodes::State>()[ep_groups_[p].back()] == EpisodeState::EmploymentPrivate) {
                legislation::LotLiquidationRg age;
                age.ouvrir(p, naissance, d, {});
                age.fermer();
                REQUIRE(age.executer(ctx).has_value());
                if (age.statut(0) == legislation::StatutLiquidation::DroitNonOuvert) {
                    return IssueNaive{false, Trimestres{0}, Trimestres{0}, true};
                }
            }
            legislation::LotLiquidationFp liq;
            liq.ajouter(carriere, 0, naissance, d, cessation(p, d));
            REQUIRE(liq.executer(ctx).has_value());
            return issue(liq, true);
        }
        legislation::LotLiquidationRg liq;
        liq.ouvrir(p, naissance, d, carriere.enfants(0));
        carriere.verser(0, liq);
        liq.fermer();
        REQUIRE(liq.executer(ctx).has_value());
        return issue(liq, false);
    }

    /// Jours de services publics avant `fin`, dans l'année `annee`, lignes de droits comprises.
    [[nodiscard]] Jours services(PersonId p, Year annee, Date fin) const {
        const BilanAnnuel b = projection(p, annee, fin);
        Jours jours = b.jours_en(EpisodeState::EmploymentFpSedentaire) + b.jours_en(EpisodeState::EmploymentFpActive);
        for (const DroitsFpId r : fp_groups_[p]) {
            jours += pop_->get<droits_fp::JoursSedentaires>()[r] + pop_->get<droits_fp::JoursActifs>()[r];
        }
        return jours;
    }

private:
    [[nodiscard]] BilanAnnuel projection(PersonId p, Year annee, Date fin) const {
        const EpisodeColumns ep{pop_->get<episodes::Start>(), pop_->get<episodes::End>(),
                                pop_->get<episodes::State>(), pop_->get<episodes::Wage>()};
        const Date debut = first_day_of(annee);
        return bilan(ep, ep_groups_[p], Fenetre{debut, std::max(debut, fin)});
    }
    [[nodiscard]] static bool emploi_public(EpisodeState s) {
        return s == EpisodeState::EmploymentFpSedentaire || s == EpisodeState::EmploymentFpActive;
    }
    /// Fin du dernier emploi public commencé avant d.
    [[nodiscard]] Date cessation(PersonId p, Date d) const {
        Date fin = d;
        for (const EpisodeId e : ep_groups_[p]) {
            if (emploi_public(pop_->get<episodes::State>()[e]) && pop_->get<episodes::Start>()[e] < d) {
                fin = std::min(d, pop_->get<episodes::End>()[e].value_or(d));
            }
        }
        return fin;
    }
    /// Services de p avant `fin` : lignes de droits, puis l'année projetée, dont les jours ne
    /// comptent pas pour la catégorie active. Rend leur durée.
    Jours ajouter_services(const legislation::ContexteRg& ctx, PersonId p, Year annee, Date fin,
                           legislation::LotCarrieresRg& carriere) const {
        const Jours jours = services(p, annee, fin);
        if (jours == Jours{0}) {
            return jours;
        }
        std::optional<Date> recrutement;
        for (const EpisodeId e : ep_groups_[p]) {
            if (!recrutement && emploi_public(pop_->get<episodes::State>()[e])) {
                recrutement = pop_->get<episodes::Start>()[e];
            }
        }
        REQUIRE(recrutement.has_value());
        const auto ligne = [&](Year y, const legislation::ServicesFp& s) { carriere.services(*recrutement, fin, y, s); };
        for (const DroitsFpId r : fp_groups_[p]) {
            ligne(pop_->get<droits_fp::Year>()[r],
                  {pop_->get<droits_fp::Traitement>()[r], pop_->get<droits_fp::JoursSedentaires>()[r],
                   pop_->get<droits_fp::JoursActifs>()[r], pop_->get<droits_fp::Trimestres>()[r]});
        }
        if (const BilanAnnuel b = projection(p, annee, fin); legislation::acquiert_fonction_publique(b)) {
            // Le versant ne joue que sur le montant, que ces essais ne lisent pas.
            legislation::LotAcquisitionFp lot;
            lot.commencer(ctx, annee);
            lot.ajouter(p, VersantFp::Etat, b);
            REQUIRE(lot.executer(ctx).has_value());
            const legislation::ServicesFp s = lot.services(0);
            ligne(annee, {s.traitement, s.sedentaires + s.actifs, Jours{0}, s.trimestres});
        }
        return jours;
    }

    const Population* pop_;
    GroupIndex<PersonId, EpisodeId> ep_groups_;
    GroupIndex<PersonId, DroitsRgId> dr_groups_;
    GroupIndex<PersonId, DroitsFpId> fp_groups_;
    legislation::FamillesRg liens_;
};

}  // namespace microsim::testing
