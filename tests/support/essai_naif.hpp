#pragma once

// Liquidation d'essai refaite personne par personne, sans rien partager avec les
// modules de départ (src/engine/departure.cpp) hors des lots législatifs : sert de
// référence aux balayages complets des 12 mois.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/avpf.hpp"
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

/// Population de T0 = 2020 où l'emploi public est fréquent, avant le rejeu, qui tire les départs passés.
///   - Population générée, où une personne sur deux voit ses emplois privés de rang pair, dans
///     sa carrière, devenir publics ; une fois sur trois en catégorie active.
///   - Femmes proches du taux plein, salariées depuis 41 à 45 ans, zéro à trois enfants, et
///     passées à la fonction publique en 2018 : selon le jour, elles atteignent deux ans de
///     services au fil de l'année planifiée. Une sur deux n'y est passée qu'en 2019, mais avait
///     déjà fait une année de services en 1985, où est né son premier enfant : il donne huit
///     trimestres au régime général, et quatre seulement avec une pension publique.
///   - Carrières longues : anciens agents actifs revenus à l'emploi privé, 60 ans en 2020 ou en
///     2023 ; et salariés à qui les 158 trimestres d'avant 2020 et les 4 de l'année planifiée en
///     donnent 162, un ou deux de moins que la réforme de 2023 n'en demande avec un levier de −6.
///   - Radiés avant 2011 : dix ans de services, finis en 2004, entre deux emplois privés ; un enfant.
///     Aucun droit public, faute de quinze ans.
inline Population agents_avant_rejeu(rng::Seed seed, std::uint32_t households) {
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
    for (int k = 0; k < 24; ++k) {
        const auto jour = [](int y, int m, unsigned d) { return sys_days{year{y} / month{static_cast<unsigned>(m)} / day{d}}; };
        const int naissance = k % 2 == 0 ? 1960 : 1963;
        const PersonId ancien = add_person(pop, add_household(pop), jour(naissance, 1 + k % 11, 10));
        add_episode(pop, ancien, jour(naissance == 1960 ? 1977 : 1979, 1, 1), jour(1985, 1, 1),
                    EpisodeState::EmploymentPrivate, Cents{2'000'000});
        add_episode(pop, ancien, jour(1985, 1, 1), jour(2005, 1, 1), EpisodeState::EmploymentFpActive, Cents{2'000'000});
        add_episode(pop, ancien, jour(2005, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
        // Trois mois de 1980 à 12 400 € par an : deux trimestres.
        const PersonId salarie = add_person(pop, add_household(pop), jour(1962 + k % 2, 1 + k % 7, 10));
        add_episode(pop, salarie, jour(1980, 10, 1), jour(1981, 1, 1), EpisodeState::EmploymentPrivate, Cents{1'240'000});
        add_episode(pop, salarie, jour(1981, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
        const PersonId radie = add_person(pop, add_household(pop), jour(1957 + k % 9, 1 + k % 11, 10));
        add_episode(pop, radie, jour(1978 + k % 5, 1, 1), jour(1995, 1, 1), EpisodeState::EmploymentPrivate,
                    Cents{2'000'000});
        add_episode(pop, radie, jour(1995, 1, 1), jour(2005, 1, 1),
                    k % 3 == 0 ? EpisodeState::EmploymentFpActive : EpisodeState::EmploymentFpSedentaire,
                    Cents{2'000'000});
        add_episode(pop, radie, jour(2005, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
        add_filiation(pop, radie, add_person(pop, add_household(pop), jour(1997, 5, 10)));
    }
    // Inaptes et invalides de 55 à 64 ans en 2020, dans chaque situation au dernier jour : sans emploi, en emploi
    // privé ou public ; un sur quatre a douze ans de services publics.
    for (int k = 0; k < 160; ++k) {
        const auto jour = [](int y, int m, unsigned d) { return sys_days{year{y} / month{static_cast<unsigned>(m)} / day{d}}; };
        constexpr std::array kDernier{EpisodeState::SicknessDisability, EpisodeState::EmploymentPrivate,
                                      EpisodeState::Inactivity, EpisodeState::EmploymentFpSedentaire,
                                      EpisodeState::UnemploymentUncompensated};
        const PersonId p = add_person(pop, add_household(pop), jour(1958 + k % 8, 1 + k % 12, 1U + static_cast<unsigned>(k % 28)));
        pop.get_mut<persons::Inaptitude>()[p] = k / 5 % 2 == 0 ? Inaptitude::Inapte : Inaptitude::ExInvalide;
        pop.get_mut<persons::DebutInaptitude>()[p] = Date{jour(2000 + k % 15, 1, 1)};
        const Date services = jour(1983, 1, 1);
        const Date dernier = jour(2012 + k % 7, 1 + k % 12, 1);
        if (k / 10 % 4 == 0) {
            add_episode(pop, p, services, jour(1995, 1, 1), EpisodeState::EmploymentFpSedentaire, Cents{1'900'000});
            add_episode(pop, p, jour(1995, 1, 1), dernier, EpisodeState::EmploymentPrivate, Cents{1'900'000});
        } else {
            add_episode(pop, p, services, dernier, EpisodeState::EmploymentPrivate, Cents{1'900'000});
        }
        const EpisodeState s = kDernier.at(static_cast<std::size_t>(k) % 5);
        add_episode(pop, p, dernier, std::nullopt, s, is_employment(s) ? Cents{1'900'000} : Cents{0});
    }
    // Inaptes encore agents publics, qui ont 62 ans au début de 2027, neuf mois avant l'âge légal. L'inaptitude leur
    // ouvre alors le régime général ; la pension publique ne s'ouvre que pour carrière longue, le 1er juillet : les
    // deux premiers trimestres de l'année planifiée s'ajoutent aux 168 d'avant 2020 (42 ans, commencés trop tôt pour
    // être réalistes), et la loi en demande 170.
    for (int k = 0; k < 12; ++k) {
        const auto jour = [](int y, int m, unsigned d) { return sys_days{year{y} / month{static_cast<unsigned>(m)} / day{d}}; };
        const PersonId p = add_person(pop, add_household(pop), jour(1965, 1 + k % 3, 10));
        pop.get_mut<persons::Inaptitude>()[p] = Inaptitude::Inapte;
        pop.get_mut<persons::DebutInaptitude>()[p] = Date{jour(2010, 1, 1)};
        add_episode(pop, p, jour(1978, 1, 1), jour(1996, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
        add_episode(pop, p, jour(1996, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    }
    return pop;
}

/// La même, rejouée.
inline Population population_avec_agents(rng::Seed seed, std::uint32_t households, const EngineParams& params = {}) {
    auto r = rejouer_droits(PopulationSansDeparts{agents_avant_rejeu(seed, households)}, reference_legislation(),
                            params, seed, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

struct IssueNaive {
    bool ouvert = false;
    Trimestres decote;
    Trimestres surcote;
    bool publique = false;  ///< essai du régime public
    bool carriere_longue = false;  ///< ouvert par cette seule voie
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

    /// Vivant, jamais parti, avec un historique, `age_examen` atteint dans l'année.
    [[nodiscard]] bool candidat(PersonId p, Year annee, std::chrono::years age_examen) const {
        const auto eps = ep_groups_[p];
        return !pop_->get<persons::DeathDate>()[p] && !eps.empty() &&
               !pop_->get<persons::DateDepart>()[p] &&
               add_years(pop_->get<persons::BirthDate>()[p], age_examen) < first_day_of(annee + std::chrono::years{1});
    }
    [[nodiscard]] bool en_emploi_prive(PersonId p) const {
        return pop_->get<episodes::State>()[ep_groups_[p].back()] == EpisodeState::EmploymentPrivate;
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
    /// du régime général. `depart_anticipe` : ce départ se fait pour carrière longue.
    [[nodiscard]] IssueNaive essayer(const legislation::ContexteRg& ctx, PersonId p, Year annee, int m,
                                     std::optional<Date> depart = std::nullopt, bool depart_anticipe = false) const {
        const Date debut = first_day_of(annee);
        const Date d = first_of_month_plus(debut, std::chrono::months{m});
        legislation::LotCarrieresRg carriere{liens_, droits_rg()};
        const bool droit_public = projeter(ctx, p, annee, m, depart, carriere);
        const auto issue = [&](const auto& liq, bool publique) {
            return liq.statut(0) == legislation::StatutLiquidation::Liquidee
                       ? IssueNaive{true, liq.trimestres_decote(0), liq.trimestres_surcote(0), publique}
                       : IssueNaive{false, Trimestres{0}, Trimestres{0}, publique};
        };
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        // Régime général, droit ouvert ou non : avec la carrière et le début d'activité, ou sans eux.
        const auto regime_general = [&](const legislation::FaitsDepart& longue, bool avec_carriere) {
            legislation::LotLiquidationRg liq;
            liq.ouvrir(p, naissance, d, avec_carriere ? carriere.enfants(0) : legislation::MajorationsEnfantsRg{}, longue);
            if (avec_carriere) {
                carriere.verser(0, liq);
            }
            liq.fermer();
            REQUIRE(liq.executer(ctx).has_value());
            return issue(liq, false);
        };
        // L'inaptitude, elle, ne dépend d'aucune des conditions de la carrière longue.
        const legislation::FaitsDepart sans_longue{std::nullopt, std::nullopt, pop_->get<persons::DebutInaptitude>()[p]};
        const bool age_legal = regime_general(sans_longue, false).ouvert;
        const legislation::FaitsDepart longue = carriere_longue(ctx, p, d, depart);
        const auto par_carriere_longue = [&](IssueNaive i, bool sans) {
            i.carriere_longue = i.ouvert && !sans;
            return i;
        };
        if (droit_public && !depart) {
            const auto regime_public = [&](const legislation::FaitsDepart& l) {
                legislation::LotLiquidationFp liq;
                liq.ajouter(carriere, 0, naissance, d, cessation(p, d), l);
                REQUIRE(liq.executer(ctx).has_value());
                return issue(liq, true);
            };
            // En emploi privé, pas de demande à l'âge de la catégorie active : l'âge légal, ou une
            // carrière longue.
            if (!age_legal && en_emploi_prive(p)) {
                IssueNaive i = regime_general(longue, true);
                i.publique = true;
                return par_carriere_longue(i, false);
            }
            return par_carriere_longue(regime_public(longue), regime_public({}).ouvert);
        }
        // Après le départ : une carrière longue l'année même du départ n'ouvre l'effet que si le
        // départ s'est fait ainsi.
        const bool admise = !depart || *depart < debut || depart_anticipe;
        return par_carriere_longue(regime_general(admise ? longue : sans_longue, true), age_legal);
    }

    /// p est invalide et sans emploi, ou inapte et hors de l'emploi public, au 1er janvier : aucun module ne
    /// choisit son départ (EAD-092).
    [[nodiscard]] bool gouverne(PersonId p, Year annee) const {
        const std::optional<Date> debut = pop_->get<persons::DebutInaptitude>()[p];
        const EpisodeState s = pop_->get<episodes::State>()[ep_groups_[p].back()];
        return debut && *debut <= first_day_of(annee) &&
               (!is_employment(s) ||
                (s == EpisodeState::EmploymentPrivate && pop_->get<persons::Inaptitude>()[p] == Inaptitude::Inapte));
    }

    /// Son départ dans `annee` : premier mois où l'inaptitude ouvre le droit depuis le délai tiré, et où tous ses
    /// régimes l'admettent.
    [[nodiscard]] std::optional<Date> depart_gouverne(const legislation::ContexteRg& ctx, PersonId p, Year annee,
                                                      const std::array<double, 5>& parts, rng::Seed seed,
                                                      rng::Replication replication) const {
        int delai = 0;
        if (pop_->get<persons::Inaptitude>()[p] == Inaptitude::Inapte) {
            const rng::StreamKey cle{seed, rng::StreamId::Inaptitude, Year{0}, replication};
            const double u = rng::uniform(cle, p, rng::EventRank{1}, rng::DrawIndex{0});
            const double v = rng::uniform(cle, p, rng::EventRank{1}, rng::DrawIndex{1});
            double cumul = 0.0;
            int classe = 0;
            while (classe < 5 && u >= cumul + parts.at(static_cast<std::size_t>(classe))) {
                cumul += parts.at(static_cast<std::size_t>(classe));
                ++classe;
            }
            delai = classe == 0 ? 0 : classe == 5 ? 60 : 12 * classe + static_cast<int>(12.0 * v);
        }
        for (int m = 0; m < 12; ++m) {
            const Date d = first_of_month_plus(first_day_of(annee), std::chrono::months{m});
            legislation::LotLiquidationRg age;
            age.ouvrir(p, pop_->get<persons::BirthDate>()[p], first_of_month_plus(d, std::chrono::months{-delai}), {},
                       {std::nullopt, std::nullopt, pop_->get<persons::DebutInaptitude>()[p]});
            age.fermer();
            REQUIRE(age.executer(ctx).has_value());
            if (age.statut(0) == legislation::StatutLiquidation::Liquidee && situation_commencee(p, d) &&
                essayer(ctx, p, annee, m).ouvert) {
                return d;
            }
        }
        return std::nullopt;
    }

    /// Retraite progressive au 1er du mois m, à la quotité `q` : elle s'ouvre si le régime général et,
    /// pour qui a deux ans de services, le régime public l'accordent.
    [[nodiscard]] bool retraite_progressive(const legislation::ContexteRg& ctx, PersonId p, Year annee, int m,
                                            Quotite q) const {
        const Date d = first_of_month_plus(first_day_of(annee), std::chrono::months{m});
        legislation::LotCarrieresRg carriere{liens_, droits_rg()};
        const bool droit_public = projeter(ctx, p, annee, m, std::nullopt, carriere);
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        legislation::LotLiquidationRg liq;
        liq.ouvrir(p, naissance, d, carriere.enfants(0), {}, std::nullopt, {.quotite = q, .plancher = std::nullopt});
        carriere.verser(0, liq);
        liq.fermer();
        REQUIRE(liq.executer(ctx).has_value());
        bool ouverte = liq.statut(0) == legislation::StatutLiquidation::Liquidee;
        if (droit_public) {
            legislation::LotLiquidationFp fp;
            fp.ajouter(carriere, 0, naissance, d, cessation(p, d), {}, std::nullopt, q);
            REQUIRE(fp.executer(ctx).has_value());
            ouverte = ouverte && fp.statut(0) == legislation::StatutLiquidation::Liquidee;
        }
        return ouverte;
    }

    /// En emploi à temps plein, et jamais passé par un temps partiel.
    [[nodiscard]] bool a_temps_plein(PersonId p) const {
        const auto eps = ep_groups_[p];
        return is_employment(pop_->get<episodes::State>()[eps.back()]) &&
               std::ranges::all_of(eps, [&](EpisodeId e) { return pop_->get<episodes::Quotite>()[e] == kTempsPlein; });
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

    /// Droit à une pension publique au jour `fin` : 730 jours de services, ou 5 478 pour qui a
    /// quitté son dernier emploi public avant 2011.
    [[nodiscard]] bool droit_public(PersonId p, Year annee, Date fin) const {
        const Date reforme = std::chrono::sys_days{std::chrono::year{2011} / 1 / 1};
        return services(p, annee, fin) >= Jours{cessation(p, fin) < reforme ? 5'478 : 730};
    }

    /// Début d'activité, et trimestres de 2023 comme pour un effet au 1er août : clause de
    /// sauvegarde des nés du 1/9/1961 au 31/12/1963, effet depuis le 1/9/2023.
    [[nodiscard]] legislation::FaitsDepart carriere_longue(const legislation::ContexteRg& ctx, PersonId p,
                                                                   Date d, std::optional<Date> depart) const {
        using namespace std::chrono;
        legislation::FaitsDepart f{pop_->get<persons::DebutActivite>()[p], std::nullopt,
                                   pop_->get<persons::DebutInaptitude>()[p]};
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        if (!f.debut || d < sys_days{2023y / 9 / 1} || naissance < sys_days{1961y / 9 / 1} ||
            naissance > sys_days{1963y / 12 / 31}) {
            return f;
        }
        const EpisodeColumns ep{pop_->get<episodes::Start>(), pop_->get<episodes::End>(),
                                pop_->get<episodes::State>(), pop_->get<episodes::Wage>(), pop_->get<episodes::Quotite>()};
        const auto fenetre = [&](Date fin) {
            const Date debut = sys_days{2023y / 1 / 1};
            return Fenetre{debut, std::max(debut, std::min(fin, depart.value_or(fin)))};
        };
        const auto jusqu_a = [&](Date fin) {
            return bilan(ep, ep_groups_[p], fenetre(fin));
        };
        legislation::LotAcquisitionRg acq;
        acq.commencer(ctx, 2023y);
        acq.ajouter(p, jusqu_a(sys_days{2023y / 7 / 1}), sys_days{2023y / 7 / 1},
                    legislation::mois_avpf(ctx, liens_, p, ep, ep_groups_[p], fenetre(sys_days{2023y / 7 / 1})),
                    legislation::trimestres_invalidite(liens_, p, ep, ep_groups_[p], fenetre(sys_days{2023y / 7 / 1})));
        REQUIRE(acq.executer(ctx).has_value());
        f.annee_2023 = legislation::TrimestresAnnee{acq.trimestres_cotises(0), acq.trimestres_assimiles(0),
                                                     acq.trimestres_avpf(0)};
        if (const BilanAnnuel b = jusqu_a(sys_days{2023y / 8 / 1}); legislation::acquiert_fonction_publique(b)) {
            legislation::LotAcquisitionFp lot;
            lot.commencer(ctx, 2023y);
            lot.ajouter(p, VersantFp::Etat, Taux{0}, b);
            REQUIRE(lot.executer(ctx).has_value());
            // Rétablis au régime général ou non, les services s'ajoutent, dans la limite de quatre.
            f.annee_2023->cotises += lot.services(0).trimestres;
        }
        return f;
    }

private:
    [[nodiscard]] legislation::DroitsRgColumns droits_rg() const {
        return {pop_->get<droits_rg::Year>(), pop_->get<droits_rg::SalairePorteAuCompte>(),
                pop_->get<droits_rg::TrimestresCotises>(), pop_->get<droits_rg::TrimestresAssimiles>(),
                pop_->get<droits_rg::TrimestresAvpf>()};
    }
    /// Carrière de p pour un effet au 1er du mois m de `annee`, seule personne du lot. Rend le droit à
    /// une pension publique.
    bool projeter(const legislation::ContexteRg& ctx, PersonId p, Year annee, int m, std::optional<Date> depart,
                  legislation::LotCarrieresRg& carriere) const {
        const Date debut = first_day_of(annee);
        const Date d = first_of_month_plus(debut, std::chrono::months{m});
        const EpisodeColumns ep{pop_->get<episodes::Start>(), pop_->get<episodes::End>(),
                                pop_->get<episodes::State>(), pop_->get<episodes::Wage>(), pop_->get<episodes::Quotite>()};
        legislation::LotAcquisitionRg acq;
        acq.commencer(ctx, annee);
        // Compte arrêté au 1er janvier, avril, juillet ou octobre.
        Date arret = first_of_month_plus(debut, std::chrono::months{m / 3 * 3});
        if (depart && *depart < arret) {
            arret = std::max(debut, *depart);
        }
        const BilanAnnuel b = bilan(ep, ep_groups_[p], Fenetre{debut, arret});
        if (arret > debut && b.actif()) {
            acq.ajouter(p, b, d, legislation::mois_avpf(ctx, liens_, p, ep, ep_groups_[p], Fenetre{debut, arret}),
                        legislation::trimestres_invalidite(liens_, p, ep, ep_groups_[p], Fenetre{debut, arret}));
        }
        REQUIRE(acq.executer(ctx).has_value());
        carriere.ouvrir(p, d, dr_groups_[p]);
        if (acq.size() == 1) {
            carriere.ligne_rg(annee, acq.salaire_porte_au_compte(0), acq.trimestres_cotises(0),
                              acq.trimestres_assimiles(0), acq.trimestres_avpf(0));
        }
        const Date fin = std::min(d, depart.value_or(d));
        ajouter_services(ctx, p, annee, fin, carriere);
        REQUIRE(carriere.executer(ctx).has_value());
        const bool publique = droit_public(p, annee, fin);
        REQUIRE((carriere.sort_des_services(0) == legislation::SortDesServices::PensionPublique) == publique);
        return publique;
    }
    [[nodiscard]] BilanAnnuel projection(PersonId p, Year annee, Date fin) const {
        const EpisodeColumns ep{pop_->get<episodes::Start>(), pop_->get<episodes::End>(),
                                pop_->get<episodes::State>(), pop_->get<episodes::Wage>(), pop_->get<episodes::Quotite>()};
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
    /// comptent pas pour la catégorie active.
    void ajouter_services(const legislation::ContexteRg& ctx, PersonId p, Year annee, Date fin,
                           legislation::LotCarrieresRg& carriere) const {
        if (services(p, annee, fin) == Jours{0}) {
            return;
        }
        std::optional<Date> recrutement;
        for (const EpisodeId e : ep_groups_[p]) {
            if (!recrutement && emploi_public(pop_->get<episodes::State>()[e])) {
                recrutement = pop_->get<episodes::Start>()[e];
            }
        }
        REQUIRE(recrutement.has_value());
        const auto ligne = [&](Year y, const legislation::ServicesFp& s) {
            carriere.services({*recrutement, fin, cessation(p, fin)}, y, s);
        };
        for (const DroitsFpId r : fp_groups_[p]) {
            ligne(pop_->get<droits_fp::Year>()[r],
                  {pop_->get<droits_fp::Traitement>()[r], pop_->get<droits_fp::JoursSedentaires>()[r],
                   pop_->get<droits_fp::JoursActifs>()[r], pop_->get<droits_fp::Trimestres>()[r],
                   CentiPoints{0}, pop_->get<droits_fp::TraitementTempsPlein>()[r],
                   pop_->get<droits_fp::JoursLiquidables>()[r]});
        }
        if (const BilanAnnuel b = projection(p, annee, fin); legislation::acquiert_fonction_publique(b)) {
            // Le versant ne joue que sur le montant, que ces essais ne lisent pas.
            legislation::LotAcquisitionFp lot;
            lot.commencer(ctx, annee);
            lot.ajouter(p, VersantFp::Etat, Taux{0}, b);
            REQUIRE(lot.executer(ctx).has_value());
            const legislation::ServicesFp s = lot.services(0);
            ligne(annee, {s.traitement, s.sedentaires + s.actifs, Jours{0}, s.trimestres, CentiPoints{0},
                          s.traitement_temps_plein, s.liquidables});
        }
    }

    const Population* pop_;
    GroupIndex<PersonId, EpisodeId> ep_groups_;
    GroupIndex<PersonId, DroitsRgId> dr_groups_;
    GroupIndex<PersonId, DroitsFpId> fp_groups_;
    legislation::FamillesRg liens_;
};

}  // namespace microsim::testing
