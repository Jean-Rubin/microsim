// Module HasardCale (engine/departure.hpp ; J3, tâche 4) : loi des départs, égalité
// avec un balayage complet, monotonie en le risque, rejeu à T0, threads, simulation
// complète. Risque annoncé, contrôle des paramètres : test_simulate.cpp ; réforme
// appariée : test_paired.cpp. Barèmes avant 2021 : euros de 2020 constants (EAD-015).

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/rng/philox.hpp"

#include <catch2/catch_test_macros.hpp>
#include <omp.h>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};
constexpr rng::Replication kRep0{0};

constexpr Date ymd(int y, unsigned m, unsigned d) {
    return sys_days{year{y} / month{m} / day{d}};
}

DepartureParams hasard_params() {
    DepartureParams p;
    p.module = DepartureModule::HasardCale;
    return p;
}

/// Législation à liquidation native, identique à Catala au centime près et plus
/// rapide : ces tests font beaucoup d'essais.
const legislation::ContexteRg& native_legislation() {
    static const NativeTestLegislation l;
    return l.context();
}

/// Départs planifiés pour `annee` par HasardCale, sur une copie de `pop`.
std::vector<std::optional<Date>> plan(const Population& pop, const DepartureParams& params,
                                      const legislation::ContexteRg& ctx, Year annee, rng::Seed seed,
                                      rng::Replication rep = kRep0) {
    Population copy = pop;
    HasardCale{params, ctx}.run(View<HasardCale::access>{copy},
                                YearContext{.year = annee - years{1}, .seed = seed, .replication = rep});
    REQUIRE(copy.size<LegislationLog>() == pop.size<LegislationLog>());
    const auto planned = copy.get<persons::PlannedRetirement>();
    // Sans service public, l'effet au régime général est le jour du départ, décote comprise.
    for (const PersonId p : copy.table<Persons>().row_ids()) {
        const std::optional<Date> effet = copy.get<persons::PlannedEffetRg>()[p];
        if (copy.get<persons::Versant>()[p]) {  // peut attendre, ou être déjà partie et attendre encore
            CHECK((!effet || !planned[p] || effet >= planned[p]));
        } else {
            CHECK(effet == planned[p]);
        }
    }
    return {planned.begin(), planned.end()};
}

std::vector<std::optional<Date>> planned_of(const Population& pop) {
    const auto planned = pop.get<persons::PlannedRetirement>();
    return {planned.begin(), planned.end()};
}

/// Population de `copies` personnes identiques, rejouée.
struct Profil {
    Date birth;
    Date start;
    Cents wage;
    std::optional<Date> stop;  ///< fin d'emploi, suivie d'inactivité
};
Population cohorte(const Profil& c, std::size_t copies) {
    Population pop{2020y};
    for (std::size_t i = 0; i < copies; ++i) {
        const PersonId p = add_person(pop, add_household(pop), c.birth, std::nullopt, Sex::Male);
        add_episode(pop, p, c.start, c.stop, EpisodeState::EmploymentPrivate, c.wage);
        if (c.stop) {
            add_episode(pop, p, *c.stop, std::nullopt, EpisodeState::Inactivity, Cents{0});
        }
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, native_legislation(), EngineParams{}, kSeed,
                            kRep0);
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Premier départ en retraite d'une trajectoire.
std::optional<Date> first_departure(const Trajectory& t) {
    for (const auto& [start, end, state, wage] : t.episodes) {
        if (state == EpisodeState::Retirement) {
            return start;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("horloge mensuelle : période où elle sonne", "[fast][engine]") {
    hazard::PeriodClock c{1.0};
    CHECK_FALSE(c.advance(0.0));
    CHECK_FALSE(c.advance(0.75));
    CHECK(c.advance(0.25));  // atteint exactement
    // silent(n, r) : la réponse de n appels à advance(r), sans rien avancer.
    for (const double r : {0.0, 0.05, 0.1, 0.25, 1.0 / 3.0, 0.7}) {
        for (int n = 1; n <= 12; ++n) {
            hazard::PeriodClock pas{1.0};
            const bool muette = pas.silent(n, r);
            bool sonnee = false;
            for (int k = 0; k < n; ++k) {
                sonnee = pas.advance(r) || sonnee;
            }
            CHECK(muette == !sonnee);
        }
    }
    hazard::PeriodClock never{1e-300};
    CHECK_FALSE(never.advance(0.0));  // un risque nul ne déclenche jamais
    hazard::PeriodClock certain{36.7};
    CHECK(certain.advance(hazard::kInfinite));
}

TEST_CASE("HasardCale : risque mensuel selon l'écart au taux plein et l'âge", "[fast][engine]") {
    HasardCaleParams h;
    h.risque_decote = {0.4, 0.2, 0.1};
    h.risque_taux_plein = 0.5;
    h.risque_surcote = 0.3;
    h.age_multiplier = {1.0, 2.0, 4.0};
    const Trimestres z{0};
    CHECK(h.risque_mensuel(62, Trimestres{1}, z) == 0.4);
    CHECK(h.risque_mensuel(62, Trimestres{4}, z) == 0.4);
    CHECK(h.risque_mensuel(62, Trimestres{5}, z) == 0.2);
    CHECK(h.risque_mensuel(62, Trimestres{12}, z) == 0.2);
    CHECK(h.risque_mensuel(62, Trimestres{13}, z) == 0.1);
    CHECK(h.risque_mensuel(62, z, z) == 0.5);
    CHECK(h.risque_mensuel(62, z, Trimestres{1}) == 0.3);
    // Classes d'âge : 65 et 67 ans ouvrent la classe suivante.
    CHECK(h.risque_mensuel(64, z, z) == 0.5);
    CHECK(h.risque_mensuel(65, z, z) == 1.0);
    CHECK(h.risque_mensuel(67, z, z) == 2.0);
    // Certain à l'âge maximal, même si les autres risques sont nuls.
    CHECK(h.risque_mensuel(69, z, z) == 2.0);
    CHECK(h.risque_mensuel(70, z, z) == hazard::kInfinite);
    h.age_multiplier = {0.0, 0.0, 0.0};
    CHECK(h.risque_mensuel(70, Trimestres{3}, z) == hazard::kInfinite);
}

TEST_CASE("HasardCale : loi des départs sur l'année", "[fast][long][engine]") {
    // Cohortes de personnes identiques ; risques de chaque mois écrits à la main. La
    // date suit P(mois m) = exp(−H(m − 1)) − exp(−H(m)), H étant la somme des risques.
    //
    // Test du χ² sur 13 classes au plus (12 mois, pas de départ), sans paramètre
    // estimé ; seuil à α = 0,001 : 32,9 pour 12 degrés de liberté. Moins de classes
    // d'effectif non nul : seuil conservatif. n = 40 personnes × 50 graines = 2 000
    // tirages ; effectifs attendus d'au moins 5 dans chaque classe gardée.
    DepartureParams dp = hasard_params();
    dp.hasard.risque_decote = {0.06, 0.03, 0.01};
    dp.hasard.risque_taux_plein = 0.20;
    dp.hasard.risque_surcote = 0.10;
    constexpr double kD = 0.06;
    constexpr double kT = 0.20;
    constexpr double kS = 0.10;

    struct Cas {
        std::string nom;
        Profil profil;
        std::array<double, 12> risques;
    };
    const std::vector<Cas> cas{
        // Né le 1/1/1958 : droit ouvert le 1/1/2020, 167 trimestres requis, 165 au
        // 31/12/2019 (test « taux plein atteint par la durée » de test_departure.cpp).
        // Compte arrêté au trimestre civil, un trimestre validé au plus par trimestre civil : 165
        // de janvier à mars, 166 d'avril à juin, 167 de juillet à septembre, 168 ensuite, donc taux
        // plein en juillet et surcote dès octobre.
        {"décote, taux plein, puis surcote", {ymd(1958, 1, 1), ymd(1978, 10, 1), Cents{930'000}, std::nullopt},
         {kD, kD, kD, kD, kD, kD, kT, kT, kT, kS, kS, kS}},
        // 62 ans le 15/3/2020 : droit ouvert le 1/4, carrière complète. Le trimestre
        // d'avril à juin est cotisé après l'âge d'ouverture : surcote dès juillet. Débuts en 1978,
        // trop tard pour une carrière longue.
        {"droit fermé, taux plein, puis surcote",
         {ymd(1958, 3, 15), ymd(1978, 1, 1), Cents{3'000'000}, std::nullopt},
         {0, 0, 0, kT, kT, kT, kS, kS, kS, kS, kS, kS}},
        // Inactif depuis le 1/7/2019, durée atteinte : ni décote ni surcote.
        {"taux plein toute l'année", {ymd(1958, 1, 1), ymd(1978, 1, 1), Cents{3'000'000}, ymd(2019, 7, 1)},
         {kT, kT, kT, kT, kT, kT, kT, kT, kT, kT, kT, kT}}};

    constexpr std::size_t kCopies = 40;
    constexpr std::uint32_t kSeeds = 50;
    for (const Cas& c : cas) {
        const Population pop = cohorte(c.profil, kCopies);
        std::array<double, 13> observed{};
        for (std::uint32_t s = 0; s < kSeeds; ++s) {
            for (const auto& d : plan(pop, dp, native_legislation(), 2020y, rng::Seed{s})) {
                observed[d ? static_cast<unsigned>(year_month_day{*d}.month()) - 1 : 12] += 1.0;
            }
        }
        const double n = static_cast<double>(kCopies) * kSeeds;
        double survival = 1.0;
        double chi2 = 0.0;
        std::ostringstream detail;
        for (std::size_t m = 0; m < 13; ++m) {
            const double next = m < 12 ? survival * std::exp(-c.risques[m]) : 0.0;
            const double expected = n * (survival - next);
            survival = next;
            detail << " " << observed[m] << "/" << expected;
            if (expected == 0.0) {
                CHECK(observed[m] == 0.0);
                continue;
            }
            REQUIRE(expected >= 5.0);
            chi2 += (observed[m] - expected) * (observed[m] - expected) / expected;
        }
        INFO(c.nom << " : χ² = " << chi2 << " ; observé/attendu :" << detail.str());
        CHECK(chi2 < 32.9);
    }
}

TEST_CASE("HasardCale : départ certain à l'âge maximal, dès que la situation a commencé", "[fast][engine]") {
    // Tous les risques sont nuls sauf la certitude à 70 ans, atteints le 15/5/2020.
    DepartureParams dp = hasard_params();
    dp.hasard.risque_decote = {0.0, 0.0, 0.0};
    dp.hasard.risque_taux_plein = 0.0;
    dp.hasard.risque_surcote = 0.0;
    const auto dates = plan(cohorte({ymd(1950, 5, 15), ymd(1976, 1, 1), Cents{3'000'000}, std::nullopt}, 5), dp,
                            native_legislation(), 2020y, kSeed);
    CHECK(std::ranges::all_of(dates, [](const auto& d) { return d == ymd(2020, 6, 1); }));
    // 70 ans déjà passés, situation ouverte le 1er janvier même : départ en février.
    const auto fevrier = plan(cohorte({ymd(1949, 5, 15), ymd(1976, 1, 1), Cents{3'000'000}, ymd(2020, 1, 1)}, 1), dp,
                              native_legislation(), 2020y, kSeed);
    CHECK(fevrier.front() == ymd(2020, 2, 1));
    // Pas encore 70 ans : personne.
    const auto aucun = plan(cohorte({ymd(1951, 5, 15), ymd(1976, 1, 1), Cents{3'000'000}, std::nullopt}, 5), dp,
                            native_legislation(), 2020y, kSeed);
    CHECK(std::ranges::none_of(aucun, [](const auto& d) { return d.has_value(); }));
}

TEST_CASE("HasardCale : le module égale un balayage complet des 12 mois", "[fast][long][engine][omp]") {
    // Propriété O de departure.hpp : seul décembre est essayé pour tous. Référence :
    // 12 essais par candidat, risques sommés dans l'ordre des mois, même uniforme lu
    // directement dans le flux Depart de l'année du départ. 2023 : réforme du 1/9/2023, puis avec
    // une durée requise abaissée, que la clause de sauvegarde ignore (test_departure.cpp). 2026 et
    // 2027 : bascule du 1/9/2026. 2028 : réforme de l'âge d'ouverture, avec effet au 1/1/2028.
    legislation::ReformeRg aod;
    aod.decalage_age_ouverture_droits = months{12};
    aod.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    aod.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    const TestLegislation reforme{aod};
    legislation::ReformeRg duree;
    duree.decalage_duree_requise = Trimestres{-6};
    const TestLegislation duree_abaissee{duree};
    const legislation::ContexteRg& reference = reference_legislation();
    const Population initial = population_avec_agents(kSeed, 90);
    const EssaiNaif naif{initial};
    const DepartureParams dp = hasard_params();
    const auto birth = initial.get<persons::BirthDate>();
    std::size_t avec_decote = 0;
    std::size_t avec_surcote = 0;
    std::size_t restes = 0;  // droit ouvert en décembre, pas de départ
    std::size_t publics = 0;
    std::size_t traversees = 0;  // deux ans de services atteints entre janvier et décembre
    std::size_t longues = 0;     // départs pour carrière longue
    std::size_t gouvernes = 0;   // départs d'inaptes et d'invalides, que le module ne choisit pas

    const std::vector<std::pair<const legislation::ContexteRg*, Year>> runs{
        {&reference, 2020y}, {&reference, 2023y}, {&duree_abaissee.context(), 2023y},
        {&reference, 2026y}, {&reference, 2027y}, {&reforme.context(), 2028y}};
    for (const auto& [ctx, annee] : runs) {
        const rng::Replication rep{7};
        const auto module = plan(initial, dp, *ctx, annee, kSeed, rep);
        const rng::StreamKey key{kSeed, rng::StreamId::Depart, annee, rep};
        for (const PersonId p : initial.table<Persons>().row_ids()) {
            std::optional<Date> expected;
            if (naif.candidat(p, annee, dp.age_examen) && naif.gouverne(p, annee)) {
                expected = naif.depart_gouverne(*ctx, p, annee, dp.delai_inaptes, kSeed, rep);
                gouvernes += expected ? 1U : 0U;
            } else if (naif.candidat(p, annee, dp.age_examen)) {
                const double e = -std::log(rng::uniform(key, p, rng::EventRank{0}, rng::DrawIndex{0}));
                double h = 0.0;
                IssueNaive issue;
                for (int m = 0; m < 12 && !expected; ++m) {
                    const Date d = first_of_month_plus(first_day_of(annee), months{m});
                    issue = naif.essayer(*ctx, p, annee, m);
                    if (!issue.ouvert || !naif.situation_commencee(p, d)) {
                        continue;
                    }
                    h += dp.hasard.risque_mensuel(age_on(birth[p], d), issue.decote, issue.surcote);
                    if (h >= e) {
                        expected = d;
                    }
                }
                avec_decote += expected && issue.decote > Trimestres{0} ? 1U : 0U;
                avec_surcote += expected && issue.surcote > Trimestres{0} ? 1U : 0U;
                restes += !expected && issue.ouvert ? 1U : 0U;
                publics += expected && issue.publique ? 1U : 0U;
                longues += expected && issue.carriere_longue ? 1U : 0U;
                traversees += issue.publique && !naif.essayer(*ctx, p, annee, 0).publique ? 1U : 0U;
            }
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            CHECK(module[p.value()] == expected);
        }
    }
    INFO("décote " << avec_decote << ", surcote " << avec_surcote << ", restés " << restes);
    CHECK(avec_decote > 0);
    CHECK(avec_surcote > 0);
    CHECK(restes > 0);
    CHECK(publics > 0);
    CHECK(longues > 0);
    CHECK(traversees > 0);
    CHECK(gouvernes > 40);
}

TEST_CASE("HasardCale : un risque plus faible chaque mois ne fait jamais partir plus tôt", "[fast][long][engine]") {
    // Même tirage, risques tirés au hasard, puis chacun multiplié par un facteur
    // dans [0, 1]. Sur une année, pour chaque personne.
    static const Population pop = replayed_population(kSeed, 30);
    std::size_t decales = 0;
    const bool ok = rc::check("départ jamais avancé", [&] {
        const auto reel = [](double max) { return max * *rc::gen::inRange(0, 1001) / 1000.0; };
        DepartureParams fort = hasard_params();
        for (double& r : fort.hasard.risque_decote) {
            r = reel(0.5);
        }
        fort.hasard.risque_taux_plein = reel(1.0);
        fort.hasard.risque_surcote = reel(0.5);
        for (double& x : fort.hasard.age_multiplier) {
            x = reel(3.0);
        }
        DepartureParams faible = fort;
        for (double& r : faible.hasard.risque_decote) {
            r *= reel(1.0);
        }
        faible.hasard.risque_taux_plein *= reel(1.0);
        faible.hasard.risque_surcote *= reel(1.0);
        const Year annee{*rc::gen::inRange(2020, 2030)};
        const rng::Seed seed{*rc::gen::arbitrary<std::uint32_t>()};
        const auto a = plan(pop, fort, native_legislation(), annee, seed);
        const auto b = plan(pop, faible, native_legislation(), annee, seed);
        for (std::size_t i = 0; i < a.size(); ++i) {
            RC_ASSERT(!b[i] || (a[i] && *a[i] <= *b[i]));
            decales += a[i] != b[i] ? 1U : 0U;
        }
    });
    CHECK(ok);
    CHECK(decales > 0);
}

TEST_CASE("HasardCale : risques divisés par deux, aucun départ avancé en simulation", "[fast][long][engine]") {
    // Plusieurs années : chaque année du départ a sa propre horloge, et rien d'autre ne
    // dépend du départ. Mêmes décès ; première retraite jamais plus tôt.
    EngineParams fort;
    fort.departure = hasard_params();
    EngineParams faible = fort;
    for (double& x : faible.departure.hasard.age_multiplier) {
        x /= 2.0;
    }
    const auto run = [](const EngineParams& params) {
        Population pop = replayed_population(kSeed, 60, params);
        const AnnualScheduler scheduler = make_annual_scheduler(params, native_legislation());
        REQUIRE(simulate(pop, scheduler,
                         SimulationOptions{.seed = kSeed, .last_year = 2030y, .validate = ValidateEachYear::No})
                    .has_value());
        return pop;
    };
    const Population a = run(fort);
    const Population b = run(faible);
    REQUIRE(std::ranges::equal(a.get<persons::DeathDate>(), b.get<persons::DeathDate>()));
    const auto ta = trajectories(a);
    const auto tb = trajectories(b);
    std::size_t retardes = 0;
    for (std::size_t i = 0; i < ta.size(); ++i) {
        const auto da = first_departure(ta[i]);
        const auto db = first_departure(tb[i]);
        INFO("personne " << i);
        CHECK((!db || (da && *da <= *db)));
        retardes += da != db ? 1U : 0U;
    }
    CHECK(retardes > 0);
}

TEST_CASE("rejeu : les départs de T0 suivent le module, la graine et la réplication choisis", "[fast][long][population][omp]") {
    const legislation::ContexteRg& ctx = reference_legislation();
    const auto rejeu = [&](const DepartureParams& dp, rng::Seed seed, rng::Replication rep) {
        SyntheticParams sp;
        sp.households = 400;  // assez de départs en 2020 pour que deux réplications diffèrent
        auto g = generate_synthetic_population(kSeed, sp);  // même population dans tous les cas
        REQUIRE(g.has_value());
        EngineParams params;
        params.departure = dp;
        auto r = rejouer_droits(std::move(*g), ctx, params, seed, rep);
        REQUIRE(r.has_value());
        return std::move(*r);
    };
    const Population taux_plein = rejeu(DepartureParams{}, kSeed, kRep0);
    const auto base = planned_of(taux_plein);
    const auto hasard = planned_of(rejeu(hasard_params(), kSeed, kRep0));
    // Le rejeu planifie comme le ferait l'étape f de 2019, avec les mêmes tirages.
    CHECK(hasard == plan(taux_plein, hasard_params(), ctx, 2020y, kSeed));
    CHECK(hasard != base);
    CHECK(hasard != planned_of(rejeu(hasard_params(), kSeed, rng::Replication{1})));
    CHECK(hasard != planned_of(rejeu(hasard_params(), rng::Seed{1}, kRep0)));
    // TauxPlein ne tire rien : sur le même passé, une autre graine donne les mêmes départs.
    Population autre_graine = taux_plein;
    make_departure(EngineParams{}, ctx).run(autre_graine, YearContext{.year = 2019y, .seed = rng::Seed{1}, .replication = rng::Replication{1}});
    CHECK(base == planned_of(autre_graine));
    // Le passé, lui, ne dépend que de la graine et de la réplication, pas du module.
    const auto departs = [](const Population& pop) {
        const auto d = pop.get<persons::DateDepart>();
        return std::vector<std::optional<Date>>(d.begin(), d.end());
    };
    CHECK(departs(taux_plein) == departs(rejeu(hasard_params(), kSeed, kRep0)));
    CHECK(departs(taux_plein) != departs(rejeu(DepartureParams{}, rng::Seed{1}, kRep0)));

    CHECK(make_departure(EngineParams{}, ctx).holds<TauxPlein>());
    EngineParams hasard_cale;
    hasard_cale.departure = hasard_params();
    CHECK(make_departure(hasard_cale, ctx).holds<HasardCale>());
}

TEST_CASE("HasardCale : simulation complète 2020-2070, 10⁴ individus, 1 et 4 threads", "[slow][engine][omp]") {
    // validate et validate_droits chaque année (simulate), audit de l'année, puis audit
    // complet : aucun écart, aucun échec législatif. Hypothèses du COR.
    const TestLegislation cor{{}, cor_hypotheses()};
    const legislation::ContexteRg& ctx = cor.context();
    EngineParams params;
    params.departure = hasard_params();
    SyntheticParams sp;
    sp.households = slow_test_size(4'300);
    auto generated = generate_synthetic_population(kSeed, sp);
    REQUIRE(generated.has_value());
    auto replayed = rejouer_droits(std::move(*generated), ctx, params, kSeed, kRep0);
    REQUIRE(replayed.has_value());
    const Population initial = std::move(*replayed);
    const std::size_t pensions_t0 = initial.size<Pensions>();

    const auto run = [&](int threads, ValidateEachYear validate, const legislation::ContexteRg* audit) {
        const int saved = omp_get_max_threads();
        omp_set_num_threads(threads);
        Population pop = initial;
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        const auto r = simulate(pop, scheduler, SimulationOptions{.seed = kSeed, .last_year = 2070y,
                                                                  .validate = validate, .audit = audit});
        omp_set_num_threads(saved);
        INFO((r ? std::string{"ok"} : describe(r.error().violations)));
        REQUIRE(r.has_value());
        return pop;
    };
    const Population pop = run(4, ValidateEachYear::Yes, &ctx);
    CHECK(pop.size<LegislationLog>() == 0);
    const Population one = run(1, ValidateEachYear::No, nullptr);
    INFO(first_difference(one, pop));
    CHECK(first_difference(one, pop).empty());

    // Départs de 2020 à 2070 : décote et surcote relues dans la liquidation réelle.
    const auto dr_groups = group_by<droits_rg::Person>(pop.table<DroitsRg>(), pop.size<Persons>());
    const legislation::DroitsRgColumns dr{pop.get<droits_rg::Year>(), pop.get<droits_rg::SalairePorteAuCompte>(),
                                          pop.get<droits_rg::TrimestresCotises>(),
                                          pop.get<droits_rg::TrimestresAssimiles>(),
                                          pop.get<droits_rg::TrimestresAvpf>()};
    const auto birth = pop.get<persons::BirthDate>();
    const legislation::FamillesRg liens = familles(pop);
    legislation::LotEnfantsRg enfants;
    std::vector<PensionId> departs;
    for (std::size_t r = pensions_t0; r < pop.size<Pensions>(); ++r) {
        const PensionId id{static_cast<PensionId::rep>(r)};
        if (pop.get<pensions::Regime>()[id] == Regime::Rg && pop.get<pensions::Kind>()[id] == PensionKind::DroitPropre) {
            departs.push_back(id);
            enfants.ajouter(liens, pop.get<pensions::Person>()[id], pop.get<pensions::Start>()[id]);
        }
    }
    REQUIRE(enfants.executer(ctx).has_value());
    legislation::LotLiquidationRg liq;
    std::map<int, std::size_t> by_age;
    for (std::size_t i = 0; i < departs.size(); ++i) {
        const PersonId p = pop.get<pensions::Person>()[departs[i]];
        const Date start = pop.get<pensions::Start>()[departs[i]];
        ++by_age[age_on(birth[p], start)];
        liq.ouvrir(p, birth[p], start, enfants.total(i));
        liq.carriere(dr, dr_groups[p]);
        liq.fermer();
    }
    REQUIRE(liq.executer(ctx).has_value());
    std::size_t decote = 0;
    std::size_t surcote = 0;
    for (std::size_t i = 0; i < liq.size(); ++i) {
        decote += liq.trimestres_decote(i) > Trimestres{0} ? 1U : 0U;
        surcote += liq.trimestres_surcote(i) > Trimestres{0} ? 1U : 0U;
    }
    std::ostringstream report;
    report << "HasardCale, départs 2020-2070 : " << departs.size() << ", avec décote " << decote << ", avec surcote "
           << surcote << "\nâge au départ :";
    for (const auto& [age, count] : by_age) {
        report << " " << age << "→" << count;
    }
    WARN(report.str());
    CHECK(departs.size() > slow_test_size(1'000));
    CHECK(decote > 0);
    CHECK(surcote > 0);
    CHECK(by_age.rbegin()->first <= 70);
}
