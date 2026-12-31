// Simulation complète 2020-2070 sur 10⁴ individus (fin de la tâche 9).
//
// La boucle reproduit simulate() étape par étape pour en mesurer chaque partie :
// mêmes modules dans le même ordre (registre AnnualSchedule), puis les mêmes
// contrôles après chaque année : journal législatif vide, validate,
// validate_droits, audit de l'année. Audit complet à la fin.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/immigration.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/legislation/module_rg.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstddef>
#include <map>
#include <optional>
#include <sstream>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

using Clock = steady_clock;

double secs(Clock::duration d) {
    return duration<double>(d).count();
}

}  // namespace

TEST_CASE("simulation complète 2020-2070, 10⁴ individus : aucune violation, aucun écart", "[slow][engine][omp]") {
    // Hypothèses macroéconomiques du COR (params/hypotheses_macro.csv).
    const TestLegislation cor{{}, cor_hypotheses()};
    const legislation::ContexteRg& ctx = cor.context();
    const EngineParams params = parametres_avec_immigration();
    const ValidationBounds bounds;

    // 4 300 foyers d'origine : environ 10⁴ personnes vivantes à T0 (10³ sous sanitizers,
    // support/test_scale.hpp).
    const auto t_replay = Clock::now();
    SyntheticParams sp;
    sp.households = slow_test_size(4'300);
    auto generated = generate_synthetic_population(kSeed, sp, params);
    REQUIRE(generated.has_value());
    auto replayed = rejouer_droits(std::move(*generated), ctx, params, kSeed, rng::Replication{0});
    REQUIRE(replayed.has_value());
    Population pop = std::move(*replayed);
    const double replay_s = secs(Clock::now() - t_replay);
    const std::size_t persons_t0 = pop.size<Persons>();
    // Vivantes seulement : la table garde aussi les conjoints décédés et les enfants partis (EAD-085).
    const auto vivantes_t0 = static_cast<double>(std::ranges::count_if(
        pop.get<persons::DeathDate>(), [](const std::optional<Date>& d) { return !d; }));
    // Environ 10⁴ personnes : bande de ±5 % à 4 300 foyers. L'erreur relative
    // d'échantillonnage croît comme √(diviseur) quand la population est divisée
    // (support/test_scale.hpp) : la bande s'élargit d'autant sous sanitizers ;
    // elle est inchangée en release (9 500 à 10 500).
    const double expected_persons = 10'000.0 * sp.households / 4'300.0;
    const double band = 0.05 * (kSanitizedBuild ? std::sqrt(double{kSanitizerDivisor}) : 1.0);
    REQUIRE(vivantes_t0 > expected_persons * (1.0 - band));
    REQUIRE(vivantes_t0 < expected_persons * (1.0 + band));
    REQUIRE(validate(pop, bounds).empty());
    REQUIRE(validate_droits(pop).empty());
    const std::size_t pensions_t0 = pop.size<Pensions>();

    const Transitions transitions{params};
    const MarcheMatrimonial matrimonial{params};
    const PartnerMatching matching{params, bounds};
    const Births births{params, bounds};
    const HouseholdDynamics households{params, bounds};
    const legislation::LegislationRg legislation{ctx};
    const legislation::AllocationsAspa allocations{ctx};
    const NetImmigration immigration{params, bounds};
    const TauxPlein taux_plein{params.departure, ctx};

    std::array<double, 12> t{};  // a, b2, e, f, validate, validate_droits, audit, b1, b1 bis, b3, e bis, e ter
    AspaCoverage aspa{};  // situations d'ASPA : le barème suit les prix, les allocataires sont peu nombreux en 2070
    for (Year y = 2020y; y <= 2070y; y += years{1}) {
        const YearContext yc{y, kSeed};
        const std::size_t log_before = pop.size<LegislationLog>();
        auto c0 = Clock::now();
        transitions.run(View<Transitions::access>{pop}, yc);
        auto c1 = Clock::now();
        matrimonial.run(View<MarcheMatrimonial::access>{pop}, yc);
        const auto c1_unions = Clock::now();
        matching.run(View<PartnerMatching::access>{pop}, yc);
        const auto c1_matching = Clock::now();
        births.run(View<Births::access>{pop}, yc);
        const auto c1_births = Clock::now();
        households.run(View<HouseholdDynamics::access>{pop}, yc);
        auto c2 = Clock::now();
        legislation.run(View<legislation::LegislationRg::access>{pop}, yc);
        const auto c3_rg = Clock::now();
        allocations.run(View<legislation::AllocationsAspa::access>{pop}, yc);
        const auto c3_aspa = Clock::now();
        immigration.run(View<NetImmigration::access>{pop}, yc);
        auto c3 = Clock::now();
        taux_plein.run(View<TauxPlein::access>{pop}, yc);
        auto c4 = Clock::now();
        pop.advance_year();
        INFO("année " << static_cast<int>(y));
        REQUIRE(pop.size<LegislationLog>() == log_before);
        const auto violations = validate(pop, bounds);
        auto c5 = Clock::now();
        const auto droits = validate_droits(pop);
        auto c6 = Clock::now();
        const auto findings = legislation::audit_legislation(pop, ctx, legislation::AuditScope::only(y));
        auto c7 = Clock::now();
        REQUIRE(describe(violations) == describe(std::vector<Violation>{}));
        REQUIRE(describe(droits) == describe(std::vector<Violation>{}));
        REQUIRE(findings.empty());
        t[0] += secs(c1 - c0);
        t[7] += secs(c1_unions - c1);
        t[8] += secs(c1_matching - c1_unions);
        t[1] += secs(c1_births - c1_matching);
        t[9] += secs(c2 - c1_births);
        t[2] += secs(c3_rg - c2);
        t[10] += secs(c3_aspa - c3_rg);
        t[11] += secs(c3 - c3_aspa);
        t[3] += secs(c4 - c3);
        t[4] += secs(c5 - c4);
        t[5] += secs(c6 - c5);
        t[6] += secs(c7 - c6);
        if (y == 2030y || y == 2070y) {
            const AspaCoverage a = aspa_coverage(pop);
            std::ranges::transform(aspa, a, aspa.begin(), [](auto x, auto z) { return std::max(x, z); });
        }
    }
    const auto c_full = Clock::now();
    const auto full = legislation::audit_legislation(pop, ctx);
    const double full_s = secs(Clock::now() - c_full);
    CHECK(full.empty());
    // Règles propres à une année : l'audit les a contrôlées sur des lignes réelles.
    const auto lignes_avec = [&](auto colonne) {
        const auto c = pop.get<decltype(colonne)>();
        return std::ranges::count_if(pop.table<Pensions>().row_ids(), [&](PensionId r) { return c[r] > Cents{0}; });
    };
    CHECK(lignes_avec(pensions::TotalEn2019{}) > 0);
    CHECK(lignes_avec(pensions::MajorationExceptionnelle{}) > 0);

    // Départs simulés (pensions ajoutées depuis T0) : âge au départ, et décotes
    // dues à une projection démentie (liquidation effective avec décote alors
    // que le départ avait été planifié au taux plein).
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto dr_groups = group_by<droits_rg::Person>(pop.table<DroitsRg>(), n);
    const legislation::DroitsRgColumns dr{pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                                          pop.get<droits_rg::TrimestresCotises>(),
                                          pop.get<droits_rg::TrimestresAssimiles>(),
                                          pop.get<droits_rg::TrimestresAvpf>()};
    legislation::LotLiquidationRg liq;
    const legislation::FamillesRg liens = familles(pop);
    legislation::LotEnfantsRg enfants;
    std::vector<PensionId> departs;
    for (std::size_t r = pensions_t0; r < pop.size<Pensions>(); ++r) {
        const PensionId id{static_cast<PensionId::rep>(r)};
        if (pop.get<pensions::Regime>()[id] != Regime::Rg || pop.get<pensions::Kind>()[id] != PensionKind::DroitPropre) {
            continue;
        }
        departs.push_back(id);
        enfants.ajouter(liens, pop.get<pensions::Person>()[id], pop.get<pensions::Start>()[id]);
    }
    REQUIRE(enfants.executer(ctx).has_value());
    std::map<int, std::size_t> by_age;
    for (std::size_t i = 0; i < departs.size(); ++i) {
        const PensionId id = departs[i];
        const PersonId p = pop.get<pensions::Person>()[id];
        const Date start = pop.get<pensions::Start>()[id];
        ++by_age[age_on(birth[p], start)];
        liq.ouvrir(p, birth[p], start, enfants.total(i));
        liq.carriere(dr, dr_groups[p]);
        liq.fermer();
    }
    REQUIRE(liq.executer(ctx).has_value());
    std::size_t with_decote = 0;
    for (std::size_t i = 0; i < liq.size(); ++i) {
        with_decote += liq.trimestres_decote(i) > Trimestres{0} ? 1U : 0U;
    }
    const std::size_t departures = departs.size();
    CHECK(departures > slow_test_size(1'000));

    std::ostringstream report;
    report << "threads " << omp_get_max_threads() << " ; personnes " << persons_t0 << " (T0) → " << n
           << " (2071), droits " << pop.size<DroitsRg>() << ", pensions " << pop.size<Pensions>() << "\n"
           << "rejeu " << replay_s << " s ; a " << t[0] << " s, b1 " << t[7] << " s, b1 bis " << t[8] << " s, b2 " << t[1] << " s, b3 " << t[9] << " s, e " << t[2] << " s, e bis " << t[10] << " s, e ter " << t[11] << " s, f " << t[3]
           << " s ; validate " << t[4] << " s, validate_droits " << t[5] << " s, audit annuel " << t[6]
           << " s ; audit complet " << full_s << " s\n"
           << "départs 2020-2070 : " << departures << ", dont avec décote (projection démentie) " << with_decote
           << "\nâge au départ :";
    for (const auto& [age, count] : by_age) {
        report << " " << age << "→" << count;
    }
    // Situations de réversion (population/coverage.hpp).
    const ReversionCoverage rv = reversion_coverage(pop);
    report << "\nréversion :";
    for (std::size_t c = 0; c < kReversionCaseCount; ++c) {
        const auto cas = static_cast<ReversionCase>(c);
        report << " " << reversion_case_name(cas) << " " << rv[c];
        // Sous sanitizers la population est dix fois plus petite : les cas rares peuvent
        // manquer.
        if (slow_test_size(10) == 10) {
            INFO(reversion_case_name(cas));
            CHECK(rv[c] > 0);
        }
    }
    // Situations d'ASPA, fin 2030 ou fin 2070.
    report << "\nASPA :";
    for (std::size_t c = 0; c < kAspaCaseCount; ++c) {
        const auto cas = static_cast<AspaCase>(c);
        report << " " << aspa_case_name(cas) << " " << aspa[c];
        if (slow_test_size(10) == 10) {
            INFO(aspa_case_name(cas));
            CHECK(aspa[c] > 0);
        }
    }
    WARN(report.str());
}

TEST_CASE("rejeu : 10⁵ personnes, 4 graines, audit complet sans écart", "[slow][population][omp]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    for (const rng::Seed seed : {rng::Seed{1}, rng::Seed{2}, rng::Seed{3}, rng::Seed{4}}) {
        const auto c0 = Clock::now();
        const Population pop = replayed_population(seed, slow_test_size(43'000));
        const auto c1 = Clock::now();
        CHECK(validate(pop).empty());
        CHECK(validate_droits(pop).empty());
        CHECK(legislation::audit_legislation(pop, ctx).empty());
        const auto c2 = Clock::now();
        WARN("graine " << static_cast<unsigned>(seed) << " : " << pop.size<Persons>() << " personnes, "
                       << pop.size<DroitsRg>() << " lignes de droits, " << pop.size<Pensions>()
                       << " pensions ; rejeu " << secs(c1 - c0) << " s, contrôles " << secs(c2 - c1) << " s");
    }
}
