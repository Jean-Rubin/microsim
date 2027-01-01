#include "microsim/engine/births.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/population/inaptitude.hpp"
#include "microsim/population/rang_avpf.hpp"
#include "microsim/rng/philox.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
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
    std::array<MilliLog, 2> effet_salaire{};
};

/// Emplacements d'une mère : au plus deux accouchements par an (min_gap >= 183 jours).
struct Slot {
    std::array<Delivery, 2> deliveries{};
    std::uint8_t count = 0;
};

/// Vie en couple d'une mère pendant l'année : intervalles [début, fin) de ses
/// unions. Au plus deux touchent l'année : celle qui est en cours au 1er janvier,
/// et une nouvelle, formée après sa fin (l'appariement n'a lieu qu'une fois par an).
struct Couple {
    std::array<Date, 2> start{Date::max(), Date::max()};
    std::array<Date, 2> end{Date::max(), Date::max()};
    std::uint8_t count = 0;

    void add(Date s, std::optional<Date> e) noexcept {
        assert(count < start.size());
        start[count] = s;
        end[count] = e.value_or(Date::max());
        ++count;
    }
    [[nodiscard]] bool at(Date d) const noexcept {
        return (start[0] <= d && d < end[0]) || (start[1] <= d && d < end[1]);
    }
};

/// Ce qui fait le risque d'une mère : sa naissance, sa vie en couple et ses enfants déjà nés au
/// 1er janvier (un second accouchement de l'année garde le même nombre).
struct Mother {
    Date birth;
    Couple couple;
    std::uint32_t enfants = 0;
};

using DeliveryPieces = hazard::Pieces<6>;

/// Morceaux du risque d'accouchement sur [cursor, horizon), coupés à
/// l'anniversaire, au début et à la fin des unions.
[[nodiscard]] DeliveryPieces delivery_pieces(const FertilityParams& f, const HazardScales& scales, const Mother& m,
                                             Date cursor, Date horizon) noexcept {
    const auto rate_at = [&](Date d) {
        return hazard::per_day(f.annual_rate_at(m.birth, d, m.enfants, m.couple.at(d)) *
                               scales(RiskFamily::Birth, Sex::Female, age_on(m.birth, d)));
    };
    const std::array<Date, 5> cuts{next_birthday_after(m.birth, cursor), m.couple.start[0], m.couple.end[0],
                                   m.couple.start[1], m.couple.end[1]};
    return hazard::date_pieces(cursor, horizon, cuts, rate_at);
}

/// Exponentielle unité du temps du n-ième accouchement de l'année.
[[nodiscard]] double delivery_clock(const rng::StreamKey& key, PersonId mother, std::uint32_t n) noexcept {
    return hazard::unit_exponential(
        rng::uniform(key, mother, rng::EventRank{n}, draws::draw_index(0, draws::birth::kTime)));
}

[[nodiscard]] bool delivery_twins(const FertilityParams& f, const rng::StreamKey& key, PersonId mother,
                                  std::uint32_t n) noexcept {
    return rng::uniform(key, mother, rng::EventRank{n}, draws::draw_index(0, draws::birth::kTwins)) < f.p_twins;
}

/// Accouchement de rang n à la date donnée : jumeaux, sexe et diplôme des enfants.
[[nodiscard]] Delivery make_delivery(const FertilityParams& f, const EngineParams& lois,
                                     const rng::StreamKey& key, PersonId mother, std::uint32_t n,
                                     Date date) noexcept {
    const rng::EventRank rank{n};
    Delivery d;
    d.date = date;
    d.children = delivery_twins(f, key, mother, n) ? 2 : 1;
    for (std::uint8_t k = 0; k < d.children; ++k) {
        const double u_sex = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::sex(k)));
        const double u_dipl = rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::diploma(k)));
        d.sex[k] = u_sex < f.p_female ? Sex::Female : Sex::Male;
        d.diploma[k] = tirer_diplome(lois.diplomes.de(d.sex[k], static_cast<int>(year_of(date))), u_dipl);
        d.effet_salaire[k] = lois.salaire.effet(
            tirer_normale(rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::effet_salaire(k, 0))),
                          rng::uniform(key, mother, rank, draws::draw_index(0, draws::birth::effet_salaire(k, 1)))));
    }
    return d;
}

/// Date d'effet du premier passage de e sur [cursor, …), ou nullopt.
[[nodiscard]] std::optional<Date> passage_date(const DeliveryPieces& pieces, Date cursor, double e) noexcept {
    const std::optional<double> tau = hazard::first_passage(pieces.view(), e);
    if (!tau) {
        return std::nullopt;
    }
    return cursor + days{static_cast<days::rep>(hazard::effect_offset(*tau))};
}

/// Accouchements d'une mère dans [cursor, horizon), risque de base (sans alignement).
[[nodiscard]] Slot draw_deliveries(const FertilityParams& f, const EngineParams& lois, const HazardScales& scales,
                                   const rng::StreamKey& key, PersonId mother, const Mother& who, Date cursor,
                                   Date horizon) noexcept {
    Slot slot;
    for (std::uint32_t n = 0; n < 2 && cursor < horizon; ++n) {
        const auto pieces = delivery_pieces(f, scales, who, cursor, horizon);
        const std::optional<Date> date = passage_date(pieces, cursor, delivery_clock(key, mother, n));
        if (!date) {
            break;
        }
        slot.deliveries[slot.count++] = make_delivery(f, lois, key, mother, n, *date);
        cursor = *date + f.min_gap;
    }
    return slot;
}

/// Exposition d'une mère visée par une cible d'alignement : son curseur et son
/// horizon, ses deux horloges, et le risque cumulé de son premier accouchement.
struct Exposure {
    Date cursor;
    Date horizon;
    double e1;
    double e2;
    double lambda1;
};

/// Date du premier accouchement avec le multiplicateur θ, s'il est retenu
/// (θ >= t₁) ; le plafond à Λ₁ absorbe l'arrondi (engine/alignment.hpp).
[[nodiscard]] Date first_delivery_at(const FertilityParams& f, const HazardScales& scales, const Mother& who,
                                     const Exposure& x, double theta) noexcept {
    const auto pieces = delivery_pieces(f, scales, who, x.cursor, x.horizon);
    const std::optional<Date> d = passage_date(pieces, x.cursor, std::min(x.e1 / theta, x.lambda1));
    assert(d.has_value());
    return *d;
}

/// Second accouchement de l'année avec le multiplicateur θ (le premier étant
/// retenu) : date, ou nullopt. Croissant en θ : le premier accouchement avance,
/// la fenêtre du second s'allonge et E₂/θ diminue.
[[nodiscard]] std::optional<Date> second_delivery_at(const FertilityParams& f, const HazardScales& scales,
                                                     const Mother& who, const Exposure& x, double theta,
                                                     bool clamp) noexcept {
    const Date cursor2 = first_delivery_at(f, scales, who, x, theta) + f.min_gap;
    if (cursor2 >= x.horizon) {
        return std::nullopt;
    }
    const auto pieces = delivery_pieces(f, scales, who, cursor2, x.horizon);
    const double lambda2 = hazard::cumulative(pieces.view());
    const double e = x.e2 / theta;
    if (!clamp && e > lambda2) {
        return std::nullopt;
    }
    return passage_date(pieces, cursor2, std::min(e, lambda2));
}

/// Seuil d'activation du second accouchement : plus petit θ de ]t₁, cap] où il a
/// lieu, à la résolution du double près (dichotomie en échelle logarithmique) ;
/// +∞ s'il n'a pas lieu en θ = cap.
[[nodiscard]] double second_threshold(const FertilityParams& f, const HazardScales& scales, const Mother& who,
                                      const Exposure& x, double t1, double cap) noexcept {
    if (!(t1 < cap) || !second_delivery_at(f, scales, who, x, cap, false)) {
        return std::numeric_limits<double>::infinity();
    }
    double lo = t1;  // pas de second accouchement (ou à la limite)
    double hi = cap;  // second accouchement
    for (int it = 0; it < 200; ++it) {
        const double mid = lo > 0.0 ? std::sqrt(lo * hi) : 0.5 * hi;
        if (!(mid > lo && mid < hi)) {
            break;  // lo et hi sont deux doubles consécutifs
        }
        (second_delivery_at(f, scales, who, x, mid, false) ? hi : lo) = mid;
    }
    return hi;
}

struct NewChild {
    PersonId mother;
    PersonId other_parent;  // invalide : pas de second parent
    HouseholdId household;
    Date birth;
    Sex sex;
    Diploma diploma;
    MilliLog effet_salaire;
};

}  // namespace

void Births::run(View<access> v, const YearContext& ctx) const noexcept {
    const FertilityParams& f = params_->fertility;
    const EngineParams& lois = *params_;
    const HazardScales& scales = *ctx.scales;
    const Date jan1 = first_day_of(ctx.year);
    const Date next_jan1 = first_day_of(ctx.year + years{1});
    const rng::StreamKey key{ctx.seed, rng::StreamId::Naissances, ctx.year, ctx.replication};

    const auto sex = v.read<persons::Sex>();
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const std::size_t n_persons = sex.size();

    // Dernier accouchement de chaque personne (date de naissance de son plus jeune enfant), et nombre
    // d'enfants.
    std::vector<std::optional<Date>> last_delivery(n_persons);
    std::vector<std::uint32_t> enfants(n_persons, 0);
    {
        const auto parent = v.read<filiations::Parent>();
        const auto child = v.read<filiations::Child>();
        for (const FiliationId fl : v.rows<Filiations>()) {
            std::optional<Date>& lb = last_delivery[parent[fl].value()];
            const Date bc = birth[child[fl]];
            ++enfants[parent[fl].value()];
            if (!lb || bc > *lb) {
                lb = bc;
            }
        }
    }

    // Mères possibles, dans l'ordre des identifiants.
    const YearRange ages = f.exposed_ages();
    std::vector<PersonId> mothers;
    for (const PersonId p : v.rows<Persons>()) {
        if (sex[p] == Sex::Female && (!death[p] || *death[p] > jan1) && add_years(birth[p], ages.min) < next_jan1 &&
            add_years(birth[p], ages.max) > jan1) {
            mothers.push_back(p);
        }
    }

    // Unions qui touchent l'année, triées par personne : elles donnent la vie en
    // couple de la mère, donc son risque, puis le second parent de l'enfant
    // (partenaire de l'union qui couvre la date de naissance).
    std::vector<std::pair<PersonId, UnionId>> unions_of;
    std::vector<Mother> who(mothers.size());
    {
        const auto a = v.read<unions::PartnerA>();
        const auto b = v.read<unions::PartnerB>();
        const auto start = v.read<unions::Start>();
        const auto end = v.read<unions::End>();
        for (const UnionId u : v.rows<Unions>()) {
            if (!end[u] || *end[u] >= jan1) {
                unions_of.emplace_back(a[u], u);
                unions_of.emplace_back(b[u], u);
            }
        }
        std::ranges::sort(unions_of);
        auto it = unions_of.begin();
        for (std::size_t k = 0; k < mothers.size(); ++k) {  // mères et unions dans le même ordre
            who[k].birth = birth[mothers[k]];
            who[k].enfants = enfants[mothers[k].value()];
            while (it != unions_of.end() && it->first < mothers[k]) {
                ++it;
            }
            for (; it != unions_of.end() && it->first == mothers[k]; ++it) {
                if (!end[it->second] || *end[it->second] > jan1) {
                    who[k].couple.add(start[it->second], end[it->second]);
                }
            }
        }
    }

    // Exposition d'une mère : [curseur, horizon), le curseur après le délai minimal
    // depuis son dernier accouchement, l'horizon à son décès (fixé à l'étape a).
    const auto window = [&](PersonId m) {
        const Date horizon = death[m] ? std::min(*death[m], next_jan1) : next_jan1;
        Date cursor = jan1;
        if (const std::optional<Date>& lb = last_delivery[m.value()]) {
            cursor = std::max(cursor, *lb + f.min_gap);
        }
        return std::pair{cursor, horizon};
    };

    // Alignement (engine/alignment.hpp), pour les mères d'une bande visée :
    //   a. seuils du premier accouchement, t₁ = E₁/Λ₁, de poids 1 + jumeaux ;
    //   b. majorant de la coupure par bande, résolu sur les premiers accouchements
    //      seuls : les seconds ne font qu'ajouter des événements, la coupure finale
    //      ne peut être que plus basse ;
    //   c. seuil du second accouchement de l'année, par dichotomie sur le tirage
    //      lui-même, pour les seules mères dont t₁ est sous ce majorant ;
    //   d. θ par bande sur tous les seuils, et accouchements retenus par mère.
    const YearTargets targets{params_->alignment, ctx.year, DemographicEvent::Birth};
    const std::size_t n_mothers = mothers.size();
    std::vector<std::uint32_t> band(n_mothers, YearTargets::kNoBand);
    std::vector<std::uint8_t> n_selected(n_mothers, 0);
    std::vector<Exposure> exposure(n_mothers);
    std::vector<Count> exposed(targets.bands().size(), Count{0});
    BandSolutions solved;
    if (!targets.empty()) {
        for (const PersonId p : v.rows<Persons>()) {
            if (sex[p] == Sex::Female && (!death[p] || *death[p] > jan1)) {
                if (const std::uint32_t b = targets.band_of(Sex::Female, age_reached(ctx.year, birth[p]));
                    b != YearTargets::kNoBand) {
                    exposed[b] += Count{1};
                }
            }
        }
        std::vector<std::uint32_t> members;  // indices dans `mothers`
        for (std::size_t k = 0; k < n_mothers; ++k) {
            band[k] = targets.band_of(Sex::Female, age_reached(ctx.year, birth[mothers[k]]));
            if (band[k] != YearTargets::kNoBand) {
                members.push_back(static_cast<std::uint32_t>(k));
            }
        }
        const auto nm = static_cast<std::int64_t>(members.size());

        // a.
        std::vector<Threshold> first(members.size());
        std::vector<std::uint32_t> member_band(members.size());
#pragma omp parallel for schedule(static) if (nm > kParallelMin)
        for (std::int64_t j = 0; j < nm; ++j) {
            const std::size_t k = members[static_cast<std::size_t>(j)];
            const PersonId m = mothers[k];
            const auto [cursor, horizon] = window(m);
            Exposure& x = exposure[k];
            x = Exposure{cursor, horizon, delivery_clock(key, m, 0), delivery_clock(key, m, 1), 0.0};
            if (cursor < horizon) {
                x.lambda1 = hazard::cumulative(delivery_pieces(f, scales, who[k], cursor, horizon).view());
            }
            const std::uint32_t weight = delivery_twins(f, key, m, 0) ? 2U : 1U;
            first[static_cast<std::size_t>(j)] =
                Threshold{activation_threshold(x.e1, x.lambda1), weight, threshold_key(k, 0)};
            member_band[static_cast<std::size_t>(j)] = band[k];
        }

        // b.
        std::vector<double> cap(targets.bands().size(), targets.bounds().max);
        {
            const BandSolutions first_only = solve_bands(targets, first, member_band, exposed);
            // Plus petit seuil non retenu de la bande (les non-retenus ne sont pas
            // triés quand tous les poids valent 1).
            for (std::size_t b = 0; b < cap.size(); ++b) {
                for (std::size_t j = first_only.offsets[b] + first_only.cells[b].selected;
                     j < first_only.offsets[b + 1]; ++j) {
                    cap[b] = std::min(cap[b], first_only.sorted[j].t);
                }
            }
        }

        // c. Candidates : t₁ sous le majorant de leur bande. Peu nombreuses (de
        //    l'ordre du dixième des mères), et la plupart écartées dès le premier
        //    essai en θ = majorant : la boucle ne passe en parallèle que si elles
        //    sont nombreuses.
        std::vector<std::size_t> candidates;  // indices dans `members`
        for (std::size_t j = 0; j < members.size(); ++j) {
            if (first[j].t <= cap[band[members[j]]]) {
                candidates.push_back(j);
            }
        }
        std::vector<Threshold> all(first);
        std::vector<Threshold> second(candidates.size(), Threshold{0.0, 0, 0});
        const auto nc = static_cast<std::int64_t>(candidates.size());
#pragma omp parallel for schedule(dynamic, 64) if (nc > kParallelMin)
        for (std::int64_t c = 0; c < nc; ++c) {
            const std::size_t j = candidates[static_cast<std::size_t>(c)];
            const std::size_t k = members[j];
            const PersonId m = mothers[k];
            const double t2 = second_threshold(f, scales, who[k], exposure[k], first[j].t, cap[band[k]]);
            if (t2 < std::numeric_limits<double>::infinity()) {
                second[static_cast<std::size_t>(c)] =
                    Threshold{t2, delivery_twins(f, key, m, 1) ? 2U : 1U, threshold_key(k, 1)};
            }
        }
        for (std::size_t c = 0; c < candidates.size(); ++c) {
            if (second[c].weight > 0) {
                all.push_back(second[c]);
                member_band.push_back(member_band[candidates[c]]);
            }
        }

        // d.
        solved = solve_bands(targets, all, member_band, exposed);
        for (std::size_t b = 0; b < solved.cells.size(); ++b) {
            for (const Threshold& t : solved.selected(b)) {
                ++n_selected[threshold_index(t.key)];
            }
        }
    }

    // Tirages, en parallèle, dans des emplacements préalloués. Hors bande visée :
    // risque de base (tâche 6). Dans une bande visée : les accouchements retenus,
    // datés avec le multiplicateur θ de la bande.
    std::vector<Slot> slots(n_mothers);
    const auto n = static_cast<std::int64_t>(n_mothers);
#pragma omp parallel for schedule(static) if (n > kParallelMin)
    for (std::int64_t kk = 0; kk < n; ++kk) {
        const auto k = static_cast<std::size_t>(kk);
        const PersonId m = mothers[k];
        Slot& slot = slots[k];
        if (band[k] == YearTargets::kNoBand) {
            const auto [cursor, horizon] = window(m);
            slot = draw_deliveries(f, lois, scales, key, m, who[k], cursor, horizon);
            continue;
        }
        const double theta = solved.cells[band[k]].theta;
        if (n_selected[k] >= 1) {
            const Date d1 = first_delivery_at(f, scales, who[k], exposure[k], theta);
            slot.deliveries[slot.count++] = make_delivery(f, lois, key, m, 0, d1);
        }
        if (n_selected[k] == 2) {
            const std::optional<Date> d2 = second_delivery_at(f, scales, who[k], exposure[k], theta, true);
            assert(d2.has_value());
            if (d2) {
                slot.deliveries[slot.count++] = make_delivery(f, lois, key, m, 1, *d2);
            }
        }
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
                    newborns.push_back(NewChild{m, other, household[m], d.date, d.sex[c], d.diploma[c],
                                                 d.effet_salaire[c]});
                }
            }
        }
    }

    // Journal d'alignement : une ligne par bande visée.
    for (std::size_t b = 0; b < targets.bands().size(); ++b) {
        append_alignment_log(v, ctx.year, targets.bands()[b], exposed[b], solved.cells[b]);
    }

    // Ajouts, en série. Aucune vue de Persons n'est utilisée après le premier ajout.
    auto suivant = static_cast<PersonId::rep>(v.rows<Persons>().size());
    for (const NewChild& c : newborns) {
        const EtatInaptitude sante =
            tirer_inaptitude(params_->labour.inaptitude, ctx.seed, ctx.replication, PersonId{suivant}, c.sex, c.diploma,
                             c.birth, params_->diplomes.de(c.sex, static_cast<int>(year_of(c.birth))));
        const PersonId child = v.append<Persons>(
            Field<persons::Sex>{c.sex}, Field<persons::Diploma>{c.diploma}, Field<persons::BirthDate>{c.birth},
            Field<persons::DeathDate>{std::nullopt}, Field<persons::Household>{c.household},
            Field<persons::PlannedRetirement>{std::nullopt}, Field<persons::PlannedEffetRg>{std::nullopt},
            Field<persons::SearchSince>{std::nullopt}, Field<persons::Versant>{std::nullopt},
            Field<persons::DebutActivite>{std::nullopt}, Field<persons::DepartAnticipe>{std::nullopt},
            Field<persons::DateDepart>{std::nullopt}, Field<persons::PlannedProgressive>{std::nullopt},
            Field<persons::EffetSalaire>{c.effet_salaire}, Field<persons::Arrivee>{std::nullopt},
            Field<persons::RangAvpf>{tirer_rang_avpf(ctx.seed, ctx.replication, PersonId{suivant})},
            Field<persons::Inaptitude>{sante.etat}, Field<persons::DebutInaptitude>{sante.debut});
        ++suivant;
        v.append<Filiations>(Field<filiations::Parent>{c.mother}, Field<filiations::Child>{child},
                             Field<filiations::Upbringing>{Upbringing::Raised});
        if (c.other_parent.is_valid()) {
            v.append<Filiations>(Field<filiations::Parent>{c.other_parent}, Field<filiations::Child>{child},
                                 Field<filiations::Upbringing>{Upbringing::Raised});
        }
    }
}

}  // namespace microsim
