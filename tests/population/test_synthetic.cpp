#include "microsim/calendar.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>
#include <rapidcheck.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

/// Petite population : 250 foyers d'origine (environ 550 personnes vivantes), un seul bloc
/// de génération (pas d'équipe de threads, coûteuse sous ASan).
SyntheticParams small_params(std::uint32_t households = 250) {
    SyntheticParams p;
    p.households = households;
    return p;
}

PopulationSansDeparts generate(rng::Seed seed, const SyntheticParams& params) {
    auto pop = generate_synthetic_population(seed, params);
    REQUIRE(pop.has_value());
    return std::move(*pop);
}

}  // namespace

TEST_CASE("synthétique : population valide, sans droits ni pensions", "[fast][population]") {
    const PopulationBeforeReplay before = generate(kSeed, small_params());
    const Population& pop = before.population();
    const auto violations = validate(before);
    INFO(describe(violations));
    REQUIRE(violations.empty());

    REQUIRE(pop.first_unsimulated_year() == 2020y);
    REQUIRE(pop.size<Persons>() > 250);
    REQUIRE(pop.size<Households>() >= 250);
    REQUIRE(pop.size<Unions>() > 0);
    REQUIRE(pop.size<Filiations>() > 0);
    REQUIRE(pop.size<Episodes>() > 0);
    REQUIRE(pop.size<DroitsRg>() == 0);
    REQUIRE(pop.size<Pensions>() == 0);
    // Les départs sont tirés par le rejeu (population/replay.hpp).
    CHECK(std::ranges::none_of(pop.get<persons::DateDepart>(), [](const auto& d) { return d.has_value(); }));
    CHECK(std::ranges::count(pop.get<episodes::State>(), EpisodeState::Retirement) == 0);
}

TEST_CASE("synthétique : déterministe à graine égale, différent sinon", "[fast][population]") {
    const SyntheticParams params = small_params(200);
    const PopulationBeforeReplay a = generate(kSeed, params);
    const PopulationBeforeReplay b = generate(kSeed, params);
    REQUIRE(first_difference(a.population(), b.population()).empty());

    const PopulationBeforeReplay c = generate(rng::Seed{20202}, params);
    REQUIRE_FALSE(first_difference(a.population(), c.population()).empty());
}

TEST_CASE("synthétique : identique avec 1 et 4 threads", "[fast][population][omp]") {
    // Trois blocs de 256 foyers, que les threads se partagent.
    const SyntheticParams params = small_params(600);
    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    const PopulationBeforeReplay one = generate(kSeed, params);
    omp_set_num_threads(4);
    const PopulationBeforeReplay four = generate(kSeed, params);
    omp_set_num_threads(saved);
    INFO(first_difference(one.population(), four.population()));
    REQUIRE(first_difference(one.population(), four.population()).empty());
}

TEST_CASE("synthétique : carrières contiguës, un épisode en cours par personne vivante", "[fast][population]") {
    // Prépare l'invariant de la tâche 6 (« toute personne vivante a un épisode en
    // cours »), contrôlé ici côté générateur seulement.
    SyntheticParams params = small_params();
    params.arrivees.part = {0.0, 0.0};  // sans arrivée tardive, dont l'historique commence plus tard
    const PopulationBeforeReplay before = generate(kSeed, params);
    const Population& pop = before.population();
    const auto by_person = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto start = pop.get<episodes::Start>();
    const auto end = pop.get<episodes::End>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();

    // Une assertion par personne : des milliers d'assertions Catch2 coûtent cher.
    const auto career_ok = [&](PersonId p) {
        const auto eps = by_person[p];
        const Date limit = death[p] ? *death[p] : pop.as_of();
        if (limit == add_years(birth[p], years{18})) {
            return eps.empty();  // enfant sorti du modèle à sa majorité : aucune carrière
        }
        const bool has_career = add_years(birth[p], EngineParams{}.history_start_age) < limit;
        if (eps.empty() != !has_career) {
            return false;
        }
        if (eps.empty()) {
            return true;
        }
        if (start[eps.front()] != add_years(birth[p], EngineParams{}.history_start_age)) {
            return false;
        }
        for (std::size_t i = 0; i + 1 < eps.size(); ++i) {
            if (!end[eps[i]] || *end[eps[i]] != start[eps[i + 1]]) {
                return false;  // trou, chevauchement, ou épisode en cours avant la fin
            }
        }
        // Jusqu'au décès, ou en cours à T0.
        return death[p] ? end[eps.back()] == death[p] : !end[eps.back()].has_value();
    };
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!career_ok(p)) {
            FAIL("carrière mal formée : personne " << p.value());
        }
    }
}

TEST_CASE("synthétique : conjoints décédés gardés, dans le ménage du survivant", "[fast][population]") {
    const PopulationBeforeReplay before = generate(kSeed, small_params());
    const Population& pop = before.population();
    const auto household = pop.get<persons::Household>();
    const auto death = pop.get<persons::DeathDate>();
    std::size_t widowhoods = 0;
    for (const UnionId u : pop.table<Unions>().row_ids()) {
        if (pop.get<unions::EndReason>()[u] != UnionEndReason::Widowhood) {
            continue;
        }
        ++widowhoods;
        const PersonId survivor = pop.get<unions::PartnerA>()[u];
        const PersonId deceased = pop.get<unions::PartnerB>()[u];
        REQUIRE_FALSE(death[survivor].has_value());
        REQUIRE(death[deceased] == pop.get<unions::End>()[u]);
        REQUIRE(household[deceased] == household[survivor]);
    }
    REQUIRE(widowhoods > 0);
}

TEST_CASE("synthétique : paramètres incohérents refusés", "[fast][population]") {
    const auto refused = [](const SyntheticParams& p, std::string_view field) {
        const auto r = generate_synthetic_population(kSeed, p);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().field == field);
    };
    const ValidationBounds bounds{};
    REQUIRE(check_params(SyntheticParams{}, bounds).has_value());

    SyntheticParams p;
    p.edge.birth_feb29 = 1.5;  // probabilité
    refused(p, "edge");

    p = {};
    p.unions.late_share[0] = -0.1;
    refused(p, "unions");

    p = {};
    p.unions.max_age_gap = years{0};
    refused(p, "unions.max_age_gap");

    p = {};
    p.unions.generations = {1980, 1955};
    refused(p, "unions");

    p = {};
    p.max_alive = years{120};  // pas sous ValidationBounds::max_age
    refused(p, "max_alive");

    p = {};
    p.past_fertility.multiplier[2] = -1.0;
    refused(p, "past_fertility");

    p = {};
    p.situation.par_sexe[0][40].veufs = -1.0;
    refused(p, "situation");

    p = {};
    p.situation.par_sexe[1][40] = {};  // aucune femme de 40 ans
    refused(p, "situation");
}

TEST_CASE("validate avant rejeu : toute ligne de droits ou de pension est une violation", "[fast][population]") {
    const PopulationBeforeReplay generated = generate(kSeed, small_params(50));
    Population pop = PopulationBeforeReplay{generated}.into_population_for_replay();

    // Une année de droits et une pension valides pour le socle commun.
    PersonId p{};
    for (const PersonId q : pop.table<Persons>().row_ids()) {
        const Date b = pop.get<persons::BirthDate>()[q];
        if (!pop.get<persons::DeathDate>()[q] && add_years(b, years{65}) < pop.as_of()) {
            p = q;
            break;
        }
    }
    REQUIRE(p.is_valid());
    const Date b = pop.get<persons::BirthDate>()[p];
    const DroitsRgId d = add_droits_rg(pop, p, year_of(b) + years{30}, Cents{2'000'000}, Trimestres{4});
    const DroitsAgircArrcoId points = add_droits_agirc_arrco(pop, p, year_of(b) + years{30}, CentiPoints{8'000});
    const DroitsFpId services = add_droits_fp(pop, p, year_of(b) + years{30}, Cents{1'500'000}, Jours{365});
    const PensionId pn = add_pension(pop, p, first_of_month_on_or_after(add_years(b, years{62})), Cents{100'000});
    const AllocationId al = add_allocation(pop, p, pop.as_of(), Cents{10'000});

    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());
    const std::vector<Violation> expected{{InvariantId::DroitsRgBeforeReplay, d},
                                          {InvariantId::PensionBeforeReplay, pn},
                                          {InvariantId::DroitsAgircArrcoBeforeReplay, points},
                                          {InvariantId::AllocationBeforeReplay, al},
                                          {InvariantId::DroitsFpBeforeReplay, services}};
    const auto got = validate(PopulationBeforeReplay{std::move(pop)});
    INFO(describe(got));
    REQUIRE(got == expected);
}

TEST_CASE("validate avant rejeu : une réduction de cumul, ou des droits en cumul intégral, sont des violations", "[fast][population]") {
    Population pop = generate(kSeed, small_params(50)).into_population_for_replay();
    const Date avant_depart = first_day_of(pop.first_unsimulated_year() - years{1});
    std::vector<std::optional<Date>> dernier_debut(pop.size<Persons>());
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        dernier_debut[pop.get<episodes::Person>()[e].value()] = pop.get<episodes::Start>()[e];
    }
    PersonId p{};
    for (const PersonId q : pop.table<Persons>().row_ids()) {
        if (!pop.get<persons::DeathDate>()[q] && dernier_debut[q.value()] && *dernier_debut[q.value()] < avant_depart &&
            add_years(pop.get<persons::BirthDate>()[q], years{65}) < pop.as_of()) {
            p = q;
            break;
        }
    }
    REQUIRE(p.is_valid());
    // Le générateur ne fait partir personne : son dernier épisode devient une retraite d'un an.
    EpisodeId dernier{};
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (pop.get<episodes::Person>()[e] == p) {
            dernier = e;
        }
    }
    const Date depart = first_day_of(pop.first_unsimulated_year() - years{1});
    if (pop.get<episodes::Start>()[dernier] < depart) {
        pop.get_mut<episodes::End>()[dernier] = depart;
        add_episode(pop, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
    }
    pop.get_mut<persons::DateDepart>()[p] = depart;
    const ReductionCumulId r =
        add_reduction_cumul(pop, p, pop.first_unsimulated_year() - years{1}, Cents{100'000}, Cents{10'000});
    const DroitsCumulId d = add_droits_cumul(pop, p, first_day_of(pop.first_unsimulated_year() - years{1}),
                                             Cents{100'000}, Trimestres{0}, Jours{30}, CentiPoints{0});
    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());
    CHECK(validate(PopulationBeforeReplay{std::move(pop)}) ==
          std::vector<Violation>{{InvariantId::ReductionCumulBeforeReplay, r},
                                 {InvariantId::DroitsCumulBeforeReplay, d}});
}

// --- Propriétés -----------------------------------------------------------------

namespace {

/// Probabilité tirée par RapidCheck : 0, 1, ou une valeur intermédiaire.
double gen_probability() {
    return static_cast<double>(*rc::gen::inRange(0, 1001)) / 1000.0;
}

void require_valid(rng::Seed seed, const SyntheticParams& params) {
    const auto r = generate_synthetic_population(seed, params);
    RC_ASSERT(r.has_value());
    const auto violations = validate(*r);
    if (!violations.empty()) {
        RC_FAIL(describe(violations));
    }
}

}  // namespace

TEST_CASE("synthétique : toute graine donne une population valide", "[fast][population]") {
    const bool ok = rc::check("validate(generate(graine)) est vide", [] {
        const rng::Seed seed{*rc::gen::arbitrary<std::uint32_t>()};
        require_valid(seed, small_params(*rc::gen::inRange<std::uint32_t>(1, 11)));
    });
    REQUIRE(ok);
}

TEST_CASE("synthétique : valide quelles que soient les probabilités de cas limites", "[fast][population]") {
    // Bornes forcées partout (probabilité 1) ou jamais (0) : la construction reste valide.
    const bool ok = rc::check("validate(generate(graine, cas limites)) est vide", [] {
        const rng::Seed seed{*rc::gen::arbitrary<std::uint32_t>()};
        SyntheticParams p = small_params(*rc::gen::inRange<std::uint32_t>(1, 11));
        auto& e = p.edge;
        for (double* x : {&e.birth_feb29, &e.birth_jan1, &e.union_at_min_age, &e.parent_gap_min, &e.parent_gap_max,
                          &e.repartner_same_day, &e.birth_on_union_start, &e.birth_on_partner_death}) {
            *x = gen_probability();
        }
        p.unions.p_same_sex = gen_probability();
        p.unions.late_share.fill(gen_probability());
        p.unions.past_cohabitation.fill(gen_probability());
        require_valid(seed, p);
    });
    REQUIRE(ok);
}
