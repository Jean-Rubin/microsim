#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <utility>
#include <variant>

namespace microsim::testing {

namespace {

using std::chrono::days;
using std::chrono::years;

/// Nombre de jours entre deux dates (b >= a).
std::int64_t days_between(Date a, Date b) {
    return static_cast<std::int64_t>((b - a).count());
}

/// Choix dans [0, n) à partir d'un entier brut (n > 0).
std::int64_t pick(std::uint32_t raw, std::int64_t n) {
    return static_cast<std::int64_t>(raw) % n;
}

rc::Gen<std::uint32_t> raw() {
    return rc::gen::arbitrary<std::uint32_t>();
}

template <class T>
rc::Gen<std::vector<T>> small_vector(std::size_t max, rc::Gen<T> g) {
    // Longueur tirée dans [0, max], puis les éléments ; le shrinking réduit d'abord
    // la longueur.
    return rc::gen::mapcat(rc::gen::inRange<std::size_t>(0, max + 1),
                           [g](std::size_t n) { return rc::gen::container<std::vector<T>>(n, g); });
}

}  // namespace

rc::Gen<PopulationPlan> gen_plan() {
    using namespace rc;
    const auto person = gen::build<PersonPlan>(
        gen::set(&PersonPlan::sex, raw()), gen::set(&PersonPlan::diploma, raw()),
        gen::set(&PersonPlan::age_days, raw()), gen::set(&PersonPlan::household, raw()),
        gen::set(&PersonPlan::dies, raw()), gen::set(&PersonPlan::death_pick, raw()));
    const auto union_plan = gen::build<UnionPlan>(
        gen::set(&UnionPlan::a, raw()), gen::set(&UnionPlan::b, raw()), gen::set(&UnionPlan::start_pick, raw()),
        gen::set(&UnionPlan::end_pick, raw()), gen::set(&UnionPlan::kind, raw()),
        gen::set(&UnionPlan::marriage_pick, raw()));
    const auto filiation = gen::build<FiliationPlan>(gen::set(&FiliationPlan::parent, raw()),
                                                     gen::set(&FiliationPlan::child, raw()),
                                                     gen::set(&FiliationPlan::raised, raw()));
    const auto episode = gen::build<EpisodePlan>(gen::set(&EpisodePlan::state, raw()),
                                                 gen::set(&EpisodePlan::length, raw()),
                                                 gen::set(&EpisodePlan::quotite, raw()),
                                                 gen::set(&EpisodePlan::wage, raw()));
    const auto droits = gen::build<DroitsPlan>(gen::set(&DroitsPlan::skip, raw()),
                                               gen::set(&DroitsPlan::salaire, raw()),
                                               gen::set(&DroitsPlan::trimestres, raw()));
    const auto career = gen::build<CareerPlan>(
        gen::set(&CareerPlan::first_offset, raw()), gen::set(&CareerPlan::episodes, small_vector(6, episode)),
        gen::set(&CareerPlan::droits_first, raw()), gen::set(&CareerPlan::droits, small_vector(6, droits)),
        gen::set(&CareerPlan::has_pension, raw()), gen::set(&CareerPlan::pension_pick, raw()),
        gen::set(&CareerPlan::pension_amount, raw()));
    return gen::build<PopulationPlan>(
        gen::set(&PopulationPlan::year, raw()), gen::set(&PopulationPlan::households, raw()),
        gen::set(&PopulationPlan::persons, small_vector(40, person)),
        gen::set(&PopulationPlan::unions, small_vector(30, union_plan)),
        gen::set(&PopulationPlan::filiations, small_vector(30, filiation)),
        gen::set(&PopulationPlan::careers, small_vector(40, career)));
}

Population build(const PopulationPlan& plan, const ValidationBounds& bounds) {
    Population pop{Year{2020 + static_cast<int>(plan.year % 51)}};
    const Date as_of = pop.as_of();
    const Year as_of_year = pop.first_unsimulated_year();

    // Ménages.
    const std::uint32_t n_households = 1 + plan.households % 8;
    for (std::uint32_t h = 0; h < n_households; ++h) {
        add_household(pop);
    }

    // Personnes : âge de 0 à 100 ans à la date d'observation ; un quart décédées,
    // à une date comprise entre la naissance et la date d'observation.
    std::vector<Date> birth;
    std::vector<std::optional<Date>> death;
    for (const PersonPlan& pp : plan.persons) {
        const std::int64_t age = pick(pp.age_days, 100 * 365 + 1);
        const Date b = plus_days(as_of, -age);
        std::optional<Date> d;
        if (pp.dies % 4 == 0) {
            d = plus_days(b, pick(pp.death_pick, age + 1));
        }
        const Sex sex = pp.sex % 2 == 0 ? Sex::Male : Sex::Female;
        const auto hh = HouseholdId{pp.household % n_households};
        const PersonId p = add_person(pop, hh, b, d, sex);
        pop.get_mut<persons::Diploma>()[p] = static_cast<Diploma>(pp.diploma % 3);
        birth.push_back(b);
        death.push_back(d);
    }
    const auto n_persons = static_cast<std::uint32_t>(birth.size());
    const auto limit_of = [&](std::uint32_t p) { return death[p] ? *death[p] : as_of; };

    // Unions : partenaires majeurs et vivants pendant toute l'union, sans
    // chevauchement avec leurs autres unions.
    std::vector<std::vector<std::pair<Date, std::optional<Date>>>> intervals(n_persons);
    const auto overlaps = [&](std::uint32_t p, Date s, std::optional<Date> e) {
        return std::ranges::any_of(intervals[p], [&](const auto& iv) {
            const bool starts_before_end = !iv.second || s < *iv.second;
            const bool ends_after_start = !e || iv.first < *e;
            return starts_before_end && ends_after_start;
        });
    };
    for (const UnionPlan& up : plan.unions) {
        if (n_persons < 2) {
            break;
        }
        const std::uint32_t a = up.a % n_persons;
        const std::uint32_t b = up.b % n_persons;
        if (a == b) {
            continue;
        }
        const Date lo = std::max(add_years(birth[a], bounds.min_union_age), add_years(birth[b], bounds.min_union_age));
        const Date hi = std::min(limit_of(a), limit_of(b));
        if (lo >= hi) {
            continue;
        }
        const Date start = plus_days(lo, pick(up.start_pick, days_between(lo, hi)));
        const bool widowed_at_hi = (death[a] && *death[a] == hi) || (death[b] && *death[b] == hi);
        std::optional<Date> end;
        UnionEndReason reason = UnionEndReason::Separation;
        if (up.kind % 3 == 0 && !death[a] && !death[b]) {
            reason = UnionEndReason::Ongoing;
        } else if (up.kind % 3 == 2 && widowed_at_hi) {
            reason = UnionEndReason::Widowhood;
            end = hi;
        } else {
            end = plus_days(start, 1 + pick(up.end_pick, days_between(start, hi)));
        }
        if (overlaps(a, start, end) || overlaps(b, start, end)) {
            continue;
        }
        // Mariage une fois sur deux, à une date de [début, fin) (ou [début, as_of]).
        std::optional<Date> marriage;
        if (up.marriage_pick % 2 == 0) {
            const Date m_hi = end ? *end : plus_days(as_of, 1);
            marriage = plus_days(start, pick(up.marriage_pick / 2, days_between(start, m_hi)));
        }
        add_union(pop, PersonId{a}, PersonId{b}, start, end, reason, marriage);
        intervals[a].emplace_back(start, end);
        intervals[b].emplace_back(start, end);
    }

    // Filiations : écart d'âge dans les bornes, pas de doublon, ni entre partenaires.
    std::set<std::pair<std::uint32_t, std::uint32_t>> pairs;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        const std::uint32_t a = pop.get<unions::PartnerA>()[u].value();
        const std::uint32_t b = pop.get<unions::PartnerB>()[u].value();
        pairs.emplace(a, b);
        pairs.emplace(b, a);
    }
    for (const FiliationPlan& fp : plan.filiations) {
        if (n_persons < 2) {
            break;
        }
        const std::uint32_t parent = fp.parent % n_persons;
        const std::uint32_t child = fp.child % n_persons;
        if (parent == child || birth[child] < add_years(birth[parent], bounds.min_parent_gap) ||
            birth[child] > add_years(birth[parent], bounds.max_parent_gap) ||
            !pairs.emplace(parent, child).second) {
            continue;
        }
        add_filiation(pop, PersonId{parent}, PersonId{child},
                      fp.raised % 2 == 0 ? Upbringing::Raised : Upbringing::NotRaised);
    }

    // Ménages cohérents avec les liens : un couple en cours a son propre ménage, comme
    // dans le modèle (jamais chez les parents de l'un des deux) ; un mineur vit avec un parent vivant s'il en a un. Des aînés aux cadets : le
    // ménage d'un parent, lui-même mineur ou non, est fixé avant celui de l'enfant.
    {
        auto household = pop.get_mut<persons::Household>();
        for (const UnionId u : pop.table<Unions>().row_ids()) {
            if (!pop.get<unions::End>()[u]) {
                const HouseholdId h = add_household(pop);
                household[pop.get<unions::PartnerA>()[u]] = h;
                household[pop.get<unions::PartnerB>()[u]] = h;
            }
        }
        std::vector<std::uint32_t> by_age(n_persons);
        std::ranges::copy(std::views::iota(0U, n_persons), by_age.begin());
        std::ranges::stable_sort(by_age, {}, [&](std::uint32_t p) { return birth[p]; });
        for (const std::uint32_t c : by_age) {
            if (death[c] || add_years(birth[c], bounds.min_union_age) <= as_of) {
                continue;
            }
            std::optional<HouseholdId> home;
            for (const FiliationId f : pop.table<Filiations>().row_ids()) {
                const PersonId p = pop.get<filiations::Parent>()[f];
                if (pop.get<filiations::Child>()[f] == PersonId{c} && !death[p.value()] &&
                    (!home || household[p] == household[PersonId{c}])) {
                    home = household[p];
                }
            }
            household[PersonId{c}] = home.value_or(household[PersonId{c}]);
        }
    }

    // Carrières : épisodes successifs, droits, pension.
    for (std::uint32_t p = 0; p < n_persons && p < plan.careers.size(); ++p) {
        const CareerPlan& cp = plan.careers[p];
        const PersonId id{p};
        const Date limit = limit_of(p);

        // Épisodes dans l'ordre chronologique, contigus (EpisodeGap). Le dernier
        // épisode d'une personne vivante reste en cours (AliveWithoutOpenEpisode) ;
        // celui d'une personne décédée s'arrête au décès, ou avant si la liste
        // d'épisodes s'épuise. Après le départ : emplois privés et retours en retraite.
        Date cursor = plus_days(birth[p], pick(cp.first_offset, 8000));
        std::optional<EpisodeId> last;
        bool deja_progressive = false;
        for (const EpisodePlan& ep : cp.episodes) {
            if (cursor >= limit) {
                break;
            }
            auto state = static_cast<EpisodeState>(1 + ep.state % 9);
            Date start = cursor;
            const bool parti = pop.get<persons::DateDepart>()[id].has_value();
            if (parti) {
                state = ep.state % 2 == 0 ? EpisodeState::EmploymentPrivate : EpisodeState::Retirement;
            }
            // Départ : au 1er du mois, après l'âge minimal ; à défaut, inactivité.
            if (state == EpisodeState::Retirement && !parti) {
                const Date r = first_of_month_on_or_after(
                    std::max(cursor, add_years(birth[p], bounds.min_liquidation_age)));
                if (r < limit) {
                    start = r;
                } else {
                    state = EpisodeState::Inactivity;
                }
            }
            if (last && start > cursor) {
                pop.get_mut<episodes::End>()[*last] = start;  // l'épisode précédent s'étend jusqu'à la retraite
            }
            const Cents wage = is_employment(state) ? Cents{ep.wage % 10'000'000} : Cents{0};
            // Temps partiel : emploi d'un retraité, ou retraite progressive d'un actif, une fois.
            const Quotite partielle = kTempsPlein - Quotite{static_cast<std::int32_t>(ep.quotite % 100)};
            const Date progressive = first_of_month_on_or_after(
                std::max({plus_days(start, 1), add_years(birth[p], bounds.min_liquidation_age),
                          first_day_of(kPremiereAnneeProgressive)}));
            const bool possible = is_employment(state) && !parti && !deja_progressive && partielle != kTempsPlein;
            // Un emploi sur deux va jusqu'à la retraite progressive : sans cela, presque aucune
            // population tirée n'en contiendrait une (âge minimal et années 2026 et suivantes).
            const bool prolonge = possible && progressive < limit && ep.quotite / 100 % 2 == 0;
            const Date end = std::min(plus_days(prolonge ? progressive : start, 1 + pick(ep.length, 5000)), limit);
            const std::optional<Date> fin = end < limit || death[p] ? std::optional{end} : std::nullopt;
            if (possible && progressive < end) {
                add_episode(pop, id, start, progressive, state, wage);
                last = add_episode(pop, id, progressive, fin, state, salaire_a_la_quotite(wage, partielle), partielle);
                deja_progressive = true;
            } else {
                last = add_episode(pop, id, start, fin, state, wage,
                                   is_employment(state) && parti ? partielle : kTempsPlein);
            }
            if (end >= limit) {
                break;
            }
            cursor = end;
        }
        if (last && !death[p]) {
            pop.get_mut<episodes::End>()[*last] = std::nullopt;
        }

        // Droits : années strictement croissantes, de la naissance à l'année
        // précédant la date d'observation (ou à l'année du décès).
        Year last_year = as_of_year - years{1};
        if (death[p]) {
            last_year = std::min(last_year, year_of(*death[p]));
        }
        Year y = year_of(birth[p]) + years{static_cast<int>(cp.droits_first % 30)};
        for (const DroitsPlan& dp : cp.droits) {
            if (y > last_year) {
                break;
            }
            // Total dans [0, 4], réparti entre cotisés et assimilés.
            const auto total = static_cast<std::int32_t>(dp.trimestres % 5);
            const auto cotises = static_cast<std::int32_t>((dp.trimestres / 5) % static_cast<std::uint32_t>(total + 1));
            add_droits_rg(pop, id, y, Cents{dp.salaire % 5'000'000}, Trimestres{cotises},
                          Trimestres{total - cotises});
            // Des points une année sur deux environ, tirés des mêmes nombres.
            if (dp.salaire % 2 == 0) {
                add_droits_agirc_arrco(pop, id, y, CentiPoints{dp.salaire % 20'000}, CentiPoints{dp.trimestres % 7});
            }
            y += years{1 + static_cast<int>(dp.skip % 3)};
        }

        // Pension de droit propre : après l'âge minimal, avant décès et date d'observation.
        if (cp.has_pension % 2 == 0) {
            const Date lo = add_years(birth[p], bounds.min_liquidation_age);
            if (lo <= limit) {
                const Date start = plus_days(lo, pick(cp.pension_pick, days_between(lo, limit) + 1));
                add_pension(pop, id, start, Cents{cp.pension_amount % 500'000});
            }
        }
    }
    return pop;
}

rc::Gen<Population> gen_valid_population() {
    return rc::gen::map(gen_plan(), [](const PopulationPlan& plan) { return build(plan); });
}

// --- Ajouts de lignes ---------------------------------------------------------

Date plus_days(Date d, std::int64_t n) {
    return d + days{static_cast<days::rep>(n)};
}

HouseholdId add_household(Population& pop) {
    return pop.table<Households>().append();
}

PersonId add_person(Population& pop, HouseholdId hh, Date birth, std::optional<Date> death, Sex sex) {
    return pop.table<Persons>().append(Field<persons::Sex>{sex}, Field<persons::Diploma>{Diploma::Secondary},
                                       Field<persons::BirthDate>{birth}, Field<persons::DeathDate>{death},
                                       Field<persons::Household>{hh},
                                       Field<persons::PlannedRetirement>{std::nullopt},
                                       Field<persons::PlannedEffetRg>{std::nullopt},
                                       Field<persons::SearchSince>{std::nullopt},
                                       Field<persons::Versant>{std::nullopt},
                                       Field<persons::DebutActivite>{std::nullopt},
                                       Field<persons::DepartAnticipe>{std::nullopt},
                                       Field<persons::DateDepart>{std::nullopt},
                                       Field<persons::PlannedProgressive>{std::nullopt},
                                       Field<persons::EffetSalaire>{MilliLog{0}},
                                       Field<persons::Arrivee>{std::nullopt},
                                       Field<persons::RangAvpf>{kRangAvpfMax},
                                       Field<persons::Inaptitude>{Inaptitude::Aucune},
                                       Field<persons::DebutInaptitude>{std::nullopt});
}

UnionId add_union(Population& pop, PersonId a, PersonId b, Date start, std::optional<Date> end,
                  UnionEndReason reason, std::optional<Date> marriage) {
    return pop.table<Unions>().append(Field<unions::PartnerA>{a}, Field<unions::PartnerB>{b},
                                      Field<unions::Start>{start}, Field<unions::End>{end},
                                      Field<unions::EndReason>{reason}, Field<unions::MarriageDate>{marriage});
}

FiliationId add_filiation(Population& pop, PersonId parent, PersonId child, Upbringing upbringing) {
    return pop.table<Filiations>().append(Field<filiations::Parent>{parent}, Field<filiations::Child>{child},
                                          Field<filiations::Upbringing>{upbringing});
}

EpisodeId add_episode(Population& pop, PersonId p, Date start, std::optional<Date> end, EpisodeState state,
                      Cents wage, Quotite quotite) {
    if (std::optional<Date>& depart = pop.get_mut<persons::DateDepart>()[p];
        state == EpisodeState::Retirement && !depart) {
        depart = start;
    }
    return pop.table<Episodes>().append(Field<episodes::Person>{p}, Field<episodes::Start>{start},
                                        Field<episodes::End>{end}, Field<episodes::State>{state},
                                        Field<episodes::Wage>{wage}, Field<episodes::Quotite>{quotite});
}

DroitsRgId add_droits_rg(Population& pop, PersonId p, Year year, Cents salaire, Trimestres cotises,
                         Trimestres assimiles, Trimestres avpf) {
    return pop.table<DroitsRg>().append(Field<droits_rg::Person>{p}, Field<droits_rg::Year>{year},
                                        Field<droits_rg::SalairePorteAuCompte>{salaire},
                                        Field<droits_rg::TrimestresCotises>{cotises},
                                        Field<droits_rg::TrimestresAssimiles>{assimiles},
                                        Field<droits_rg::TrimestresAvpf>{avpf});
}

DroitsAgircArrcoId add_droits_agirc_arrco(Population& pop, PersonId p, Year year, CentiPoints tranche_1,
                                          CentiPoints tranche_2) {
    return pop.table<DroitsAgircArrco>().append(Field<droits_agirc_arrco::Person>{p},
                                                Field<droits_agirc_arrco::Year>{year},
                                                Field<droits_agirc_arrco::PointsTranche1>{tranche_1},
                                                Field<droits_agirc_arrco::PointsTranche2>{tranche_2});
}

PensionId add_pension(Population& pop, PersonId p, Date start, Cents monthly_amount) {
    return pop.table<Pensions>().append(Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::Rg},
                                        Field<pensions::Kind>{PensionKind::DroitPropre},
                                        Field<pensions::Origin>{p},
                                        Field<pensions::Start>{start},
                                        Field<pensions::MonthlyAmount>{monthly_amount},
                                        Field<pensions::AmountAtStart>{monthly_amount},
                                        Field<pensions::BaseAmount>{monthly_amount},
                                        Field<pensions::SurcoteAmount>{Cents{0}},
                                        Field<pensions::BaseAmountTauxPlein>{monthly_amount}, Field<pensions::MinimumAmount>{Cents{0}},
        Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
        Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{Cents{0}},
        Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{start});
}

PensionId add_reversion(Population& pop, PersonId p, PersonId defunt, Date start, Cents monthly_amount) {
    return pop.table<Pensions>().append(
        Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::Rg},
        Field<pensions::Kind>{PensionKind::Reversion}, Field<pensions::Origin>{defunt}, Field<pensions::Start>{start},
        Field<pensions::MonthlyAmount>{monthly_amount}, Field<pensions::AmountAtStart>{monthly_amount},
        Field<pensions::BaseAmount>{monthly_amount}, Field<pensions::SurcoteAmount>{Cents{0}},
        Field<pensions::BaseAmountTauxPlein>{monthly_amount}, Field<pensions::MinimumAmount>{Cents{0}},
        Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
        Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{Cents{0}},
        Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{start});
}

PensionId add_pension_agirc_arrco(Population& pop, PersonId p, Date start, CentiPoints points, Cents monthly_amount) {
    return pop.table<Pensions>().append(
        Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::AgircArrco},
        Field<pensions::Kind>{PensionKind::DroitPropre}, Field<pensions::Origin>{p}, Field<pensions::Start>{start},
        Field<pensions::MonthlyAmount>{monthly_amount}, Field<pensions::AmountAtStart>{monthly_amount},
        Field<pensions::BaseAmount>{monthly_amount}, Field<pensions::SurcoteAmount>{Cents{0}},
        Field<pensions::BaseAmountTauxPlein>{monthly_amount}, Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{points},
        Field<pensions::Coefficient>{Taux{100'000}}, Field<pensions::PointsMajoration>{CentiPoints{0}},
        Field<pensions::Capital>{Cents{0}},
        Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{start});
}

PensionId add_reversion_agirc_arrco(Population& pop, PersonId p, PersonId defunt, Date start, CentiPoints points,
                                    Cents monthly_amount, std::optional<Date> end) {
    const Cents servi = end ? Cents{0} : monthly_amount;
    return pop.table<Pensions>().append(
        Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::AgircArrco},
        Field<pensions::Kind>{PensionKind::Reversion}, Field<pensions::Origin>{defunt}, Field<pensions::Start>{start},
        Field<pensions::MonthlyAmount>{servi}, Field<pensions::AmountAtStart>{monthly_amount},
        Field<pensions::BaseAmount>{servi}, Field<pensions::SurcoteAmount>{Cents{0}},
        Field<pensions::BaseAmountTauxPlein>{servi}, Field<pensions::MinimumAmount>{Cents{0}},
        Field<pensions::Points>{points}, Field<pensions::Coefficient>{Taux{100'000}},
        Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{Cents{0}},
        Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{end},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{start});
}

PensionId add_pension_publique(Population& pop, PersonId p, Regime regime, PersonId origin, Date start,
                               Cents monthly_amount) {
    const bool en_points = regime == Regime::Rafp;
    return pop.table<Pensions>().append(
        Field<pensions::Person>{p}, Field<pensions::Regime>{regime},
        Field<pensions::Kind>{origin == p ? PensionKind::DroitPropre : PensionKind::Reversion},
        Field<pensions::Origin>{origin}, Field<pensions::Start>{start},
        Field<pensions::MonthlyAmount>{monthly_amount}, Field<pensions::AmountAtStart>{monthly_amount},
        Field<pensions::BaseAmount>{monthly_amount}, Field<pensions::SurcoteAmount>{Cents{0}},
        Field<pensions::BaseAmountTauxPlein>{monthly_amount}, Field<pensions::MinimumAmount>{Cents{0}},
        Field<pensions::Points>{CentiPoints{en_points ? 100'000 : 0}},
        Field<pensions::Coefficient>{Taux{en_points ? 100'000 : 0}},
        Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{Cents{0}},
        Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{start});
}

DroitsFpId add_droits_fp(Population& pop, PersonId p, Year year, Cents traitement, Jours sedentaires, Jours actifs,
                         Trimestres trimestres, VersantFp versant, CentiPoints points_rafp) {
    std::optional<VersantFp>& v = pop.get_mut<persons::Versant>()[p];
    v = v.value_or(versant);
    return pop.table<DroitsFp>().append(Field<droits_fp::Person>{p}, Field<droits_fp::Year>{year},
                                        Field<droits_fp::Traitement>{traitement},
                                        Field<droits_fp::JoursSedentaires>{sedentaires},
                                        Field<droits_fp::JoursActifs>{actifs},
                                        Field<droits_fp::Trimestres>{trimestres},
                                        Field<droits_fp::PointsRafp>{points_rafp},
                                        Field<droits_fp::TraitementTempsPlein>{traitement},
                                        Field<droits_fp::JoursLiquidables>{CentiJours{
                                            std::int64_t{(sedentaires + actifs).value()} * 100}});
}

DroitsReversionId add_droits_reversion(Population& pop, PersonId p, PersonId defunt, std::optional<Date> effet,
                                       Regime regime, PensionKind nature) {
    const bool rg = regime == Regime::Rg;
    const EtatDroitReversion ouvert = rg ? EtatDroitReversion::Revisable : EtatDroitReversion::DefinitiveEntiere;
    // Régime général : la pension du défunt. Ailleurs : la réversion elle-même, une fois ouverte.
    return pop.table<DroitsReversion>().append(
        Field<droits_reversion::Person>{p}, Field<droits_reversion::Origin>{defunt},
        Field<droits_reversion::Regime>{regime}, Field<droits_reversion::Kind>{nature},
        Field<droits_reversion::Etat>{effet ? ouvert : EtatDroitReversion::EnAttente},
        Field<droits_reversion::DateEffet>{effet},
        Field<droits_reversion::DateDefinitive>{rg ? std::nullopt : effet},
        Field<droits_reversion::EnfantsEus>{NombreEnfants{0}},
        Field<droits_reversion::DureeAssurance>{Trimestres{rg && !is_nouvelle(nature) ? 160 : 0}},
        Field<droits_reversion::BaseAmount>{Cents{rg || effet ? 100'000 : 0}},
        Field<droits_reversion::SurcoteAmount>{Cents{0}},
        Field<droits_reversion::BaseAmountTauxPlein>{Cents{rg ? 100'000 : 0}},
        Field<droits_reversion::MontantReduit>{Cents{0}}, Field<droits_reversion::ServiAnnee>{Cents{0}},
        Field<droits_reversion::MajorationAmount>{Cents{0}});
}

ReductionCumulId add_reduction_cumul(Population& pop, PersonId p, Year year, Cents revenu, Cents reduction_base,
                                     Cents reduction_complementaire, RegleCumul regle) {
    return pop.table<ReductionsCumul>().append(
        Field<reductions_cumul::Person>{p}, Field<reductions_cumul::Year>{year}, Field<reductions_cumul::Regle>{regle},
        Field<reductions_cumul::Revenu>{revenu}, Field<reductions_cumul::ReductionBase>{reduction_base},
        Field<reductions_cumul::ReductionComplementaire>{reduction_complementaire},
        Field<reductions_cumul::SuspensionBase>{Cents{0}}, Field<reductions_cumul::MoisSuspendus>{MoisCivils{}});
}

DroitsCumulId add_droits_cumul(Population& pop, PersonId p, Date debut, Cents salaire, Trimestres trimestres,
                               Jours jours, CentiPoints points) {
    return pop.table<DroitsCumul>().append(
        Field<droits_cumul::Person>{p}, Field<droits_cumul::Year>{year_of(debut)}, Field<droits_cumul::Debut>{debut},
        Field<droits_cumul::SalairePorteAuCompte>{salaire}, Field<droits_cumul::TrimestresCotises>{trimestres},
        Field<droits_cumul::Jours>{jours}, Field<droits_cumul::Points>{points});
}

PensionId add_nouvelle_pension(Population& pop, PersonId p, Date start, Cents monthly_amount, CentiPoints points) {
    const PensionId r = points > CentiPoints{0} ? add_pension_agirc_arrco(pop, p, start, points, monthly_amount)
                                                : add_pension(pop, p, start, monthly_amount);
    pop.get_mut<pensions::Kind>()[r] = PensionKind::NouvellePension;
    return r;
}

PensionId add_pension_progressive(Population& pop, PersonId p, Regime regime, Date start, Cents fraction, Cents entier,
                                  Cents plancher) {
    const PensionId r = regime == Regime::AgircArrco ? add_pension_agirc_arrco(pop, p, start, CentiPoints{10'000}, fraction)
                        : regime == Regime::Rg       ? add_pension(pop, p, start, fraction)
                                                     : add_pension_publique(pop, p, regime, p, start, fraction);
    pop.get_mut<pensions::Kind>()[r] = PensionKind::Progressive;
    pop.get_mut<pensions::MontantEntier>()[r] = entier;
    pop.get_mut<pensions::Plancher>()[r] = plancher;
    return r;
}

AllocationId add_allocation(Population& pop, PersonId p, Date start, Cents monthly_amount, std::optional<Date> end) {
    return pop.table<Allocations>().append(Field<allocations::Person>{p}, Field<allocations::Start>{start},
                                           Field<allocations::End>{end},
                                           Field<allocations::MonthlyAmount>{end ? Cents{0} : monthly_amount});
}

AlignmentLogId add_alignment_log(Population& pop, Year year, DemographicEvent event, Sex sex, int age_min,
                                 int age_max, Count target, double theta) {
    return pop.table<AlignmentLog>().append(
        Field<alignment_log::Year>{year}, Field<alignment_log::Event>{event}, Field<alignment_log::Sex>{sex},
        Field<alignment_log::AgeMin>{age_min}, Field<alignment_log::AgeMax>{age_max},
        Field<alignment_log::Exposed>{target * 10}, Field<alignment_log::Target>{target},
        Field<alignment_log::Realized>{target}, Field<alignment_log::Theta>{theta},
        Field<alignment_log::Status>{AlignmentStatus::Aligned});
}

LegislationLogId add_legislation_log(Population& pop, Year year, PersonId p, LegislationCall call,
                                     legislation::LegislationError error) {
    return pop.table<LegislationLog>().append(Field<legislation_log::Year>{year}, Field<legislation_log::Person>{p},
                                              Field<legislation_log::Call>{call},
                                              Field<legislation_log::Error>{error});
}

MatchingLogId add_matching_log(Population& pop, Year year, PartnerPool pool, Sex sex, Count matched,
                               Count remaining) {
    return pop.table<MatchingLog>().append(
        Field<matching_log::Year>{year}, Field<matching_log::Pool>{pool}, Field<matching_log::Sex>{sex},
        Field<matching_log::Searching>{remaining}, Field<matching_log::Entered>{matched},
        Field<matching_log::Matched>{matched}, Field<matching_log::Deceased>{Count{0}},
        Field<matching_log::Remaining>{remaining});
}

std::string describe(const std::vector<Violation>& violations) {
    std::ostringstream os;
    os << violations.size() << " violation(s) :";
    for (const Violation& v : violations) {
        os << ' ' << v;
    }
    return os.str();
}

}  // namespace microsim::testing

namespace microsim {

std::ostream& operator<<(std::ostream& os, const Violation& v) {
    os << invariant_name(v.invariant) << '(';
    std::visit([&os](auto id) { os << id.value(); }, v.entity);
    return os << ')';
}

}  // namespace microsim
