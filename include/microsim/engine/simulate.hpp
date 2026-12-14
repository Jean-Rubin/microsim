#pragma once

// Pilote de simulation : enchaîne les années de la boucle annuelle (SPEC.md § 2).
//
// Pour chaque année t, de first_unsimulated_year() à last_year inclus :
// exécution de toutes les étapes du registre, passage de la date d'observation
// au 1er janvier t+1, puis, si demandé, validate (SPEC.md § 12 : après chaque
// année dans les builds de débogage, par défaut). Pas d'exception : une
// violation arrête la simulation et renvoie l'année et les violations.
//
// Le pilote ne prend qu'une Population : une PopulationBeforeReplay (droits non
// rejoués) ne peut pas être simulée.

#include "microsim/engine/hazard_scales.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <expected>
#include <utility>
#include <vector>

namespace microsim {

enum class ValidateEachYear : std::uint8_t { No, Yes };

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
};

/// Année dont le bilan viole des invariants, et ces violations.
struct YearFailure {
    Year year;
    std::vector<Violation> violations;
};

template <class S, class Modules>
[[nodiscard]] std::expected<void, YearFailure> simulate(Population& pop,
                                                        const Scheduler<S, Population, Modules>& scheduler,
                                                        const SimulationOptions& options) {
    while (pop.first_unsimulated_year() <= options.last_year) {
        const Year year = pop.first_unsimulated_year();
        scheduler.run_year(pop, YearContext{year, options.seed, options.scales});
        pop.advance_year();
        if (options.validate == ValidateEachYear::Yes) {
            std::vector<Violation> violations = validate(pop, options.bounds);
            if (!violations.empty()) {
                return std::unexpected(YearFailure{year, std::move(violations)});
            }
        }
    }
    return {};
}

}  // namespace microsim
