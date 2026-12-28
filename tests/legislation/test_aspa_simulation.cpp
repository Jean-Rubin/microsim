// ASPA dans la simulation (J3, tâche 10) : foyers examinés, vie des allocations d'un
// 1er janvier à l'autre, audit et agrégats, sur des populations construites à la main. Les
// règles de calcul ont leurs cas types dans test_aspa.cpp et legislation/commun/tests/.
//
// Barème de 2020, repris en 2021 (prix stables) : 10 838,40 € seul, 16 826,64 € en couple,
// soit 903,20 € par mois pour un seul allocataire et 701,11 € pour chacun des deux.

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/output/tables.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <numeric>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

constexpr Date kT0 = ymd(2020, 1, 1);
constexpr Cents kSeul{90'320};
constexpr Cents kCouple{70'111};

/// Période d'allocation : début, fin, montant courant.
using Periode = std::tuple<Date, std::optional<Date>, Cents>;

std::vector<Periode> periodes(const Population& pop, PersonId p) { return person_records(pop)[p.value()].allocations; }

std::vector<Periode> depuis_t0(Cents montant) { return {{kT0, std::nullopt, montant}}; }

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    const auto violations = validate(*r);
    INFO(describe(violations));
    REQUIRE(violations.empty());
    REQUIRE(legislation::audit_legislation(*r, reference_legislation()).empty());
    return std::move(*r);
}

/// Couple en cours, dans un seul ménage.
std::pair<PersonId, PersonId> couple(Population& pop, Date naissance_a, Date naissance_b, bool marie) {
    const HouseholdId h = add_household(pop);
    const PersonId a = add_person(pop, h, naissance_a);
    const PersonId b = add_person(pop, h, naissance_b, std::nullopt, Sex::Male);
    add_union(pop, a, b, ymd(1990, 6, 1), std::nullopt, UnionEndReason::Ongoing,
              marie ? std::optional{ymd(1990, 6, 1)} : std::nullopt);
    return {a, b};
}

/// Le module seul, pour l'année en cours de la population ; puis passage à l'année suivante.
void annee(Population& pop, const legislation::ContexteRg& ctx = reference_legislation()) {
    legislation::AllocationsAspa{ctx}.run(View<legislation::AllocationsAspa::access>{pop},
                                          YearContext{pop.first_unsimulated_year(), rng::Seed{0}});
    pop.advance_year();
    const auto violations = validate(pop);
    INFO(describe(violations));
    REQUIRE(violations.empty());
}

}  // namespace

TEST_CASE("ASPA simulée : foyers de T0", "[fast][legislation][aspa]") {
    Population pop{2020y};
    const PersonId seule = add_person(pop, add_household(pop), ymd(1950, 3, 15));
    // 65 ans le 1er janvier 2020, et le lendemain.
    const PersonId juste = add_person(pop, add_household(pop), ymd(1955, 1, 1));
    const PersonId trop_jeune = add_person(pop, add_household(pop), ymd(1955, 1, 2));
    const auto [a1, b1] = couple(pop, ymd(1950, 3, 15), ymd(1948, 5, 2), true);
    // Union libre : même foyer. Un seul a 65 ans, et l'autre a le plus petit identifiant.
    const auto [a2, b2] = couple(pop, ymd(1957, 3, 15), ymd(1948, 5, 2), false);
    const auto [a3, b3] = couple(pop, ymd(1956, 3, 15), ymd(1957, 5, 2), true);  // 63 et 62 ans
    // Séparés en juin 2019 : deux personnes seules.
    const PersonId ex_a = add_person(pop, add_household(pop), ymd(1950, 3, 15));
    const PersonId ex_b = add_person(pop, add_household(pop), ymd(1948, 5, 2), std::nullopt, Sex::Male);
    add_union(pop, ex_a, ex_b, ymd(1990, 6, 1), ymd(2019, 6, 1), UnionEndReason::Separation);
    // Hébergée par son enfant salarié : le ménage ne compte pas.
    const HouseholdId menage = add_household(pop);
    const PersonId mere = add_person(pop, menage, ymd(1950, 3, 15));
    const PersonId enfant = add_person(pop, menage, ymd(1980, 3, 15));
    add_filiation(pop, mere, enfant);
    add_episode(pop, enfant, ymd(2005, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{4'000'000});
    // Partenaire salarié : 20 000 € par an, réduits par l'abattement.
    const auto [a4, b4] = couple(pop, ymd(1950, 3, 15), ymd(1965, 5, 2), false);
    add_episode(pop, b4, ymd(2018, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{2'000'000});
    // De même s'il est fonctionnaire : le traitement et les primes comptent.
    const auto [a6, b6] = couple(pop, ymd(1950, 3, 15), ymd(1965, 5, 2), false);
    add_episode(pop, b6, ymd(2018, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    // Partenaire trop bien payé.
    const auto [a5, b5] = couple(pop, ymd(1950, 3, 15), ymd(1965, 5, 2), false);
    add_episode(pop, b5, ymd(2018, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{6'000'000});
    // Morte avant T0.
    const PersonId morte = add_person(pop, add_household(pop), ymd(1945, 3, 15), ymd(2019, 11, 3));
    pop = rejouer(std::move(pop));

    CHECK(periodes(pop, seule) == depuis_t0(kSeul));
    CHECK(periodes(pop, juste) == depuis_t0(kSeul));
    CHECK(periodes(pop, trop_jeune).empty());
    CHECK(periodes(pop, a1) == depuis_t0(kCouple));
    CHECK(periodes(pop, b1) == depuis_t0(kCouple));
    CHECK(periodes(pop, a2).empty());
    CHECK(periodes(pop, b2) == depuis_t0(kSeul));
    CHECK(periodes(pop, a3).empty());
    CHECK(periodes(pop, b3).empty());
    CHECK(periodes(pop, ex_a) == depuis_t0(kSeul));
    CHECK(periodes(pop, ex_b) == depuis_t0(kSeul));
    CHECK(periodes(pop, mere) == depuis_t0(kSeul));
    CHECK(periodes(pop, enfant).empty());
    // Abattement : 6 SMIC mensuels, au SMIC horaire de 10,15 € du 1/1/2020 (9 236,50 €).
    // Écart au plafond : 16 826,64 - (salaire - 9 236,50), moins que le montant d'une personne seule.
    const Cents salaire{std::llround(2'000'000 * reference_legislation().indices->salaire(2019y))};
    const Cents attendu{(1'682'664 - (salaire.value() - 923'650)) / 12};
    REQUIRE(attendu < kSeul);
    CHECK(periodes(pop, a4) == depuis_t0(attendu));
    CHECK(periodes(pop, b4).empty());
    CHECK(periodes(pop, a6) == depuis_t0(attendu));
    CHECK(periodes(pop, b6).empty());
    CHECK(periodes(pop, a5).empty());
    CHECK(periodes(pop, morte).empty());

    // Aucune pension : les agrégats comptent ces allocataires dans leurs seules colonnes.
    output::YearlyTables tables{output::RunKeys{.scenario = "essai"}, false};
    tables.before_year(pop);
    tables.add_year(pop, 2019y);
    const auto somme = [&](std::string_view nom) {
        const auto& cols = tables.aggregates().columns;
        const auto it = std::ranges::find_if(cols, [&](const auto& c) { return c.name == nom; });
        REQUIRE(it != cols.end());
        const auto& v = std::get<output::Int64Data>(it->values).v;
        return std::accumulate(v.begin(), v.end(), std::int64_t{0});
    };
    CHECK(somme("aspa_in_service") == 10);
    CHECK(somme("aspa_monthly_sum") == (kSeul * std::int64_t{6} + kCouple * std::int64_t{2} + attendu * std::int64_t{2}).value());
    CHECK(somme("pensions_in_service") == 0);
    CHECK(somme("pension_monthly_sum") == 0);
    CHECK(somme("reversion_monthly_sum") == 0);
}

TEST_CASE("ASPA simulée : une allocation change, cesse, reprend, puis s'arrête au décès", "[fast][legislation][aspa]") {
    Population pop{2020y};
    const PersonId veuve = add_person(pop, add_household(pop), ymd(1950, 3, 15));
    const PersonId mari = add_person(pop, add_household(pop), ymd(1948, 3, 15), ymd(2015, 4, 2), Sex::Male);
    add_union(pop, veuve, mari, ymd(1970, 6, 1), ymd(2015, 4, 2), UnionEndReason::Widowhood, ymd(1970, 6, 1));
    // Pension personnelle et réversion, des deux régimes : toutes comptent.
    const PensionId rg = add_pension(pop, veuve, ymd(2015, 1, 1), Cents{20'000});
    add_pension_agirc_arrco(pop, veuve, ymd(2015, 1, 1), CentiPoints{10'000}, Cents{5'000});
    add_reversion(pop, veuve, mari, ymd(2015, 5, 1), Cents{10'000});
    add_reversion_agirc_arrco(pop, veuve, mari, ymd(2015, 5, 1), CentiPoints{10'000}, Cents{3'000});
    const Cents hors_rg{18'000};
    const auto pension = [&](std::int64_t m) { pop.get_mut<pensions::MonthlyAmount>()[rg] = Cents{m}; };

    annee(pop);  // 1/1/2021
    CHECK(periodes(pop, veuve) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, kSeul - hors_rg - Cents{20'000}}});

    // 1/1/2022 : barème + 1,5 %, soit 11 000,98 €. Même période, nouveau montant.
    pension(30'000);
    annee(pop);
    const std::int64_t du_2022 = 1'100'098 / 12 - 18'000;
    CHECK(periodes(pop, veuve) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, Cents{du_2022 - 30'000}}});

    // 1/1/2023 : au-dessus du plafond. 1/1/2024 : toujours, la période reste close.
    pension(150'000);
    annee(pop);
    const Periode close{ymd(2021, 1, 1), ymd(2023, 1, 1), Cents{0}};
    CHECK(periodes(pop, veuve) == std::vector<Periode>{close});
    annee(pop);
    CHECK(periodes(pop, veuve) == std::vector<Periode>{close});
    CHECK(aspa_coverage(pop)[static_cast<std::size_t>(AspaCase::Reprise)] == 0);

    // 1/1/2025 : elle reprend, dans une nouvelle période.
    pension(30'000);
    annee(pop);
    auto p = periodes(pop, veuve);
    REQUIRE(p.size() == 2);
    CHECK((p[0] == close));  // parenthèses : clang 19 refuse de décomposer un tuple
    CHECK(std::get<0>(p[1]) == ymd(2025, 1, 1));
    CHECK_FALSE(std::get<1>(p[1]).has_value());
    CHECK(std::get<2>(p[1]) > Cents{du_2022 - 30'000});
    CHECK(aspa_coverage(pop)[static_cast<std::size_t>(AspaCase::Reprise)] == 1);

    // Morte en juin 2025 : la période en cours reste telle quelle.
    pop.get_mut<persons::DeathDate>()[veuve] = ymd(2025, 6, 12);
    annee(pop);
    CHECK(periodes(pop, veuve) == p);
    CHECK(aspa_coverage(pop)[static_cast<std::size_t>(AspaCase::ServieAuDeces)] == 1);
}

TEST_CASE("ASPA simulée : dès 62 ans après un départ pour carrière longue", "[fast][legislation][aspa]") {
    Population pop{2025y};
    const auto retraite = [&](Date naissance, Date depart, bool carriere_longue) {
        const PersonId p = add_person(pop, add_household(pop), naissance);
        add_episode(pop, p, ymd(1985, 1, 1), depart, EpisodeState::EmploymentPrivate, Cents{1'500'000});
        add_episode(pop, p, depart, std::nullopt, EpisodeState::Retirement, Cents{0});
        add_pension(pop, p, depart, Cents{30'000});
        pop.get_mut<persons::DateDepart>()[p] = depart;
        if (carriere_longue) {
            add_droits_rg(pop, p, 1981y, Cents{500'000}, Trimestres{4}, Trimestres{0});
            pop.get_mut<persons::DebutActivite>()[p] = DebutAvant::Ans20;
            pop.get_mut<persons::DepartAnticipe>()[p] = DepartAnticipe::CarriereLongue;
        }
        return p;
    };
    // 62 ans en 2025, 61 ans, puis un départ d'avant septembre 2023 et un départ ordinaire à 62 ans.
    const PersonId ouvre = retraite(ymd(1963, 3, 15), ymd(2024, 1, 1), true);
    const PersonId trop_jeune = retraite(ymd(1964, 3, 15), ymd(2024, 1, 1), true);
    const PersonId ancienne = retraite(ymd(1962, 3, 15), ymd(2023, 8, 1), true);
    const PersonId ordinaire = retraite(ymd(1963, 3, 15), ymd(2025, 12, 1), false);
    const PersonId agee = retraite(ymd(1955, 3, 15), ymd(2018, 1, 1), false);
    // Seconde membre d'un couple : son âge est le sien, et son conjoint de 60 ans n'a droit à rien.
    const HouseholdId menage = add_household(pop);
    const PersonId conjoint = add_person(pop, menage, ymd(1965, 5, 2), std::nullopt, Sex::Male);
    const PersonId seconde = retraite(ymd(1963, 3, 15), ymd(2024, 1, 1), true);
    pop.get_mut<persons::Household>()[seconde] = menage;
    add_union(pop, conjoint, seconde, ymd(1990, 6, 1), std::nullopt, UnionEndReason::Ongoing);

    annee(pop);  // examen du 1/1/2026
    REQUIRE(periodes(pop, agee).size() == 1);
    CHECK(periodes(pop, ouvre) == periodes(pop, agee));  // mêmes ressources, même allocation
    CHECK(periodes(pop, trop_jeune).empty());
    CHECK(periodes(pop, ancienne).empty());
    CHECK(periodes(pop, ordinaire).empty());
    CHECK(periodes(pop, conjoint).empty());
    CHECK(periodes(pop, seconde).size() == 1);

    // L'audit retrouve ces allocations, et refuse celle d'un départ ordinaire.
    const auto ecarts = [&] {
        std::vector<PersonId> r;
        for (const AuditFinding& f :
             legislation::audit_legislation(pop, reference_legislation(), legislation::AuditScope::only(2025y))) {
            if (f.kind == AuditKind::AllocationMismatch) {
                r.push_back(f.person);
            }
        }
        return r;
    };
    CHECK(ecarts().empty());
    pop.get_mut<persons::DepartAnticipe>()[ouvre] = std::nullopt;
    CHECK(ecarts() == std::vector<PersonId>{ouvre});
}

TEST_CASE("ASPA simulée : couple dissous", "[fast][legislation][aspa]") {
    Population pop{2020y};
    const auto [a, b] = couple(pop, ymd(1950, 3, 15), ymd(1948, 5, 2), true);
    // La pension du mari compte pour les deux : (16 826,64 - 12 × 300) / 24 = 551,11 €.
    add_pension(pop, b, ymd(2013, 6, 1), Cents{30'000});
    constexpr Cents kChacun{55'111};
    annee(pop);
    CHECK(periodes(pop, a) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, kChacun}});
    CHECK(periodes(pop, b) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, kChacun}});
    // Le mari meurt en 2021 : l'épouse est une personne seule au 1er janvier suivant, et
    // la pension du défunt, qui garde sa ligne, ne compte plus.
    const UnionId u{0};
    pop.get_mut<persons::DeathDate>()[b] = ymd(2021, 6, 12);
    pop.get_mut<unions::End>()[u] = ymd(2021, 6, 12);
    pop.get_mut<unions::EndReason>()[u] = UnionEndReason::Widowhood;
    annee(pop);
    CHECK(periodes(pop, a) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, Cents{1'100'098 / 12}}});
    CHECK(periodes(pop, b) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, kChacun}});
}

TEST_CASE("ASPA simulée : un échec du backend est journalisé et ne change rien", "[fast][legislation][aspa]") {
    Population pop{2020y};
    const PersonId seule = add_person(pop, add_household(pop), ymd(1950, 3, 15));
    annee(pop);
    const PersonId autre = add_person(pop, add_household(pop), ymd(1950, 3, 15));

    const macro::IndicesMacro indices{test_hypotheses(), 1900y, 2100y};
    auto publies = legislation::charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    REQUIRE(publies.has_value());
    auto baremes = legislation::baremes_depuis_hypotheses(*publies, indices, 1901y, 2100y);
    REQUIRE(baremes.has_value());
    baremes->aspa.clear();
    const legislation::NativeBackend sans_bareme{std::move(*baremes)};
    const legislation::ContexteRg ctx{legislation::LegislationBackendRef{sans_bareme}, &indices, test_parts_fp()};
    annee(pop, ctx);

    CHECK(periodes(pop, seule) == std::vector<Periode>{{ymd(2021, 1, 1), std::nullopt, kSeul}});
    CHECK(periodes(pop, autre).empty());
    REQUIRE(pop.size<LegislationLog>() == 2);
    for (const LegislationLogId l : pop.table<LegislationLog>().row_ids()) {
        CHECK(pop.get<legislation_log::Year>()[l] == 2021y);
        CHECK(pop.get<legislation_log::Call>()[l] == LegislationCall::Aspa);
        CHECK(pop.get<legislation_log::Error>()[l] == legislation::LegislationError::MissingBareme);
    }
}

TEST_CASE("ASPA simulée : une réforme relève aussi les allocations en cours", "[fast][legislation][aspa]") {
    Population initiale{2020y};
    const PersonId seule = add_person(initiale, add_household(initiale), ymd(1950, 3, 15));
    const PersonId bientot = add_person(initiale, add_household(initiale), ymd(1959, 6, 15));  // 62 ans en 2021
    initiale = rejouer(std::move(initiale));
    const TestLegislation reforme{{},
                                  test_hypotheses(),
                                  {},
                                  {.effet_a_partir_du = ymd(2022, 1, 1),
                                   .coefficient_montant_seul = Taux{120'000},
                                   .coefficient_montant_couple = std::nullopt,
                                   .age = months{62 * 12},
                                   .age_carriere_longue = std::nullopt}};
    const auto simuler = [&](const legislation::ContexteRg& ctx, Year derniere) {
        Population pop = initiale;
        const EngineParams params = quiet_params();
        REQUIRE(simulate(pop, make_annual_scheduler(params, ctx),
                         SimulationOptions{.seed = rng::Seed{1}, .last_year = derniere, .audit = &ctx})
                    .has_value());
        return pop;
    };
    CHECK(person_records(simuler(reforme.context(), 2020y)) == person_records(simuler(reference_legislation(), 2020y)));
    const Population ref = simuler(reference_legislation(), 2021y);
    const Population ref_reforme = simuler(reforme.context(), 2021y);
    CHECK(periodes(ref, seule) == depuis_t0(Cents{1'100'098 / 12}));
    CHECK(periodes(ref_reforme, seule) == depuis_t0(Cents{1'100'098 * 12 / 10 / 12}));
    CHECK(periodes(ref, bientot).empty());
    CHECK(periodes(ref_reforme, bientot) ==
          std::vector<Periode>{{ymd(2022, 1, 1), std::nullopt, Cents{1'100'098 * 12 / 10 / 12}}});
}

TEST_CASE("ASPA : l'audit détecte un montant faux, une ligne absente ou en trop", "[fast][legislation][aspa]") {
    Population pop{2020y};
    const PersonId seule = add_person(pop, add_household(pop), ymd(1950, 3, 15));
    const auto [a, b] = couple(pop, ymd(1950, 3, 15), ymd(1948, 5, 2), true);
    const PersonId jeune = add_person(pop, add_household(pop), ymd(1957, 3, 15));
    pop = rejouer(std::move(pop));
    REQUIRE(pop.size<Allocations>() == 3);
    PersonId fautive{};
    SECTION("montant d'une personne seule") {
        fautive = seule;
        pop.get_mut<allocations::MonthlyAmount>()[AllocationId{0}] += Cents{1};
    }
    SECTION("montant du second membre d'un couple") {
        fautive = b;
        for (const AllocationId r : pop.table<Allocations>().row_ids()) {
            if (pop.get<allocations::Person>()[r] == b) {
                pop.get_mut<allocations::MonthlyAmount>()[r] -= Cents{1};
            }
        }
    }
    SECTION("allocation close à tort") {
        fautive = seule;
        pop.get_mut<allocations::End>()[AllocationId{0}] = kT0;
        pop.get_mut<allocations::MonthlyAmount>()[AllocationId{0}] = Cents{0};
    }
    SECTION("allocation sans droit") {
        fautive = jeune;
        add_allocation(pop, jeune, kT0, kSeul);
    }
    const std::vector<AuditFinding> attendu{{AuditKind::AllocationMismatch, fautive, 2020y}};
    CHECK(legislation::audit_legislation(pop, reference_legislation()) == attendu);
    CHECK(legislation::audit_legislation(pop, reference_legislation(), legislation::AuditScope::only(2019y)) == attendu);
    // Les périodes d'une année plus ancienne ne sont plus vérifiables.
    CHECK(legislation::audit_legislation(pop, reference_legislation(), legislation::AuditScope::only(2018y)).empty());
}
