#include "microsim/engine/matching.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <limits>

namespace microsim {

namespace matching {

namespace {

/// En deçà de ce nombre de recherches, un tour reste en série (engine/transitions.cpp).
constexpr std::int64_t kParallelMin = 4096;

/// Part du score connue sans tirage : écarts d'âge et de diplôme.
[[nodiscard]] double base_score(const MatchingParams& params, const Seeker& a, const Seeker& b) noexcept {
    const double gap = std::abs(hazard::days_between(a.birth, b.birth)) / hazard::kDaysPerYear;
    const int levels = std::abs(static_cast<int>(a.diploma) - static_cast<int>(b.diploma));
    return gap + params.diploma_weight * static_cast<double>(levels);
}

[[nodiscard]] bool contains(std::span<const PersonId> list, PersonId p) noexcept {
    return std::ranges::find(list, p) != list.end();
}

[[nodiscard]] bool related(std::span<const Seeker> s, const Kinship& kin, std::size_t i, std::size_t j) noexcept {
    return contains(kin.parents[i], s[j].id) || contains(kin.parents[j], s[i].id) ||
           contains(kin.former[i], s[j].id) ||
           std::ranges::any_of(kin.parents[i], [&](PersonId p) { return contains(kin.parents[j], p); });
}

/// Les deux partenaires vivent au-delà du premier jour de l'union.
[[nodiscard]] bool alive_at_start(const Seeker& a, const Seeker& b) noexcept {
    const Date start = std::max(a.since, b.since);
    return (!a.death || start < *a.death) && (!b.death || start < *b.death);
}

[[nodiscard]] double max_gap_days(const MatchingParams& params) noexcept {
    return static_cast<double>(params.max_age_gap.count()) * hazard::kDaysPerYear;
}

}  // namespace

PersonLists::PersonLists(std::size_t n, std::vector<std::pair<std::uint32_t, PersonId>> links)
    : offsets_(n + 1, 0) {
    std::ranges::sort(links);
    persons_.reserve(links.size());
    for (const auto& [i, p] : links) {
        ++offsets_[i + 1];
        persons_.push_back(p);
    }
    for (std::size_t i = 0; i < n; ++i) {
        offsets_[i + 1] += offsets_[i];
    }
}

PairRank pair_rank(const MatchingParams& params, const rng::StreamKey& key, const Seeker& a,
                   const Seeker& b) noexcept {
    const auto [lo, hi] = std::minmax(a.id, b.id);
    const double u =
        rng::uniform(key, lo, rng::EventRank{hi.value()}, draws::draw_index(draws::matching::kPairNoise, 0));
    return PairRank{base_score(params, a, b) + params.noise_weight * u, lo, hi};
}

bool admissible(const MatchingParams& params, std::span<const Seeker> seekers, const Kinship& kin, std::size_t i,
                std::size_t j) noexcept {
    const Seeker& a = seekers[i];
    const Seeker& b = seekers[j];
    return i != j && a.pool == b.pool && (a.pool == PartnerPool::SameSex) == (a.sex == b.sex) &&
           std::abs(hazard::days_between(a.birth, b.birth)) <= max_gap_days(params) && alive_at_start(a, b) &&
           !related(seekers, kin, i, j);
}

std::vector<std::uint32_t> match_seekers(const MatchingParams& params, const rng::StreamKey& key,
                                         std::span<const Seeker> seekers, const Kinship& kin) {
    const std::size_t n = seekers.size();
    const double max_gap = max_gap_days(params);

    // Personnes libres, par (vivier, sexe), triées par date de naissance.
    struct Slot {
        Date birth;
        std::uint32_t index;
    };
    std::array<std::vector<Slot>, 4> free;
    const auto list_of = [](PartnerPool pool, Sex sex) {
        return 2U * static_cast<std::size_t>(pool) + (sex == Sex::Male ? 0U : 1U);
    };
    const auto candidates_of = [&](const Seeker& s) {
        const bool male = (s.sex == Sex::Male) == (s.pool == PartnerPool::SameSex);
        return list_of(s.pool, male ? Sex::Male : Sex::Female);
    };
    for (std::size_t i = 0; i < n; ++i) {
        free[list_of(seekers[i].pool, seekers[i].sex)].push_back(
            Slot{seekers[i].birth, static_cast<std::uint32_t>(i)});
    }
    for (auto& list : free) {
        std::ranges::stable_sort(list, {}, &Slot::birth);
    }

    // Meilleure paire de la personne i parmi les personnes libres.
    const auto best_of = [&](std::uint32_t i) {
        const Seeker& s = seekers[i];
        const std::vector<Slot>& list = free[candidates_of(s)];
        auto right = std::ranges::lower_bound(list, s.birth, {}, &Slot::birth);
        auto left = right;
        std::uint32_t best = kUnmatched;
        PairRank best_rank{std::numeric_limits<double>::infinity(), PersonId{}, PersonId{}};
        constexpr double kNone = std::numeric_limits<double>::infinity();
        while (true) {
            const double gap_right = right != list.end() ? hazard::days_between(s.birth, right->birth) : kNone;
            const double gap_left = left != list.begin() ? hazard::days_between((left - 1)->birth, s.birth) : kNone;
            const double gap = std::min(gap_left, gap_right);
            if (gap > max_gap || gap / hazard::kDaysPerYear > best_rank.score) {
                break;
            }
            const std::uint32_t j = gap_right <= gap_left ? (right++)->index : (--left)->index;
            const Seeker& o = seekers[j];
            if (j == i || base_score(params, s, o) > best_rank.score || !alive_at_start(s, o)) {
                continue;
            }
            const PairRank rank = pair_rank(params, key, s, o);
            if (rank < best_rank && !related(seekers, kin, i, j)) {
                best = j;
                best_rank = rank;
            }
        }
        return best;
    };

    // Tours : la meilleure de toutes les paires restantes est toujours un choix
    // réciproque, donc chaque tour en apparie au moins une.
    std::vector<std::uint32_t> partner(n, kUnmatched);
    std::vector<std::uint32_t> best(n, kUnmatched);
    std::vector<std::uint32_t> active(n);  // libres, avec au moins une paire possible
    for (std::size_t i = 0; i < n; ++i) {
        active[i] = static_cast<std::uint32_t>(i);
    }
    std::vector<std::uint32_t> stale = active;  // choix à (re)calculer
    while (!stale.empty()) {
        const auto m = static_cast<std::int64_t>(stale.size());
#pragma omp parallel for schedule(dynamic, 64) if (m > kParallelMin)
        for (std::int64_t k = 0; k < m; ++k) {
            const std::uint32_t i = stale[static_cast<std::size_t>(k)];
            best[i] = best_of(i);
        }
        for (const std::uint32_t i : active) {
            if (best[i] != kUnmatched && best[best[i]] == i) {
                partner[i] = best[i];
            }
        }
        // Sans paire possible : personne ne peut non plus la choisir (admissibilité
        // symétrique), elle quitte les listes comme les personnes appariées.
        const auto gone = [&](std::uint32_t i) { return partner[i] != kUnmatched || best[i] == kUnmatched; };
        std::erase_if(active, gone);
        for (auto& list : free) {
            std::erase_if(list, [&](const Slot& s) { return gone(s.index); });
        }
        stale.clear();
        for (const std::uint32_t i : active) {
            if (partner[best[i]] != kUnmatched) {
                stale.push_back(i);
            }
        }
    }
    return partner;
}

}  // namespace matching

namespace {

using matching::Seeker;
using std::chrono::days;
using std::chrono::years;

/// En deçà de ce nombre de personnes, la boucle reste en série (engine/transitions.cpp).
constexpr std::int64_t kParallelMin = 4096;

/// Date d'entrée en recherche dans [from, to), ou nullopt.
[[nodiscard]] std::optional<Date> entry_date(const MatchingParams& params, const rng::StreamKey& key, PersonId p,
                                             Sex sex, Date birth, bool past_union, Date from, Date to) noexcept {
    std::array<Date, MatchingParams::kAgeCuts> cuts{};
    for (std::size_t c = 0; c < cuts.size(); ++c) {
        cuts[c] = add_years(birth, params.age_cuts[c]);
    }
    const auto pieces = hazard::date_pieces(from, to, cuts, [&](Date d) {
        std::size_t band = 0;
        while (band < cuts.size() && d >= cuts[band]) {
            ++band;
        }
        return hazard::per_day(params.entry_annual_rate(sex, band, past_union));
    });
    const double u = rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(draws::matching::kEntry, 0));
    const std::optional<double> tau = hazard::first_passage(pieces.view(), hazard::unit_exponential(u));
    if (!tau) {
        return std::nullopt;
    }
    return from + days{static_cast<days::rep>(hazard::effect_offset(*tau))};
}

/// Vivier d'une recherche commencée à la date `since`. Clé de l'année d'entrée :
/// une entrée prend effet au plus tôt le 2 janvier et au plus tard le 1er janvier
/// suivant, donc la veille est toujours dans l'année du tirage.
[[nodiscard]] PartnerPool draw_pool(const MatchingParams& params, const YearContext& ctx, PersonId p,
                                    Date since) noexcept {
    const rng::StreamKey key{ctx.seed, rng::StreamId::Appariement, year_of(since - days{1}), ctx.replication};
    const double u = rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(draws::matching::kPool, 0));
    return u < params.p_same_sex ? PartnerPool::SameSex : PartnerPool::OtherSex;
}

/// Situation d'une personne vis-à-vis des unions, après l'étape b1.
struct UnionStatus {
    std::optional<Date> last_end;  // fin de la dernière union close
    bool ongoing = false;
};

}  // namespace

void PartnerMatching::run(View<access> v, const YearContext& ctx) const noexcept {
    const MatchingParams& params = params_->matching;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key{ctx.seed, rng::StreamId::Appariement, ctx.year, ctx.replication};

    const auto sex = v.read<persons::Sex>();
    const auto diploma = v.read<persons::Diploma>();
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const auto since = v.write<persons::SearchSince>();
    const std::size_t n_persons = sex.size();

    std::vector<UnionStatus> status(n_persons);
    {
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        const auto end = v.read<unions::End>();
        for (const UnionId u : v.rows<Unions>()) {
            for (const PersonId p : {a[u], b[u]}) {
                UnionStatus& s = status[p.value()];
                if (!end[u]) {
                    s.ongoing = true;
                } else if (!s.last_end || *end[u] > *s.last_end) {
                    s.last_end = end[u];
                }
            }
        }
    }

    // 1. Entrées en recherche. Chaque itération n'écrit que la ligne de sa personne.
    std::vector<PersonId> exposed;
    for (const PersonId p : v.rows<Persons>()) {
        if (!since[p] && !status[p.value()].ongoing && (!death[p] || *death[p] > jan1) &&
            add_years(birth[p], bounds_.min_union_age) < next_jan1) {
            exposed.push_back(p);
        }
    }
    const auto n_exposed = static_cast<std::int64_t>(exposed.size());
#pragma omp parallel for schedule(static) if (n_exposed > kParallelMin)
    for (std::int64_t k = 0; k < n_exposed; ++k) {
        const PersonId p = exposed[static_cast<std::size_t>(k)];
        const std::optional<Date> last_end = status[p.value()].last_end;
        const Date from = std::max({jan1, add_years(birth[p], bounds_.min_union_age), last_end.value_or(jan1)});
        const Date to = death[p] ? std::min(*death[p], next_jan1) : next_jan1;
        if (from >= to) {
            continue;
        }
        const std::optional<Date> d = entry_date(params, key, p, sex[p], birth[p], last_end.has_value(), from, to);
        // Une recherche qui commencerait le jour du décès est sans objet.
        if (d && (!death[p] || *d < *death[p])) {
            since[p] = *d;
        }
    }

    // 2. Personnes en recherche, par identifiant, et leurs liens.
    std::vector<Seeker> seekers;
    std::vector<std::uint32_t> seeker_of(n_persons, matching::kUnmatched);
    for (const PersonId p : v.rows<Persons>()) {
        if (const std::optional<Date> s = since[p]) {
            seeker_of[p.value()] = static_cast<std::uint32_t>(seekers.size());
            seekers.push_back(Seeker{p, sex[p], diploma[p], birth[p], *s, death[p], draw_pool(params, ctx, p, *s)});
        }
    }
    std::vector<std::pair<std::uint32_t, PersonId>> parent_links;
    {
        const auto parent = v.read<filiations::Parent>();
        const auto child = v.read<filiations::Child>();
        for (const FiliationId f : v.rows<Filiations>()) {
            if (const std::uint32_t i = seeker_of[child[f].value()]; i != matching::kUnmatched) {
                parent_links.emplace_back(i, parent[f]);
            }
        }
    }
    std::vector<std::pair<std::uint32_t, PersonId>> former_links;
    {
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        for (const UnionId u : v.rows<Unions>()) {
            const std::uint32_t i = seeker_of[a[u].value()];
            const std::uint32_t j = seeker_of[b[u].value()];
            if (i != matching::kUnmatched && j != matching::kUnmatched) {
                former_links.emplace_back(i, b[u]);
                former_links.emplace_back(j, a[u]);
            }
        }
    }
    const matching::Kinship kin{matching::PersonLists{seekers.size(), std::move(parent_links)},
                                matching::PersonLists{seekers.size(), std::move(former_links)}};
    const std::vector<std::uint32_t> partner = matching::match_seekers(params, key, seekers, kin);

    // 3. Unions, dans l'ordre du plus petit PersonId du couple ; fin des recherches ; journal.
    struct Counts {
        Count searching{0}, entered{0}, matched{0}, deceased{0}, remaining{0};
    };
    std::array<std::array<Counts, 2>, 2> log{};  // [vivier][sexe]
    for (std::size_t i = 0; i < seekers.size(); ++i) {
        const Seeker& s = seekers[i];
        Counts& c = log[static_cast<std::size_t>(s.pool)][s.sex == Sex::Male ? 0U : 1U];
        (s.since > jan1 ? c.entered : c.searching) += Count{1};
        if (partner[i] == matching::kUnmatched) {
            if (s.death) {
                since[s.id] = std::nullopt;
                c.deceased += Count{1};
            } else {
                c.remaining += Count{1};
            }
            continue;
        }
        c.matched += Count{1};
        since[s.id] = std::nullopt;
        if (partner[i] < i) {
            continue;  // union déjà ajoutée
        }
        const Seeker& o = seekers[partner[i]];
        const Date start = std::max(s.since, o.since);
        assert(start > jan1);
        std::optional<Date> end = s.death;
        if (o.death && (!end || *o.death < *end)) {
            end = o.death;
        }
        v.append<Unions>(Field<unions::PartnerA>{s.id}, Field<unions::PartnerB>{o.id}, Field<unions::Start>{start},
                         Field<unions::End>{end},
                         Field<unions::EndReason>{end ? UnionEndReason::Widowhood : UnionEndReason::Ongoing},
                         Field<unions::MarriageDate>{std::nullopt});
    }
    for (const PartnerPool pool : {PartnerPool::OtherSex, PartnerPool::SameSex}) {
        for (const Sex x : {Sex::Male, Sex::Female}) {
            const Counts& c = log[static_cast<std::size_t>(pool)][x == Sex::Male ? 0U : 1U];
            v.append<MatchingLog>(Field<matching_log::Year>{ctx.year}, Field<matching_log::Pool>{pool},
                                  Field<matching_log::Sex>{x}, Field<matching_log::Searching>{c.searching},
                                  Field<matching_log::Entered>{c.entered}, Field<matching_log::Matched>{c.matched},
                                  Field<matching_log::Deceased>{c.deceased},
                                  Field<matching_log::Remaining>{c.remaining});
        }
    }
}

}  // namespace microsim
