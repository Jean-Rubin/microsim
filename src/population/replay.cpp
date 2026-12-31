#include "microsim/population/replay.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/emploi_retraite.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/legislation/module_rg.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace microsim {

namespace {

/// Lignes du journal ajoutées depuis `from` : vide si l'année s'est bien passée.
std::vector<ReplayFailure> failures_since(const Population& pop, std::size_t from) {
    std::vector<ReplayFailure> out;
    const auto& log = pop.table<LegislationLog>();
    for (std::size_t r = from; r < log.size(); ++r) {
        const LegislationLogId id{static_cast<LegislationLogId::rep>(r)};
        out.push_back({log.get<legislation_log::Year>()[id], log.get<legislation_log::Person>()[id],
                       log.get<legislation_log::Call>()[id], log.get<legislation_log::Error>()[id]});
    }
    return out;
}

ReplayError error_of(std::vector<ReplayFailure> failures) {
    const bool too_early = std::ranges::all_of(failures, [](const ReplayFailure& f) {
        return (f.call == LegislationCall::Liquidation || f.call == LegislationCall::LiquidationFp) &&
               f.error == legislation::LegislationError::DroitNonOuvert;
    });
    return ReplayError{too_early ? ReplayErrorKind::RetraiteAvantOuverture : ReplayErrorKind::Legislation,
                       std::move(failures)};
}

constexpr std::chrono::years kUnAn{1};

/// Départs passés d'une population qui n'en a pas. Les épisodes de la population sont retirés, puis
/// rendus année par année, amputés de ce qui suit le départ : au moment de tirer les départs de
/// l'année y, la table contient les épisodes commencés avant y + 1, comme dans la simulation à la fin
/// de y, et la liquidation d'essai voit la carrière que la vraie liquidation verra.
class DepartsPasses {
public:
    DepartsPasses(Population& pop, const EngineParams& params, const legislation::ContexteRg& reference,
                  rng::Seed seed, rng::Replication replication)
        : pop_{&pop},
          params_{&params},
          reference_{&reference},
          seed_{seed},
          replication_{replication},
          carrieres_{std::exchange(pop.table<Episodes>(), {})},
          ordre_(carrieres_.size()),
          ouvert_(pop.size<Persons>()),
          dernier_emploi_(pop.size<Persons>()) {
        // Par année de début ; dans l'année, l'ordre de la table, donc des dates pour chacun.
        std::iota(ordre_.begin(), ordre_.end(), EpisodeId::rep{0});
        const auto debut = carrieres_.get<episodes::Start>();
        std::ranges::stable_sort(ordre_, {}, [&](EpisodeId::rep e) { return year_of(debut[EpisodeId{e}]); });
        pop.table<Episodes>().reserve(carrieres_.size());
    }
    DepartsPasses(const DepartsPasses&) = delete;
    DepartsPasses& operator=(const DepartsPasses&) = delete;

    /// Épisodes, départs et emplois de retraité de l'année y ; dates d'effet au régime général.
    void jouer(Year y) {
        const std::size_t avant = pop_->size<Episodes>();
        const std::size_t premier = suivant_;
        ajouter(y, [](PersonId, Date) { return true; });
        planifier_departs_passes(View<DepartureAccess>{*pop_},
                                 YearContext{.year = y - kUnAn, .seed = seed_, .replication = replication_},
                                 params_->departure, *reference_);
        const std::vector<PersonId> partants = ecrire_departs();
        if (!partants.empty()) {
            // La fin de la table est refaite sans les épisodes commencés après le départ.
            pop_->table<Episodes>().truncate(avant);
            suivant_ = premier;
            const auto depart = pop_->get<persons::DateDepart>();
            ajouter(y, [&](PersonId p, Date debut) { return !depart[p] || debut < *depart[p]; });
            ouvrir_retraites(partants);
        }
        if (y >= params_->departure.passes.emploi_de_retraite_depuis) {
            emplois_de_retraite(y);
        }
    }

    /// Une fois toutes les années jouées : les épisodes d'une personne redeviennent contigus, dans
    /// l'ordre des dates.
    void regrouper() {
        const auto table = std::exchange(pop_->table<Episodes>(), {});
        const auto person = table.get<episodes::Person>();
        std::vector<EpisodeId::rep> ordre(table.size());
        std::iota(ordre.begin(), ordre.end(), EpisodeId::rep{0});
        std::ranges::stable_sort(ordre, {}, [&](EpisodeId::rep e) { return person[EpisodeId{e}]; });
        pop_->table<Episodes>().reserve(table.size());
        for (const EpisodeId::rep e : ordre) {
            copier(table, EpisodeId{e});
        }
    }

private:
    using TableEpisodes = Population::table_type<Episodes>;

    EpisodeId copier(const TableEpisodes& de, EpisodeId e) {
        return pop_->table<Episodes>().append(
            Field<episodes::Person>{de.get<episodes::Person>()[e]}, Field<episodes::Start>{de.get<episodes::Start>()[e]},
            Field<episodes::End>{de.get<episodes::End>()[e]}, Field<episodes::State>{de.get<episodes::State>()[e]},
            Field<episodes::Wage>{de.get<episodes::Wage>()[e]}, Field<episodes::Quotite>{de.get<episodes::Quotite>()[e]});
    }

    /// Rend les épisodes commencés en y que `garder(personne, début)` accepte, sauf ceux des
    /// personnes parties avant y.
    template <class Garder>
    void ajouter(Year y, Garder&& garder) {
        const auto personne = carrieres_.get<episodes::Person>();
        const auto debut = carrieres_.get<episodes::Start>();
        const auto depart = pop_->get<persons::DateDepart>();
        const Date jan1 = first_day_of(y);
        for (; suivant_ < ordre_.size(); ++suivant_) {
            const EpisodeId e{ordre_[suivant_]};
            if (year_of(debut[e]) != y) {
                break;
            }
            const PersonId p = personne[e];
            if ((!depart[p] || *depart[p] >= jan1) && garder(p, debut[e])) {
                copier(carrieres_, e);
            }
        }
    }

    /// DateDepart des départs planifiés. Les partants, dans l'ordre des identifiants.
    std::vector<PersonId> ecrire_departs() {
        const auto planned = pop_->get<persons::PlannedRetirement>();
        const auto depart = pop_->get_mut<persons::DateDepart>();
        std::vector<PersonId> partants;
        for (const PersonId p : pop_->table<Persons>().row_ids()) {
            if (planned[p]) {
                depart[p] = planned[p];
                partants.push_back(p);
            }
        }
        return partants;
    }

    /// Clôt l'épisode en cours de chaque partant au jour du départ, et ouvre l'épisode Retirement
    /// jusqu'à son décès, s'il est connu.
    void ouvrir_retraites(const std::vector<PersonId>& partants) {
        reperer_derniers_episodes();
        for (const PersonId p : partants) {
            const Date d = *pop_->get<persons::DateDepart>()[p];
            pop_->get_mut<episodes::End>()[ouvert_[p.value()]] = d;
            pop_->table<Episodes>().append(
                Field<episodes::Person>{p}, Field<episodes::Start>{d},
                Field<episodes::End>{pop_->get<persons::DeathDate>()[p]},
                Field<episodes::State>{EpisodeState::Retirement}, Field<episodes::Wage>{Cents{0}},
                Field<episodes::Quotite>{kTempsPlein});
        }
    }

    /// Dernier épisode de chacun, et dernier emploi d'avant le départ, à temps plein comme tout
    /// emploi du générateur : ceux de Transitions.
    void reperer_derniers_episodes() {
        std::ranges::fill(dernier_emploi_, EpisodeId{});
        const auto personne = pop_->get<episodes::Person>();
        const auto debut = pop_->get<episodes::Start>();
        const auto etat = pop_->get<episodes::State>();
        const auto depart = pop_->get<persons::DateDepart>();
        for (const EpisodeId e : pop_->table<Episodes>().row_ids()) {
            const PersonId p = personne[e];
            ouvert_[p.value()] = e;
            if (is_employment(etat[e]) && (!depart[p] || debut[e] < *depart[p])) {
                dernier_emploi_[p.value()] = e;
            }
        }
    }

    /// Reprises et arrêts d'emploi des retraités pendant l'année y.
    void emplois_de_retraite(Year y) {
        reperer_derniers_episodes();
        const Date jan1 = first_day_of(y);
        const Date suivant = first_day_of(y + kUnAn);
        const auto depart = pop_->get<persons::DateDepart>();
        const auto deces = pop_->get<persons::DeathDate>();
        const auto etat = pop_->get<episodes::State>();
        std::vector<RetraiteExpose> exposes;
        for (const PersonId p : pop_->table<Persons>().row_ids()) {
            const std::optional<Date>& d = depart[p];
            if (!d || !dernier_emploi_[p.value()].is_valid()) {
                continue;
            }
            const EpisodeId ouvert = ouvert_[p.value()];
            exposes.push_back({.person = p,
                               .depart = *d,
                               .debut = std::max(*d, jan1),
                               .fin = suivant,
                               .deces = deces[p],
                               .en_emploi = is_employment(etat[ouvert]),
                               .ouvert = ouvert,
                               .dernier_emploi = dernier_emploi_[p.value()]});
        }
        simuler_emploi_des_retraites(
            View<Transitions::access>{*pop_}, params_->cumul_emploi,
            rng::StreamKey{seed_, rng::StreamId::CumulEmploi, y, replication_}, exposes);
    }

    Population* pop_;
    const EngineParams* params_;
    const legislation::ContexteRg* reference_;
    rng::Seed seed_;
    rng::Replication replication_;
    TableEpisodes carrieres_;              // telles que le générateur les a tirées
    std::vector<EpisodeId::rep> ordre_;    // lignes de carrieres_, par année de début
    std::size_t suivant_ = 0;              // première ligne d'ordre_ pas encore rendue
    std::vector<EpisodeId> ouvert_;        // par personne : dernier épisode
    std::vector<EpisodeId> dernier_emploi_;  // par personne : dernier emploi d'avant le départ
};

/// Années d'avant T0, corps commun des deux rejeux. `effets(y)` date les effets de l'année y au régime
/// général ; `fini()` est appelée une fois le passé joué.
template <class Effets, class Fini>
std::expected<PopulationPasseRejoue, ReplayError> rejouer_annees(Population pop, Year first,
                                                                 const legislation::ContexteRg& reference,
                                                                 rng::Seed seed, rng::Replication replication,
                                                                 Effets&& effets, Fini&& fini) {
    const Year t0 = pop.first_unsimulated_year();
    const legislation::LegislationRg legislation{reference};
    for (Year y = first; y < t0; y += kUnAn) {
        const std::size_t log_before = pop.size<LegislationLog>();
        effets(pop, y);
        legislation.run(View<legislation::LegislationRg::access>{pop},
                        YearContext{.year = y, .seed = seed, .replication = replication});
        if (auto f = failures_since(pop, log_before); !f.empty()) {
            return std::unexpected(error_of(std::move(f)));
        }
    }
    fini();
    return PopulationPasseRejoue{std::move(pop)};
}

/// Année du premier épisode, ou T0 s'il n'y en a pas.
Year premiere_annee(const Population& pop) {
    Year first = pop.first_unsimulated_year();
    for (const Date s : pop.get<episodes::Start>()) {
        first = std::min(first, year_of(s));
    }
    return first;
}

}  // namespace

std::expected<PopulationPasseRejoue, ReplayError> rejouer_passe(PopulationSansDeparts&& before,
                                                                const legislation::ContexteRg& reference,
                                                                const EngineParams& params, rng::Seed seed,
                                                                rng::Replication replication) {
    Population pop = std::move(before).into_population_for_replay();
    const Year first = premiere_annee(pop);
    std::optional<DepartsPasses> departs;
    return rejouer_annees(
        std::move(pop), first, reference, seed, replication,
        [&](Population& q, Year y) {
            if (!departs) {
                departs.emplace(q, params, reference, seed, replication);
            }
            departs->jouer(y);
        },
        [&] {
            if (departs) {
                departs->regrouper();
            }
        });
}

std::expected<Population, ReplayError> ouvrir_t0(PopulationPasseRejoue&& passe, const legislation::ContexteRg& reference,
                                                 const DepartureParams& departure, rng::Seed seed,
                                                 rng::Replication replication) {
    Population pop = std::move(passe).into_population();
    // Derniers modules de l'année t0 - 1 : allocataires de T0, puis départs et effets de T0.
    const YearContext derniere{
        .year = pop.first_unsimulated_year() - kUnAn, .seed = seed, .replication = replication};
    legislation::AllocationsAspa{reference}.run(View<legislation::AllocationsAspa::access>{pop}, derniere);
    make_departure(departure, reference).run(pop, derniere);
    if (auto f = failures_since(pop, 0); !f.empty()) {
        return std::unexpected(error_of(std::move(f)));
    }
    return pop;
}

std::expected<Population, ReplayError> rejouer_droits(PopulationBeforeReplay&& before,
                                                      const legislation::ContexteRg& reference,
                                                      const DepartureParams& departure, rng::Seed seed,
                                                      rng::Replication replication) {
    Population pop = std::move(before).into_population_for_replay();
    const Year first = premiere_annee(pop);
    // Les départs sont déjà des épisodes : restent les effets de y, planifiés comme à la fin de y - 1.
    auto passe = rejouer_annees(
        std::move(pop), first, reference, seed, replication,
        [&](Population& q, Year y) {
            planifier_effets_rg(View<DepartureAccess>{q},
                                YearContext{.year = y - kUnAn, .seed = seed, .replication = replication}, reference);
        },
        [] {});
    if (!passe) {
        return std::unexpected(std::move(passe.error()));
    }
    return ouvrir_t0(std::move(*passe), reference, departure, seed, replication);
}

std::expected<Population, ReplayError> rejouer_droits(PopulationSansDeparts&& before,
                                                      const legislation::ContexteRg& reference,
                                                      const EngineParams& params, rng::Seed seed,
                                                      rng::Replication replication) {
    auto passe = rejouer_passe(std::move(before), reference, params, seed, replication);
    if (!passe) {
        return std::unexpected(std::move(passe.error()));
    }
    return ouvrir_t0(std::move(*passe), reference, params.departure, seed, replication);
}

}  // namespace microsim
