#include "microsim/population/synthetic.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/rng/streams.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

// Organisation
// ------------
// 1. Phase parallèle (OpenMP) : les foyers d'origine sont répartis en blocs de
//    kChunk foyers. Chaque bloc remplit un Batch, tampon en colonnes où les
//    personnes sont désignées par leur indice dans le bloc. Un foyer ne lit que
//    les paramètres et son propre flux aléatoire : le contenu d'un bloc ne dépend
//    pas du thread qui le calcule.
// 2. Phase série : les blocs sont ajoutés à la population dans leur ordre, avec
//    renumérotation (sommes préfixes des personnes et des ménages secondaires).
//
// Pas d'allocation par individu : les vecteurs d'un bloc croissent par
// doublement, et le tampon de travail d'un foyer (ses unions) est vidé sans
// être libéré.

namespace microsim {

namespace {

using std::chrono::days;
using std::chrono::months;
using std::chrono::year_month;
using std::chrono::year_month_day;
using std::chrono::years;

constexpr std::uint32_t kChunk = 256;
constexpr std::uint32_t kPrimary = 0;  // ménage principal du foyer (sinon : k-ième ménage secondaire)

// --- Dates ------------------------------------------------------------------------

[[nodiscard]] Date plus_days(Date d, std::int64_t n) noexcept {
    return d + days{static_cast<days::rep>(n)};
}

[[nodiscard]] std::int64_t days_between(Date a, Date b) noexcept {
    return static_cast<std::int64_t>((b - a).count());
}

/// Intervalle de dates, bornes incluses ; vide si lo > hi.
struct Window {
    Date lo;
    Date hi;

    [[nodiscard]] bool empty() const noexcept { return lo > hi; }
    [[nodiscard]] bool contains(Date d) const noexcept { return lo <= d && d <= hi; }
    [[nodiscard]] Window operator&(const Window& o) const noexcept {
        return {std::max(lo, o.lo), std::min(hi, o.hi)};
    }
};

// --- Lois bornées (inversion d'une uniforme de ]0, 1[) ------------------------------

[[nodiscard]] std::int64_t uniform_int(double u, std::int64_t lo, std::int64_t hi) noexcept {
    assert(lo <= hi);
    const double n = static_cast<double>(hi - lo) + 1.0;
    const auto k = static_cast<std::int64_t>(u * n);
    return lo + std::min(k, hi - lo);
}

[[nodiscard]] Date uniform_date(double u, Window w) noexcept {
    assert(!w.empty());
    return plus_days(w.lo, uniform_int(u, 0, days_between(w.lo, w.hi)));
}

[[nodiscard]] std::int64_t uniform_days(double u, DayRange r) noexcept {
    return uniform_int(u, static_cast<std::int64_t>(r.min.count()), static_cast<std::int64_t>(r.max.count()));
}

[[nodiscard]] bool bernoulli(double u, double p) noexcept {
    return u < p;  // p = 0 : jamais ; p = 1 : toujours (u < 1)
}

template <std::size_t N>
[[nodiscard]] std::size_t categorical(double u, const std::array<double, N>& w) noexcept {
    double total = 0.0;
    for (const double x : w) {
        total += x;
    }
    const double target = u * total;
    double acc = 0.0;
    std::size_t last_positive = 0;
    for (std::size_t i = 0; i < N; ++i) {
        if (w[i] > 0.0) {
            last_positive = i;
            acc += w[i];
            if (target < acc) {
                return i;
            }
        }
    }
    return last_positive;  // arrondi : la dernière modalité de poids non nul
}

/// Date de w de mois et jour donnés, la plus proche de `near` ; absente si w n'en
/// contient pas (un 29 février n'existe que les années bissextiles).
[[nodiscard]] std::optional<Date> nearest_month_day(Window w, Date near, std::chrono::month m, std::chrono::day d) {
    if (w.empty()) {
        return std::nullopt;
    }
    std::optional<Date> best;
    const int y0 = static_cast<int>(year_of(w.lo));
    const int y1 = static_cast<int>(year_of(w.hi));
    for (int y = y0; y <= y1; ++y) {
        const year_month_day ymd{Year{y}, m, d};
        if (!ymd.ok()) {
            continue;
        }
        const Date c{ymd};
        if (w.contains(c) && (!best || std::abs(days_between(near, c)) < std::abs(days_between(near, *best)))) {
            best = c;
        }
    }
    return best;
}

// --- Aléa ---------------------------------------------------------------------------

/// Motif d'un tirage : champ de 8 bits du rang (voir UnitRng).
enum class DrawPurpose : std::uint8_t {
    Sex = 1,
    Diploma = 2,
    Birth = 3,
    Death = 4,
    LeaveHome = 5,
    Twins = 6,
    Upbringing = 7,
    UnionStart = 10,
    UnionEnd = 11,
    UnionMarriage = 12,
    UnionChildren = 13,
    OutsideChildren = 14,
    // 20 et 21 : fin des études et départ en retraite, jusqu'à J5. Valeurs non réutilisées.
    Spell = 22,
    Arrivee = 23,
    EffetSalaire = 24,
};

/// Seul point de tirage du générateur. Flux : clé (graine, PopulationSynthetique,
/// T0), entité HouseholdId{u} du foyer d'origine. Rang sur 32 bits :
///
///   31..24  personne locale (indice dans le foyer, < 256)
///   23..16  motif (DrawPurpose)
///   15..0   séquence (numéro d'union, d'épisode…)
///
/// Le triplet (personne, motif, séquence) désigne un seul besoin ; l'indice de
/// tirage (DrawIndex) numérote les uniformes de ce besoin. Changer un motif ne
/// décale aucun autre tirage.
class UnitRng {
public:
    UnitRng(const rng::StreamKey& key, HouseholdId unit) noexcept : key_{&key}, unit_{unit} {}

    template <std::size_t N>
    [[nodiscard]] std::array<double, N> draws(DrawPurpose purpose, std::uint32_t person, std::uint32_t seq) const noexcept {
        assert(person <= 0xFFU && "plus de 256 personnes dans un foyer (check_params)");
        assert(seq <= 0xFFFFU && "séquence hors du champ de 16 bits (check_params)");
        const std::uint32_t rank =
            (person << 24U) | (std::uint32_t{static_cast<std::uint8_t>(purpose)} << 16U) | seq;
        return rng::uniforms<N>(*key_, unit_, rng::EventRank{rank});
    }

private:
    const rng::StreamKey* key_;
    HouseholdId unit_;
};

// --- Tampon d'un bloc -----------------------------------------------------------------

/// Population d'un bloc de foyers, en colonnes ; personnes désignées par leur indice
/// dans le bloc.
struct Batch {
    // Personnes.
    std::vector<Sex> sex;
    std::vector<Diploma> diploma;
    std::vector<MilliLog> effet_salaire;
    std::vector<Date> birth;
    std::vector<std::optional<Date>> death;
    std::vector<std::uint32_t> household;  // kPrimary, ou k >= 1 : k-ième ménage secondaire du foyer
    // Par foyer.
    std::vector<std::uint32_t> unit_persons;
    std::vector<std::uint32_t> unit_secondary;
    // Unions.
    std::vector<std::uint32_t> u_a;
    std::vector<std::uint32_t> u_b;
    std::vector<Date> u_start;
    std::vector<std::optional<Date>> u_end;
    std::vector<UnionEndReason> u_reason;
    std::vector<std::optional<Date>> u_marriage;
    // Filiations.
    std::vector<std::uint32_t> f_parent;
    std::vector<std::uint32_t> f_child;
    std::vector<Upbringing> f_upbringing;
    // Épisodes, contigus et chronologiques par personne.
    std::vector<std::uint32_t> e_person;
    std::vector<Date> e_start;
    std::vector<std::optional<Date>> e_end;
    std::vector<EpisodeState> e_state;
    std::vector<Cents> e_wage;
};

// --- Génération d'un foyer d'origine ----------------------------------------------------

/// Union du référent, telle que la voient les enfants qui en naissent.
struct LocalUnion {
    std::uint32_t partner;  // indice local
    Date start;
    std::optional<Date> end;
    UnionEndReason reason;
};

class UnitGenerator {
public:
    UnitGenerator(const SyntheticParams& params, const EngineParams& engine, const ValidationBounds& bounds,
                  const rng::StreamKey& key, Batch& batch) noexcept
        : p_{params},
          engine_{engine},
          b_{bounds},
          key_{key},
          batch_{batch},
          t0_{first_day_of(params.t0)},
          last_day_{plus_days(t0_, -1)} {}

    void run(std::uint32_t unit) {
        const UnitRng rng{key_, HouseholdId{unit}};
        rng_ = &rng;
        base_ = static_cast<std::uint32_t>(batch_.birth.size());
        n_local_ = 0;
        secondary_ = 0;
        unions_.clear();

        // 1. Référent, vivant à T0.
        const std::uint32_t ref = n_local_;
        const Window ref_window{add_years(t0_, -p_.ages.reference.max), add_years(t0_, -p_.ages.reference.min)};
        const auto rb = rng.draws<3>(DrawPurpose::Birth, ref, 0);  // position, 29 février, 1er janvier
        const Date ref_birth = calendar_edges(uniform_date(rb[0], ref_window), ref_window, rb[1], rb[2]);
        const Sex ref_sex = rng.draws<1>(DrawPurpose::Sex, ref, 0)[0] < 0.5 ? Sex::Male : Sex::Female;
        add_person(ref_sex, ref_birth, std::nullopt, kPrimary);

        // 2. Unions successives du référent, chacune suivie des enfants qui en naissent.
        std::optional<Date> prev_end;
        for (std::uint32_t k = 0; k < p_.unions.max_unions; ++k) {
            if (!add_union(k, ref, ref_birth, ref_sex, prev_end)) {
                break;
            }
            const LocalUnion lu = unions_.back();
            const auto nc = rng.draws<1>(DrawPurpose::UnionChildren, ref, k);
            const std::size_t count = categorical(nc[0], p_.children.per_union_weights);
            const Window period{lu.start, lu.end ? *lu.end : last_day_};
            for (std::size_t i = 0; i < count; ++i) {
                add_child(ref, lu.partner, period, &lu);
            }
            if (!lu.end) {
                break;  // union en cours à T0
            }
            prev_end = lu.end;
        }

        // 3. Enfants du référent seul (hors union, ou d'un parent absent du modèle).
        const auto no = rng.draws<1>(DrawPurpose::OutsideChildren, ref, 0);
        const std::size_t outside = categorical(no[0], p_.children.outside_union_weights);
        for (std::size_t i = 0; i < outside; ++i) {
            add_child(ref, std::nullopt, Window{ref_birth, last_day_}, nullptr);
        }

        // 4. Épisodes de chaque personne, dans l'ordre des personnes.
        for (std::uint32_t local = 0; local < n_local_; ++local) {
            add_career(local);
        }

        batch_.unit_persons.push_back(n_local_);
        batch_.unit_secondary.push_back(secondary_);
        rng_ = nullptr;
    }

private:
    [[nodiscard]] std::uint32_t at(std::uint32_t local) const noexcept { return base_ + local; }
    [[nodiscard]] Date birth_of(std::uint32_t local) const noexcept { return batch_.birth[at(local)]; }
    [[nodiscard]] std::optional<Date> death_of(std::uint32_t local) const noexcept { return batch_.death[at(local)]; }

    /// Cas limites de calendrier sur une date tirée dans w : 29 février, puis 1er janvier.
    [[nodiscard]] Date calendar_edges(Date d, Window w, double u_feb29, double u_jan1) const {
        if (bernoulli(u_feb29, p_.edge.birth_feb29)) {
            if (const auto c = nearest_month_day(w, d, std::chrono::February, std::chrono::day{29})) {
                return *c;
            }
        }
        if (bernoulli(u_jan1, p_.edge.birth_jan1)) {
            if (const auto c = nearest_month_day(w, d, std::chrono::January, std::chrono::day{1})) {
                return *c;
            }
        }
        return d;
    }

    /// Nouvelle personne ; son diplôme est tiré ici. Renvoie son indice local.
    std::uint32_t add_person(Sex sex, Date birth, std::optional<Date> death, std::uint32_t household) {
        const std::uint32_t local = n_local_++;
        const auto dd = rng_->draws<1>(DrawPurpose::Diploma, local, 0);
        batch_.sex.push_back(sex);
        batch_.diploma.push_back(
            tirer_diplome(engine_.diplomes.de(sex, static_cast<int>(year_of(birth))), dd[0]));
        const auto e = rng_->draws<2>(DrawPurpose::EffetSalaire, local, 0);
        batch_.effet_salaire.push_back(engine_.salaire.effet(tirer_normale(e[0], e[1])));
        batch_.birth.push_back(birth);
        batch_.death.push_back(death);
        batch_.household.push_back(household);
        return local;
    }

    /// Union k du référent. Faux si elle n'a pas lieu (décidé avant tout tirage de date).
    bool add_union(std::uint32_t k, std::uint32_t ref, Date ref_birth, Sex ref_sex, std::optional<Date> prev_end) {
        const UnitRng& rng = *rng_;
        const auto& law = p_.unions;

        // Début : première union selon l'âge du référent ; les suivantes après la fin
        // de la précédente.
        const auto s = rng.draws<3>(DrawPurpose::UnionStart, ref, k);  // a lieu, position, cas limite
        Date start;
        if (k == 0) {
            if (!bernoulli(s[0], law.p_first)) {
                return false;
            }
            const Window w{add_years(ref_birth, law.first_union_age.min), add_years(ref_birth, law.first_union_age.max)};
            start = uniform_date(s[1], w);
            if (bernoulli(s[2], p_.edge.union_at_min_age)) {
                start = add_years(ref_birth, b_.min_union_age);
            }
        } else {
            if (!prev_end || !bernoulli(s[0], law.p_repartner)) {
                return false;
            }
            start = plus_days(*prev_end, uniform_days(s[1], law.gap_between));
            if (bernoulli(s[2], p_.edge.repartner_same_day)) {
                start = *prev_end;
            }
        }
        if (start > last_day_) {
            return false;
        }

        // Conjoint : majeur au début, vivant à T0 sous l'âge maximal, écart d'âge borné.
        const std::uint32_t partner = n_local_;
        const Window adult{add_years(t0_, -p_.ages.max_alive), add_years(start, -b_.min_union_age)};
        const Window w = adult & Window{plus_days(ref_birth, law.partner_birth_offset.min.count()),
                                        plus_days(ref_birth, law.partner_birth_offset.max.count())};
        if (w.empty()) {
            return false;
        }
        const auto pb = rng.draws<4>(DrawPurpose::Birth, partner, 0);  // position, âge minimal, 29 février, 1er janvier
        Date partner_birth = calendar_edges(uniform_date(pb[0], w), w, pb[2], pb[3]);
        if (bernoulli(pb[1], p_.edge.partner_at_min_age) && w.contains(adult.hi)) {
            partner_birth = adult.hi;  // exactement l'âge minimal au début de l'union
        }
        const bool same_sex = rng.draws<1>(DrawPurpose::Sex, partner, 0)[0] < law.p_same_sex;
        const Sex partner_sex = same_sex ? ref_sex : (ref_sex == Sex::Male ? Sex::Female : Sex::Male);

        // Fin : en cours à T0, séparation, ou veuvage (décès du conjoint à la date de fin).
        const auto e = rng.draws<2>(DrawPurpose::UnionEnd, ref, k);  // durée, veuvage
        std::optional<Date> end = plus_days(start, uniform_days(e[0], law.duration));
        UnionEndReason reason = UnionEndReason::Separation;
        std::optional<Date> partner_death;
        if (*end > last_day_) {
            end.reset();
            reason = UnionEndReason::Ongoing;
        } else if (bernoulli(e[1], law.p_widowhood)) {
            reason = UnionEndReason::Widowhood;
            partner_death = end;
        }

        // Mariage éventuel, dans [début, fin) et au plus tard la veille de T0.
        const auto m = rng.draws<2>(DrawPurpose::UnionMarriage, ref, k);  // marié, date
        std::optional<Date> marriage;
        if (bernoulli(m[0], law.p_married)) {
            const Window mw = Window{start, end ? plus_days(*end, -1) : last_day_} &
                              Window{plus_days(start, law.marriage_delay.min.count()),
                                     plus_days(start, law.marriage_delay.max.count())};
            if (!mw.empty()) {
                marriage = uniform_date(m[1], mw);
            }
        }

        // Ménage à T0 : le conjoint en cours et le conjoint décédé (dernier ménage)
        // sont dans le ménage principal ; un ex-conjoint a son propre ménage.
        const std::uint32_t household = reason == UnionEndReason::Separation ? ++secondary_ : kPrimary;
        add_person(partner_sex, partner_birth, partner_death, household);

        batch_.u_a.push_back(at(ref));
        batch_.u_b.push_back(at(partner));
        batch_.u_start.push_back(start);
        batch_.u_end.push_back(end);
        batch_.u_reason.push_back(reason);
        batch_.u_marriage.push_back(marriage);
        unions_.push_back(LocalUnion{partner, start, end, reason});
        return true;
    }

    /// Enfant du parent `a` (et du conjoint `b` s'il y en a un), né dans `period`.
    /// Rien si aucune date n'est possible (décidé avant le tirage de la date).
    void add_child(std::uint32_t a, std::optional<std::uint32_t> b, Window period, const LocalUnion* lu) {
        const std::uint32_t child = n_local_;
        const UnitRng& rng = *rng_;

        // Fenêtre valide (bornes de validation) et fenêtre courante (paramètres).
        Window valid = period & Window{period.lo, last_day_};
        Window normal = valid;
        const auto restrict_parent = [&](std::uint32_t parent) {
            const Date pb = birth_of(parent);
            valid = valid & Window{add_years(pb, b_.min_parent_gap), add_years(pb, b_.max_parent_gap)};
            if (const auto d = death_of(parent)) {
                valid.hi = std::min(valid.hi, *d);
            }
            normal = normal & Window{add_years(pb, p_.children.parent_age.min), add_years(pb, p_.children.parent_age.max)};
        };
        restrict_parent(a);
        if (b) {
            restrict_parent(*b);
        }
        normal = normal & valid;

        // Tirages : position, écart minimal, écart maximal, début d'union, décès du
        // conjoint, 29 février, 1er janvier, parent de référence des écarts.
        const auto d = rng.draws<8>(DrawPurpose::Birth, child, 0);
        const Date gap_parent_birth = birth_of(b && d[7] >= 0.5 ? *b : a);
        std::optional<Date> birth;
        const auto try_edge = [&](double u, double prob, Date candidate) {
            if (!birth && bernoulli(u, prob) && valid.contains(candidate)) {
                birth = candidate;
            }
        };
        try_edge(d[1], p_.edge.parent_gap_min, add_years(gap_parent_birth, b_.min_parent_gap));
        try_edge(d[2], p_.edge.parent_gap_max, add_years(gap_parent_birth, b_.max_parent_gap));
        if (lu != nullptr) {
            try_edge(d[3], p_.edge.birth_on_union_start, lu->start);
            if (lu->reason == UnionEndReason::Widowhood) {
                try_edge(d[4], p_.edge.birth_on_partner_death, *lu->end);
            }
        }
        if (!birth) {
            if (normal.empty()) {
                return;
            }
            birth = calendar_edges(uniform_date(d[0], normal), normal, d[5], d[6]);
        }
        create_child(a, b, *birth, lu);

        // Jumeau : même date de naissance, mêmes parents ; pas de triplés.
        if (bernoulli(rng.draws<1>(DrawPurpose::Twins, child, 0)[0], p_.children.p_twins)) {
            create_child(a, b, *birth, lu);
        }
    }

    void create_child(std::uint32_t a, std::optional<std::uint32_t> b, Date birth, const LocalUnion* lu) {
        const std::uint32_t child = n_local_;
        const UnitRng& rng = *rng_;
        const Sex sex = rng.draws<1>(DrawPurpose::Sex, child, 0)[0] < 0.5 ? Sex::Male : Sex::Female;

        const auto x = rng.draws<2>(DrawPurpose::Death, child, 0);  // décès, date
        std::optional<Date> death;
        if (bernoulli(x[0], p_.children.p_death)) {
            death = uniform_date(x[1], Window{birth, last_day_});
        }

        // Ménage à T0 : chez le référent tant que l'âge de départ n'est pas atteint
        // (et pour un enfant décédé : dernier ménage) ; sinon son propre ménage.
        const auto l = rng.draws<1>(DrawPurpose::LeaveHome, child, 0);
        const auto leave = years{static_cast<years::rep>(uniform_int(
            l[0], p_.children.leave_home_age.min.count(), p_.children.leave_home_age.max.count()))};
        const bool at_home = death.has_value() || add_years(birth, leave) > t0_;
        const std::uint32_t household = at_home ? kPrimary : ++secondary_;
        add_person(sex, birth, death, household);

        batch_.f_parent.push_back(at(a));
        batch_.f_child.push_back(at(child));
        batch_.f_upbringing.push_back(Upbringing::Raised);
        if (b) {
            // Un parent séparé n'a pas toujours élevé l'enfant.
            Upbringing up = Upbringing::Raised;
            if (lu != nullptr && lu->reason == UnionEndReason::Separation &&
                !bernoulli(rng.draws<1>(DrawPurpose::Upbringing, child, 0)[0], p_.children.p_raised_by_ex)) {
                up = Upbringing::NotRaised;
            }
            batch_.f_parent.push_back(at(*b));
            batch_.f_child.push_back(at(child));
            batch_.f_upbringing.push_back(up);
        }
    }

    /// Épisode [start, end). Une fin égale à la date de fin de la personne (décès ou
    /// T0) est le décès, ou un épisode en cours à T0.
    void push_episode(std::uint32_t local, EpisodeState state, Date start, Date end, Date end_date, Cents wage) {
        assert(start < end && end <= end_date);
        std::optional<Date> stored = end;
        if (end == end_date && !death_of(local)) {
            stored.reset();
        }
        batch_.e_person.push_back(at(local));
        batch_.e_start.push_back(start);
        batch_.e_end.push_back(stored);
        batch_.e_state.push_back(state);
        batch_.e_wage.push_back(wage);
    }

    /// Historique d'épisodes, contigu, de l'âge d'entrée, ou de l'arrivée, jusqu'au décès ou à T0, comme si personne ne
    /// partait en retraite : le rejeu tire les départs et retire ce qui les suit.
    ///
    /// Mêmes risques que le module Transitions, par événements : une horloge sur le risque total de
    /// l'état, puis la destination, tirée selon les risques du jour où elle sonne. Même loi que les
    /// horloges par destination de Transitions, dont seuls les nombres communs entre scénarios ont besoin.
    void add_career(std::uint32_t local) {
        const Date birth = birth_of(local);
        const Date end_date = death_of(local).value_or(t0_);
        Date entry = add_years(birth, engine_.history_start_age);
        if (entry >= end_date) {
            return;
        }
        const LabourParams::Profil profil{batch_.sex[at(local)], batch_.diploma[at(local)],
                                          static_cast<int>(year_of(birth))};
        EpisodeState state = EpisodeState::Studies;
        const auto& tard = p_.arrivees;
        const auto a = rng_->draws<2>(DrawPurpose::Arrivee, local, 0);  // tardive, date
        if (bernoulli(a[0], tard.part[sex_index(profil.sex)])) {
            const Date arrivee =
                uniform_date(a[1], Window{add_years(birth, tard.age.min), add_years(birth, tard.age.max)});
            if (arrivee < end_date && arrivee > entry) {
                entry = arrivee;
                state = EpisodeState::Inactivity;
            }
        }
        Cents wage{0};
        std::optional<EmploiPrecedent> emploi;
        Date start = entry;
        for (std::uint32_t spell = 0;; ++spell) {
            const auto s = rng_->draws<4>(DrawPurpose::Spell, local, spell);  // horloge, destination, salaire (2)
            const std::optional<Exit> exit = next_exit(profil, birth, state, start, end_date, s[0], s[1]);
            push_episode(local, state, start, exit ? exit->date : end_date, end_date, wage);
            if (!exit) {
                return;
            }
            state = exit->to;
            start = exit->date;
            wage = Cents{0};
            if (is_employment(state)) {
                wage = engine_.salaire.nouvel_emploi(profil.sex, profil.diploma, batch_.effet_salaire[at(local)], emploi,
                                                     state, tirer_normale(s[2], s[3]));
                emploi = EmploiPrecedent{state, wage};
            }
        }
    }

    struct Exit {
        Date date;
        EpisodeState to;
    };

    /// Sortie de l'état où la personne est depuis `start`, ou nullopt si elle n'a pas lieu avant `end`.
    /// Risques constants entre deux coupures : 1er janvier, anniversaire, seuil d'ancienneté.
    [[nodiscard]] std::optional<Exit> next_exit(const LabourParams::Profil& profil, Date birth, EpisodeState state,
                                                Date start, Date end, double u_clock, double u_to) const noexcept {
        const LabourParams& l = engine_.labour;
        const days threshold = l.duration_threshold[career_index(state)];
        const Date after = threshold > days{0} ? start + threshold : end;
        double left = hazard::unit_exponential(u_clock);
        for (Date d = start; d < end;) {
            const Date stop = std::min({end, first_day_of(year_of(d) + years{1}), next_birthday_after(birth, d),
                                        d < after ? after : end});
            TransitionRow rates{};
            double total = 0.0;
            for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                rates[j] = l.annual_rate(state, career_state(j), profil, static_cast<int>(year_of(d)),
                                         age_on(birth, d), threshold > days{0} && d >= after);
                total += rates[j];
            }
            const double per_day = hazard::per_day(total);
            const auto length = static_cast<double>(days_between(d, stop));
            if (per_day * length >= left) {
                const Date date = plus_days(d, hazard::effect_offset(std::min(left / per_day, length)));
                if (date >= end) {
                    return std::nullopt;
                }
                return Exit{date, career_state(categorical(u_to, rates))};
            }
            left -= per_day * length;
            d = stop;
        }
        return std::nullopt;
    }

    const SyntheticParams& p_;
    const EngineParams& engine_;
    const ValidationBounds& b_;
    const rng::StreamKey& key_;
    Batch& batch_;
    Date t0_;
    Date last_day_;  // veille de T0 : dernier jour d'un événement daté

    // État du foyer en cours.
    const UnitRng* rng_ = nullptr;
    std::uint32_t base_ = 0;       // indice dans le bloc de la personne locale 0
    std::uint32_t n_local_ = 0;    // personnes du foyer
    std::uint32_t secondary_ = 0;  // ménages secondaires du foyer
    std::vector<LocalUnion> unions_;
};

// --- Assemblage ----------------------------------------------------------------------

template <class Tag>
void reserve(Population& pop, std::size_t n) {
    pop.table<Tag>().reserve(n);
}

Population assemble(const std::vector<Batch>& batches, const SyntheticParams& params) {
    Population pop{params.t0};
    const std::uint32_t n_units = params.households;

    std::size_t n_persons = 0, n_unions = 0, n_filiations = 0, n_episodes = 0;
    std::uint64_t n_secondary = 0;
    for (const Batch& b : batches) {
        n_persons += b.birth.size();
        n_unions += b.u_a.size();
        n_filiations += b.f_parent.size();
        n_episodes += b.e_person.size();
        for (const std::uint32_t s : b.unit_secondary) {
            n_secondary += s;
        }
    }
    const std::size_t n_households = std::size_t{n_units} + static_cast<std::size_t>(n_secondary);
    reserve<Households>(pop, n_households);
    reserve<Persons>(pop, n_persons);
    reserve<Unions>(pop, n_unions);
    reserve<Filiations>(pop, n_filiations);
    reserve<Episodes>(pop, n_episodes);
    for (std::size_t h = 0; h < n_households; ++h) {
        pop.table<Households>().append();
    }

    std::uint32_t person_base = 0;
    std::uint32_t unit = 0;
    std::uint32_t next_secondary = n_units;
    const auto person = [&person_base](std::uint32_t i) { return PersonId{person_base + i}; };
    for (const Batch& b : batches) {
        std::uint32_t i = 0;
        for (std::size_t j = 0; j < b.unit_persons.size(); ++j, ++unit) {
            for (std::uint32_t k = 0; k < b.unit_persons[j]; ++k, ++i) {
                const std::uint32_t h = b.household[i];
                const HouseholdId hh = h == kPrimary ? HouseholdId{unit} : HouseholdId{next_secondary + h - 1};
                pop.table<Persons>().append(Field<persons::Sex>{b.sex[i]}, Field<persons::Diploma>{b.diploma[i]},
                                            Field<persons::BirthDate>{b.birth[i]},
                                            Field<persons::DeathDate>{b.death[i]}, Field<persons::Household>{hh},
                                            Field<persons::PlannedRetirement>{std::nullopt},
                                            Field<persons::PlannedEffetRg>{std::nullopt},
                                            Field<persons::SearchSince>{std::nullopt},
                                            Field<persons::Versant>{std::nullopt},
                                            Field<persons::DebutActivite>{std::nullopt},
                                            Field<persons::DepartAnticipe>{std::nullopt},
                                            Field<persons::DateDepart>{std::nullopt},
                                            Field<persons::PlannedProgressive>{std::nullopt},
                                            Field<persons::EffetSalaire>{b.effet_salaire[i]});
            }
            next_secondary += b.unit_secondary[j];
        }
        for (std::size_t r = 0; r < b.u_a.size(); ++r) {
            pop.table<Unions>().append(Field<unions::PartnerA>{person(b.u_a[r])},
                                       Field<unions::PartnerB>{person(b.u_b[r])},
                                       Field<unions::Start>{b.u_start[r]}, Field<unions::End>{b.u_end[r]},
                                       Field<unions::EndReason>{b.u_reason[r]},
                                       Field<unions::MarriageDate>{b.u_marriage[r]});
        }
        for (std::size_t r = 0; r < b.f_parent.size(); ++r) {
            pop.table<Filiations>().append(Field<filiations::Parent>{person(b.f_parent[r])},
                                           Field<filiations::Child>{person(b.f_child[r])},
                                           Field<filiations::Upbringing>{b.f_upbringing[r]});
        }
        for (std::size_t r = 0; r < b.e_person.size(); ++r) {
            pop.table<Episodes>().append(Field<episodes::Person>{person(b.e_person[r])},
                                         Field<episodes::Start>{b.e_start[r]}, Field<episodes::End>{b.e_end[r]},
                                         Field<episodes::State>{b.e_state[r]}, Field<episodes::Wage>{b.e_wage[r]},
                                         Field<episodes::Quotite>{kTempsPlein});
        }
        person_base += static_cast<std::uint32_t>(b.birth.size());
    }
    return pop;
}

}  // namespace

std::expected<PopulationSansDeparts, SyntheticParamsError> generate_synthetic_population(
    rng::Seed seed, const SyntheticParams& params, const EngineParams& engine, const ValidationBounds& bounds,
    rng::Replication replication) {
    if (auto ok = check_params(params, bounds); !ok) {
        return std::unexpected(ok.error());
    }
    const rng::StreamKey key{seed, rng::StreamId::PopulationSynthetique, params.t0, replication};
    const std::uint32_t n_units = params.households;
    const auto n_chunks = static_cast<std::int64_t>((std::uint64_t{n_units} + kChunk - 1) / kChunk);
    std::vector<Batch> batches(static_cast<std::size_t>(n_chunks));

    // Chaque bloc ne dépend que de ses foyers : l'ordre et la répartition entre
    // threads n'ont aucun effet sur son contenu. Un seul bloc : pas d'équipe de
    // threads (son démarrage coûterait plus que le bloc).
#pragma omp parallel for schedule(static) if (n_chunks > 1)
    for (std::int64_t c = 0; c < n_chunks; ++c) {
        Batch& batch = batches[static_cast<std::size_t>(c)];
        UnitGenerator gen{params, engine, bounds, key, batch};
        const auto first = static_cast<std::uint32_t>(c) * kChunk;
        const std::uint32_t last = std::min(n_units, first + kChunk);
        for (std::uint32_t u = first; u < last; ++u) {
            gen.run(u);
        }
    }
    return PopulationSansDeparts{assemble(batches, params)};
}

}  // namespace microsim
