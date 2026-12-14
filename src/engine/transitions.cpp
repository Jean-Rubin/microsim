#include "microsim/engine/transitions.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/hazard_scales.hpp"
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

/// En deçà de ce nombre d'itérations, une boucle reste en série : démarrer une
/// équipe de threads coûterait plus. Le résultat est le même dans les deux cas.
constexpr std::int64_t kParallelMin = 4096;

[[nodiscard]] Date effect_date(Date origin, double tau) noexcept {
    return origin + days{static_cast<days::rep>(hazard::effect_offset(tau))};
}

/// Situation d'une personne pendant les tours.
struct Career {
    EpisodeState state;
    Date start;    // début de l'épisode en cours (ancienneté)
    Date cursor;   // instant courant
    Date horizon;  // min(décès, 1er janvier t+1), exclu
};

struct LabourEvent {
    Date date;
    EpisodeState to;
    Cents wage;
};

/// Date de décès dans [from, to], ou nullopt. Une seule horloge par (personne,
/// année) : le rang est toujours 0.
[[nodiscard]] std::optional<Date> draw_death(const EngineParams& params, const HazardScales& scales,
                                             const rng::StreamKey& key, PersonId p, Sex sex, Date birth,
                                             Date from, Date to) noexcept {
    const MortalityParams& m = params.mortality;
    const Date omega = add_years(birth, m.omega);
    const auto rate_at = [&](Date d) {
        if (d >= omega) {
            return hazard::kInfinite;
        }
        const int age = age_on(birth, d);
        return hazard::per_day(m.annual_rate(sex, age) * scales(RiskFamily::Death, sex, age));
    };
    const auto pieces =
        hazard::date_pieces(from, to, std::array<Date, 2>{next_birthday_after(birth, from), omega}, rate_at);
    const double u = rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(0, 0));
    const std::optional<double> tau = hazard::first_passage(pieces.view(), hazard::unit_exponential(u));
    if (!tau) {
        return std::nullopt;
    }
    return effect_date(from, *tau);
}

/// Prochain événement du marché du travail depuis c.cursor, ou nullopt (censure
/// à l'horizon). Méthode des temps latents : un tirage par destination possible,
/// indexé par la destination ; on retient le premier passage le plus précoce
/// (à égalité, la destination de plus petite valeur).
[[nodiscard]] std::optional<LabourEvent> next_labour_event(const EngineParams& params, const HazardScales& scales,
                                                           const rng::StreamKey& key_labour,
                                                           const rng::StreamKey& key_wage, PersonId p,
                                                           std::uint32_t rank, Sex sex, Diploma diploma,
                                                           Date birth, const Career& c) noexcept {
    assert(rank <= draws::kMaxRank);
    const LabourParams& l = params.labour;
    const std::size_t from = career_index(c.state);
    const days threshold = l.duration_threshold[from];
    const bool has_threshold = threshold > days{0};
    const Date threshold_date = has_threshold ? c.start + threshold : c.horizon;
    const std::array<Date, 2> cuts{next_birthday_after(birth, c.cursor), threshold_date};

    double best = hazard::kInfinite;
    std::optional<EpisodeState> to;
    for (std::size_t j = 0; j < kCareerStateCount; ++j) {
        if (l.annual_rates[from][j] == 0.0) {
            continue;  // aucun tirage : l'indice ne dépend que de la destination
        }
        const EpisodeState dest = career_state(j);
        const RiskFamily family = labour_family(dest);
        const auto rate_at = [&](Date d) {
            const int age = age_on(birth, d);
            const bool after = has_threshold && d >= threshold_date;
            return hazard::per_day(l.annual_rate(c.state, dest, diploma, age, after) * scales(family, sex, age));
        };
        const auto pieces = hazard::date_pieces(c.cursor, c.horizon, cuts, rate_at);
        const double u =
            rng::uniform(key_labour, p, rng::EventRank{rank}, draws::draw_index(draws::labour_risk(dest), 0));
        const std::optional<double> tau = hazard::first_passage(pieces.view(), hazard::unit_exponential(u));
        if (tau && *tau < best) {
            best = *tau;
            to = dest;
        }
    }
    if (!to) {
        return std::nullopt;
    }

    Cents wage{0};
    if (is_employment(*to)) {
        const CentsRange& r = l.annual_wage[static_cast<std::size_t>(diploma)];
        const double u = rng::uniform(key_wage, p, rng::EventRank{rank}, draws::draw_index(0, 0));
        const std::int64_t span = (r.max - r.min).value() + 1;
        const auto offset = std::min(static_cast<std::int64_t>(u * static_cast<double>(span)), span - 1);
        wage = r.min + Cents{offset};
    }
    return LabourEvent{effect_date(c.cursor, best), *to, wage};
}

}  // namespace

void Transitions::run(View<access> v, const YearContext& ctx) const noexcept {
    const EngineParams& params = *params_;
    const HazardScales& scales = *ctx.scales;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key_death{ctx.seed, rng::StreamId::Mortalite, ctx.year};
    const rng::StreamKey key_labour{ctx.seed, rng::StreamId::MarcheTravail, ctx.year};
    const rng::StreamKey key_wage{ctx.seed, rng::StreamId::Salaires, ctx.year};

    const auto sex = v.read<persons::Sex>();
    const auto diploma = v.read<persons::Diploma>();
    const auto birth = v.read<persons::BirthDate>();
    const std::size_t n_persons = sex.size();

    // Dernier épisode de chaque personne : l'état courant est déduit, jamais
    // stocké (comme un GroupIndex). Les épisodes d'une personne sont dans l'ordre
    // chronologique (EpisodeOrder), le dernier est donc le plus récent.
    std::vector<EpisodeId> last(n_persons);
    {
        const auto person = v.read<episodes::Person>();
        for (const EpisodeId e : v.rows<Episodes>()) {
            last[person[e].value()] = e;
        }
    }

    // Personnes vivantes au 1er janvier, dans l'ordre des identifiants.
    std::vector<PersonId> alive;
    alive.reserve(n_persons);
    {
        const auto death = v.read<persons::DeathDate>();
        for (const PersonId p : v.rows<Persons>()) {
            if (!death[p]) {
                alive.push_back(p);
            }
        }
    }
    const std::size_t n_alive = alive.size();

    // 1. Décès, entrée dans l'historique, situation au 1er janvier.
    std::vector<std::optional<Date>> death(n_alive);
    std::vector<Career> career(n_alive);
    std::vector<std::optional<Date>> entry(n_alive);
    std::vector<unsigned char> in_labour(n_alive, 0);
    {
        const auto ep_start = v.read<episodes::Start>();
        const auto ep_state = v.read<episodes::State>();
        const auto n = static_cast<std::int64_t>(n_alive);
#pragma omp parallel for schedule(static) if (n > kParallelMin)
        for (std::int64_t k = 0; k < n; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const PersonId p = alive[i];
            death[i] = draw_death(params, scales, key_death, p, sex[p], birth[p], jan1, next_jan1);
            const Date horizon = death[i].value_or(next_jan1);
            Career c{EpisodeState::Studies, jan1, jan1, horizon};
            if (const EpisodeId e = last[p.value()]; e.is_valid()) {
                c.state = ep_state[e];
                c.start = ep_start[e];
                in_labour[i] = c.state != EpisodeState::Retirement ? 1 : 0;
            } else {
                // Sans historique : il commence au 16e anniversaire, s'il tombe
                // avant le décès. Il ne peut être antérieur au 1er janvier que dans
                // une population initiale qui n'aurait pas ouvert l'historique.
                const Date s = std::max(add_years(birth[p], params.history_start_age), jan1);
                if (s < horizon) {
                    c.start = s;
                    c.cursor = s;
                    entry[i] = s;
                    in_labour[i] = 1;
                }
            }
            career[i] = c;
        }
    }

    // 2. Marché du travail, par tours. Chaque tour tire un événement par personne
    //    active, en parallèle, sans rien écrire dans la population ; puis, en
    //    série, le journal du tour et le compactage stable de la liste.
    struct Logged {
        std::uint32_t i;  // indice dans `alive`
        LabourEvent event;
    };
    std::vector<std::vector<Logged>> journal;
    std::vector<std::uint32_t> active;
    active.reserve(n_alive);
    for (std::size_t i = 0; i < n_alive; ++i) {
        if (in_labour[i] != 0 && career[i].cursor < career[i].horizon) {
            active.push_back(static_cast<std::uint32_t>(i));
        }
    }
    std::vector<std::optional<LabourEvent>> next;
    for (std::uint32_t rank = 0; !active.empty(); ++rank) {
        // Chaque événement avance le curseur d'au moins un jour : au plus 366 tours.
        assert(rank <= draws::kMaxRank);
        next.assign(active.size(), std::nullopt);
        const auto m = static_cast<std::int64_t>(active.size());
#pragma omp parallel for schedule(static) if (m > kParallelMin)
        for (std::int64_t k = 0; k < m; ++k) {
            const std::uint32_t i = active[static_cast<std::size_t>(k)];
            const PersonId p = alive[i];
            next[static_cast<std::size_t>(k)] = next_labour_event(params, scales, key_labour, key_wage, p, rank,
                                                                  sex[p], diploma[p], birth[p], career[i]);
        }

        std::vector<Logged>& log = journal.emplace_back();
        log.reserve(active.size());
        std::size_t kept = 0;
        for (std::size_t k = 0; k < active.size(); ++k) {
            const std::uint32_t i = active[k];
            const std::optional<LabourEvent>& ev = next[k];
            if (!ev || (death[i] && ev->date >= *death[i])) {
                continue;  // censure, ou transition le jour du décès (sans objet)
            }
            log.push_back(Logged{i, *ev});
            Career& c = career[i];
            c.state = ev->to;
            c.start = ev->date;
            c.cursor = ev->date;
            if (c.cursor < c.horizon) {
                active[kept++] = i;
            }
        }
        active.resize(kept);
    }

    // 3. Application, en série. Ordre des ajouts : entrées, puis tour par tour,
    //    personne par personne : chronologique pour chaque personne. Les vues
    //    d'Episodes sont redemandées après chaque ajout (view.hpp).
    std::vector<EpisodeId> open(n_alive);
    for (std::size_t i = 0; i < n_alive; ++i) {
        const PersonId p = alive[i];
        open[i] = last[p.value()];
        if (entry[i]) {
            open[i] = v.append<Episodes>(Field<episodes::Person>{p}, Field<episodes::Start>{*entry[i]},
                                         Field<episodes::End>{std::nullopt},
                                         Field<episodes::State>{EpisodeState::Studies},
                                         Field<episodes::Wage>{Cents{0}});
        }
    }
    for (const std::vector<Logged>& log : journal) {
        for (const Logged& l : log) {
            assert(open[l.i].is_valid());
            v.write<episodes::End>()[open[l.i]] = l.event.date;
            open[l.i] = v.append<Episodes>(Field<episodes::Person>{alive[l.i]}, Field<episodes::Start>{l.event.date},
                                           Field<episodes::End>{std::nullopt},
                                           Field<episodes::State>{l.event.to},
                                           Field<episodes::Wage>{l.event.wage});
        }
    }

    // Décès : date, fermeture de l'épisode en cours.
    {
        const auto death_w = v.write<persons::DeathDate>();
        const auto end_w = v.write<episodes::End>();
        for (std::size_t i = 0; i < n_alive; ++i) {
            if (death[i]) {
                death_w[alive[i]] = *death[i];
                if (open[i].is_valid()) {
                    end_w[open[i]] = *death[i];
                }
            }
        }
    }

    // Unions en cours dont un partenaire est mort cette année : fin au premier
    // décès, par veuvage. Une union en cours ne compte que des vivants au
    // 1er janvier (UnionPartnerDeadDuringUnion), donc tout décès vu ici est de l'année.
    {
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        const auto dd = v.read<persons::DeathDate>();
        const auto end_w = v.write<unions::End>();
        const auto reason_w = v.write<unions::EndReason>();
        for (const UnionId u : v.rows<Unions>()) {
            if (end_w[u]) {
                continue;
            }
            const std::optional<Date> da = dd[a[u]];
            const std::optional<Date> db = dd[b[u]];
            if (da || db) {
                end_w[u] = da && db ? std::min(*da, *db) : (da ? *da : *db);
                reason_w[u] = UnionEndReason::Widowhood;
            }
        }
    }
}

}  // namespace microsim
