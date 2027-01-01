#include "microsim/population/synthetic.hpp"

#include "foyers.hpp"
#include "microsim/calendar.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/population/inaptitude.hpp"
#include "microsim/population/rang_avpf.hpp"
#include "microsim/rng/streams.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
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
    // Changés par la situation de départ observée (J5, tâche 8) : 1, 5, 6, 13 et 14 ne servent plus.
    Diploma = 2,
    Birth = 3,
    Death = 4,
    Upbringing = 7,
    UnionStart = 10,
    UnionEnd = 11,
    UnionMarriage = 12,
    // 20 et 21 : fin des études et départ en retraite, jusqu'à J5. Valeurs non réutilisées.
    Spell = 22,
    Arrivee = 23,
    EffetSalaire = 24,
    Inaptitude = 32,  // dans le flux du même nom
    Position = 25,  // décalage commun à tous les foyers
    UnitKind = 26,
    UnionKind = 27,
    Partner = 28,
    Delivery = 29,
    BirthEdge = 30,
    Child = 31,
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
    std::vector<EtatInaptitude> inaptitude;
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

/// Union d'un foyer. `a` est la personne de référence, ou le survivant.
struct LocalUnion {
    std::uint32_t a;  // indices locaux
    std::uint32_t b;
    Date start;
    std::optional<Date> end;
    UnionEndReason reason;
    std::optional<Date> marriage;

    [[nodiscard]] bool has(std::uint32_t p) const noexcept { return a == p || b == p; }
    [[nodiscard]] std::uint32_t other(std::uint32_t p) const noexcept { return a == p ? b : a; }
    /// En couple le jour d.
    [[nodiscard]] bool covers(Date d) const noexcept { return start <= d && (!end || d < *end); }
};

/// Date à laquelle un enfant sort du modèle : adulte à T0 et plus dans la situation d'un enfant de ses
/// parents (en couple, ou d'un âge où le célibataire est la référence d'un foyer), il y figure déjà par un
/// autre foyer (EAD-084).
constexpr years kAgeSortie{18};

class UnitGenerator {
public:
    UnitGenerator(const SyntheticParams& params, const EngineParams& engine, const ValidationBounds& bounds,
                  const foyers::Composition& composition, double decalage, const rng::StreamKey& key,
                  const rng::StreamKey& cle_sante, Batch& batch) noexcept
        : p_{params},
          engine_{engine},
          b_{bounds},
          composition_{composition},
          decalage_{decalage},
          key_{key},
          cle_sante_{cle_sante},
          batch_{batch},
          t0_{first_day_of(params.t0)},
          last_day_{plus_days(t0_, -1)} {}

    void run(std::uint32_t unit) {
        using foyers::Type;
        const UnitRng rng{key_, HouseholdId{unit}};
        rng_ = &rng;
        base_ = static_cast<std::uint32_t>(batch_.birth.size());
        n_local_ = 0;
        unit_ = HouseholdId{unit};
        premiere_filiation_ = batch_.f_parent.size();
        secondary_ = 0;
        unions_.clear();

        // 1. Type et âge de la référence. Les positions des foyers se suivent à un pas irrationnel : les
        //    effectifs simulés sont ceux de la situation observée, à une personne ou deux près par cellule.
        double entier = 0.0;
        const double position = std::modf(decalage_ + static_cast<double>(unit) * kNombreDOr, &entier);
        const auto foyer = composition_.foyer(position);
        const bool homme = foyer.type == Type::CoupleHommes || foyer.type == Type::Veuf ||
                           foyer.type == Type::Divorce || foyer.type == Type::CelibataireHomme;
        const std::uint32_t ref = 0;
        const Date ref_birth = birth_at_age(foyer.age, foyer.rang, ref);
        add_person(homme ? Sex::Male : Sex::Female, ref_birth, kPrimary);

        // 2. Conjoints et unions passées ou en cours.
        switch (foyer.type) {
            case Type::Couple: couple(ref, foyer.age); break;
            case Type::CoupleFemmes:
            case Type::CoupleHommes: {
                const std::uint32_t autre = add_partner(ref, 0, same_sex(ref), last_day_, true, kPrimary);
                current_union(ref, autre, 0, std::nullopt);
                break;
            }
            case Type::Veuve:
            case Type::Veuf: veuvage(ref); break;
            case Type::Divorce: divorce(ref, 0, foyer.age, true); break;
            case Type::DivorceeExDecede: divorce(ref, 0, foyer.age, false); break;
            case Type::CelibataireHomme: ancienne_compagne(ref, foyer.age); break;
            case Type::CelibataireFemme: break;
        }

        // 3. Enfants de chaque femme.
        const std::uint32_t adultes = n_local_;
        for (std::uint32_t local = 0; local < adultes; ++local) {
            if (sex_of(local) == Sex::Female && !(local != ref && foyer.type == Type::CoupleFemmes)) {
                add_children(local);
            }
        }

        // 4. Épisodes de chaque personne, dans l'ordre des personnes.
        for (std::uint32_t local = 0; local < n_local_; ++local) {
            add_career(local);
        }

        for (const LocalUnion& u : unions_) {
            batch_.u_a.push_back(at(u.a));
            batch_.u_b.push_back(at(u.b));
            batch_.u_start.push_back(u.start);
            batch_.u_end.push_back(u.end);
            batch_.u_reason.push_back(u.reason);
            batch_.u_marriage.push_back(u.marriage);
        }
        assert(n_local_ <= kMaxPersonsPerUnit);
        batch_.unit_persons.push_back(n_local_);
        batch_.unit_secondary.push_back(secondary_);
        rng_ = nullptr;
    }

private:
    /// Partie fractionnaire du nombre d'or : suite la mieux répartie sur [0, 1[.
    static constexpr double kNombreDOr = 0.6180339887498949;
    /// Reste d'une vie après une rupture ou un veuvage : de quoi loger les événements suivants avant T0.
    static constexpr std::int64_t kMargeRupture = 400;

    [[nodiscard]] std::uint32_t at(std::uint32_t local) const noexcept { return base_ + local; }
    [[nodiscard]] Date birth_of(std::uint32_t local) const noexcept { return batch_.birth[at(local)]; }
    [[nodiscard]] std::optional<Date> death_of(std::uint32_t local) const noexcept { return batch_.death[at(local)]; }
    [[nodiscard]] Sex sex_of(std::uint32_t local) const noexcept { return batch_.sex[at(local)]; }
    [[nodiscard]] Date majority(std::uint32_t local) const noexcept {
        return add_years(birth_of(local), b_.min_union_age);
    }
    [[nodiscard]] static int generation(Date birth) noexcept { return static_cast<int>(year_of(birth)); }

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

    /// Naissances d'une personne d'âge révolu `age` à T0, majeure la veille.
    [[nodiscard]] Window births_at_age(int age) const noexcept {
        return Window{plus_days(add_years(t0_, -years{age + 1}), 1), add_years(t0_, -years{age})} &
               Window{Date::min(), add_years(last_day_, -b_.min_union_age)};
    }
    [[nodiscard]] Date birth_at_age(int age, double rang, std::uint32_t local) const {
        const Window w = births_at_age(age);
        const auto u = rng_->draws<2>(DrawPurpose::Birth, local, 0);
        return calendar_edges(uniform_date(rang, w), w, u[0], u[1]);
    }

    /// Nouvelle personne, vivante ; son diplôme est tiré ici. Renvoie son indice local.
    std::uint32_t add_person(Sex sex, Date birth, std::uint32_t household) {
        const std::uint32_t local = n_local_++;
        const auto dd = rng_->draws<1>(DrawPurpose::Diploma, local, 0);
        batch_.sex.push_back(sex);
        batch_.diploma.push_back(tirer_diplome(engine_.diplomes.de(sex, generation(birth)), dd[0]));
        const auto e = rng_->draws<2>(DrawPurpose::EffetSalaire, local, 0);
        batch_.effet_salaire.push_back(engine_.salaire.effet(tirer_normale(e[0], e[1])));
        const UnitRng sante{cle_sante_, unit_};
        batch_.inaptitude.push_back(tirer_inaptitude(engine_.labour.inaptitude, sex, batch_.diploma.back(), birth,
                                                     engine_.diplomes.de(sex, generation(birth)),
                                                     sante.draws<3>(DrawPurpose::Inaptitude, local, 0)));
        batch_.birth.push_back(birth);
        batch_.death.push_back(std::nullopt);
        batch_.household.push_back(household);
        return local;
    }

    // --- Conjoints ---

    struct PartnerLaw {
        Sex sex;
        double mean;  // écart de naissance partenaire − référence, en années
    };
    [[nodiscard]] PartnerLaw opposite_sex(std::uint32_t p) const noexcept {
        return sex_of(p) == Sex::Male ? PartnerLaw{Sex::Female, p_.unions.age_gap_mean}
                                      : PartnerLaw{Sex::Male, -p_.unions.age_gap_mean};
    }
    [[nodiscard]] PartnerLaw same_sex(std::uint32_t p) const noexcept { return PartnerLaw{sex_of(p), 0.0}; }

    /// Partenaire de `p` selon la loi de l'écart d'âge, majeur au plus tard le jour `adulte` ; s'il est
    /// `vivant` à T0, sous l'âge maximal.
    std::uint32_t add_partner(std::uint32_t p, std::uint32_t seq, PartnerLaw law, Date adulte, bool vivant,
                              std::uint32_t household) {
        const Date pb = birth_of(p);
        const auto gap = static_cast<int>(p_.unions.max_age_gap.count());
        Window w{add_years(pb, -years{gap}), std::min(add_years(pb, years{gap}), add_years(adulte, -b_.min_union_age))};
        if (vivant) {
            w.lo = std::max(w.lo, add_years(t0_, -p_.max_alive));
        }
        const auto u = rng_->draws<4>(DrawPurpose::Partner, p, seq);
        const Date birth = date_by_year(u[0], u[1], w, [&](Date d) {
            return foyers::cloche(static_cast<double>(days_between(pb, d)) / hazard::kDaysPerYear, law.mean,
                                  p_.unions.age_gap_sd);
        });
        return add_person(law.sex, calendar_edges(birth, w, u[2], u[3]), household);
    }

    /// Date dans w : année à partir de w.lo selon `poids`, évalué en son milieu, puis jour uniforme. Si tous
    /// les poids sont nuls, dernière année.
    template <class Poids>
    [[nodiscard]] static Date date_by_year(double u_year, double u_day, Window w, Poids&& poids) noexcept {
        assert(!w.empty());
        const auto slice = [&](int k) {
            return Window{add_years(w.lo, years{k}), std::min(w.hi, plus_days(add_years(w.lo, years{k + 1}), -1))};
        };
        const auto weight = [&](Window s) {
            const std::int64_t n = days_between(s.lo, s.hi) + 1;
            return static_cast<double>(n) * poids(plus_days(s.lo, n / 2));
        };
        double total = 0.0;
        int n = 0;
        for (Window s = slice(0); !s.empty(); s = slice(++n)) {
            total += weight(s);
        }
        double left = u_year * total;
        int k = 0;
        for (; k + 1 < n; ++k) {
            left -= weight(slice(k));
            if (left < 0.0) {
                break;
            }
        }
        return uniform_date(u_day, slice(k));
    }

    /// Début d'une union de a et b dans [au plus tôt, fin] : selon l'âge de la femme (de a s'il n'y en a pas
    /// une seule). `libre` : union libre en cours, plus récente.
    [[nodiscard]] Date union_start(std::uint32_t a, std::uint32_t b, std::uint32_t seq, Date earliest, Date latest,
                                   bool libre) const {
        const Date adult = std::max(majority(a), majority(b));
        const Window w{std::max(earliest, adult), latest};
        const auto u = rng_->draws<3>(DrawPurpose::UnionStart, a, seq);
        if (bernoulli(u[2], p_.edge.union_at_min_age) && w.contains(adult)) {
            return adult;
        }
        const Date birth = birth_of(sex_of(a) == Sex::Male && sex_of(b) == Sex::Female ? b : a);
        const auto& law = p_.unions;
        const double mean = foyers::entre(law.generations, law.start_age, generation(birth));
        const double late = foyers::entre(law.generations, law.late_share, generation(birth));
        const double span = static_cast<double>(days_between(adult, last_day_) + 1) / hazard::kDaysPerYear;
        constexpr double kSqrt2Pi = 2.5066282746310002;
        return date_by_year(u[0], u[1], w, [&](Date d) {
            const double age = static_cast<double>(days_between(birth, d)) / hazard::kDaysPerYear;
            const double x = (1.0 - late) * foyers::cloche(age, mean, law.start_age_sd) / (law.start_age_sd * kSqrt2Pi) +
                             late / span;
            const double duree = static_cast<double>(days_between(d, last_day_)) / hazard::kDaysPerYear;
            return libre ? x * std::exp(-duree / law.unmarried_duration) : x;
        });
    }

    /// Mariage après le début de l'union, au plus tard le jour `latest`.
    [[nodiscard]] Date marriage_date(std::uint32_t a, std::uint32_t seq, Date start, Date latest) const {
        const auto& law = p_.unions;
        const double max = foyers::entre(law.marriage_delay_years, {0.0, law.max_marriage_delay},
                                         static_cast<int>(year_of(start)));
        const auto u = rng_->draws<1>(DrawPurpose::UnionMarriage, a, seq);
        const Date hi = std::min(latest, plus_days(start, static_cast<std::int64_t>(max * hazard::kDaysPerYear)));
        return uniform_date(u[0], Window{start, hi});
    }

    /// Union de a et b en cours à T0, mariée ou non selon l'âge de a.
    void current_union(std::uint32_t a, std::uint32_t b, std::uint32_t seq, std::optional<Date> after) {
        const auto& e = p_.situation.de(sex_of(a), age_on(birth_of(a), t0_));
        const auto u = rng_->draws<2>(DrawPurpose::UnionKind, a, seq);  // marié, le jour de la rupture d'avant
        const bool married = u[0] * e.en_couple() < e.maries;
        const Date adult = std::max(majority(a), majority(b));
        Date start;
        if (after && *after >= adult && bernoulli(u[1], p_.edge.repartner_same_day)) {
            start = *after;
        } else {
            start = union_start(a, b, seq, after ? plus_days(*after, 1) : adult, last_day_, !married);
        }
        std::optional<Date> marriage;
        if (married) {
            marriage = marriage_date(a, seq, start, last_day_);
        }
        unions_.push_back(LocalUnion{a, b, start, std::nullopt, UnionEndReason::Ongoing, marriage});
    }

    /// Union rompue de a et b. Renvoie la date de la rupture, au plus tard le jour `latest`.
    Date ended_union(std::uint32_t a, std::uint32_t b, std::uint32_t seq, bool married, Date latest) {
        const Date start =
            union_start(a, b, seq, std::max(majority(a), majority(b)), plus_days(latest, -kMargeRupture / 2), false);
        const auto& law = p_.unions;
        const auto u = rng_->draws<2>(DrawPurpose::UnionEnd, a, seq);
        const Date end = date_by_year(u[0], u[1], Window{plus_days(start, 30), latest}, [&](Date d) {
            const double duree = static_cast<double>(days_between(start, d)) / hazard::kDaysPerYear;
            return duree * std::exp(-duree / law.separation_duration) *
                   (year_of(d) < Year{1975} ? law.separation_before_1975 : 1.0);
        });
        std::optional<Date> marriage;
        if (married) {
            marriage = marriage_date(a, seq, start, plus_days(end, -1));
        }
        unions_.push_back(LocalUnion{a, b, start, end, UnionEndReason::Separation, marriage});
        return end;
    }

    void couple(std::uint32_t femme, int age) {
        const auto u = rng_->draws<4>(DrawPurpose::UnitKind, femme, 0);  // âge du mari, jour, ex-femme, inutilisé
        const int age_mari = composition_.age_mari(age, u[0]);
        const std::uint32_t mari = n_local_;
        add_person(Sex::Male, birth_at_age(age_mari, u[1], mari), kPrimary);
        std::optional<Date> after;
        if (bernoulli(u[2], composition_.p_ex_femme(age_mari))) {
            const std::uint32_t ex = add_partner(mari, 0, opposite_sex(mari), plus_days(last_day_, -3 * kMargeRupture),
                                                 true, ++secondary_);
            after = ended_union(mari, ex, 0, true, plus_days(last_day_, -kMargeRupture));
        }
        current_union(femme, mari, 0, after);
    }

    void veuvage(std::uint32_t survivant) {
        const std::uint32_t mort = add_partner(survivant, 0, opposite_sex(survivant), plus_days(last_day_, -2 * kMargeRupture),
                                               false, kPrimary);
        const Date start = union_start(survivant, mort, 0, std::max(majority(survivant), majority(mort)),
                                       plus_days(last_day_, -kMargeRupture), false);
        const Date marriage = marriage_date(survivant, 0, start, plus_days(last_day_, -kMargeRupture / 2));
        const Date end = certain_death(mort, plus_days(marriage, 1));
        unions_.push_back(LocalUnion{survivant, mort, start, end, UnionEndReason::Widowhood, marriage});
    }

    /// Personne divorcée, et son ex-conjoint : seul de son côté, ou décédé depuis (toujours si c'est l'homme,
    /// dont la situation à T0 serait sinon la référence d'un autre foyer).
    void divorce(std::uint32_t ref, std::uint32_t seq, int age, bool ref_homme) {
        const auto u = rng_->draws<1>(DrawPurpose::UnitKind, ref, 1);
        const bool mort = !ref_homme || bernoulli(u[0], composition_.p_ex_decede(Sex::Female, age));
        const std::uint32_t ex = add_partner(ref, seq, opposite_sex(ref), plus_days(last_day_, -3 * kMargeRupture),
                                             !mort, ++secondary_);
        const Date end = ended_union(ref, ex, seq, true, plus_days(last_day_, -kMargeRupture));
        if (mort) {
            certain_death(ex, plus_days(end, 1));
        }
    }

    /// Ancienne vie commune d'un célibataire avec une femme célibataire à T0, elle aussi.
    void ancienne_compagne(std::uint32_t homme, int age) {
        const auto& law = p_.unions;
        const auto u = rng_->draws<1>(DrawPurpose::UnitKind, homme, 2);
        if (age < 30 || !bernoulli(u[0], foyers::entre(law.generations, law.past_cohabitation, generation(birth_of(homme))))) {
            return;
        }
        const Date adulte = add_years(add_years(t0_, -years{foyers::kAgeCelibataire}), b_.min_union_age);
        const std::uint32_t ex = add_partner(homme, 0, opposite_sex(homme), adulte, true, ++secondary_);
        ended_union(homme, ex, 0, false, plus_days(last_day_, -kMargeRupture));
    }

    // --- Décès ---

    /// Parcourt le risque de décès de `p` à partir du jour `from` : f(début, fin, risque par jour), tant qu'elle
    /// renvoie vrai, jusqu'à T0. L'année de la naissance, tout le quotient pèse sur les jours qui restent.
    template <class F>
    void mortality(std::uint32_t p, Date from, F&& f) const {
        const Date birth = birth_of(p);
        const Date omega = add_years(birth, engine_.mortality.omega);
        for (Date d = from; d < t0_;) {
            if (d >= omega) {
                f(d, t0_, hazard::kInfinite);
                return;
            }
            const Date jan1 = first_day_of(year_of(d) + years{1});
            const Date stop = std::min({t0_, jan1, omega, next_birthday_after(birth, d)});
            const double annual = engine_.mortality.annual_rate(sex_of(p), batch_.diploma[at(p)], birth, d);
            const double per_day = year_of(d) == year_of(birth) ? annual / static_cast<double>(days_between(birth, jan1))
                                                                : hazard::per_day(annual);
            if (!f(d, stop, per_day)) {
                return;
            }
            d = stop;
        }
    }

    /// Date du décès quand le risque cumulé depuis `from` atteint e ; absente s'il ne l'atteint pas avant T0.
    [[nodiscard]] std::optional<Date> death_after(std::uint32_t p, Date from, double e) const {
        std::optional<Date> out;
        double left = e;
        mortality(p, from, [&](Date d, Date stop, double per_day) {
            if (per_day == hazard::kInfinite) {
                out = d;
                return false;
            }
            const double h = per_day * static_cast<double>(days_between(d, stop));
            if (h >= left) {
                out = std::min(plus_days(d, hazard::effect_offset(left / per_day)), stop);
                return false;
            }
            left -= h;
            return true;
        });
        if (out && *out > last_day_) {
            out = last_day_;
        }
        return out;
    }

    /// Décès de `p`, certain entre `from` et T0 : la loi de la mortalité, sachant qu'il a lieu.
    Date certain_death(std::uint32_t p, Date from) {
        double total = 0.0;
        mortality(p, from, [&](Date d, Date stop, double per_day) {
            total += per_day == hazard::kInfinite ? per_day : per_day * static_cast<double>(days_between(d, stop));
            return true;
        });
        const auto u = rng_->draws<1>(DrawPurpose::Death, p, 0);
        Date death = last_day_;
        if (total > 0.0) {
            const double e = -std::log1p(u[0] * std::expm1(-total));  // exponentielle, sachant e < total
            death = death_after(p, from, std::min(e, total)).value_or(last_day_);
        }
        batch_.death[at(p)] = std::max(death, from);
        return *batch_.death[at(p)];
    }

    // --- Enfants ---

    /// Union de la mère qui couvre le jour d, fin par décès comprise ; nulle sinon.
    [[nodiscard]] const LocalUnion* union_at(std::uint32_t mother, Date d) const noexcept {
        for (const LocalUnion& u : unions_) {
            if (u.has(mother) && (u.covers(d) || (u.reason == UnionEndReason::Widowhood && u.end == d))) {
                return &u;
            }
        }
        return nullptr;
    }

    /// Enfants d'une femme, de sa première année féconde à T0 ou à son décès, selon la fécondité du moteur.
    /// Les cas limites tirés pour elle imposent quelques dates.
    void add_children(std::uint32_t mother) {
        const FertilityParams& f = engine_.fertility;
        const Date birth = birth_of(mother);
        const Date end = death_of(mother).value_or(last_day_);  // dernier jour possible
        const YearRange ages = f.exposed_ages();

        // Dates imposées, dans l'ordre.
        std::array<Date, 8> forced{};
        std::size_t n_forced = 0;
        const auto force = [&](double u, double prob, Date d) {
            if (bernoulli(u, prob) && d >= add_years(birth, b_.min_parent_gap) &&
                d <= std::min(end, add_years(birth, b_.max_parent_gap)) && n_forced < forced.size()) {
                std::size_t k = n_forced++;
                for (; k > 0 && forced[k - 1] > d; --k) {
                    forced[k] = forced[k - 1];
                }
                forced[k] = d;
            }
        };
        const auto g = rng_->draws<2>(DrawPurpose::BirthEdge, mother, 0);
        force(g[0], p_.edge.parent_gap_min, add_years(birth, b_.min_parent_gap));
        for (std::uint32_t k = 0; k < unions_.size(); ++k) {
            const LocalUnion& u = unions_[k];
            if (!u.has(mother)) {
                continue;
            }
            const auto x = rng_->draws<2>(DrawPurpose::BirthEdge, mother, k + 1);
            force(x[0], p_.edge.birth_on_union_start, u.start);
            if (u.reason == UnionEndReason::Widowhood) {
                force(x[1], p_.edge.birth_on_partner_death, *u.end);
            }
            const Date limit = add_years(birth_of(u.other(mother)), b_.max_parent_gap);
            if (u.covers(limit)) {
                force(g[1], p_.edge.parent_gap_max, limit);
            }
        }

        std::uint32_t children = 0;
        std::size_t next = 0;
        Date cursor = add_years(birth, std::max(ages.min, b_.min_parent_gap));
        if (n_forced > 0) {
            cursor = std::min(cursor, forced[0]);
        }
        for (std::uint32_t k = 0; children < kMaxChildrenPerMother; ++k) {
            const auto u = rng_->draws<4>(DrawPurpose::Delivery, mother, k);  // horloge, jumeaux, 29 février, 1er janvier
            while (next < n_forced && forced[next] < cursor) {
                ++next;
            }
            std::optional<Date> date = next_delivery(mother, children, cursor, end, hazard::unit_exponential(u[0]));
            if (date) {
                date = calendar_edges(*date, Window{std::max(cursor, plus_days(*date, -183)), std::min(end, plus_days(*date, 183))},
                                      u[2], u[3]);
            }
            if (next < n_forced && (!date || forced[next] < *date + f.min_gap)) {
                date = forced[next];
            }
            if (!date) {
                return;
            }
            const std::uint32_t count = bernoulli(u[1], f.p_twins) ? 2 : 1;
            for (std::uint32_t j = 0; j < count; ++j) {
                create_child(mother, *date);
            }
            children += count;
            cursor = *date + f.min_gap;
        }
    }

    /// Accouchement suivant d'une mère de `children` enfants, à partir du jour `cursor`.
    [[nodiscard]] std::optional<Date> next_delivery(std::uint32_t mother, std::uint32_t children, Date cursor, Date end,
                                                    double e) const {
        const FertilityParams& f = engine_.fertility;
        const Date birth = birth_of(mother);
        const double correction = p_.past_fertility.at(generation(birth));
        const Date limit = std::min(plus_days(end, 1), add_years(birth, f.exposed_ages().max));
        for (Date d = cursor; d < limit;) {
            Date stop = std::min({limit, first_day_of(year_of(d) + years{1}), next_birthday_after(birth, d)});
            bool in_union = false;
            for (const LocalUnion& u : unions_) {
                if (!u.has(mother)) {
                    continue;
                }
                in_union = in_union || u.covers(d);
                for (const Date c : {u.start, u.end.value_or(limit)}) {
                    if (c > d) {
                        stop = std::min(stop, c);
                    }
                }
            }
            const double per_day = hazard::per_day(correction * f.annual_rate_at(birth, d, children, in_union));
            const double h = per_day * static_cast<double>(days_between(d, stop));
            if (h > 0.0 && h >= e) {
                return std::min(plus_days(d, hazard::effect_offset(e / per_day) - 1), plus_days(stop, -1));
            }
            e -= h;
            d = stop;
        }
        return std::nullopt;
    }

    void create_child(std::uint32_t mother, Date birth) {
        const UnitRng& rng = *rng_;
        const std::uint32_t child = n_local_;
        const auto x = rng.draws<4>(DrawPurpose::Child, child, 0);  // sexe, décès, sortie, départ du foyer

        // Second parent : le partenaire du jour, si l'écart d'âge est possible (engine/births.hpp).
        const LocalUnion* lu = union_at(mother, birth);
        std::optional<std::uint32_t> father;
        if (lu != nullptr) {
            const std::uint32_t o = lu->other(mother);
            if (birth >= add_years(birth_of(o), b_.min_parent_gap) && birth <= add_years(birth_of(o), b_.max_parent_gap)) {
                father = o;
            }
        }

        // Parent chez qui il vit : après une séparation, celui qui a gardé les enfants, s'il est vivant.
        std::uint32_t home = mother;
        if (father && lu->reason == UnionEndReason::Separation) {
            const auto k = static_cast<std::uint32_t>(lu - unions_.data());
            home = bernoulli(rng.draws<1>(DrawPurpose::Upbringing, mother, k)[0], engine_.households.p_custody_mother)
                       ? mother
                       : *father;
            if (death_of(home)) {
                home = home == mother ? *father : mother;
            }
        }

        add_person(x[0] < engine_.fertility.p_female ? Sex::Female : Sex::Male, birth, kPrimary);
        std::optional<Date> death = death_after(child, birth, hazard::unit_exponential(x[1]));
        const Date sortie = add_years(birth, kAgeSortie);
        if (sortie <= last_day_ && (!death || *death > sortie)) {
            const int age = age_on(birth, t0_);
            const auto& e = p_.situation.de(sex_of(child), age);
            if (age >= foyers::kAgeCelibataire || x[2] * e.total() >= e.celibataires) {
                death = sortie;
            }
        }
        batch_.death[at(child)] = death;

        // Ménage à T0 : celui du parent tant que l'âge de départ n'est pas atteint (et pour un enfant décédé :
        // dernier ménage) ; sinon le sien.
        const YearRange leave_ages = engine_.households.leave_home_age;
        const auto leave = years{static_cast<years::rep>(uniform_int(x[3], leave_ages.min.count(), leave_ages.max.count()))};
        const bool at_home = death.has_value() || add_years(birth, leave) > t0_;
        batch_.household[at(child)] = at_home ? batch_.household[at(home)] : ++secondary_;

        const auto link = [&](std::uint32_t parent) {
            // Un parent séparé n'a pas toujours élevé l'enfant.
            const bool away = father && lu->reason == UnionEndReason::Separation && parent != home;
            const bool raised = !away || bernoulli(rng.draws<1>(DrawPurpose::Upbringing, child, 0x100)[0],
                                                   engine_.households.p_raised_by_ex);
            batch_.f_parent.push_back(at(parent));
            batch_.f_child.push_back(at(child));
            batch_.f_upbringing.push_back(raised ? Upbringing::Raised : Upbringing::NotRaised);
        };
        link(mother);
        if (father) {
            link(*father);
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
        trouver_enfants(local);
        const Date birth = birth_of(local);
        const Date end_date = death_of(local).value_or(t0_);
        if (end_date == add_years(birth, kAgeSortie)) {
            return;  // sorti du modèle : aucun droit
        }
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
            const std::optional<Exit> exit = next_exit(profil, batch_.inaptitude[at(local)], birth, state, start, end_date, s[0], s[1]);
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

    /// Naissances des enfants d'une femme, dans l'ordre : `naissances_`. Vide pour un homme.
    void trouver_enfants(std::uint32_t local) {
        naissances_.clear();
        if (sex_of(local) != Sex::Female) {
            return;
        }
        for (std::size_t r = premiere_filiation_; r < batch_.f_parent.size(); ++r) {
            if (batch_.f_parent[r] == at(local)) {
                naissances_.push_back(batch_.birth[batch_.f_child[r]]);
            }
        }
        std::ranges::sort(naissances_);
    }

    /// Effet des enfants l'année de `d`, comme dans Transitions : enfants nés avant le 1er janvier.
    [[nodiscard]] FacteurEnfants effet_enfants(Sex s, Year annee) const noexcept {
        const Date jan1 = first_day_of(annee);
        const auto n = std::ranges::lower_bound(naissances_, jan1) - naissances_.begin();
        if (n == 0) {
            return {};
        }
        return engine_.labour.enfants.facteur(
            s, SituationEnfants{static_cast<int>(n), age_on(naissances_[static_cast<std::size_t>(n - 1)], jan1)},
            static_cast<int>(annee));
    }

    /// Sortie de l'état où la personne est depuis `start`, ou nullopt si elle n'a pas lieu avant `end`.
    /// Risques constants entre deux coupures : 1er janvier, anniversaire, seuil d'ancienneté.
    [[nodiscard]] std::optional<Exit> next_exit(const LabourParams::Profil& profil, const EtatInaptitude& inaptitude,
                                                Date birth, EpisodeState state,
                                                Date start, Date end, double u_clock, double u_to) const noexcept {
        const LabourParams& l = engine_.labour;
        const days threshold = l.duration_threshold[career_index(state)];
        const Date after = threshold > days{0} ? start + threshold : end;
        double left = hazard::unit_exponential(u_clock);
        std::optional<Year> annee;
        FacteurEnfants enfants;
        FacteurInaptitude sante;
        for (Date d = start; d < end;) {
            const Date stop = std::min({end, first_day_of(year_of(d) + years{1}), next_birthday_after(birth, d),
                                        d < after ? after : end});
            if (annee != year_of(d)) {
                annee = year_of(d);
                if (!naissances_.empty()) {
                    enfants = effet_enfants(profil.sex, *annee);
                }
                if (inaptitude.debut) {
                    sante = l.inaptitude.facteur(inaptitude.etat, profil.sex, age_reached(*annee, birth),
                                                 *inaptitude.debut <= first_day_of(*annee));
                }
            }
            TransitionRow rates{};
            double total = 0.0;
            for (std::size_t j = 0; j < kCareerStateCount; ++j) {
                rates[j] = l.annual_rate(state, career_state(j), profil, static_cast<int>(year_of(d)),
                                         age_on(birth, d), threshold > days{0} && d >= after, enfants, sante);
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
    const foyers::Composition& composition_;
    double decalage_;
    const rng::StreamKey& key_;
    const rng::StreamKey& cle_sante_;  // même année que key_, T0 : les tirages par personne ont l'année 0
    Batch& batch_;
    Date t0_;
    Date last_day_;  // veille de T0 : dernier jour d'un événement daté

    // État du foyer en cours.
    const UnitRng* rng_ = nullptr;
    HouseholdId unit_;
    std::uint32_t base_ = 0;       // indice dans le bloc de la personne locale 0
    std::uint32_t n_local_ = 0;    // personnes du foyer
    std::uint32_t secondary_ = 0;  // ménages secondaires du foyer
    std::vector<LocalUnion> unions_;
    std::size_t premiere_filiation_ = 0;  // du foyer, dans le bloc
    std::vector<Date> naissances_;        // enfants de la personne dont la carrière est tirée
};

// --- Assemblage ----------------------------------------------------------------------

template <class Tag>
void reserve(Population& pop, std::size_t n) {
    pop.table<Tag>().reserve(n);
}

Population assemble(const std::vector<Batch>& batches, const SyntheticParams& params, rng::Seed seed,
                    rng::Replication replication) {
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
                                            Field<persons::EffetSalaire>{b.effet_salaire[i]},
                                            Field<persons::Arrivee>{std::nullopt},
                                            Field<persons::RangAvpf>{tirer_rang_avpf(seed, replication, person(i))},
                                            Field<persons::Inaptitude>{b.inaptitude[i].etat},
                                            Field<persons::DebutInaptitude>{b.inaptitude[i].debut});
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
    const rng::StreamKey cle_sante{seed, rng::StreamId::Inaptitude, params.t0, replication};
    const std::uint32_t n_units = params.households;
    const auto n_chunks = static_cast<std::int64_t>((std::uint64_t{n_units} + kChunk - 1) / kChunk);
    const foyers::Composition composition{params, engine};
    const double decalage = UnitRng{key, HouseholdId{0}}.draws<1>(DrawPurpose::Position, 0, 0)[0];
    std::vector<Batch> batches(static_cast<std::size_t>(n_chunks));

    // Chaque bloc ne dépend que de ses foyers : l'ordre et la répartition entre
    // threads n'ont aucun effet sur son contenu. Un seul bloc : pas d'équipe de
    // threads (son démarrage coûterait plus que le bloc).
#pragma omp parallel for schedule(static) if (n_chunks > 1)
    for (std::int64_t c = 0; c < n_chunks; ++c) {
        Batch& batch = batches[static_cast<std::size_t>(c)];
        UnitGenerator gen{params, engine, bounds, composition, decalage, key, cle_sante, batch};
        const auto first = static_cast<std::uint32_t>(c) * kChunk;
        const std::uint32_t last = std::min(n_units, first + kChunk);
        for (std::uint32_t u = first; u < last; ++u) {
            gen.run(u);
        }
    }
    return PopulationSansDeparts{assemble(batches, params, seed, replication)};
}

}  // namespace microsim
