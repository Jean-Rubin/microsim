#include "microsim/engine/births.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/rng/philox.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace microsim {

namespace {

using std::chrono::days;
using std::chrono::years;

constexpr std::int64_t kParallelMin = 4096;

/// Un accouchement : date et enfants (un, ou deux jumeaux).
struct Delivery {
    Date date;
    std::uint8_t children = 0;
    std::array<Sex, 2> sex{};
    std::array<Diploma, 2> diploma{};
};

/// Emplacements d'une mère : au plus deux accouchements par an (min_gap >= 183 jours).
struct Slot {
    std::array<Delivery, 2> deliveries{};
    std::uint8_t count = 0;
};

[[nodiscard]] Diploma draw_diploma(const std::array<double, 3>& weights, double u) noexcept {
    const double total = weights[0] + weights[1] + weights[2];
    double acc = 0.0;
    for (std::size_t k = 0; k + 1 < weights.size(); ++k) {
        acc += weights[k];
        if (u * total < acc) {
            return static_cast<Diploma>(k);
        }
    }
    return Diploma::Higher;
}

/// Accouchements d'une mère dans [cursor, horizon).
[[nodiscard]] Slot draw_deliveries(const FertilityParams& f, const HazardScales& scales, const rng::StreamKey& key,
                                   PersonId mother, Date birth, Date cursor, Date horizon) noexcept {
    Slot slot;
    for (std::uint32_t n = 0; n < 2 && cursor < horizon; ++n) {
        const auto rate_at = [&](Date d) {
            const int age = age_on(birth, d);
            return hazard::per_day(f.annual_rate_at(age) * scales(RiskFamily::Birth, Sex::Female, age));
        };
        const auto pieces = hazard::date_pieces(cursor, horizon,
                                                std::array<Date, 1>{next_birthday_after(birth, cursor)}, rate_at);
        const rng::EventRank rank{n};
        const double u_time = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::kTime));
        const std::optional<double> tau = hazard::first_passage(pieces.view(), hazard::unit_exponential(u_time));
        if (!tau) {
            break;
        }
        Delivery& d = slot.deliveries[slot.count++];
        d.date = cursor + days{static_cast<days::rep>(hazard::effect_offset(*tau))};
        const bool twins = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::kTwins)) < f.p_twins;
        d.children = twins ? 2 : 1;
        for (std::uint8_t k = 0; k < d.children; ++k) {
            const double u_sex = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::sex(k)));
            const double u_dipl = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::diploma(k)));
            d.sex[k] = u_sex < f.p_female ? Sex::Female : Sex::Male;
            d.diploma[k] = draw_diploma(f.diploma_weights, u_dipl);
        }
        cursor = d.date + f.min_gap;
    }
    return slot;
}

struct NewChild {
    PersonId mother;
    PersonId other_parent;  // invalide : pas de second parent
    HouseholdId household;
    Date birth;
    Sex sex;
    Diploma diploma;
};

}  // namespace

void Births::run(View<access> v, const YearContext& ctx) const noexcept {
    const FertilityParams& f = params_->fertility;
    const HazardScales& scales = *ctx.scales;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key{ctx.seed, rng::StreamId::Naissances, ctx.year};

    const auto sex = v.read<persons::Sex>();
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const std::size_t n_persons = sex.size();

    // Dernier accouchement de chaque personne (date de naissance de son plus jeune enfant).
    std::vector<std::optional<Date>> last_delivery(n_persons);
    {
        const auto parent = v.read<filiations::Parent>();
        const auto child = v.read<filiations::Child>();
        for (const FiliationId fl : v.rows<Filiations>()) {
            std::optional<Date>& lb = last_delivery[parent[fl].value()];
            const Date bc = birth[child[fl]];
            if (!lb || bc > *lb) {
                lb = bc;
            }
        }
    }

    // Mères possibles, dans l'ordre des identifiants.
    std::vector<PersonId> mothers;
    for (const PersonId p : v.rows<Persons>()) {
        if (sex[p] == Sex::Female && (!death[p] || *death[p] > jan1) && add_years(birth[p], f.ages.min) < next_jan1 &&
            add_years(birth[p], f.ages.max) > jan1) {
            mothers.push_back(p);
        }
    }

    // Tirages, en parallèle, dans des emplacements préalloués.
    std::vector<Slot> slots(mothers.size());
    const auto n = static_cast<std::int64_t>(mothers.size());
#pragma omp parallel for schedule(static) if (n > kParallelMin)
    for (std::int64_t k = 0; k < n; ++k) {
        const PersonId m = mothers[static_cast<std::size_t>(k)];
        const Date horizon = death[m] ? std::min(*death[m], next_jan1) : next_jan1;
        Date cursor = jan1;
        if (const std::optional<Date>& lb = last_delivery[m.value()]) {
            cursor = std::max(cursor, *lb + f.min_gap);
        }
        slots[static_cast<std::size_t>(k)] = draw_deliveries(f, scales, key, m, birth[m], cursor, horizon);
    }

    // Second parent : partenaire de l'union qui couvre la date de naissance.
    // Unions utiles : en cours au 1er janvier ou finies depuis ; triées par personne.
    std::vector<std::pair<PersonId, UnionId>> unions_of;
    {
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        const auto end = v.read<unions::End>();
        for (const UnionId u : v.rows<Unions>()) {
            if (!end[u] || *end[u] >= jan1) {
                unions_of.emplace_back(a[u], u);
                unions_of.emplace_back(b[u], u);
            }
        }
        std::ranges::sort(unions_of);
    }

    // Tampon des nouveau-nés, dans l'ordre canonique, avant tout ajout.
    std::vector<NewChild> newborns;
    {
        const auto household = v.read<persons::Household>();
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        const auto start = v.read<unions::Start>();
        const auto end = v.read<unions::End>();
        const auto other_parent_of = [&](PersonId m, Date d) {
            const auto [lo, hi] = std::ranges::equal_range(unions_of, m, {}, &std::pair<PersonId, UnionId>::first);
            for (auto it = lo; it != hi; ++it) {
                const UnionId u = it->second;
                if (start[u] <= d && (!end[u] || d <= *end[u])) {
                    const PersonId o = a[u] == m ? b[u] : a[u];
                    if (d >= add_years(birth[o], bounds_.min_parent_gap) &&
                        d <= add_years(birth[o], bounds_.max_parent_gap)) {
                        return o;
                    }
                }
            }
            return PersonId::invalid();
        };
        for (std::size_t k = 0; k < mothers.size(); ++k) {
            const PersonId m = mothers[k];
            const Slot& slot = slots[k];
            for (std::uint8_t j = 0; j < slot.count; ++j) {
                const Delivery& d = slot.deliveries[j];
                const PersonId other = other_parent_of(m, d.date);
                for (std::uint8_t c = 0; c < d.children; ++c) {
                    newborns.push_back(NewChild{m, other, household[m], d.date, d.sex[c], d.diploma[c]});
                }
            }
        }
    }

    // Ajouts, en série. Aucune vue de Persons n'est utilisée après le premier ajout.
    for (const NewChild& c : newborns) {
        const PersonId child = v.append<Persons>(
            Field<persons::Sex>{c.sex}, Field<persons::Diploma>{c.diploma}, Field<persons::BirthDate>{c.birth},
            Field<persons::DeathDate>{std::nullopt}, Field<persons::Household>{c.household});
        v.append<Filiations>(Field<filiations::Parent>{c.mother}, Field<filiations::Child>{child},
                             Field<filiations::Upbringing>{Upbringing::Raised});
        if (c.other_parent.is_valid()) {
            v.append<Filiations>(Field<filiations::Parent>{c.other_parent}, Field<filiations::Child>{child},
                                 Field<filiations::Upbringing>{Upbringing::Raised});
        }
    }
}

}  // namespace microsim
