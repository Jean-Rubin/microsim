#include "microsim/population/coverage.hpp"

#include "microsim/calendar.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

// Coût, pour P personnes et n lignes : O(P + n) pour les index et les parcours,
// plus le tri des enfants de chaque parent (petits groupes) pour les jumeaux.

namespace microsim {

std::string_view coverage_case_name(CoverageCase c) noexcept {
    switch (c) {
        case CoverageCase::BirthFeb29: return "BirthFeb29";
        case CoverageCase::BirthJan1: return "BirthJan1";
        case CoverageCase::Twins: return "Twins";
        case CoverageCase::UnionAtMinAge: return "UnionAtMinAge";
        case CoverageCase::ParentGapAtMin: return "ParentGapAtMin";
        case CoverageCase::ParentGapAtMax: return "ParentGapAtMax";
        case CoverageCase::RepartneringSameDay: return "RepartneringSameDay";
        case CoverageCase::BirthOnUnionStart: return "BirthOnUnionStart";
        case CoverageCase::BirthOnPartnerDeath: return "BirthOnPartnerDeath";
        case CoverageCase::RetirementAtMinAge: return "RetirementAtMinAge";
        case CoverageCase::SeveralEpisodesInYear: return "SeveralEpisodesInYear";
        case CoverageCase::ThreeEpisodesInYear: return "ThreeEpisodesInYear";
        case CoverageCase::EmploymentPrivate: return "EmploymentPrivate";
        case CoverageCase::EmploymentFpSedentaire: return "EmploymentFpSedentaire";
        case CoverageCase::EmploymentFpActive: return "EmploymentFpActive";
        case CoverageCase::UnemploymentCompensated: return "UnemploymentCompensated";
        case CoverageCase::UnemploymentUncompensated: return "UnemploymentUncompensated";
        case CoverageCase::SicknessDisability: return "SicknessDisability";
        case CoverageCase::Studies: return "Studies";
        case CoverageCase::Inactivity: return "Inactivity";
        case CoverageCase::Retirement: return "Retirement";
        case CoverageCase::CareerStartBefore20: return "CareerStartBefore20";
        case CoverageCase::Interruption: return "Interruption";
        case CoverageCase::RetiredAtT0: return "RetiredAtT0";
        case CoverageCase::DeceasedSpouse: return "DeceasedSpouse";
        case CoverageCase::Separation: return "Separation";
        case CoverageCase::Repartnering: return "Repartnering";
        case CoverageCase::MarriedUnion: return "MarriedUnion";
        case CoverageCase::UnmarriedUnion: return "UnmarriedUnion";
        case CoverageCase::DeceasedChild: return "DeceasedChild";
        case CoverageCase::ChildLeftHome: return "ChildLeftHome";
        case CoverageCase::SingleParent: return "SingleParent";
        case CoverageCase::BlendedFamily: return "BlendedFamily";
        case CoverageCase::WidowedWithMinor: return "WidowedWithMinor";
        case CoverageCase::AdultChildAtHome: return "AdultChildAtHome";
        case CoverageCase::ChildrenOfSeveralCouples: return "ChildrenOfSeveralCouples";
        case CoverageCase::FullOrphanMinor: return "FullOrphanMinor";
    }
    return {};
}

namespace {

[[nodiscard]] CoverageCase state_case(EpisodeState s) noexcept {
    switch (s) {
        case EpisodeState::EmploymentPrivate: return CoverageCase::EmploymentPrivate;
        case EpisodeState::EmploymentFpSedentaire: return CoverageCase::EmploymentFpSedentaire;
        case EpisodeState::EmploymentFpActive: return CoverageCase::EmploymentFpActive;
        case EpisodeState::UnemploymentCompensated: return CoverageCase::UnemploymentCompensated;
        case EpisodeState::UnemploymentUncompensated: return CoverageCase::UnemploymentUncompensated;
        case EpisodeState::SicknessDisability: return CoverageCase::SicknessDisability;
        case EpisodeState::Studies: return CoverageCase::Studies;
        case EpisodeState::Inactivity: return CoverageCase::Inactivity;
        case EpisodeState::Retirement: return CoverageCase::Retirement;
    }
    return CoverageCase::Inactivity;
}

class Counter {
public:
    Counter(const Population& pop, const CoverageThresholds& t)
        : pop_{pop},
          t_{t},
          n_{pop.size<Persons>()},
          birth_{pop.get<persons::BirthDate>()},
          death_{pop.get<persons::DeathDate>()},
          household_{pop.get<persons::Household>()},
          unions_of_{group_by<unions::PartnerA, unions::PartnerB>(pop.table<Unions>(), n_)},
          children_of_{group_by<filiations::Parent>(pop.table<Filiations>(), n_)},
          parents_of_{group_by<filiations::Child>(pop.table<Filiations>(), n_)},
          episodes_of_{group_by<episodes::Person>(pop.table<Episodes>(), n_)} {}

    CoverageReport run() {
        persons();
        unions();
        filiations();
        families();
        episodes();
        return report_;
    }

private:
    void add(CoverageCase c, std::uint64_t k = 1) { report_.counts[static_cast<std::size_t>(c)] += k; }

    [[nodiscard]] bool alive(PersonId p) const { return !death_[p].has_value(); }

    void persons() {
        using namespace std::chrono;
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            const year_month_day ymd{birth_[p]};
            if (ymd.month() == February && ymd.day() == day{29}) {
                add(CoverageCase::BirthFeb29);
            }
            if (ymd.month() == January && ymd.day() == day{1}) {
                add(CoverageCase::BirthJan1);
            }
        }
    }

    void unions() {
        const auto a = pop_.get<unions::PartnerA>();
        const auto b = pop_.get<unions::PartnerB>();
        const auto start = pop_.get<unions::Start>();
        const auto end = pop_.get<unions::End>();
        const auto reason = pop_.get<unions::EndReason>();
        const auto marriage = pop_.get<unions::MarriageDate>();

        for (const UnionId u : pop_.table<Unions>().row_ids()) {
            if (add_years(birth_[a[u]], t_.bounds.min_union_age) == start[u] ||
                add_years(birth_[b[u]], t_.bounds.min_union_age) == start[u]) {
                add(CoverageCase::UnionAtMinAge);
            }
            const auto same_day_for = [&](PersonId x) {
                return std::ranges::any_of(unions_of_[x], [&](UnionId v) { return v != u && end[v] == start[u]; });
            };
            if (same_day_for(a[u]) || same_day_for(b[u])) {
                add(CoverageCase::RepartneringSameDay);
            }
            if (reason[u] == UnionEndReason::Widowhood) {
                add(CoverageCase::DeceasedSpouse);
            }
            if (reason[u] == UnionEndReason::Separation) {
                add(CoverageCase::Separation);
            }
            add(marriage[u] ? CoverageCase::MarriedUnion : CoverageCase::UnmarriedUnion);
        }
        ongoing_.assign(n_, 0);
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            if (unions_of_[p].size() >= 2) {
                add(CoverageCase::Repartnering);
            }
            for (const UnionId u : unions_of_[p]) {
                if (!end[u]) {
                    ongoing_[p.value()] = 1;
                }
            }
        }
    }

    void filiations() {
        const auto child = pop_.get<filiations::Child>();
        const auto parent = pop_.get<filiations::Parent>();
        const auto start = pop_.get<unions::Start>();
        const auto end = pop_.get<unions::End>();
        const auto reason = pop_.get<unions::EndReason>();
        const auto a = pop_.get<unions::PartnerA>();
        const auto b = pop_.get<unions::PartnerB>();

        for (const FiliationId f : pop_.table<Filiations>().row_ids()) {
            const Date bp = birth_[parent[f]];
            const Date bc = birth_[child[f]];
            if (bc == add_years(bp, t_.bounds.min_parent_gap)) {
                add(CoverageCase::ParentGapAtMin);
            }
            if (bc == add_years(bp, t_.bounds.max_parent_gap)) {
                add(CoverageCase::ParentGapAtMax);
            }
        }

        // Jumeaux : enfants d'un même parent nés le même jour.
        std::vector<unsigned char> twin(n_, 0);
        std::vector<std::pair<Date, PersonId>> kids;
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            kids.clear();
            for (const FiliationId f : children_of_[p]) {
                kids.emplace_back(birth_[child[f]], child[f]);
            }
            std::ranges::sort(kids);
            for (std::size_t i = 1; i < kids.size(); ++i) {
                if (kids[i].first == kids[i - 1].first) {
                    twin[kids[i].second.value()] = 1;
                    twin[kids[i - 1].second.value()] = 1;
                }
            }
        }

        for (const PersonId c : pop_.table<Persons>().row_ids()) {
            const auto ps = parents_of_[c];
            if (ps.empty()) {
                continue;
            }
            if (twin[c.value()] != 0) {
                add(CoverageCase::Twins);
            }
            if (!alive(c)) {
                add(CoverageCase::DeceasedChild);
            }
            // Naissance le jour du début de l'union des parents, ou du décès d'un
            // parent qui met fin à leur union.
            bool on_start = false;
            bool on_death = false;
            for (std::size_t i = 0; i < ps.size(); ++i) {
                for (std::size_t j = i + 1; j < ps.size(); ++j) {
                    const PersonId x = parent[ps[i]];
                    const PersonId y = parent[ps[j]];
                    for (const UnionId u : unions_of_[x]) {
                        if (!((a[u] == x && b[u] == y) || (a[u] == y && b[u] == x))) {
                            continue;
                        }
                        on_start = on_start || start[u] == birth_[c];
                        on_death = on_death || (reason[u] == UnionEndReason::Widowhood && end[u] == birth_[c]);
                    }
                }
            }
            if (on_start) {
                add(CoverageCase::BirthOnUnionStart);
            }
            if (on_death) {
                add(CoverageCase::BirthOnPartnerDeath);
            }
            // Enfant parti : vivant, majeur, hors du ménage de chacun de ses parents.
            if (alive(c) && add_years(birth_[c], t_.bounds.min_union_age) <= pop_.as_of() &&
                std::ranges::none_of(ps, [&](FiliationId f) { return household_[parent[f]] == household_[c]; })) {
                add(CoverageCase::ChildLeftHome);
            }
        }

        // Parent seul : vivant, sans union en cours, un enfant vivant dans son ménage.
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            if (!alive(p) || ongoing_[p.value()] != 0) {
                continue;
            }
            if (std::ranges::any_of(children_of_[p], [&](FiliationId f) {
                    return alive(child[f]) && household_[child[f]] == household_[p];
                })) {
                add(CoverageCase::SingleParent);
            }
        }
    }

    void families() {
        const auto child = pop_.get<filiations::Child>();
        const auto parent = pop_.get<filiations::Parent>();
        const auto a = pop_.get<unions::PartnerA>();
        const auto b = pop_.get<unions::PartnerB>();
        const auto end = pop_.get<unions::End>();
        const auto reason = pop_.get<unions::EndReason>();
        const auto minor = [&](PersonId c) { return add_years(birth_[c], t_.bounds.min_union_age) > pop_.as_of(); };
        const auto is_parent = [&](PersonId p, PersonId c) {
            return std::ranges::any_of(parents_of_[c], [&](FiliationId f) { return parent[f] == p; });
        };
        // Un enfant mineur vivant de p, dans son ménage, qui vérifie `also`.
        const auto minor_at_home = [&](PersonId p, auto also) {
            return std::ranges::any_of(children_of_[p], [&](FiliationId f) {
                const PersonId c = child[f];
                return alive(c) && minor(c) && household_[c] == household_[p] && also(c);
            });
        };

        for (const UnionId u : pop_.table<Unions>().row_ids()) {
            if (!end[u] && (minor_at_home(a[u], [&](PersonId c) { return !is_parent(b[u], c); }) ||
                            minor_at_home(b[u], [&](PersonId c) { return !is_parent(a[u], c); }))) {
                add(CoverageCase::BlendedFamily);
            }
        }
        std::vector<PersonId> others;
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            if (!alive(p)) {
                continue;
            }
            // Dernière union (début le plus tardif) finie par veuvage, sans nouvelle union.
            std::optional<UnionId> last;
            for (const UnionId u : unions_of_[p]) {
                if (!last || pop_.get<unions::Start>()[u] > pop_.get<unions::Start>()[*last]) {
                    last = u;
                }
            }
            if (last && reason[*last] == UnionEndReason::Widowhood && minor_at_home(p, [](PersonId) { return true; })) {
                add(CoverageCase::WidowedWithMinor);
            }
            // Autres parents des enfants de p, distincts.
            others.clear();
            for (const FiliationId f : children_of_[p]) {
                for (const FiliationId g : parents_of_[child[f]]) {
                    if (parent[g] != p) {
                        others.push_back(parent[g]);
                    }
                }
            }
            if (std::ranges::any_of(others, [&](PersonId q) { return q != others.front(); })) {
                add(CoverageCase::ChildrenOfSeveralCouples);
            }
            const auto ps = parents_of_[p];
            if (ps.empty()) {
                continue;
            }
            if (minor(p)) {
                if (std::ranges::none_of(ps, [&](FiliationId f) { return alive(parent[f]); })) {
                    add(CoverageCase::FullOrphanMinor);
                }
            } else if (std::ranges::any_of(ps, [&](FiliationId f) {
                           return alive(parent[f]) && household_[parent[f]] == household_[p];
                       })) {
                add(CoverageCase::AdultChildAtHome);
            }
        }
    }

    void episodes() {
        const auto start = pop_.get<episodes::Start>();
        const auto state = pop_.get<episodes::State>();

        for (const EpisodeId e : pop_.table<Episodes>().row_ids()) {
            add(state_case(state[e]));
        }
        for (const PersonId p : pop_.table<Persons>().row_ids()) {
            const auto eps = episodes_of_[p];
            if (eps.empty()) {
                continue;
            }
            // Épisodes commencés une même année civile (lignes dans l'ordre des débuts).
            std::size_t run = 0;
            std::size_t best = 0;
            std::optional<Year> run_year;
            const std::optional<Date> depart = pop_.get<persons::DateDepart>()[p];
            bool first_employment_seen = false;
            bool employed_before = false;
            bool gap_after_employment = false;
            bool interruption = false;
            for (const EpisodeId e : eps) {
                const Year y = year_of(start[e]);
                run = (run_year == y) ? run + 1 : 1;
                run_year = y;
                best = std::max(best, run);

                const EpisodeState s = state[e];
                if (is_employment(s)) {
                    if (!first_employment_seen) {
                        first_employment_seen = true;
                        if (start[e] < add_years(birth_[p], t_.early_career_age)) {
                            add(CoverageCase::CareerStartBefore20);
                        }
                    }
                    // Un emploi de retraité ne prolonge pas la carrière.
                    interruption = interruption || (gap_after_employment && (!depart || start[e] < *depart));
                    employed_before = true;
                } else if (s != EpisodeState::Retirement && employed_before) {
                    gap_after_employment = true;
                }
            }
            if (depart == first_of_month_on_or_after(add_years(birth_[p], t_.min_retirement_age))) {
                add(CoverageCase::RetirementAtMinAge);
            }
            if (best >= 2) {
                add(CoverageCase::SeveralEpisodesInYear);
            }
            if (best >= 3) {
                add(CoverageCase::ThreeEpisodesInYear);
            }
            if (interruption) {
                add(CoverageCase::Interruption);
            }
            if (alive(p) && depart) {
                add(CoverageCase::RetiredAtT0);
            }
        }
    }

    const Population& pop_;
    const CoverageThresholds& t_;
    std::size_t n_;
    ColumnView<const Date, PersonId> birth_;
    ColumnView<const std::optional<Date>, PersonId> death_;
    ColumnView<const HouseholdId, PersonId> household_;
    GroupIndex<PersonId, UnionId> unions_of_;
    GroupIndex<PersonId, FiliationId> children_of_;
    GroupIndex<PersonId, FiliationId> parents_of_;
    GroupIndex<PersonId, EpisodeId> episodes_of_;
    std::vector<unsigned char> ongoing_;
    CoverageReport report_;
};

}  // namespace

CoverageReport coverage(const Population& pop, const CoverageThresholds& thresholds) {
    return Counter{pop, thresholds}.run();
}

std::string format(const CoverageReport& report) {
    std::ostringstream os;
    for (const CoverageCase c : kAllCoverageCases) {
        std::string name{coverage_case_name(c)};
        name.resize(std::max<std::size_t>(name.size(), 28), ' ');
        os << name << ' ' << report[c] << '\n';
    }
    return os.str();
}

// --- Réversion ------------------------------------------------------------------------

std::string_view reversion_case_name(ReversionCase c) noexcept {
    switch (c) {
        case ReversionCase::OpenedInYearOfDeath: return "OpenedInYearOfDeath";
        case ReversionCase::BothSpousesDeadSameYear: return "BothSpousesDeadSameYear";
        case ReversionCase::WidowedBefore55: return "WidowedBefore55";
        case ReversionCase::OpenedAfterWaiting55: return "OpenedAfterWaiting55";
        case ReversionCase::SeveralAyantsDroit: return "SeveralAyantsDroit";
        case ReversionCase::ReportDePart: return "ReportDePart";
        case ReversionCase::SeveralReversions: return "SeveralReversions";
        case ReversionCase::DefuntSansPension: return "DefuntSansPension";
        case ReversionCase::RessourcesTropElevees: return "RessourcesTropElevees";
        case ReversionCase::DefinitiveReduite: return "DefinitiveReduite";
        case ReversionCase::Eteinte: return "Eteinte";
        case ReversionCase::SurvivantEnMenage: return "SurvivantEnMenage";
    }
    return {};
}

ReversionCoverage reversion_coverage(const Population& pop) {
    using std::chrono::years;
    ReversionCoverage out{};
    const auto add = [&](ReversionCase c, bool yes) { out[static_cast<std::size_t>(c)] += yes ? 1U : 0U; };
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto a = pop.get<unions::PartnerA>();
    const auto b = pop.get<unions::PartnerB>();
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        add(ReversionCase::BothSpousesDeadSameYear,
            pop.get<unions::EndReason>()[u] == UnionEndReason::Widowhood && pop.get<unions::MarriageDate>()[u] &&
                death[a[u]] && death[b[u]] && year_of(*death[a[u]]) == year_of(*death[b[u]]));
    }
    std::vector<unsigned char> en_couple(n, 0);
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (!pop.get<unions::End>()[u]) {
            en_couple[a[u].value()] = 1;
            en_couple[b[u].value()] = 1;
        }
    }
    std::vector<unsigned char> pensionne(n, 0);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == Regime::Rg && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            pensionne[pop.get<pensions::Person>()[r].value()] = 1;
        }
    }
    const auto& droits = pop.table<DroitsReversion>();
    const auto person = droits.get<droits_reversion::Person>();
    const auto origin = droits.get<droits_reversion::Origin>();
    const auto etat = droits.get<droits_reversion::Etat>();
    const auto effet = droits.get<droits_reversion::DateEffet>();
    const auto par_beneficiaire = group_by<droits_reversion::Person>(droits, n);
    const auto par_defunt = group_by<droits_reversion::Origin>(droits, n);
    // Réversion d'une première pension : celle d'une nouvelle pension l'accompagne, sans cas de plus.
    const auto rg = [&](DroitsReversionId r) {
        return droits.get<droits_reversion::Regime>()[r] == Regime::Rg &&
               droits.get<droits_reversion::Kind>()[r] == PensionKind::Reversion;
    };
    for (const DroitsReversionId r : droits.row_ids()) {
        if (!rg(r)) {
            continue;
        }
        const PersonId p = person[r];
        const Date deces = *death[origin[r]];
        const bool ouvert = effet[r].has_value();
        const bool jeune = add_years(birth[p], years{55}) > deces;
        add(ReversionCase::OpenedInYearOfDeath, ouvert && year_of(*effet[r]) == year_of(deces));
        add(ReversionCase::WidowedBefore55, jeune);
        add(ReversionCase::OpenedAfterWaiting55, jeune && ouvert);
        add(ReversionCase::ReportDePart, ouvert && std::ranges::any_of(par_defunt[origin[r]], [&](DroitsReversionId s) {
                const std::optional<Date> autre = death[person[s]];
                return s != r && rg(s) && autre && *autre > *effet[r] && (!death[p] || *death[p] > *autre);
            }));
        add(ReversionCase::DefuntSansPension, ouvert && pensionne[origin[r].value()] == 0);
        // Première date possible : le mois qui suit le décès et les 55 ans. Les droits
        // d'avant 2020 sont écartés : le rejeu ouvre les plus anciens en 2014 (EAD-028).
        const Date possible = std::max(deces, add_years(birth[p], years{55}));
        add(ReversionCase::RessourcesTropElevees,
            ouvert && year_of(possible) >= Year{2020} && *effet[r] > first_of_month_plus(possible, std::chrono::months{2}));
        add(ReversionCase::DefinitiveReduite, etat[r] == EtatDroitReversion::DefinitiveReduite);
        add(ReversionCase::Eteinte, etat[r] == EtatDroitReversion::Eteinte);
        add(ReversionCase::SurvivantEnMenage, ouvert && !death[p] && en_couple[p.value()] != 0);
    }
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        add(ReversionCase::SeveralAyantsDroit, std::ranges::count_if(par_defunt[p], rg) >= 2);
        add(ReversionCase::SeveralReversions,
            std::ranges::count_if(par_beneficiaire[p], [&](DroitsReversionId r) { return rg(r) && effet[r].has_value(); }) >= 2);
    }
    return out;
}

std::string_view aspa_case_name(AspaCase c) noexcept {
    switch (c) {
        case AspaCase::Seul: return "Seul";
        case AspaCase::CoupleUnAllocataire: return "CoupleUnAllocataire";
        case AspaCase::CoupleDeuxAllocataires: return "CoupleDeuxAllocataires";
        case AspaCase::AvecReversion: return "AvecReversion";
        case AspaCase::SansPension: return "SansPension";
        case AspaCase::SansCarriere: return "SansCarriere";
        case AspaCase::Close: return "Close";
        case AspaCase::Reprise: return "Reprise";
        case AspaCase::ServieAuDeces: return "ServieAuDeces";
    }
    return {};
}

AspaCoverage aspa_coverage(const Population& pop) {
    AspaCoverage out{};
    const auto add = [&](AspaCase c, bool yes) { out[static_cast<std::size_t>(c)] += yes ? 1U : 0U; };
    const std::size_t n = pop.size<Persons>();
    const auto death = pop.get<persons::DeathDate>();
    std::vector<unsigned char> pensionne(n, 0);
    std::vector<unsigned char> reversion(n, 0);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        const PersonId p = pop.get<pensions::Person>()[r];
        pensionne[p.value()] = 1;
        if (is_reversion(pop.get<pensions::Kind>()[r])) {
            reversion[p.value()] = 1;
        }
    }
    std::vector<unsigned char> employe(n, 0);
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (is_employment(pop.get<episodes::State>()[e])) {
            employe[pop.get<episodes::Person>()[e].value()] = 1;
        }
    }
    const auto lignes = group_by<allocations::Person>(pop.table<Allocations>(), n);
    std::vector<unsigned char> allocataire(n, 0);  // vivant, période en cours
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        std::size_t en_cours = 0;
        for (const AllocationId r : lignes[p]) {
            const bool close = pop.get<allocations::End>()[r].has_value();
            add(AspaCase::Close, close);
            add(AspaCase::ServieAuDeces, !close && death[p]);
            en_cours += close ? 0U : 1U;
        }
        allocataire[p.value()] = en_cours > 0 && !death[p] ? 1 : 0;
        const bool servi = !lignes[p].empty();
        add(AspaCase::Reprise, lignes[p].size() >= 2);
        add(AspaCase::SansPension, servi && pensionne[p.value()] == 0);
        add(AspaCase::SansCarriere, servi && pensionne[p.value()] == 0 && employe[p.value()] == 0);
        add(AspaCase::AvecReversion, allocataire[p.value()] != 0 && reversion[p.value()] != 0);
    }
    std::vector<unsigned char> en_couple(n, 0);
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (pop.get<unions::End>()[u]) {
            continue;
        }
        const std::size_t a = pop.get<unions::PartnerA>()[u].value();
        const std::size_t b = pop.get<unions::PartnerB>()[u].value();
        en_couple[a] = en_couple[b] = 1;
        add(AspaCase::CoupleUnAllocataire, allocataire[a] != allocataire[b]);
        add(AspaCase::CoupleDeuxAllocataires, allocataire[a] != 0 && allocataire[b] != 0);
    }
    for (std::size_t i = 0; i < n; ++i) {
        add(AspaCase::Seul, allocataire[i] != 0 && en_couple[i] == 0);
    }
    return out;
}

}  // namespace microsim
