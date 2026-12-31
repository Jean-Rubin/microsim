// Foyers d'origine et duplication (population/duplication.hpp ; J5, tâche 9).

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include "microsim/legislation/audit.hpp"
#include "microsim/population/duplication.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

const legislation::ContexteRg& native() {
    static const NativeTestLegislation l;
    return l.context();
}

PopulationPasseRejoue passe(std::uint32_t households) {
    SyntheticParams sp;
    sp.households = households;
    auto g = generate_synthetic_population(kSeed, sp);
    REQUIRE(g.has_value());
    auto r = rejouer_passe(std::move(*g), native(), EngineParams{}, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Nombre de foyers d'origine à copier 0, 1, 2 ou 3 fois : un motif qui mêle les quatre.
std::vector<std::uint32_t> motif(std::size_t n) {
    std::vector<std::uint32_t> copies(n);
    for (std::size_t f = 0; f < n; ++f) {
        copies[f] = std::vector<std::uint32_t>{1, 0, 2, 1, 3}[f % 5];
    }
    return copies;
}

/// Personne d'origine de chaque ligne de la population dupliquée, selon le rangement documenté.
std::vector<PersonId> origines(const FoyersOrigine& foyers, const std::vector<std::uint32_t>& copies) {
    std::vector<PersonId> out;
    for (std::uint32_t k = 0; k < std::ranges::max(copies); ++k) {
        for (std::uint32_t p = 0; p < foyers.de.size(); ++p) {
            if (copies[foyers.de[p].value()] > k) {
                out.push_back(PersonId{p});
            }
        }
    }
    return out;
}

/// Extraits sans identifiant : ce qu'une copie partage avec l'original.
std::vector<PersonRecord> sans_identifiants(const Population& pop) {
    std::vector<PersonRecord> out = person_records(pop);
    for (PersonRecord& r : out) {
        std::get<HouseholdId>(r.person) = {};
        for (auto& p : r.pensions) {
            std::get<PersonId>(p) = {};
        }
        for (auto& d : r.droits_reversion) {
            std::get<PersonId>(d) = {};
        }
    }
    return out;
}

}  // namespace

TEST_CASE("foyers d'origine : une union, une filiation, un ménage ou une réversion relient", "[fast][population]") {
    Population pop{2020y};
    const Date naissance = sys_days{1950y / 1 / 1};
    const auto personne = [&](HouseholdId h) { return add_person(pop, h, naissance, std::nullopt, Sex::Male); };
    const HouseholdId commun = add_household(pop);
    const PersonId a = personne(add_household(pop));
    const PersonId b = personne(commun);
    const PersonId c = personne(commun);
    const PersonId d = personne(add_household(pop));
    const PersonId seul = personne(add_household(pop));
    add_filiation(pop, d, a);
    const FoyersOrigine f = foyers_d_origine(pop);
    CHECK(f.nombre == 3);  // {a, d}, {b, c}, {seul}
    CHECK(f.de[a.value()] == f.de[d.value()]);
    CHECK(f.de[b.value()] == f.de[c.value()]);
    CHECK(f.de[a.value()] == FoyerId{0});
    CHECK(f.de[seul.value()] == FoyerId{2});
}

TEST_CASE("duplication : une copie de chaque foyer redonne la population", "[fast][population][omp]") {
    PopulationPasseRejoue p = passe(60);
    const Population avant = p.population();
    const FoyersOrigine foyers = foyers_d_origine(avant);
    // Le générateur ne relie jamais deux de ses foyers, et tout foyer est d'un seul tenant.
    REQUIRE(foyers.nombre == 60);
    const Population apres =
        dupliquer(std::move(p), foyers, std::vector<std::uint32_t>(foyers.nombre, 1)).into_population();
    INFO(first_difference(avant, apres));
    CHECK(first_difference(avant, apres).empty());
}

TEST_CASE("duplication : chaque copie a ses identifiants, le passé de l'original et aucun lien au-dehors",
          "[fast][population][omp]") {
    PopulationPasseRejoue p = passe(100);
    const Population avant = p.population();
    const FoyersOrigine foyers = foyers_d_origine(avant);
    const std::vector<std::uint32_t> copies = motif(foyers.nombre);
    const Population apres = dupliquer(std::move(p), foyers, copies).into_population();

    // Autant de foyers d'origine que de copies : deux copies liées n'en feraient qu'un, une copie cassée deux.
    const FoyersOrigine nouveaux = foyers_d_origine(apres);
    CHECK(nouveaux.nombre == std::accumulate(copies.begin(), copies.end(), std::size_t{0}));

    const std::vector<PersonId> origine = origines(foyers, copies);
    REQUIRE(apres.size<Persons>() == origine.size());
    const auto modele = sans_identifiants(avant);
    const auto copie = sans_identifiants(apres);
    std::size_t differentes = 0;
    for (std::size_t i = 0; i < origine.size(); ++i) {
        differentes += copie[i] == modele[origine[i].value()] ? 0U : 1U;
    }
    CHECK(differentes == 0);

    // Les liens relient les copies des bonnes personnes, dans la même copie du foyer.
    const auto suit = [&](auto col_a, auto col_b) {
        std::size_t faux = 0;
        for (std::size_t r = 0; r < col_a.size(); ++r) {
            faux += nouveaux.de[col_a.span()[r].value()] == nouveaux.de[col_b.span()[r].value()] ? 0U : 1U;
        }
        return faux;
    };
    CHECK(suit(apres.get<unions::PartnerA>(), apres.get<unions::PartnerB>()) == 0);
    CHECK(suit(apres.get<filiations::Parent>(), apres.get<filiations::Child>()) == 0);
    CHECK(suit(apres.get<pensions::Person>(), apres.get<pensions::Origin>()) == 0);
    CHECK(suit(apres.get<droits_reversion::Person>(), apres.get<droits_reversion::Origin>()) == 0);
    REQUIRE(apres.size<Pensions>() > 0);
    REQUIRE(apres.size<DroitsReversion>() > 0);

    // Les invariants portent sur une population ouverte : entre les deux temps du rejeu, il reste les départs
    // planifiés de 2019.
    const auto ouverte =
        ouvrir_t0(PopulationPasseRejoue{apres}, native(), DepartureParams{}, kSeed, rng::Replication{0});
    REQUIRE(ouverte.has_value());
    CHECK(describe(validate(*ouverte)) == describe({}));
    CHECK(describe(validate_droits(*ouverte)) == describe({}));
}

TEST_CASE("duplication : les invariants tiennent quels que soient la population et les copies", "[fast][population]") {
    rc::check("population valide, copies quelconques : population valide", [] {
        Population pop = *gen_valid_population();
        const FoyersOrigine foyers = foyers_d_origine(pop);
        const auto copies = *rc::gen::container<std::vector<std::uint32_t>>(
            foyers.nombre, rc::gen::inRange<std::uint32_t>(0, 4));
        const std::size_t attendues = std::accumulate(copies.begin(), copies.end(), std::size_t{0});
        const Population apres =
            dupliquer(PopulationPasseRejoue{std::move(pop)}, foyers, copies).into_population();
        RC_ASSERT(describe(validate(apres)) == describe({}));
        RC_ASSERT(foyers_d_origine(apres).nombre == attendues);
    });
}

TEST_CASE("duplication : les copies partagent leur passé et divergent dès T0", "[fast][long][population][omp]") {
    PopulationPasseRejoue p = passe(150);
    const FoyersOrigine foyers = foyers_d_origine(p.population());
    const std::size_t n = p.population().size<Persons>();
    auto ouverte = ouvrir_t0(dupliquer(std::move(p), foyers, std::vector<std::uint32_t>(foyers.nombre, 2)), native(),
                             DepartureParams{}, kSeed, rng::Replication{0});
    REQUIRE(ouverte.has_value());
    Population pop = std::move(*ouverte);
    REQUIRE(pop.size<Persons>() == 2 * n);
    const auto differentes = [&](const std::vector<PersonRecord>& r) {
        std::size_t d = 0;
        for (std::size_t i = 0; i < n; ++i) {
            d += r[i] == r[n + i] ? 0U : 1U;
        }
        return d;
    };
    // À T0, seuls peuvent différer les départs déjà planifiés, tirés par personne.
    std::vector<PersonRecord> t0 = sans_identifiants(pop);
    for (PersonRecord& r : t0) {
        std::get<5>(r.person) = {};   // PlannedRetirement
        std::get<6>(r.person) = {};   // PlannedEffetRg
        std::get<12>(r.person) = {};  // PlannedProgressive
    }
    CHECK(differentes(t0) == 0);

    const EngineParams params;  // l'ordonnanceur en garde l'adresse
    const AnnualScheduler scheduler = make_annual_scheduler(params, native());
    REQUIRE(simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = 2022y}).has_value());
    CHECK(describe(validate_droits(pop)) == describe({}));
    CHECK(legislation::audit_legislation(pop, native(), legislation::AuditScope::full()).empty());
    CHECK(differentes(sans_identifiants(pop)) > n / 20);
}
