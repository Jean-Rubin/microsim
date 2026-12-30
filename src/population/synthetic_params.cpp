#include "microsim/population/synthetic_params.hpp"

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

template <std::size_t N>
[[nodiscard]] bool valid_weights(const std::array<double, N>& w) noexcept {
    double total = 0.0;
    for (const double x : w) {
        if (!(x >= 0.0) || !std::isfinite(x)) {
            return false;
        }
        total += x;
    }
    return total > 0.0;
}

[[nodiscard]] bool ordered(DayRange r) noexcept {
    return r.min <= r.max;
}
[[nodiscard]] bool ordered(YearRange r) noexcept {
    return r.min <= r.max;
}

}  // namespace

std::uint32_t max_persons_per_unit(const SyntheticParams& params) noexcept {
    const auto& u = params.unions;
    const auto& c = params.children;
    const auto per_union = static_cast<std::uint64_t>(c.per_union_weights.size() - 1);
    const auto outside = static_cast<std::uint64_t>(c.outside_union_weights.size() - 1);
    // Référent, un conjoint par union, enfants (chacun peut avoir un jumeau).
    const std::uint64_t n = 1U + std::uint64_t{u.max_unions} + 2U * (std::uint64_t{u.max_unions} * per_union + outside);
    return n > std::numeric_limits<std::uint32_t>::max() ? std::numeric_limits<std::uint32_t>::max()
                                                          : static_cast<std::uint32_t>(n);
}

Result check_params(const SyntheticParams& p, const ValidationBounds& b) {
    using std::chrono::days;
    using std::chrono::years;

    if (!p.t0.ok() || p.t0 < Year{1900}) {
        return fail("t0", "année hors de [1900, 32767]");
    }

    // Âges.
    if (!ordered(p.ages.reference) || p.ages.reference.min < years{0}) {
        return fail("ages.reference", "bornes non ordonnées ou négatives");
    }
    if (p.ages.reference.min < b.min_union_age) {
        return fail("ages.reference", "référent mineur à T0");
    }
    if (p.ages.reference.max > p.ages.max_alive) {
        return fail("ages.max_alive", "inférieur à l'âge maximal du référent");
    }
    if (p.ages.max_alive >= b.max_age) {
        return fail("ages.max_alive", "doit rester sous ValidationBounds::max_age");
    }

    // Unions.
    const auto& u = p.unions;
    for (const double x : {u.p_first, u.p_repartner, u.p_widowhood, u.p_same_sex, u.p_married}) {
        if (!is_probability(x)) {
            return fail("unions", "probabilité hors de [0, 1]");
        }
    }
    if (u.max_unions > 16) {
        return fail("unions.max_unions", "plus de 16 unions");
    }
    if (!ordered(u.first_union_age) || u.first_union_age.min < b.min_union_age) {
        return fail("unions.first_union_age", "bornes non ordonnées ou sous l'âge minimal d'union");
    }
    if (!ordered(u.gap_between) || u.gap_between.min < days{0}) {
        return fail("unions.gap_between", "bornes non ordonnées ou négatives");
    }
    if (!ordered(u.duration) || u.duration.min < days{1}) {
        return fail("unions.duration", "bornes non ordonnées ou durée nulle");
    }
    if (!ordered(u.partner_birth_offset)) {
        return fail("unions.partner_birth_offset", "bornes non ordonnées");
    }
    if (!ordered(u.marriage_delay) || u.marriage_delay.min < days{0}) {
        return fail("unions.marriage_delay", "bornes non ordonnées ou négatives");
    }

    // Enfants.
    const auto& c = p.children;
    for (const double x : {c.p_twins, c.p_death, c.p_raised_by_ex}) {
        if (!is_probability(x)) {
            return fail("children", "probabilité hors de [0, 1]");
        }
    }
    if (!valid_weights(c.per_union_weights) || !valid_weights(c.outside_union_weights)) {
        return fail("children", "poids négatifs ou de somme nulle");
    }
    if (!ordered(c.parent_age) || c.parent_age.min < b.min_parent_gap || c.parent_age.max > b.max_parent_gap) {
        return fail("children.parent_age", "hors des bornes d'écart d'âge parent-enfant");
    }
    if (!ordered(c.leave_home_age) || c.leave_home_age.min < b.min_union_age) {
        return fail("children.leave_home_age", "bornes non ordonnées ou avant la majorité");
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
    for (const double x : {e.birth_feb29, e.birth_jan1, e.union_at_min_age, e.partner_at_min_age, e.parent_gap_min,
                           e.parent_gap_max, e.repartner_same_day, e.birth_on_union_start, e.birth_on_partner_death}) {
        if (!is_probability(x)) {
            return fail("edge", "probabilité hors de [0, 1]");
        }
    }

    // Compteur Philox : personne locale sur 8 bits ; identifiants sur 32 bits.
    const std::uint32_t per_unit = max_persons_per_unit(p);
    if (per_unit > 0xFFU) {
        return fail("unions.max_unions", "plus de 255 personnes par foyer (champ personne du compteur)");
    }
    if (std::uint64_t{p.households} * per_unit >= std::numeric_limits<std::uint32_t>::max()) {
        return fail("households", "trop de personnes pour des identifiants sur 32 bits");
    }
    return {};
}

}  // namespace microsim
