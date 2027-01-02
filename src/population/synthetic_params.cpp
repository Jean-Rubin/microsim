#include "microsim/population/synthetic_params.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace microsim {

namespace {

using Result = std::expected<void, SyntheticParamsError>;

[[nodiscard]] Result fail(std::string_view field, std::string_view reason) {
    return std::unexpected(SyntheticParamsError{field, reason});
}

[[nodiscard]] bool is_probability(double p) noexcept {
    return p >= 0.0 && p <= 1.0;  // faux pour NaN
}

[[nodiscard]] bool is_weight(double x) noexcept {
    return x >= 0.0 && std::isfinite(x);
}

[[nodiscard]] bool ordered(YearRange r) noexcept {
    return r.min <= r.max;
}

}  // namespace

Result check_params(const SyntheticParams& p, const ValidationBounds& b) {
    using std::chrono::years;

    if (!p.t0.ok() || p.t0 < Year{1900}) {
        return fail("t0", "année hors de [1900, 32767]");
    }

    if (p.max_alive >= b.max_age || p.max_alive <= years{SituationConjugale::kAgeMax}) {
        return fail("max_alive", "doit rester sous ValidationBounds::max_age, au-dessus du dernier âge de la situation");
    }

    // Situation conjugale.
    double adultes = 0.0;
    for (const auto& ages : p.situation.par_sexe) {
        for (std::size_t a = 0; a < ages.size(); ++a) {
            const auto& e = ages[a];
            for (const double x : {e.maries, e.union_libre, e.veufs, e.divorces, e.celibataires}) {
                if (!is_weight(x)) {
                    return fail("situation", "effectif négatif ou non fini");
                }
            }
            if (e.total() <= 0.0) {
                return fail("situation", "âge sans personne");
            }
            adultes += a >= 25 ? e.total() : 0.0;
        }
    }
    if (!(adultes > 0.0)) {
        return fail("situation", "aucun adulte");
    }

    // Unions.
    const auto& u = p.unions;
    if (!is_probability(u.p_same_sex) || !std::ranges::all_of(u.late_share, is_probability) ||
        !std::ranges::all_of(u.past_cohabitation, is_probability)) {
        return fail("unions", "probabilité hors de [0, 1]");
    }
    if (u.max_age_gap < years{1} || u.max_age_gap > years{40}) {
        return fail("unions.max_age_gap", "hors de [1, 40]");
    }
    if (!(std::abs(u.age_gap_mean) <= static_cast<double>(u.max_age_gap.count())) || !(u.age_gap_sd > 0.0) ||
        !std::isfinite(u.age_gap_sd)) {
        return fail("unions.age_gap", "moyenne hors des bornes, ou écart type nul, négatif ou non fini");
    }
    if (u.generations[0] >= u.generations[1] || u.marriage_delay_years[0] >= u.marriage_delay_years[1]) {
        return fail("unions", "générations ou années non croissantes");
    }
    for (const double x : {u.start_age[0], u.start_age[1], u.start_age_sd, u.unmarried_duration,
                           u.separation_duration, u.separation_before_1975}) {
        if (!(x > 0.0) || !std::isfinite(x)) {
            return fail("unions", "âge, durée ou poids nul, négatif ou non fini");
        }
    }
    if (!is_weight(u.max_marriage_delay)) {
        return fail("unions.max_marriage_delay", "négatif ou non fini");
    }

    // Fécondité passée.
    for (std::size_t k = 0; k < p.past_fertility.generations.size(); ++k) {
        if (!is_weight(p.past_fertility.multiplier[k]) ||
            (k > 0 && p.past_fertility.generations[k] <= p.past_fertility.generations[k - 1])) {
            return fail("past_fertility", "générations non croissantes, ou multiplicateur négatif ou non fini");
        }
    }

    // Arrivées tardives.
    for (const double x : p.arrivees.part) {
        if (!is_probability(x)) {
            return fail("arrivees.part", "probabilité hors de [0, 1]");
        }
    }
    if (!ordered(p.arrivees.age) || p.arrivees.age.min < years{0}) {
        return fail("arrivees.age", "bornes non ordonnées ou négatives");
    }

    // Cas limites.
    const auto& e = p.edge;
    for (const double x : {e.birth_feb29, e.birth_jan1, e.union_at_min_age, e.parent_gap_min, e.parent_gap_max,
                           e.repartner_same_day, e.birth_on_union_start, e.birth_on_partner_death}) {
        if (!is_probability(x)) {
            return fail("edge", "probabilité hors de [0, 1]");
        }
    }

    if (std::uint64_t{p.households} * kMaxPersonsPerUnit >= std::numeric_limits<std::uint32_t>::max()) {
        return fail("households", "trop de personnes pour des identifiants sur 32 bits");
    }
    return {};
}

}  // namespace microsim
