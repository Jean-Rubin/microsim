#include "microsim/population/replay.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/legislation/module_rg.hpp"

#include <algorithm>
#include <utility>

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

}  // namespace

std::expected<Population, ReplayError> rejouer_droits(PopulationBeforeReplay&& before,
                                                      const legislation::ContexteRg& reference,
                                                      const DepartureParams& departure, rng::Seed seed,
                                                      rng::Replication replication) {
    Population pop = std::move(before).into_population_for_replay();
    const Year t0 = pop.first_unsimulated_year();

    Year first = t0;
    for (const Date s : pop.get<episodes::Start>()) {
        first = std::min(first, year_of(s));
    }

    const legislation::LegislationRg legislation{reference};
    for (Year y = first; y < t0; y += std::chrono::years{1}) {
        const std::size_t log_before = pop.size<LegislationLog>();
        // Les effets de y, planifiés comme à la fin de y - 1 ; les départs sont déjà des épisodes.
        planifier_effets_rg(
            View<DepartureAccess>{pop},
            YearContext{.year = y - std::chrono::years{1}, .seed = seed, .replication = replication}, reference);
        legislation.run(View<legislation::LegislationRg::access>{pop},
                        YearContext{.year = y, .seed = seed, .replication = replication});
        if (auto f = failures_since(pop, log_before); !f.empty()) {
            return std::unexpected(error_of(std::move(f)));
        }
    }

    // Derniers modules de l'année t0 - 1 : allocataires de T0, puis départs et effets de T0.
    const YearContext derniere{.year = t0 - std::chrono::years{1}, .seed = seed, .replication = replication};
    legislation::AllocationsAspa{reference}.run(View<legislation::AllocationsAspa::access>{pop}, derniere);
    make_departure(departure, reference).run(pop, derniere);
    if (auto f = failures_since(pop, 0); !f.empty()) {
        return std::unexpected(error_of(std::move(f)));
    }
    return pop;
}

}  // namespace microsim
