// Rejeu des droits à T0 (population/replay.hpp) et audit (legislation/audit.hpp).

#include "support/engine_support.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/coverage.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/synthetic.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

PopulationSansDeparts generate(rng::Seed seed, std::uint32_t households) {
    SyntheticParams sp;
    sp.households = households;
    auto g = generate_synthetic_population(seed, sp);
    REQUIRE(g.has_value());
    return std::move(*g);
}

struct Counts {
    std::size_t retirees = 0;   // personnes parties
    std::size_t pensions = 0;   // personnes avec une pension de base
    std::size_t planned = 0;
};

Counts counts(const Population& pop) {
    Counts c;
    for (const std::optional<Date>& d : pop.get<persons::DateDepart>()) {
        c.retirees += d ? 1U : 0U;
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

/// Écart quadratique moyen, par sexe (Male, Female), entre la part des retraités du modèle et celle
/// du COR, de 60 à 69 ans et de 2000 à 2019 (params/cibles/taux_retraites_2000_2019.csv).
std::array<double, 2> ecart_au_cor(const Population& pop) {
    std::ifstream in{std::filesystem::path{MICROSIM_PARAMS_DIR} / "cibles/taux_retraites_2000_2019.csv"};
    REQUIRE(in.good());
    const auto sexe = pop.get<persons::Sex>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto depart = pop.get<persons::DateDepart>();
    std::array<double, 2> carres{};
    std::array<int, 2> cellules{};
    for (std::string ligne; std::getline(in, ligne);) {
        if (ligne.starts_with('#')) {
            continue;
        }
        std::ranges::replace(ligne, ';', ' ');
        std::istringstream champs{ligne};
        std::string s;
        int age = 0;
        int annee = 0;
        double taux = 0.0;
        REQUIRE((champs >> s >> age >> annee >> taux));
        const Sex x = s == "homme" ? Sex::Male : Sex::Female;
        const Date fin = first_day_of(year{annee + 1});
        std::size_t vivants = 0;
        std::size_t retraites = 0;
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            if (sexe[p] == x && year_of(birth[p]) == year{annee - age} && (!death[p] || *death[p] >= fin)) {
                ++vivants;
                retraites += depart[p] && *depart[p] < fin ? 1U : 0U;
            }
        }
        REQUIRE(vivants > 0);
        const double ecart = static_cast<double>(retraites) / static_cast<double>(vivants) - taux / 1e5;
        const std::size_t k = x == Sex::Male ? 0 : 1;
        carres[k] += ecart * ecart;
        ++cellules[k];
    }
    CHECK((cellules == std::array{200, 200}));
    return {std::sqrt(carres[0] / cellules[0]), std::sqrt(carres[1] / cellules[1])};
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

TEST_CASE("rejeu : droits, pensions et départs de T0 conformes, audit complet sans écart", "[fast][long][population][omp]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    auto replayed = rejouer_droits(generate(kSeed, 200), ctx, EngineParams{}, kSeed, rng::Replication{0});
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

    // Les épisodes d'une personne sont contigus.
    std::vector<unsigned char> vue(pop.size<Persons>(), 0);
    PersonId precedente{};
    for (const PersonId p : pop.get<episodes::Person>()) {
        if (p != precedente) {
            CHECK(vue[p.value()] == 0);
            vue[p.value()] = 1;
            precedente = p;
        }
    }
}

TEST_CASE("rejeu : des départs déjà écrits redonnent les mêmes droits", "[fast][population][omp]") {
    // Les départs tirés, puis rejoués comme des épisodes : l'essai qui a ouvert le droit et la
    // liquidation voient la même carrière.
    const legislation::ContexteRg& ctx = reference_legislation();
    auto tiree = rejouer_droits(generate(kSeed, 60), ctx, EngineParams{}, kSeed, rng::Replication{0});
    REQUIRE(tiree.has_value());
    auto rejouee = rejouer_droits(sans_droits(*tiree), ctx, DepartureParams{}, kSeed, rng::Replication{0});
    REQUIRE(rejouee.has_value());
    CHECK((person_records(*tiree) == person_records(*rejouee)));
}

TEST_CASE("rejeu : ancien agent public, carrière longue ouverte par étapes de 2005 à 2008", "[fast][population]") {
    // Nés le 10 février 1948, au travail depuis septembre 1962, partis dès que le droit s'ouvre. Le
    // salarié du privé a cotisé 42 années de quatre trimestres de 1962 à 2003 : les 168 trimestres que
    // le régime général demande à 56 ans, atteints en février 2004. L'autre a d'abord servi vingt-trois
    // ans dans la fonction publique, qui n'admet personne avant 2005, 59 ans en 2005, puis 58 ans au
    // 1er juillet 2006 : il attend cette date, alors que le régime général l'admettrait avant.
    EngineParams params;
    params.departure.passes.hommes.risque_taux_plein = 1e6;
    Population pop{2020y};
    const auto personne = [&](bool agent) {
        const PersonId p = add_person(pop, add_household(pop), ymd(1948, 2, 10), std::nullopt, Sex::Male);
        const Date milieu = ymd(1985, 9, 1);
        add_episode(pop, p, ymd(1962, 9, 1), milieu,
                    agent ? EpisodeState::EmploymentFpSedentaire : EpisodeState::EmploymentPrivate, Cents{3'000'000});
        add_episode(pop, p, milieu, std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
        return p;
    };
    const PersonId salarie = personne(false);
    const PersonId agent = personne(true);
    auto r = rejouer_droits(PopulationSansDeparts{std::move(pop)}, reference_legislation(), params, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    const auto depart = r->get<persons::DateDepart>();
    REQUIRE((depart[salarie] && depart[agent]));
    CHECK(*depart[salarie] == ymd(2004, 3, 1));
    CHECK(*depart[agent] == ymd(2006, 7, 1));
}

TEST_CASE("rejeu : salarié né avant la première année des barèmes", "[fast][population]") {
    // Né en 1899, au travail avant 18 ans : son début d'activité est connu, et le rejeu essaie donc un
    // départ pour carrière longue dès 1954. Les barèmes commencent en 1901 : le rejeu refusait la
    // population entière, faute de coefficient pour 1899. Il part à
    // 60 ans : les pensions d'avant avril 1983 suivent les règles de cette date (EAD-067), et ses 43 années
    // de 1916 à 1958 dépassent les 150 trimestres du taux plein.
    EngineParams params;
    params.departure.passes.hommes.risque_taux_plein = 1e6;
    params.departure.passes.hommes.risque_decote = {};
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1899, 4, 17), ymd(1966, 11, 1), Sex::Male);
    add_episode(pop, p, ymd(1916, 1, 1), ymd(1966, 11, 1), EpisodeState::EmploymentPrivate, Cents{2'400'000});
    auto r = rejouer_droits(PopulationSansDeparts{std::move(pop)}, reference_legislation(), params, kSeed, rng::Replication{0});
    REQUIRE(r.has_value());
    CHECK(r->get<persons::DebutActivite>()[p].has_value());
    const std::optional<Date> depart = r->get<persons::DateDepart>()[p];
    REQUIRE(depart.has_value());
    CHECK(*depart == ymd(1959, 5, 1));
}

TEST_CASE("rejeu : départs passés à tous les âges que la loi ouvrait", "[fast][long][population][omp]") {
    auto replayed = rejouer_droits(generate(kSeed, 400), reference_legislation(), EngineParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE(replayed.has_value());
    const Population& pop = *replayed;
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto depart = pop.get<persons::DateDepart>();
    std::size_t avant_60 = 0;
    std::size_t a_60_avant_2011 = 0;
    std::size_t apres_65 = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (!depart[p]) {
            continue;
        }
        const Date d = *depart[p];
        const int age = age_on(birth[p], d);
        CHECK((!death[p] || d < *death[p]));
        CHECK(d < pop.as_of());
        avant_60 += age < 60 ? 1U : 0U;
        a_60_avant_2011 += age == 60 && d < first_day_of(2011y) ? 1U : 0U;
        apres_65 += age >= 65 ? 1U : 0U;
    }
    INFO("avant 60 ans " << avant_60 << ", à 60 ans avant 2011 " << a_60_avant_2011 << ", après 65 ans " << apres_65);
    CHECK(avant_60 > 0);
    CHECK(a_60_avant_2011 > 50);
    CHECK(apres_65 > 0);
}

TEST_CASE("rejeu : refusé sous une réforme qui recule l'âge d'ouverture", "[fast][population]") {
    // Des départs déjà écrits se rejouent avec la législation qui les a ouverts : sous
    // « âge + 1 an », les départs passés à l'âge légal n'ouvrent pas de droit.
    auto tiree = rejouer_droits(generate(kSeed, 60), reference_legislation(), EngineParams{}, kSeed, rng::Replication{0});
    REQUIRE(tiree.has_value());
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    const TestLegislation age_plus_un{reforme};
    auto replayed = rejouer_droits(sans_droits(std::move(*tiree)), age_plus_un.context(), DepartureParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE_FALSE(replayed.has_value());
    CHECK(replayed.error().kind == ReplayErrorKind::RetraiteAvantOuverture);
    CHECK_FALSE(replayed.error().failures.empty());
}

TEST_CASE("rejeu : emploi de retraité depuis 2009, pas avant", "[fast][long][population][omp]") {
    auto replayed = rejouer_droits(generate(kSeed, 400), reference_legislation(), EngineParams{}, kSeed,
                                   rng::Replication{0});
    REQUIRE(replayed.has_value());
    const Population& pop = *replayed;
    const auto depart = pop.get<persons::DateDepart>();
    std::size_t reprises = 0;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        const PersonId p = pop.get<episodes::Person>()[e];
        const Date debut = pop.get<episodes::Start>()[e];
        if (is_employment(pop.get<episodes::State>()[e]) && depart[p] && debut >= *depart[p]) {
            ++reprises;
            CHECK(debut >= first_day_of(2009y));
        }
    }
    CHECK(reprises > 5);
}

TEST_CASE("rejeu : départs passés à 10⁵ personnes, proches des taux de retraités du COR", "[slow][full_size][population][omp]") {
    // Réglage des départs passés (EAD-057), avec les paramètres et la population de référence : écart de 0,040
    // pour les hommes et 0,059 pour les femmes (0,067 à 0,071 avant l'effet des enfants, J5, tâche 10 bis).
    // Un taux porte sur 600 personnes environ, soit 0,02 d'écart type : les bornes sont au-delà.
    // Refus, invariants et audit sur quatre graines : engine/test_simulate_full.cpp.
    const NativeTestLegislation native;
    const auto demographie = charger_demographie(std::filesystem::path{MICROSIM_PARAMS_DIR} / "demographie");
    REQUIRE(demographie.has_value());
    SyntheticParams sp;
    sp.households = 43'000;
    sp.situation = demographie->situation;
    const EngineParams& reference = parametres_de_reference();
    auto generee = generate_synthetic_population(rng::Seed{20201}, sp, reference);
    REQUIRE(generee.has_value());
    auto replayed = rejouer_droits(std::move(*generee), native.context(), reference, rng::Seed{20201}, rng::Replication{0});
    REQUIRE(replayed.has_value());
    const auto [hommes, femmes] = ecart_au_cor(*replayed);
    WARN("écart au COR : hommes " << hommes << ", femmes " << femmes);
    CHECK(hommes < 0.06);
    CHECK(femmes < 0.09);
    const CoverageReport cas = coverage(*replayed, CoverageThresholds{ValidationBounds{}, years{60}, years{20}});
    CHECK(cas[CoverageCase::RetirementAtMinAge] > 0);
    CHECK(cas[CoverageCase::Retirement] > 0);
    CHECK(cas[CoverageCase::RetiredAtT0] > 0);
}

TEST_CASE("audit : un centime d'écart sur une ligne de droits est signalé", "[fast][long][population]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    auto replayed = rejouer_droits(generate(kSeed, 30), ctx, EngineParams{}, kSeed,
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
        // Une personne qui n'est pas partie, et qui n'a pas laissé de réversion : pour les autres, des
        // services faux donnent aussi une pension fausse.
        std::vector<unsigned char> retraites(pop.size<Persons>(), 0);
        for (const PensionId id : pop.table<Pensions>().row_ids()) {
            retraites[pop.get<pensions::Person>()[id].value()] = 1;
            retraites[pop.get<pensions::Origin>()[id].value()] = 1;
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
            // Sans coefficient de solidarité : celui de la dernière section change vraiment la ligne.
            if (pop.get<pensions::Regime>()[id] == Regime::AgircArrco &&
                pop.get<pensions::Coefficient>()[id] != Taux{99'000}) {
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
        std::vector<unsigned char> pensionnes(pop.size<Persons>(), 0);
        for (const PersonId q : pop.get<pensions::Person>()) {
            pensionnes[q.value()] = 1;
        }
        const auto libre = std::ranges::find(pensionnes, 0);
        REQUIRE(libre != pensionnes.end());
        const PersonId p{static_cast<std::uint32_t>(libre - pensionnes.begin())};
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

