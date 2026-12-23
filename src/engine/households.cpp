#include "microsim/engine/households.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <chrono>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim {

namespace {

using std::chrono::years;

/// Ordre des événements d'un même jour.
enum class Kind : std::uint8_t { UnionStart, Birth, Separation, LeaveHome, Death };

struct Event {
    Date date;
    Kind kind;
    std::uint32_t row;  // UnionId (UnionStart, Separation) ou PersonId

    friend auto operator<=>(const Event&, const Event&) = default;
};

/// État des ménages pendant l'année.
class Dynamics {
public:
    Dynamics(View<HouseholdDynamics::access> v, const HouseholdParams& params, const ValidationBounds& bounds,
             const YearContext& ctx)
        : v_{v},
          params_{params},
          majority_{bounds.min_union_age},
          settled_age_{bounds.min_liquidation_age},
          jan1_{first_day_of(ctx.year)},
          key_{ctx.seed, rng::StreamId::Menages, ctx.year, ctx.replication},
          sex_{v.read<persons::Sex>()},
          birth_{v.read<persons::BirthDate>()},
          death_{v.read<persons::DeathDate>()},
          a_{v.read<unions::PartnerA>()},
          b_{v.read<unions::PartnerB>()},
          parent_{v.read<filiations::Parent>()},
          child_{v.read<filiations::Child>()},
          household_{v.write<persons::Household>()},
          upbringing_{v.write<filiations::Upbringing>()},
          children_of_{GroupIndex<PersonId, FiliationId>::from_keys(parent_, birth_.size())},
          parents_of_{GroupIndex<PersonId, FiliationId>::from_keys(child_, birth_.size())} {}

    void run() {
        for (const Event& e : events()) {
            switch (e.kind) {
                case Kind::UnionStart: start_union(UnionId{e.row}, e.date); break;
                case Kind::Birth: born(PersonId{e.row}); break;
                case Kind::Separation: separate(UnionId{e.row}, e.date); break;
                case Kind::LeaveHome: leave_home(PersonId{e.row}, e.date); break;
                case Kind::Death: orphan(PersonId{e.row}, e.date); break;
            }
        }
    }

private:
    /// Événements de l'année, triés. Les étapes b les datent dans ]1er janvier t,
    /// 1er janvier t+1] ; tout ce qui suit le 1er janvier est donc de l'année.
    [[nodiscard]] std::vector<Event> events() const {
        std::vector<Event> out;
        const auto start = v_.read<unions::Start>();
        const auto end = v_.read<unions::End>();
        const auto reason = v_.read<unions::EndReason>();
        for (const UnionId u : v_.rows<Unions>()) {
            if (start[u] > jan1_) {
                out.push_back(Event{start[u], Kind::UnionStart, u.value()});
            }
            if (end[u] && *end[u] > jan1_ && reason[u] == UnionEndReason::Separation) {
                out.push_back(Event{*end[u], Kind::Separation, u.value()});
            }
        }
        for (const PersonId p : v_.rows<Persons>()) {
            if (birth_[p] > jan1_) {
                out.push_back(Event{birth_[p], Kind::Birth, p.value()});
                continue;
            }
            if (death_[p] && *death_[p] > jan1_ && !children_of_[p].empty()) {
                out.push_back(Event{*death_[p], Kind::Death, p.value()});
            }
            // Départ : le tirage ne dépend que de l'âge. Un adulte hors de chez ses
            // parents n'y revient pas : inutile de le tirer.
            if ((!death_[p] || *death_[p] > jan1_) && at_parents(p)) {
                const Date birthday = next_birthday_after(birth_[p], jan1_);
                const int age = age_on(birth_[p], birthday);
                if (leaves_at(p, age)) {
                    out.push_back(Event{birthday, Kind::LeaveHome, p.value()});
                }
            }
        }
        std::ranges::sort(out);
        return out;
    }

    [[nodiscard]] double draw(PersonId entity, std::uint8_t risk) const noexcept {
        return rng::uniform(key_, entity, rng::EventRank{0}, draws::draw_index(risk, 0));
    }

    [[nodiscard]] bool alive(PersonId p, Date d) const { return !death_[p] || *death_[p] > d; }
    [[nodiscard]] bool minor(PersonId p, Date d) const { return add_years(birth_[p], majority_) > d; }

    /// L'éducation donnée par ce parent peut encore changer : il n'a pas atteint l'âge
    /// avant lequel personne ne liquide. Elle entre dans le calcul de sa pension.
    [[nodiscard]] bool upbringing_open(PersonId parent, Date d) const {
        return add_years(birth_[parent], settled_age_) > d;
    }

    [[nodiscard]] bool at_parents(PersonId p) const {
        return std::ranges::any_of(parents_of_[p],
                                   [&](FiliationId f) { return household_[parent_[f]] == household_[p]; });
    }

    [[nodiscard]] bool leaves_at(PersonId p, int age) const {
        const auto min = static_cast<int>(params_.leave_home_age.min.count());
        const auto max = static_cast<int>(params_.leave_home_age.max.count());
        if (age < min) {
            return false;
        }
        return age >= max || draw(p, draws::household::kLeaveHome) * static_cast<double>(max - age + 1) < 1.0;
    }

    [[nodiscard]] HouseholdId new_household() { return v_.append<Households>(); }

    /// p passe dans le ménage `to` avec sa descendance vivante du même ménage, sauf
    /// les enfants de `keeper` (et leur propre descendance).
    void move(PersonId p, HouseholdId to, Date d, PersonId keeper = PersonId::invalid()) {
        const HouseholdId from = household_[p];
        if (from == to) {
            return;
        }
        household_[p] = to;
        stack_.assign(1, p);
        while (!stack_.empty()) {
            const PersonId x = stack_.back();
            stack_.pop_back();
            for (const FiliationId f : children_of_[x]) {
                const PersonId c = child_[f];
                if (household_[c] == from && alive(c, d) && !(keeper.is_valid() && link(keeper, c))) {
                    household_[c] = to;
                    stack_.push_back(c);
                }
            }
        }
    }

    /// Ligne de filiation (parent, enfant), si elle existe.
    [[nodiscard]] std::optional<FiliationId> link(PersonId parent, PersonId c) const {
        for (const FiliationId f : parents_of_[c]) {
            if (parent_[f] == parent) {
                return f;
            }
        }
        return std::nullopt;
    }

    void start_union(UnionId u, Date d) {
        const HouseholdId h = new_household();
        move(a_[u], h, d);
        move(b_[u], h, d);
    }

    /// Première filiation d'un nouveau-né : sa mère (Births).
    void born(PersonId c) {
        if (const auto fs = parents_of_[c]; !fs.empty()) {
            household_[c] = household_[parent_[fs.front()]];
        }
    }

    void separate(UnionId u, Date d) {
        const PersonId lo = std::min(a_[u], b_[u]);
        const PersonId hi = std::max(a_[u], b_[u]);
        const double x = draw(lo, draws::household::kCustody);
        PersonId keeper = x < 0.5 ? lo : hi;
        if (sex_[lo] != sex_[hi]) {
            const PersonId mother = sex_[lo] == Sex::Female ? lo : hi;
            keeper = x < params_.p_custody_mother ? mother : (mother == lo ? hi : lo);
        }
        const PersonId leaver = keeper == lo ? hi : lo;
        move(leaver, new_household(), d, keeper);
        for (const FiliationId f : children_of_[leaver]) {
            const PersonId c = child_[f];
            if (upbringing_open(leaver, d) && minor(c, d) && link(keeper, c) &&
                draw(c, draws::household::kRaisedByEx) >= params_.p_raised_by_ex) {
                upbringing_[f] = Upbringing::NotRaised;
            }
        }
    }

    void leave_home(PersonId p, Date d) {
        if (alive(p, d) && at_parents(p)) {
            move(p, new_household(), d);
        }
    }

    /// Décès du parent p à la date d.
    void orphan(PersonId p, Date d) {
        for (const FiliationId f : children_of_[p]) {
            const PersonId c = child_[f];
            if (household_[c] != household_[p] || !alive(c, d) || !minor(c, d)) {
                continue;
            }
            std::optional<FiliationId> host;
            bool at_home = false;
            for (const FiliationId g : parents_of_[c]) {
                const PersonId q = parent_[g];
                if (alive(q, d)) {
                    at_home = at_home || household_[q] == household_[c];
                    host = host ? host : g;
                }
            }
            if (!at_home && host) {
                move(c, household_[parent_[*host]], d);
                if (upbringing_open(parent_[*host], d)) {
                    upbringing_[*host] = Upbringing::Raised;
                }
            }
        }
    }

    View<HouseholdDynamics::access> v_;
    const HouseholdParams& params_;
    years majority_;
    years settled_age_;
    Date jan1_;
    rng::StreamKey key_;
    ColumnView<const Sex, PersonId> sex_;
    ColumnView<const Date, PersonId> birth_;
    ColumnView<const std::optional<Date>, PersonId> death_;
    ColumnView<const PersonId, UnionId> a_;
    ColumnView<const PersonId, UnionId> b_;
    ColumnView<const PersonId, FiliationId> parent_;
    ColumnView<const PersonId, FiliationId> child_;
    ColumnView<HouseholdId, PersonId> household_;
    ColumnView<Upbringing, FiliationId> upbringing_;
    GroupIndex<PersonId, FiliationId> children_of_;
    GroupIndex<PersonId, FiliationId> parents_of_;
    std::vector<PersonId> stack_;
};

}  // namespace

void HouseholdDynamics::run(View<access> v, const YearContext& ctx) const noexcept {
    Dynamics{v, params_->households, bounds_, ctx}.run();
}

}  // namespace microsim
