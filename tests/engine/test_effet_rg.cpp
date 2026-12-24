// Date d'effet au régime général distincte du départ (J4, tâche 4) : planification
// (engine/departure.hpp), rejeu, liquidation, arrêt du compte et audit.
//
// Le modèle ne liquide pas encore de pension publique (tâche 6). Ces tests en posent une à
// la main, au jour du départ : c'est elle qui dissocie les deux dates. L'emploi public
// valide encore au régime général. L'audit ne sait pas recalculer cette ligne : il la
// signale (PensionNonVerifiee), et rien d'autre ne doit l'être.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using legislation::AuditFinding;
using legislation::AuditKind;

constexpr rng::Seed kSeed{20201};
constexpr PersonId kP{0};
constexpr Cents kPensionPublique{180'000};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

Population rejouer(Population pop) {
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, reference_legislation(), DepartureParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Aide-soignant : emploi privé du 1/10/1978 au 1/1/1990, puis public, 20 000 € par an.
/// Départ le 1/8/2015 avec une pension de la CNRACL. La durée requise (167 trimestres) n'est
/// jamais atteinte : le taux plein du régime général vient à 67 ans.
Population parti_en_2015(Date naissance = ymd(1958, 6, 15), std::optional<Date> deces = std::nullopt) {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), naissance, deces);
    const Date depart = ymd(2015, 8, 1);
    add_episode(pop, p, ymd(1978, 10, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, p, ymd(1990, 1, 1), depart, EpisodeState::EmploymentFpActive, Cents{2'000'000});
    add_episode(pop, p, depart, deces, EpisodeState::Retirement, Cents{0});
    add_pension_publique(pop, p, Regime::Cnracl, p, depart, kPensionPublique);
    return pop;
}

/// Salarié né le 1/1/1958 (62 ans le 1/1/2020), 9 300 € par an depuis le 1/10/1978 : 165
/// trimestres au 31/12/2019, il en manque 2 (calcul dans test_departure.cpp).
Population proche_du_taux_plein() {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), ymd(1958, 1, 1), std::nullopt, Sex::Male);
    add_episode(pop, p, ymd(1978, 10, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{930'000});
    return rejouer(std::move(pop));
}

/// Départ en 2020 avec une pension publique le même jour, puis effets de 2020 replanifiés.
void partir_en_2020(Population& pop, PersonId p, Date depart) {
    pop.get_mut<persons::PlannedRetirement>()[p] = depart;
    add_pension_publique(pop, p, Regime::Sre, p, depart, kPensionPublique);
    planifier_effets_rg(View<DepartureAccess>{pop}, YearContext{.year = 2019y, .seed = kSeed},
                        reference_legislation());
    REQUIRE(pop.size<LegislationLog>() == 0);
}

void simuler(Population& pop, Year last_year, const EngineParams& params = quiet_params()) {
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, scheduler,
                            SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = ValidateEachYear::Yes});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
}

/// Tout est conforme, à la pension publique près, que l'audit ne recalcule pas.
void controler(const Population& pop, Year depart) {
    CHECK(describe(validate(pop)) == describe(std::vector<Violation>{}));
    CHECK(describe(validate_droits(pop)) == describe(std::vector<Violation>{}));
    CHECK(legislation::audit_legislation(pop, reference_legislation()) ==
          std::vector<AuditFinding>{{AuditKind::PensionNonVerifiee, kP, depart}});
}

std::optional<Date> effet_planifie(const Population& pop) { return pop.get<persons::PlannedEffetRg>()[kP]; }

/// Pension de droit propre d'un régime ; invalide si elle manque.
PensionId pension(const Population& pop, Regime regime, PersonId p = kP) {
    for (const PensionId r : pop.table<Pensions>().row_ids()) {
        if (pop.get<pensions::Regime>()[r] == regime && pop.get<pensions::Person>()[r] == p &&
            pop.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            return r;
        }
    }
    return PensionId::invalid();
}

DroitsRgId droits_de(const Population& pop, Year y) {
    for (const DroitsRgId r : pop.table<DroitsRg>().row_ids()) {
        if (pop.get<droits_rg::Person>()[r] == kP && pop.get<droits_rg::Year>()[r] == y) {
            return r;
        }
    }
    return DroitsRgId::invalid();
}

}  // namespace

TEST_CASE("effet RG : parti avant T0, effet à 67 ans, dix ans après", "[fast][engine][effet_rg]") {
    Population pop = rejouer(parti_en_2015());

    // Rejeu : ni pension du régime général, ni date planifiée ; les points attendent aussi.
    CHECK(pop.size<Pensions>() == 1);
    CHECK_FALSE(effet_planifie(pop).has_value());
    CHECK_FALSE(pop.get<persons::PlannedRetirement>()[kP].has_value());
    controler(pop, 2015y);

    // Le départ ne clôt pas le compte : l'année 2015 retient le salaire jusqu'au 1er août,
    // 212 jours sur 365, soit 11 616,44 €. Arrêté au trimestre civil, il en perdrait 31.
    const DroitsRgId r2015 = droits_de(pop, 2015y);
    REQUIRE(r2015.is_valid());
    CHECK(pop.get<droits_rg::SalairePorteAuCompte>()[r2015] == Cents{1'161'644});
    CHECK_FALSE(droits_de(pop, 2016y).is_valid());

    // Horizon de 2023 : l'effet n'a pas eu lieu, et n'a jamais été planifié.
    simuler(pop, 2023y);
    CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
    CHECK_FALSE(effet_planifie(pop).has_value());
    controler(pop, 2015y);

    // 67 ans le 15/6/2025 : effet le 1er juillet, aux deux régimes, sans décote.
    simuler(pop, 2024y);
    CHECK(effet_planifie(pop) == ymd(2025, 7, 1));
    CHECK_FALSE(pension(pop, Regime::Rg).is_valid());
    simuler(pop, 2026y);
    const PensionId rg = pension(pop, Regime::Rg);
    const PensionId aa = pension(pop, Regime::AgircArrco);
    REQUIRE(rg.is_valid());
    REQUIRE(aa.is_valid());
    CHECK(pop.get<pensions::Start>()[rg] == ymd(2025, 7, 1));
    CHECK(pop.get<pensions::Start>()[aa] == ymd(2025, 7, 1));
    CHECK(pop.get<pensions::BaseAmount>()[rg] == pop.get<pensions::BaseAmountTauxPlein>()[rg]);
    CHECK(pop.get<pensions::Coefficient>()[aa] == Taux{100'000});
    CHECK_FALSE(effet_planifie(pop).has_value());
    CHECK(pop.size<Pensions>() == 3);  // effet unique
    // Revalorisée le 1er janvier qui suit l'effet, pas le départ : une seule fois.
    CHECK(pop.get<pensions::MonthlyAmount>()[rg] > pop.get<pensions::AmountAtStart>()[rg]);
    controler(pop, 2015y);
}

TEST_CASE("effet RG : parti avant T0, effet avant T0 ou l'année de T0", "[fast][engine][effet_rg]") {
    SECTION("dans le passé : liquidé par le rejeu") {
        // 67 ans le 15/6/2017.
        const Population pop = rejouer(parti_en_2015(ymd(1950, 6, 15)));
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rg)] == ymd(2017, 7, 1));
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::AgircArrco)] == ymd(2017, 7, 1));
        CHECK_FALSE(effet_planifie(pop).has_value());
        controler(pop, 2015y);
    }
    SECTION("l'année de T0 : planifié par le rejeu, comme les départs de T0") {
        // 67 ans le 15/6/2020.
        Population pop = rejouer(parti_en_2015(ymd(1953, 6, 15)));
        CHECK(pop.size<Pensions>() == 1);
        CHECK(effet_planifie(pop) == ymd(2020, 7, 1));
        controler(pop, 2015y);
        simuler(pop, 2020y);
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(pop.get<pensions::Start>()[pension(pop, Regime::Rg)] == ymd(2020, 7, 1));
        controler(pop, 2015y);
    }
}

TEST_CASE("effet RG : départ et effet la même année", "[fast][engine][effet_rg]") {
    const Population initial = proche_du_taux_plein();
    const auto effet = [&](Date depart) {
        Population pop = initial;
        partir_en_2020(pop, kP, depart);
        CHECK(pop.get<persons::PlannedRetirement>()[kP] == depart);  // le départ n'est pas touché
        return effet_planifie(pop);
    };
    // Rien n'est acquis après le départ. Jusqu'au 1er avril : 91 jours, 2 312 €, un trimestre,
    // il en manque encore un. Prolonger l'emploi au-delà donnerait à tort le taux plein.
    CHECK_FALSE(effet(ymd(2020, 2, 1)).has_value());
    CHECK_FALSE(effet(ymd(2020, 4, 1)).has_value());
    // Jusqu'au 1er mai : 121 jours, 3 074 €, deux trimestres, mais le compte d'un effet de mai
    // ou de juin s'arrête au 31 mars. Taux plein au 1er juillet.
    CHECK(effet(ymd(2020, 5, 1)) == ymd(2020, 7, 1));
    CHECK(effet(ymd(2020, 7, 1)) == ymd(2020, 7, 1));
    // Taux plein acquis depuis juillet : effet au départ, pas avant.
    CHECK(effet(ymd(2020, 9, 1)) == ymd(2020, 9, 1));

    SECTION("compte arrêté à l'effet, dans l'année") {
        Population pop = initial;
        partir_en_2020(pop, kP, ymd(2020, 5, 1));
        simuler(pop, 2020y);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2020, 7, 1));
        CHECK(pop.get<pensions::BaseAmount>()[rg] == pop.get<pensions::BaseAmountTauxPlein>()[rg]);
        CHECK(pop.get<droits_rg::TrimestresCotises>()[droits_de(pop, 2020y)] == Trimestres{2});
        controler(pop, 2020y);
    }
    SECTION("sans taux plein par la durée, 67 ans le 1/1/2025") {
        Population pop = initial;
        partir_en_2020(pop, kP, ymd(2020, 2, 1));
        simuler(pop, 2025y);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2025, 1, 1));
        controler(pop, 2020y);
    }
    SECTION("sans pension publique : effet au départ, avec sa décote") {
        Population pop = initial;
        pop.get_mut<persons::PlannedRetirement>()[kP] = ymd(2020, 4, 1);
        planifier_effets_rg(View<DepartureAccess>{pop}, YearContext{.year = 2019y, .seed = kSeed},
                            reference_legislation());
        CHECK(effet_planifie(pop) == ymd(2020, 4, 1));
        // Une réversion publique n'est pas une pension propre : rien ne change.
        Population veuf = pop;
        const PersonId defunte = add_person(veuf, add_household(veuf), ymd(1956, 1, 1), ymd(2019, 1, 1));
        add_pension_publique(veuf, kP, Regime::Sre, defunte, ymd(2019, 2, 1), kPensionPublique);
        planifier_effets_rg(View<DepartureAccess>{veuf}, YearContext{.year = 2019y, .seed = kSeed},
                            reference_legislation());
        CHECK(effet_planifie(veuf) == ymd(2020, 4, 1));
        simuler(pop, 2020y);
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::BaseAmount>()[rg] < pop.get<pensions::BaseAmountTauxPlein>()[rg]);
        CHECK(legislation::audit_legislation(pop, reference_legislation()).empty());
    }
}

TEST_CASE("effet RG : décès entre le départ et l'effet, le jour de l'effet, ou le lendemain",
          "[fast][engine][effet_rg]") {
    // Départ le 1/5/2020, effet le 1/7/2020 ; décès certain à 65 ans.
    const auto run = [](Date naissance) {
        Population pop{2020y};
        const PersonId p = add_person(pop, add_household(pop), naissance, std::nullopt, Sex::Male);
        add_episode(pop, p, ymd(1974, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
        pop = rejouer(std::move(pop));
        pop.get_mut<persons::PlannedRetirement>()[p] = ymd(2020, 5, 1);
        pop.get_mut<persons::PlannedEffetRg>()[p] = ymd(2020, 7, 1);
        add_pension_publique(pop, p, Regime::Sre, p, ymd(2020, 5, 1), kPensionPublique);
        EngineParams params = quiet_params();
        params.mortality.omega = years{65};
        simuler(pop, 2021y, params);
        controler(pop, 2020y);
        return pop;
    };
    SECTION("entre les deux") {
        const Population pop = run(ymd(1955, 6, 10));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 6, 10));
        CHECK(pop.size<Pensions>() == 1);
        // Le compte est clos par le décès, au 31 mars : 91 jours de salaire sur 366.
        CHECK(pop.get<droits_rg::SalairePorteAuCompte>()[droits_de(pop, 2020y)] == Cents{745'902});
    }
    SECTION("le jour de l'effet : pas de pension") {
        const Population pop = run(ymd(1955, 7, 1));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 7, 1));
        CHECK(pop.size<Pensions>() == 1);
    }
    SECTION("le lendemain : pension, à son montant d'origine") {
        const Population pop = run(ymd(1955, 7, 2));
        REQUIRE(pop.get<persons::DeathDate>()[kP] == ymd(2020, 7, 2));
        const PensionId rg = pension(pop, Regime::Rg);
        REQUIRE(rg.is_valid());
        CHECK(pop.get<pensions::Start>()[rg] == ymd(2020, 7, 1));
        CHECK(pop.get<pensions::MonthlyAmount>()[rg] == pop.get<pensions::AmountAtStart>()[rg]);
    }
}

namespace {

/// Sur une population rejouée : des candidats au départ de `annee`, un sur trois est déjà
/// parti dans l'année précédente, un sur trois part dans l'année, chacun avec une pension
/// publique ; le dernier part dans l'année sans elle. Départ planifié à la main.
struct Dissociee {
    Population pop;
    std::vector<std::optional<Date>> depart;
    std::vector<unsigned char> publique;
};

Dissociee dissocier(const Population& initial, Year annee) {
    const std::size_t n = initial.size<Persons>();
    Dissociee x{initial, std::vector<std::optional<Date>>(n), std::vector<unsigned char>(n, 0)};
    const EssaiNaif naif{initial};
    int k = 0;
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        x.pop.get_mut<persons::PlannedRetirement>()[p] = std::nullopt;
        if (!naif.candidat(p, annee, DepartureParams{}.age_examen)) {
            continue;
        }
        const bool avant = k % 3 == 0;
        const Year y = avant ? annee - years{1} : annee;
        const Date d = first_of_month_plus(first_day_of(y), months{(k / 3 * 5 + k) % 12});
        ++k;
        if (avant && !naif.situation_commencee(p, d)) {
            continue;
        }
        x.depart[p.value()] = d;
        if (avant) {
            EpisodeId dernier = EpisodeId::invalid();
            for (const EpisodeId e : initial.table<Episodes>().row_ids()) {
                if (initial.get<episodes::Person>()[e] == p) {
                    dernier = e;
                }
            }
            x.pop.get_mut<episodes::End>()[dernier] = d;
            add_episode(x.pop, p, d, std::nullopt, EpisodeState::Retirement, Cents{0});
        } else {
            x.pop.get_mut<persons::PlannedRetirement>()[p] = d;
        }
        if (k % 3 != 0) {
            add_pension_publique(x.pop, p, Regime::Sre, p, d, kPensionPublique);
            x.publique[p.value()] = 1;
        }
    }
    return x;
}

/// Date d'effet attendue : essai de chacun des douze mois, sans la propriété P.
std::optional<Date> effet_naif(const EssaiNaif& naif, const legislation::ContexteRg& ctx, PersonId p, Year annee,
                               Date depart, bool publique) {
    if (!publique && depart >= first_day_of(annee)) {
        return depart;
    }
    for (int m = 0; m < 12; ++m) {
        const Date d = first_of_month_plus(first_day_of(annee), months{m});
        const IssueNaive i = naif.essayer(ctx, p, annee, m, depart);
        if (d >= depart && i.ouvert && i.decote == Trimestres{0}) {
            return d;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("effet RG : la planification égale un balayage complet des 12 mois", "[fast][engine][effet_rg][omp]") {
    // Propriété P après le départ (departure.hpp) : seul décembre est essayé pour tous.
    // Mêmes années et même réforme que pour le départ (test_departure.cpp).
    legislation::ReformeRg aod;
    aod.decalage_age_ouverture_droits = months{12};
    aod.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    aod.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    const TestLegislation reforme{aod};
    const legislation::ContexteRg& reference = reference_legislation();
    const Population initial = replayed_population(kSeed, 150);

    std::size_t au_depart = 0;
    std::size_t plus_tard = 0;
    std::size_t en_attente = 0;
    const std::vector<std::pair<const legislation::ContexteRg*, Year>> runs{
        {&reference, 2020y}, {&reference, 2026y}, {&reforme.context(), 2027y}, {&reforme.context(), 2028y}};
    for (const auto& [ctx, annee] : runs) {
        Dissociee x = dissocier(initial, annee);
        const auto planned = std::vector(x.pop.get<persons::PlannedRetirement>().begin(),
                                         x.pop.get<persons::PlannedRetirement>().end());
        planifier_effets_rg(View<DepartureAccess>{x.pop}, YearContext{.year = annee - years{1}, .seed = kSeed}, *ctx);
        REQUIRE(x.pop.size<LegislationLog>() == 0);
        CHECK(std::ranges::equal(planned, x.pop.get<persons::PlannedRetirement>()));
        const EssaiNaif naif{x.pop};
        for (const PersonId p : x.pop.table<Persons>().row_ids()) {
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            const std::optional<Date> depart = x.depart[p.value()];
            const std::optional<Date> effet = x.pop.get<persons::PlannedEffetRg>()[p];
            if (!depart) {
                CHECK_FALSE(effet.has_value());
                continue;
            }
            CHECK(effet == effet_naif(naif, *ctx, p, annee, *depart, x.publique[p.value()] != 0));
            CHECK((!effet || *effet >= *depart));
            au_depart += effet == depart ? 1U : 0U;
            plus_tard += effet && *effet > *depart ? 1U : 0U;
            en_attente += effet ? 0U : 1U;
        }
    }
    INFO(au_depart << " au départ, " << plus_tard << " plus tard, " << en_attente << " en attente");
    CHECK(au_depart > 0);
    CHECK(plus_tard > 0);
    CHECK(en_attente > 0);
}

TEST_CASE("effet RG : une pension publique ne change aucun départ, quel que soit le module",
          "[fast][engine][effet_rg][omp]") {
    // L'effet se planifie après les départs, sans tirage : mêmes départs que sans pension
    // publique, et la date d'effet suit la même règle pour les deux modules.
    DepartureParams params;
    params.module = GENERATE(DepartureModule::TauxPlein, DepartureModule::HasardCale);
    const Population initial = replayed_population(kSeed, 150);
    const YearContext ctx{.year = 2019y, .seed = kSeed};
    Population sans = initial;
    make_departure(params, reference_legislation()).run(sans, ctx);
    // Une pension publique pour chaque candidat, à une date sans importance pour le module.
    Population avec = initial;
    const EssaiNaif naif{initial};
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        if (naif.candidat(p, 2020y, params.age_examen)) {
            add_pension_publique(avec, p, Regime::Sre, p, ymd(2020, 1, 1), kPensionPublique);
        }
    }
    make_departure(params, reference_legislation()).run(avec, ctx);
    CHECK(std::ranges::equal(sans.get<persons::PlannedRetirement>(), avec.get<persons::PlannedRetirement>()));

    std::size_t departs = 0;
    std::size_t differes = 0;
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        INFO("personne " << p.value());
        const std::optional<Date> depart = sans.get<persons::PlannedRetirement>()[p];
        CHECK(sans.get<persons::PlannedEffetRg>()[p] == depart);
        const std::optional<Date> effet = avec.get<persons::PlannedEffetRg>()[p];
        CHECK(effet == (depart ? effet_naif(naif, reference_legislation(), p, 2020y, *depart, true) : std::nullopt));
        departs += depart ? 1U : 0U;
        differes += depart && effet != depart ? 1U : 0U;
    }
    INFO(departs << " départs, dont " << differes << " sans effet ce jour-là");
    CHECK(departs > 0);
    // TauxPlein ne part qu'au taux plein : effet le jour même. HasardCale part aussi avec décote.
    CHECK((differes > 0) == (params.module == DepartureModule::HasardCale));
}

TEST_CASE("effet RG : ni les épisodes ni les décès n'en dépendent", "[fast][engine][effet_rg][omp]") {
    // Nombres aléatoires communs, tous risques actifs. Mêmes départs de 2020, avec ou sans
    // pension publique : avec elle, l'effet au régime général attend le taux plein.
    EngineParams params;
    params.departure.module = DepartureModule::HasardCale;
    const Population initial = replayed_population(kSeed, 150, params);
    Population sans = initial;
    Population avec = initial;
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        if (const std::optional<Date> d = initial.get<persons::PlannedRetirement>()[p]) {
            add_pension_publique(avec, p, Regime::Sre, p, *d, kPensionPublique);
        }
    }
    planifier_effets_rg(View<DepartureAccess>{avec}, YearContext{.year = 2019y, .seed = kSeed},
                        reference_legislation());
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    // Sans invariants : la pension posée à la main reste, même si un décès précède le départ.
    const SimulationOptions options{.seed = kSeed, .last_year = 2023y, .validate = ValidateEachYear::No};
    REQUIRE(simulate(sans, scheduler, options).has_value());
    REQUIRE(simulate(avec, scheduler, options).has_value());
    CHECK(std::ranges::equal(sans.get<persons::DeathDate>(), avec.get<persons::DeathDate>()));
    const auto a = trajectories(sans);
    const auto b = trajectories(avec);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        CHECK(a[i].episodes == b[i].episodes);
    }
    // Les effets, eux, diffèrent.
    CHECK(avec.size<Pensions>() > sans.size<Pensions>());
    CHECK(std::ranges::count(avec.get<pensions::Regime>(), Regime::Rg) <
          std::ranges::count(sans.get<pensions::Regime>(), Regime::Rg));
}

TEST_CASE("effet RG : l'audit signale un effet oublié ou une pension différée avec décote",
          "[fast][engine][effet_rg][audit]") {
    SECTION("oublié : taux plein acquis le 1er janvier, et toujours pas de pension") {
        // 67 ans le 15/12/2019, effet le 1/1/2020.
        Population pop = rejouer(parti_en_2015(ymd(1952, 12, 15)));
        REQUIRE(effet_planifie(pop) == ymd(2020, 1, 1));
        pop.get_mut<persons::PlannedEffetRg>()[kP] = std::nullopt;
        simuler(pop, 2020y);
        const std::vector<AuditFinding> attendu{{AuditKind::EffetRgMismatch, kP, 2020y},
                                                {AuditKind::PensionNonVerifiee, kP, 2015y}};
        CHECK(legislation::audit_legislation(pop, reference_legislation()) == attendu);
        CHECK(legislation::audit_legislation(pop, reference_legislation(), legislation::AuditScope::only(2020y)) ==
              std::vector{attendu.front()});
        // Le module se rattrape : effet au 1er janvier suivant.
        CHECK(effet_planifie(pop) == ymd(2021, 1, 1));
    }
    SECTION("différée, avec décote") {
        // 62 ans en 2020, 151 trimestres sur 167.
        Population pop = rejouer(parti_en_2015());
        pop.get_mut<persons::PlannedEffetRg>()[kP] = ymd(2020, 8, 1);
        simuler(pop, 2020y);
        REQUIRE(pension(pop, Regime::Rg).is_valid());
        CHECK(legislation::audit_legislation(pop, reference_legislation()) ==
              std::vector<AuditFinding>{{AuditKind::EffetRgMismatch, kP, 2020y},
                                        {AuditKind::PensionNonVerifiee, kP, 2015y}});
    }
}
