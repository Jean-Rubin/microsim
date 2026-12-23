#pragma once

// Distance de Kolmogorov-Smirnov pour des durées en jours entiers.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace microsim::testing {

/// D = sup_n |F(n) − G(n)| sur les entiers observés. `total` compte aussi les
/// durées censurées, absentes de `n` : elles sont au-delà de toutes les autres.
/// Pour une loi discrète, la valeur critique continue de KS est conservatrice.
template <class Cdf>
[[nodiscard]] double ks_distance(std::vector<std::int64_t> n, std::size_t total, Cdf&& g) {
    std::ranges::sort(n);
    const double t = static_cast<double>(total);
    double d = 0.0;
    for (std::size_t i = 0; i < n.size(); ++i) {
        // F(v) après la dernière occurrence de v ; F(v − 1) avant la première.
        if (i + 1 == n.size() || n[i + 1] != n[i]) {
            d = std::max(d, std::abs(static_cast<double>(i + 1) / t - g(n[i])));
        }
        if (i == 0 || n[i - 1] != n[i]) {
            d = std::max(d, std::abs(static_cast<double>(i) / t - g(n[i] - 1)));
        }
    }
    return d;
}

/// Seuil de D pour α = 0,001.
[[nodiscard]] inline double ks_threshold(std::size_t total) {
    return 1.95 / std::sqrt(static_cast<double>(total));
}

}  // namespace microsim::testing
