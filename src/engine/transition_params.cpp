#include "microsim/engine/transition_params.hpp"

#include <cmath>

namespace microsim {

namespace {

using Result = std::expected<void, EngineParamsError>;

[[nodiscard]] Result fail(std::string_view field, std::string_view reason) {
    return std::unexpected(EngineParamsError{field, reason});
}

[[nodiscard]] bool is_probability(double p) noexcept {
    return p >= 0.0 && p <= 1.0;  // faux pour NaN
}

[[nodiscard]] bool is_rate(double r) noexcept {
    return r >= 0.0 && std::isfinite(r);
}

}  // namespace

Result check_params(const EngineParams& p, const ValidationBounds& b) {
    using std::chrono::days;
    using std::chrono::years;

    if (p.history_start_age < years{0}) {
        return fail("history_start_age", "négatif");
    }

    // Mortalité.
    const auto& m = p.mortality;
    for (const double a : m.gompertz_a) {
        if (!is_rate(a)) {
            return fail("mortality.gompertz_a", "négatif ou non fini");
        }
    }
    if (!is_rate(m.gompertz_b)) {
        return fail("mortality.gompertz_b", "négatif ou non fini");
    }
    if (m.omega <= years{0} || m.omega > b.max_age) {
        return fail("mortality.omega", "hors de ]0, ValidationBounds::max_age]");
    }

    // Marché du travail.
    const auto& l = p.labour;
    for (std::size_t i = 0; i < kCareerStateCount; ++i) {
        const bool from_employment = is_employment(career_state(i));
        for (std::size_t j = 0; j < kCareerStateCount; ++j) {
            if (!is_rate(l.annual_rates[i][j]) || !is_rate(l.after_threshold[i][j])) {
                return fail("labour.annual_rates", "risque ou multiplicateur négatif ou non fini");
            }
        }
        if (!from_employment && l.annual_rates[i][i] != 0.0) {
            return fail("labour.annual_rates", "changement d'épisode sans changement d'état hors emploi");
        }
        if (!from_employment && l.annual_rates[i][career_index(EpisodeState::UnemploymentCompensated)] != 0.0) {
            return fail("labour.annual_rates", "chômage indemnisé hors sortie d'emploi");
        }
        if (l.duration_threshold[i] < days{0}) {
            return fail("labour.duration_threshold", "négatif");
        }
    }
    for (std::size_t k = 0; k < l.age_cuts.size(); ++k) {
        if (k > 0 && l.age_cuts[k] < l.age_cuts[k - 1]) {
            return fail("labour.age_cuts", "non croissants");
        }
    }
    for (const double x : l.age_multiplier) {
        if (!is_rate(x)) {
            return fail("labour.age_multiplier", "négatif ou non fini");
        }
    }
    for (const CentsRange& w : l.annual_wage) {
        if (w.min < Cents{0} || w.min > w.max) {
            return fail("labour.annual_wage", "bornes non ordonnées ou négatives");
        }
    }

    // Fécondité.
    const auto& f = p.fertility;
    if (f.ages.min > f.ages.max || f.ages.min < b.min_parent_gap || f.ages.max > b.max_parent_gap) {
        return fail("fertility.ages", "hors des bornes d'écart d'âge parent-enfant");
    }
    if (!is_rate(f.annual_rate)) {
        return fail("fertility.annual_rate", "négatif ou non fini");
    }
    if (f.min_gap < days{183}) {
        return fail("fertility.min_gap", "moins de 183 jours (plus de deux accouchements par an)");
    }
    if (!is_probability(f.p_twins) || !is_probability(f.p_female)) {
        return fail("fertility", "probabilité hors de [0, 1]");
    }
    double total = 0.0;
    for (const double w : f.diploma_weights) {
        if (!(w >= 0.0) || !std::isfinite(w)) {
            return fail("fertility.diploma_weights", "poids négatif ou non fini");
        }
        total += w;
    }
    if (total <= 0.0) {
        return fail("fertility.diploma_weights", "somme nulle");
    }
    return {};
}

}  // namespace microsim
