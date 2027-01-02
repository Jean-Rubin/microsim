#include "microsim/engine/matrimonial.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/rng/philox.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim {

namespace {

using std::chrono::days;
using std::chrono::years;

/// En deçà de ce nombre d'unions, la boucle reste en série (engine/transitions.cpp).
constexpr std::int64_t kParallelMin = 4096;

/// Date d'effet du premier passage de l'horloge du risque `risk`, ou nullopt.
template <std::size_t N>
[[nodiscard]] std::optional<Date> event_date(const rng::StreamKey& key, PersonId couple, std::uint8_t risk,
                                             const hazard::Pieces<N>& pieces, Date from) noexcept {
    const double u = rng::uniform(key, couple, rng::EventRank{0}, draws::draw_index(risk, 0));
    const std::optional<double> tau = hazard::first_passage(pieces.view(), hazard::unit_exponential(u));
    if (!tau) {
        return std::nullopt;
    }
    return from + days{static_cast<days::rep>(hazard::effect_offset(*tau))};
}

/// Premier décès des deux partenaires.
[[nodiscard]] std::optional<Date> first_death(std::optional<Date> a, std::optional<Date> b) noexcept {
    if (a && b) {
        return std::min(*a, *b);
    }
    return a ? a : b;
}

}  // namespace

void MarcheMatrimonial::run(View<access> v, const YearContext& ctx) const noexcept {
    const UnionParams& params = params_->unions;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key{ctx.seed, rng::StreamId::MarcheMatrimonial, ctx.year, ctx.replication};

    const auto death = v.read<persons::DeathDate>();
    const auto a = v.read<unions::PartnerA>();
    const auto b = v.read<unions::PartnerB>();
    const auto start = v.read<unions::Start>();
    const auto end = v.write<unions::End>();
    const auto reason = v.write<unions::EndReason>();
    const auto marriage = v.write<unions::MarriageDate>();

    // Unions en cours au 1er janvier. Leurs partenaires y sont vivants
    // (UnionPartnerDeadDuringUnion) : tout décès lu ici est de l'année.
    std::vector<UnionId> ongoing;
    ongoing.reserve(v.rows<Unions>().size());
    for (const UnionId u : v.rows<Unions>()) {
        if (!end[u]) {
            ongoing.push_back(u);
        }
    }

    // Chaque itération n'écrit que la ligne de son union.
    const auto n = static_cast<std::int64_t>(ongoing.size());
#pragma omp parallel for schedule(static) if (n > kParallelMin)
    for (std::int64_t k = 0; k < n; ++k) {
        const UnionId u = ongoing[static_cast<std::size_t>(k)];
        const PersonId couple = std::min(a[u], b[u]);
        const std::optional<Date> widowhood = first_death(death[a[u]], death[b[u]]);
        assert(!widowhood || *widowhood > jan1);
        const Date horizon = widowhood.value_or(next_jan1);

        // Tranche d'ancienneté du couple un jour donné.
        std::array<Date, UnionParams::kCuts> seniority{};
        for (std::size_t c = 0; c < UnionParams::kCuts; ++c) {
            seniority[c] = add_years(start[u], params.seniority_cuts[c]);
        }
        const auto band_at = [&](Date d) {
            std::size_t band = 0;
            while (band < UnionParams::kCuts && d >= seniority[band]) {
                ++band;
            }
            return band;
        };

        // Mariage éventuel, sans tenir compte de la séparation (horloge à part).
        std::optional<Date> married = marriage[u];
        if (!married) {
            const auto pieces = hazard::date_pieces(jan1, horizon, seniority, [&](Date d) {
                return hazard::per_day(params.marriage_annual_rates[band_at(d)]);
            });
            married = event_date(key, couple, draws::matrimonial::kMarriage, pieces, jan1);
        }

        // Séparation : le mariage change le risque à partir de sa date.
        std::array<Date, UnionParams::kCuts + 1> cuts{};
        std::ranges::copy(seniority, cuts.begin());
        cuts[UnionParams::kCuts] = married.value_or(horizon);  // l'horizon ne coupe rien
        const auto pieces = hazard::date_pieces(jan1, horizon, cuts, [&](Date d) {
            return hazard::per_day(params.separation_annual_rate(band_at(d), married && d >= *married));
        });
        const std::optional<Date> separation =
            event_date(key, couple, draws::matrimonial::kSeparation, pieces, jan1);

        if (separation && (!widowhood || *separation < *widowhood)) {
            end[u] = *separation;
            reason[u] = UnionEndReason::Separation;
        } else if (widowhood) {
            end[u] = *widowhood;
            reason[u] = UnionEndReason::Widowhood;
        }
        // Mariage dans [début, fin) : le jour de la fin, il est sans objet.
        if (married && !marriage[u] && (!end[u] || *married < *end[u])) {
            marriage[u] = *married;
        }
    }
}

}  // namespace microsim
