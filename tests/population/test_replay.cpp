// Rejeu des droits à T0 (population/replay.hpp) et audit (legislation/audit.hpp).

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

PopulationBeforeReplay generate(rng::Seed seed, std::uint32_t households, double retirement_at_min_age) {
    SyntheticParams sp;
    sp.households = households;
    sp.edge.retirement_at_min_age = retirement_at_min_age;
    auto g = generate_synthetic_population(seed, sp);
    REQUIRE(g.has_value());
    return std::move(*g);
}

struct Counts {
    std::size_t retirees = 0;   // épisodes Retirement
    std::size_t pensions = 0;   // personnes avec une pension de base
    std::size_t planned = 0;
};

Counts counts(const Population& pop) {
    Counts c;
    for (const EpisodeState s : pop.get<episodes::State>()) {
        c.retirees += s == EpisodeState::Retirement ? 1U : 0U;
    }
    // Personnes qui ont une pension de base de droit propre (les réversions n'y sont pour rien).
    std::vector<unsigned char> pensionnes(pop.size<Persons>(), 0);
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (is_base(pop.get<pensions::Regime>()[r]) && pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            pensionnes[pop.get<pensions::Person>()[r].value()] = 1;
        }
    }
    c.pensions = static_cast<std::size_t>(std::ranges::count(pensionnes, 1));
    for (const auto& d : pop.get<persons::PlannedRetirement>()) {
        c.planned += d ? 1U : 0U;
    }
    return c;
}

/// Contrôles complets d'une population rejouée : socle, cohérence, audit complet.
void check_replayed(const Population& pop, const legislation::ContexteRg& ctx) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    const auto findings = legislation::audit_legislation(pop, ctx);
    CHECK(findings.empty());
    CHECK(pop.size<LegislationLog>() == 0);
}

}  // namespace

TEST_CASE("rejeu : droits, pensions et départs de T0 conformes, audit complet sans écart", "[fast][population][omp]") {
    // 60 foyers, dont des retraités partis exactement à l'âge minimal du
    // générateur (1er du mois qui suit 62 ans) : aucun « droit non ouvert ».
    const legislation::ContexteRg& ctx = reference_legislation();
    auto replayed = rejouer_droits(generate(kSeed, 60, 0.5), ctx, DepartureParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE(replayed.has_value());
    const Population& pop = *replayed;
    const Counts c = counts(pop);
    INFO("retraités " << c.retirees << ", départs planifiés en 2020 " << c.planned);
    CHECK(c.retirees > 0);
    CHECK(c.pensions == c.retirees);
    CHECK(c.planned > 0);
    CHECK(pop.size<DroitsRg>() > 0);
    CHECK(pop.size<DroitsAgircArrco>() > 0);
    CHECK(pop.size<DroitsFp>() > 0);
    check_replayed(pop, ctx);
}

TEST_CASE("rejeu : refusé sous une réforme qui recule l'âge d'ouverture", "[fast][population]") {
    // Le passé se rejoue avec la législation de référence : sous « âge + 1 an »,
    // les départs passés à 62 ans n'ouvrent pas de droit.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    const TestLegislation age_plus_un{reforme};
    auto replayed = rejouer_droits(generate(kSeed, 60, 0.5), age_plus_un.context(), DepartureParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE_FALSE(replayed.has_value());
    CHECK(replayed.error().kind == ReplayErrorKind::RetraiteAvantOuverture);
    CHECK_FALSE(replayed.error().failures.empty());
}

TEST_CASE("audit : un centime d'écart sur une ligne de droits est signalé", "[fast][long][population]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    auto replayed = rejouer_droits(generate(kSeed, 20, 0.05), ctx, DepartureParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE(replayed.has_value());
    Population pop = std::move(*replayed);
    REQUIRE(pop.size<DroitsRg>() > 0);

    SECTION("droits") {
        // Ligne quelconque : la première d'une personne dont le salaire porté au compte est non nul.
        DroitsRgId r = DroitsRgId::invalid();
        for (const DroitsRgId id : pop.table<DroitsRg>().row_ids()) {
            if (pop.get<droits_rg::SalairePorteAuCompte>()[id] > Cents{0}) {
                r = id;
                break;
            }
        }
        REQUIRE(r.is_valid());
        pop.get_mut<droits_rg::SalairePorteAuCompte>()[r] += Cents{1};
        const auto findings = legislation::audit_legislation(pop, ctx);
        REQUIRE(findings.size() >= 1);
        CHECK(findings.front() == legislation::AuditFinding{legislation::AuditKind::DroitsRgMismatch,
                                                            pop.get<droits_rg::Person>()[r],
                                                            pop.get<droits_rg::Year>()[r]});
    }
    SECTION("points Agirc-Arrco (J3, tâche 5)") {
        REQUIRE(pop.size<DroitsAgircArrco>() > 0);
        // Une personne sans pension : pour les autres, les points faux donnent aussi une
        // pension Agirc-Arrco fausse (section suivante).
        std::vector<unsigned char> retraites(pop.size<Persons>(), 0);
        for (const PersonId p : pop.get<pensions::Person>()) {
            retraites[p.value()] = 1;
        }
        DroitsAgircArrcoId r = DroitsAgircArrcoId::invalid();
        for (const DroitsAgircArrcoId id : pop.table<DroitsAgircArrco>().row_ids()) {
            if (retraites[pop.get<droits_agirc_arrco::Person>()[id].value()] == 0) {
                r = id;
                break;
            }
        }
        REQUIRE(r.is_valid());
        SECTION("tranche 1") { pop.get_mut<droits_agirc_arrco::PointsTranche1>()[r] += CentiPoints{1}; }
        SECTION("tranche 2") { pop.get_mut<droits_agirc_arrco::PointsTranche2>()[r] += CentiPoints{1}; }
        CHECK(legislation::audit_legislation(pop, ctx) ==
              std::vector<legislation::AuditFinding>{{legislation::AuditKind::DroitsAgircArrcoMismatch,
                                                      pop.get<droits_agirc_arrco::Person>()[r],
                                                      pop.get<droits_agirc_arrco::Year>()[r]}});
    }
    SECTION("services publics (J4, tâche 3)") {
        REQUIRE(pop.size<DroitsFp>() > 0);
        // Une personne qui n'est pas partie : pour les autres, des services faux donnent aussi une
        // pension fausse.
        std::vector<unsigned char> retraites(pop.size<Persons>(), 0);
        for (const PersonId q : pop.get<pensions::Person>()) {
            retraites[q.value()] = 1;
        }
        DroitsFpId r = DroitsFpId::invalid();
        for (const DroitsFpId id : pop.table<DroitsFp>().row_ids()) {
            if (retraites[pop.get<droits_fp::Person>()[id].value()] == 0) {
                r = id;
                break;
            }
        }
        REQUIRE(r.is_valid());
        const PersonId p = pop.get<droits_fp::Person>()[r];
        const auto ecart = legislation::AuditFinding{legislation::AuditKind::DroitsFpMismatch, p,
                                                     pop.get<droits_fp::Year>()[r]};
        SECTION("traitement") {
            pop.get_mut<droits_fp::Traitement>()[r] += Cents{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("jours sédentaires") {
            pop.get_mut<droits_fp::JoursSedentaires>()[r] += Jours{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("jours actifs") {
            pop.get_mut<droits_fp::JoursActifs>()[r] += Jours{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("traitement ramené au temps complet") {
            pop.get_mut<droits_fp::TraitementTempsPlein>()[r] += Cents{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("jours pondérés par la quotité") {
            pop.get_mut<droits_fp::JoursLiquidables>()[r] -= CentiJours{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("trimestres") {
            pop.get_mut<droits_fp::Trimestres>()[r] += Trimestres{1};
            CHECK(legislation::audit_legislation(pop, ctx) == std::vector{ecart});
        }
        SECTION("autre versant, ou versant absent : toutes les années de la personne") {
            // Les deux versants n'ont pas la même part de primes : le traitement change.
            auto versant = pop.get_mut<persons::Versant>();
            REQUIRE(versant[p]);
            SECTION("autre") {
                versant[p] = *versant[p] == VersantFp::Etat ? VersantFp::TerritorialHospitalier : VersantFp::Etat;
            }
            SECTION("absent") { versant[p] = std::nullopt; }
            std::size_t lignes = 0;
            for (const PersonId q : pop.get<droits_fp::Person>()) {
                lignes += q == p ? 1U : 0U;
            }
            const auto findings = legislation::audit_legislation(pop, ctx);
            CHECK(findings.size() == lignes);
            CHECK(std::ranges::all_of(findings, [&](const legislation::AuditFinding& f) {
                return f.kind == legislation::AuditKind::DroitsFpMismatch && f.person == p;
            }));
        }
        SECTION("la portée d'une année ne voit que ses lignes") {
            pop.get_mut<droits_fp::Traitement>()[r] += Cents{1};
            CHECK(legislation::audit_legislation(pop, ctx, legislation::AuditScope::only(ecart.year)) ==
                  std::vector{ecart});
            const auto avant = legislation::AuditScope::only(ecart.year - years{1});
            CHECK(legislation::audit_legislation(pop, ctx, avant).empty());
        }
    }
    SECTION("pension Agirc-Arrco (J3, tâche 6)") {
        PensionId r = PensionId::invalid();
        for (const PensionId id : pop.table<Pensions>().row_ids()) {
            if (pop.get<pensions::Regime>()[id] == Regime::AgircArrco) {
                r = id;
                break;
            }
        }
        REQUIRE(r.is_valid());
        const auto ecart = std::vector<legislation::AuditFinding>{{legislation::AuditKind::PensionAgircArrcoMismatch,
                                                                   pop.get<pensions::Person>()[r],
                                                                   year_of(pop.get<pensions::Start>()[r])}};
        SECTION("montant en cours") { pop.get_mut<pensions::MonthlyAmount>()[r] += Cents{1}; }
        SECTION("montant à la date d'effet") { pop.get_mut<pensions::AmountAtStart>()[r] += Cents{1}; }
        SECTION("montant sans majoration") { pop.get_mut<pensions::BaseAmount>()[r] += Cents{1}; }
        SECTION("points") { pop.get_mut<pensions::Points>()[r] += CentiPoints{1}; }
        SECTION("coefficient") { pop.get_mut<pensions::Coefficient>()[r] = Taux{99'000}; }
        SECTION("majoration") { pop.get_mut<pensions::PointsMajoration>()[r] += CentiPoints{1}; }
        CHECK(legislation::audit_legislation(pop, ctx) == ecart);
    }
    SECTION("pension Agirc-Arrco en trop") {
        const PersonId p{0};
        for (const PersonId q : pop.get<pensions::Person>()) {
            REQUIRE(q != p);
        }
        add_pension_agirc_arrco(pop, p, first_day_of(Year{2019}), CentiPoints{100}, Cents{100});
        const auto findings = legislation::audit_legislation(pop, ctx);
        CHECK(findings == std::vector<legislation::AuditFinding>{
                              {legislation::AuditKind::PensionAgircArrcoMismatch, p, Year{2019}}});
    }
    SECTION("pension") {
        REQUIRE(pop.size<Pensions>() > 0);
        const PensionId r{0};
        pop.get_mut<pensions::MonthlyAmount>()[r] += Cents{1};
        CHECK(legislation::audit_legislation(pop, ctx) ==
              std::vector<legislation::AuditFinding>{{legislation::AuditKind::PensionMismatch,
                                                      pop.get<pensions::Person>()[r],
                                                      year_of(pop.get<pensions::Start>()[r])}});
    }
    SECTION("montants pour la réversion (J2, tâche 7)") {
        REQUIRE(pop.size<Pensions>() > 0);
        const PensionId r{0};
        const auto ecart = std::vector<legislation::AuditFinding>{{legislation::AuditKind::PensionComponentsMismatch,
                                                                   pop.get<pensions::Person>()[r],
                                                                   year_of(pop.get<pensions::Start>()[r])}};
        SECTION("pension de base") { pop.get_mut<pensions::BaseAmount>()[r] += Cents{1}; }
        SECTION("surcote") { pop.get_mut<pensions::SurcoteAmount>()[r] += Cents{1}; }
        SECTION("complément du minimum contributif") { pop.get_mut<pensions::MinimumAmount>()[r] += Cents{1}; }
        SECTION("pension de base au taux plein") { pop.get_mut<pensions::BaseAmountTauxPlein>()[r] += Cents{1}; }
        CHECK(legislation::audit_legislation(pop, ctx) == ecart);
    }
    SECTION("pension à la date d'effet (tâche 11)") {
        REQUIRE(pop.size<Pensions>() > 0);
        const PensionId r{0};
        pop.get_mut<pensions::AmountAtStart>()[r] += Cents{1};
        CHECK(legislation::audit_legislation(pop, ctx) ==
              std::vector<legislation::AuditFinding>{{legislation::AuditKind::PensionAtStartMismatch,
                                                      pop.get<pensions::Person>()[r],
                                                      year_of(pop.get<pensions::Start>()[r])}});
    }
}

