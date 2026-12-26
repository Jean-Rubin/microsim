// Retraite progressive (J4 bis, tâche 8) : ses lignes de pension ne sont jamais prises pour une
// première pension définitive. La simulation n'en ouvre encore aucune : elles sont ajoutées à la main,
// et tout le reste doit être inchangé.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/output/paired.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20'208};
constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Fraction de retraite progressive d'un régime, montants tous égaux.
PensionId ajouter_progressive(Population& pop, PersonId p, Regime regime, Date start, Cents montant) {
    const PensionId r = regime == Regime::AgircArrco ? add_pension_agirc_arrco(pop, p, start, CentiPoints{10'000}, montant)
                        : regime == Regime::Rg       ? add_pension(pop, p, start, montant)
                                                     : add_pension_publique(pop, p, regime, p, start, montant);
    pop.get_mut<pensions::Kind>()[r] = PensionKind::Progressive;
    return r;
}

void simuler(Population& pop, Year last_year) {
    const EngineParams params{};  // l'ordonnanceur en garde des références
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = last_year});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

/// Trajectoires sans les fractions ni l'ASPA, qui les compte dans les ressources.
std::vector<PersonRecord> hors_progressive(const Population& pop) {
    std::vector<PersonRecord> out = person_records(pop);
    for (PersonRecord& x : out) {
        std::erase_if(x.pensions, [](const auto& t) { return std::get<PensionKind>(t) == PensionKind::Progressive; });
        x.allocations.clear();
    }
    return out;
}

std::int64_t somme(const output::ColumnData& c) {
    const auto& v = std::get<output::Int64Data>(c.values).v;
    return std::accumulate(v.begin(), v.end(), std::int64_t{0});
}

}  // namespace

TEST_CASE("Retraite progressive : types de pension", "[fast][legislation][progressive]") {
    constexpr auto k = PensionKind::Progressive;
    STATIC_CHECK(static_cast<int>(k) == 3);
    STATIC_CHECK_FALSE(is_reversion(k));
    STATIC_CHECK_FALSE(is_nouvelle(k));
    STATIC_CHECK_FALSE(is_definitive(k));
    for (const PensionKind autre : {PensionKind::DroitPropre, PensionKind::Reversion, PensionKind::NouvellePension,
                                    PensionKind::ReversionNouvelle}) {
        CHECK(is_definitive(autre));
    }
    // Ses mensualités s'ajoutent aux pensions propres servies.
    CHECK(output::cumul_de(Regime::Rg, k) == &output::Servi::pension);
    CHECK(output::cumul_de(Regime::Sre, k) == &output::Servi::sre_pension);
}

TEST_CASE("Retraite progressive : jamais une première pension définitive", "[slow][legislation][progressive][omp]") {
    Population sans = replayed_population(kSeed, 600);
    Population avec = sans;
    const Date debut = ymd(2019, 7, 1);
    std::vector<unsigned char> retraite(avec.size<Persons>(), 0);
    for (const PensionId r : avec.table<Pensions>().row_ids()) {
        if (!is_reversion(avec.get<pensions::Kind>()[r])) {
            retraite[avec.get<pensions::Person>()[r].value()] = 1;
        }
    }
    // Tous les vivants de 55 ans et plus sans pension propre, dans chacun de leurs régimes.
    std::vector<PersonId> titulaires;
    std::size_t publics = 0;
    for (const PersonId p : avec.table<Persons>().row_ids()) {
        if (avec.get<persons::DeathDate>()[p] || retraite[p.value()] != 0 ||
            avec.get<persons::BirthDate>()[p] > ymd(1964, 7, 1)) {
            continue;
        }
        titulaires.push_back(p);
        ajouter_progressive(avec, p, Regime::Rg, debut, Cents{40'000});
        ajouter_progressive(avec, p, Regime::AgircArrco, debut, Cents{20'000});
        if (const std::optional<VersantFp> versant = avec.get<persons::Versant>()[p]) {
            ajouter_progressive(avec, p, *versant == VersantFp::Etat ? Regime::Sre : Regime::Cnracl, debut, Cents{30'000});
            ++publics;
        }
    }
    REQUIRE(titulaires.size() > 100);
    REQUIRE(publics > 20);
    CHECK(describe(validate(avec)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(avec)) == describe(std::vector<Violation>{}));

    output::YearlyTables t_sans{output::RunKeys{.scenario = "essai"}, false};
    output::YearlyTables t_avec{output::RunKeys{.scenario = "essai"}, false};
    for (Year y = Year{2020}; y <= Year{2040}; ++y) {
        simuler(sans, y);
        simuler(avec, y);
        t_sans.add_year(sans, y);
        t_avec.add_year(avec, y);
    }

    // Départs, droits, pensions, réversions, cumul et journal : les mêmes, personne par personne.
    const std::vector<PersonRecord> a = hors_progressive(sans);
    const std::vector<PersonRecord> b = hors_progressive(avec);
    REQUIRE(a.size() == b.size());
    std::size_t differents = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        differents += a[i] == b[i] ? 0U : 1U;
    }
    CHECK(differents == 0);
    CHECK(legislation::audit_legislation(avec, reference_legislation()).empty());

    // Le test a de quoi échouer : titulaires partis, titulaires morts, dont des agents publics dont
    // naît une réversion publique.
    std::size_t partis = 0;
    std::size_t morts = 0;
    for (const PersonId p : titulaires) {
        partis += avec.get<persons::DateDepart>()[p] ? 1U : 0U;
        morts += avec.get<persons::DeathDate>()[p] ? 1U : 0U;
    }
    std::size_t reversions_publiques = 0;
    std::vector<unsigned char> titulaire(avec.size<Persons>(), 0);
    for (const PersonId p : titulaires) {
        titulaire[p.value()] = 1;
    }
    for (const PensionId r : avec.table<Pensions>().row_ids()) {
        reversions_publiques += is_public_base(avec.get<pensions::Regime>()[r]) &&
                                        avec.get<pensions::Kind>()[r] == PensionKind::Reversion &&
                                        titulaire[avec.get<pensions::Origin>()[r].value()] != 0
                                    ? 1U
                                    : 0U;
    }
    INFO(titulaires.size() << " titulaires, dont " << publics << " agents publics, " << partis << " partis, " << morts
                           << " morts, " << reversions_publiques << " réversions publiques");
    CHECK(partis > 50);
    CHECK(morts > 20);
    CHECK(reversions_publiques > 3);

    // La revalorisation ne touche pas une fraction : elle n'a pas encore de règle (tâche 9).
    for (const PensionId r : avec.table<Pensions>().row_ids()) {
        if (avec.get<pensions::Kind>()[r] == PensionKind::Progressive) {
            REQUIRE(avec.get<pensions::MonthlyAmount>()[r] == avec.get<pensions::AmountAtStart>()[r]);
        }
    }

    // Agrégats : aucun effectif ne la compte, les masses de pensions propres la comprennent.
    const auto& c_sans = t_sans.aggregates().columns;
    const auto& c_avec = t_avec.aggregates().columns;
    REQUIRE(c_sans.size() == c_avec.size());
    std::size_t masses = 0;
    for (std::size_t k = 0; k < c_sans.size(); ++k) {
        const std::string& nom = c_sans[k].name;
        if (!std::holds_alternative<output::Int64Data>(c_sans[k].values)) {
            CHECK(c_sans[k] == c_avec[k]);
            continue;
        }
        INFO(nom);
        const bool masse = std::ranges::contains(std::array<std::string, 5>{"pension_monthly_sum", "aa_pension_monthly_sum",
                                                                            "sre_pension_monthly_sum",
                                                                            "cnracl_pension_monthly_sum",
                                                                            "total_pension_monthly_sum"},
                                                 nom);
        masses += masse ? 1U : 0U;
        if (masse) {
            CHECK(somme(c_avec[k]) > somme(c_sans[k]));
        } else if (!nom.starts_with("aspa")) {
            CHECK(c_sans[k] == c_avec[k]);
        }
    }
    CHECK(masses == 5);
}
