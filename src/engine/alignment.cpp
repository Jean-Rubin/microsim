#include "microsim/engine/alignment.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <tuple>

namespace microsim {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

[[nodiscard]] bool by_band(const TargetBand& a, const TargetBand& b) noexcept {
    return std::tuple{static_cast<int>(a.year), a.event, a.sex, a.age_min} <
           std::tuple{static_cast<int>(b.year), b.event, b.sex, b.age_min};
}

}  // namespace

std::optional<std::string_view> check_alignment(const AlignmentParams& p) {
    const ThetaBounds& b = p.theta;
    if (!(b.min > 0.0) || !(b.min <= 1.0) || !(b.max >= 1.0) || !std::isfinite(b.max)) {
        return "theta : il faut 0 < min <= 1 <= max < ∞";
    }
    for (const TargetBand& t : p.targets) {
        if (t.age_min < 0 || t.age_max > kMaxAlignmentAge || t.age_min > t.age_max) {
            return "targets : âges hors de [0, 120] ou inversés";
        }
        if (t.event != DemographicEvent::Death && t.event != DemographicEvent::Birth) {
            return "targets : événement inconnu";
        }
        if (t.event == DemographicEvent::Birth && t.sex != Sex::Female) {
            return "targets : naissances par âge de la mère seulement (sexe féminin)";
        }
        if (const Count* c = std::get_if<Count>(&t.value); c != nullptr && *c < Count{0}) {
            return "targets : compte négatif";
        }
        if (const TargetRate* r = std::get_if<TargetRate>(&t.value);
            r != nullptr && !(r->per_head >= 0.0 && std::isfinite(r->per_head))) {
            return "targets : taux négatif ou non fini";
        }
    }
    std::vector<TargetBand> sorted = p.targets;
    std::ranges::sort(sorted, by_band);
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        const TargetBand& a = sorted[i - 1];
        const TargetBand& c = sorted[i];
        if (a.year == c.year && a.event == c.event && a.sex == c.sex && c.age_min <= a.age_max) {
            return "targets : bandes qui se chevauchent";
        }
    }
    return std::nullopt;
}

YearTargets::YearTargets(const AlignmentParams& params, Year year, DemographicEvent event)
    : bounds_{params.theta} {
    index_.fill(kNoBand);
    for (const TargetBand& t : params.targets) {
        if (t.year == year && t.event == event) {
            bands_.push_back(t);
        }
    }
    std::ranges::sort(bands_, by_band);
    for (std::size_t k = 0; k < bands_.size(); ++k) {
        for (int a = bands_[k].age_min; a <= bands_[k].age_max; ++a) {
            index_[slot(bands_[k].sex, a)] = static_cast<std::uint32_t>(k);
        }
    }
}

std::vector<Count> round_targets(const YearTargets& targets, std::span<const Count> exposed) {
    const std::span<const TargetBand> bands = targets.bands();
    assert(exposed.size() == bands.size());
    std::vector<Count> out(bands.size(), Count{0});
    // Suite équirépartie à deux dimensions (inverses du nombre plastique et de son carré) : année, bande.
    constexpr double kPasAnnee = 0.7548776662466927;
    constexpr double kPasAge = 0.5698402909980532;
    for (std::size_t b = 0; b < bands.size(); ++b) {
        if (const Count* c = std::get_if<Count>(&bands[b].value)) {
            out[b] = *c;
            continue;
        }
        const double rang = static_cast<double>(bands[b].age_min) +
                            (bands[b].sex == Sex::Male ? 0.0 : static_cast<double>(kMaxAlignmentAge + 1));
        const double x = kPasAnnee * static_cast<double>(static_cast<int>(bands[b].year)) + kPasAge * rang;
        const double attente =
            std::get<TargetRate>(bands[b].value).per_head * static_cast<double>(exposed[b].value());
        out[b] = Count{std::llround(std::floor(attente + (x - std::floor(x))))};
    }
    return out;
}

double activation_threshold(double e, double lambda) noexcept {
    if (lambda == kInf) {
        return 0.0;
    }
    if (!(lambda > 0.0)) {
        return kInf;
    }
    return e / lambda;
}

namespace {

[[nodiscard]] bool before(const Threshold& a, const Threshold& b) noexcept {
    return a.t < b.t || (a.t == b.t && a.key < b.key);
}

/// θ dans le palier [lo, hi) ∩ [θmin, θmax] (non vide) : sa moyenne géométrique.
[[nodiscard]] double inside(double lo, double hi, const ThetaBounds& bounds) noexcept {
    lo = std::max(lo, bounds.min);
    hi = std::min(hi, bounds.max);
    assert(lo <= hi);
    return lo < hi ? std::sqrt(lo * hi) : lo;
}

/// Poids unitaires (décès) : sélection en O(n), sans tri complet.
[[nodiscard]] CellSolution solve_unit(std::span<Threshold> thr, Count target, const ThetaBounds& bounds) noexcept {
    const std::size_t n = thr.size();
    const auto want = static_cast<std::size_t>(std::max<std::int64_t>(target.value(), 0));
    std::size_t n_min = 0, n_max = 0;
    for (const Threshold& x : thr) {
        n_min += x.t <= bounds.min ? 1U : 0U;
        n_max += x.t <= bounds.max ? 1U : 0U;
    }
    const auto capped = [&](double theta, std::size_t k, AlignmentStatus status) {
        std::ranges::partition(thr, [&](const Threshold& x) { return x.t <= theta; });
        return CellSolution{theta, target, Count{static_cast<std::int64_t>(k)}, status, k};
    };
    if (want > n_max) {
        return capped(bounds.max, n_max, AlignmentStatus::CappedHigh);
    }
    if (want < n_min) {
        return capped(bounds.min, n_min, AlignmentStatus::CappedLow);
    }
    // Les `want` plus petits seuils en tête ; t₍ₖ₎ est le plus grand d'entre eux,
    // t₍ₖ₊₁₎ le plus petit des autres.
    double lo = 0.0;
    double hi = kInf;
    if (want > 0) {
        std::ranges::nth_element(thr, thr.begin() + static_cast<std::ptrdiff_t>(want - 1), before);
        lo = thr[want - 1].t;
    }
    if (want < n) {
        hi = std::ranges::min_element(thr.subspan(want), before)->t;
    }
    return CellSolution{inside(lo, hi, bounds), target, Count{static_cast<std::int64_t>(want)},
                        AlignmentStatus::Aligned, want};
}

}  // namespace

CellSolution solve_cell(std::span<Threshold> thr, Count target, const ThetaBounds& bounds) noexcept {
    const std::size_t n = thr.size();
    const std::int64_t want = target.value();
    const bool any_finite = std::ranges::any_of(thr, [](const Threshold& x) { return x.t < kInf; });
    if (want > 0 && !any_finite) {
        CellSolution s;
        s.target = target;
        s.status = AlignmentStatus::NoExposure;
        return s;  // θ = 1, rien de retenu
    }
    if (std::ranges::all_of(thr, [](const Threshold& x) { return x.weight == 1; })) {
        return solve_unit(thr, target, bounds);
    }

    std::ranges::sort(thr, before);
    // Nombre de seuils <= θ et leur poids, pour θ donné (préfixe du tri).
    const auto prefix = [&](double theta) {
        std::size_t k = 0;
        std::int64_t w = 0;
        while (k < n && thr[k].t <= theta) {
            w += thr[k].weight;
            ++k;
        }
        return std::pair{k, w};
    };
    const auto [k_min, w_min] = prefix(bounds.min);
    const auto [k_max, w_max] = prefix(bounds.max);
    if (want > w_max) {
        return CellSolution{bounds.max, target, Count{w_max}, AlignmentStatus::CappedHigh, k_max};
    }
    if (want < w_min) {
        return CellSolution{bounds.min, target, Count{w_min}, AlignmentStatus::CappedLow, k_min};
    }

    // Plus petit préfixe de poids >= cible, à partir de celui de θmin.
    std::size_t k = k_min;
    std::int64_t w = w_min;
    while (w < want) {
        assert(k < k_max);
        w += thr[k].weight;
        ++k;
    }
    AlignmentStatus status = AlignmentStatus::Aligned;
    if (w > want) {
        // Le seuil marginal pèse plus que ce qui manque : on s'arrête avant lui.
        --k;
        w -= thr[k].weight;
        assert(want - w == 1 && "poids d'un seuil > 2");
        status = AlignmentStatus::AlignedOffByJump;
    }
    // Palier [t₍ₖ₎, t₍ₖ₊₁₎) ∩ [θmin, θmax] : non vide, car k_min <= k <= k_max.
    const double theta = inside(k == 0 ? 0.0 : thr[k - 1].t, k == n ? kInf : thr[k].t, bounds);
    return CellSolution{theta, target, Count{w}, status, k};
}

BandSolutions solve_bands(const YearTargets& targets, std::span<const Threshold> thresholds,
                          std::span<const std::uint32_t> band, std::span<const Count> exposed) {
    assert(thresholds.size() == band.size());
    const std::size_t n_bands = targets.bands().size();
    assert(exposed.size() == n_bands);
    BandSolutions out;
    out.cells.resize(n_bands);
    out.offsets.assign(n_bands + 1, 0);
    // Tri par dénombrement, stable : l'ordre d'entrée est conservé dans chaque bande.
    for (const std::uint32_t b : band) {
        assert(b < n_bands);
        ++out.offsets[b + 1];
    }
    for (std::size_t b = 0; b < n_bands; ++b) {
        out.offsets[b + 1] += out.offsets[b];
    }
    out.sorted.resize(thresholds.size());
    {
        std::vector<std::size_t> cursor(out.offsets.begin(), out.offsets.end() - 1);
        for (std::size_t j = 0; j < thresholds.size(); ++j) {
            out.sorted[cursor[band[j]]++] = thresholds[j];
        }
    }
    // En série : une sélection en O(n) par bande, de l'ordre de la milliseconde par
    // année pour 10⁵ personnes ; une région parallèle coûterait davantage.
    const std::vector<Count> rounded = round_targets(targets, exposed);
    for (std::size_t b = 0; b < n_bands; ++b) {
        const std::span cell = std::span{out.sorted}.subspan(out.offsets[b], out.offsets[b + 1] - out.offsets[b]);
        out.cells[b] = solve_cell(cell, rounded[b], targets.bounds());
    }
    return out;
}

}  // namespace microsim
