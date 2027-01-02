#pragma once

// Pilote de simulation : enchaîne les années de la boucle annuelle (SPEC.md § 2).
//
// Pour chaque année t, de first_unsimulated_year() à last_year inclus :
// exécution de toutes les étapes du registre, passage de la date d'observation
// au 1er janvier t+1, puis, si demandé, validate (SPEC.md § 12 : après chaque
// année dans les builds de débogage, par défaut). Pas d'exception : une
// violation arrête la simulation et renvoie l'année et les violations.
//
// Alignement (engine/alignment.hpp) : une cellule impossible à caler est toujours
// plafonnée et signalée dans le journal AlignmentLog. En mode strict
// (AlignmentCheck::Fail), elle arrête aussi la simulation : l'erreur donne
// l'année et les lignes du journal en cause.
//
// Législation (tâche 9) : toute ligne nouvelle du journal LegislationLog arrête
// la simulation (pas de mode « signalement »). Avec validate, la cohérence des
// droits (validate_droits) est contrôlée aussi ; avec un contexte d'audit, les
// valeurs des droits et des pensions de l'année sont recalculées
// (legislation/audit.hpp, portée Year(t)).
//
// Le pilote ne prend qu'une Population : une PopulationBeforeReplay (droits non
// rejoués) ne peut pas être simulée.

#include "microsim/engine/hazard_scales.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>
#include <vector>

namespace microsim {

enum class ValidateEachYear : std::uint8_t { No, Yes };

/// Conduite face à une cellule d'alignement impossible (NoExposure, CappedHigh,
/// CappedLow) : la signaler dans le journal seulement, ou arrêter la simulation.
enum class AlignmentCheck : std::uint8_t { Report, Fail };

/// Statut d'une cellule qui n'a pas pu être calée (à un jumeau près).
[[nodiscard]] constexpr bool is_alignment_failure(AlignmentStatus s) noexcept {
    switch (s) {
        case AlignmentStatus::Aligned:
        case AlignmentStatus::AlignedOffByJump:
            return false;
        case AlignmentStatus::NoExposure:
        case AlignmentStatus::CappedHigh:
        case AlignmentStatus::CappedLow:
            return true;
    }
    return true;
}

#ifdef NDEBUG
inline constexpr ValidateEachYear kValidateEachYearByDefault = ValidateEachYear::No;
#else
inline constexpr ValidateEachYear kValidateEachYearByDefault = ValidateEachYear::Yes;
#endif

struct SimulationOptions {
    rng::Seed seed;
    Year last_year;  // dernière année simulée, incluse
    const HazardScales* scales = &kUnitScales;  // jamais nul
    ValidateEachYear validate = kValidateEachYearByDefault;
    ValidationBounds bounds{};
    AlignmentCheck alignment_check = AlignmentCheck::Report;
    /// Contexte du recalcul des droits de l'année (audit) ; nul : pas d'audit.
    const legislation::ContexteRg* audit = nullptr;
    /// Réplication (rng/philox.hpp) : 0 par défaut.
    rng::Replication replication{0};
};

/// Année qui a échoué : violations d'invariants, (mode strict) cellules
/// d'alignement impossibles, échecs législatifs (lignes des journaux), ou écarts
/// de l'audit.
struct YearFailure {
    Year year;
    std::vector<Violation> violations;
    std::vector<AlignmentLogId> alignment = {};
    std::vector<LegislationLogId> legislation = {};
    std::vector<legislation::AuditFinding> audit = {};
};

template <class S, class Modules>
[[nodiscard]] std::expected<void, YearFailure> simulate(Population& pop,
                                                        const Scheduler<S, Population, Modules>& scheduler,
                                                        const SimulationOptions& options) {
    while (pop.first_unsimulated_year() <= options.last_year) {
        const Year year = pop.first_unsimulated_year();
        const std::size_t log_before = pop.size<AlignmentLog>();
        const std::size_t legislation_before = pop.size<LegislationLog>();
        scheduler.run_year(pop, YearContext{year, options.seed, options.scales, options.replication});
        pop.advance_year();
        if (pop.size<LegislationLog>() > legislation_before) {
            std::vector<LegislationLogId> failed;
            for (std::size_t r = legislation_before; r < pop.size<LegislationLog>(); ++r) {
                failed.push_back(LegislationLogId{static_cast<LegislationLogId::rep>(r)});
            }
            return std::unexpected(YearFailure{.year = year, .violations = {}, .legislation = std::move(failed)});
        }
        if (options.alignment_check == AlignmentCheck::Fail) {
            std::vector<AlignmentLogId> failed;
            const auto status = pop.get<alignment_log::Status>();
            for (std::size_t r = log_before; r < pop.size<AlignmentLog>(); ++r) {
                const AlignmentLogId id{static_cast<AlignmentLogId::rep>(r)};
                if (is_alignment_failure(status[id])) {
                    failed.push_back(id);
                }
            }
            if (!failed.empty()) {
                return std::unexpected(YearFailure{year, {}, std::move(failed)});
            }
        }
        if (options.validate == ValidateEachYear::Yes) {
            std::vector<Violation> violations = validate(pop, options.bounds);
            std::vector<Violation> droits = validate_droits(pop);
            violations.insert(violations.end(), droits.begin(), droits.end());
            if (!violations.empty()) {
                return std::unexpected(YearFailure{year, std::move(violations)});
            }
        }
        if (options.audit != nullptr) {
            std::vector<legislation::AuditFinding> findings =
                legislation::audit_legislation(pop, *options.audit, legislation::AuditScope::only(year),
                                               legislation::CleNonRecours{options.seed, options.replication});
            if (!findings.empty()) {
                return std::unexpected(YearFailure{.year = year, .violations = {}, .audit = std::move(findings)});
            }
        }
    }
    return {};
}

}  // namespace microsim
