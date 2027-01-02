// Module TauxPlein (engine/departure.hpp) et départ planifié dans Transitions.
//
// Carrières construites à la main, rejouées avec la législation de référence des
// tests (support/engine_support.hpp) : le rejeu planifie les départs de 2020.
// Barèmes avant 2021 : euros de 2020 constants (EAD-015), SMIC horaire 10,15 €,
// donc un trimestre pour 150 × 10,15 = 1 522,50 € de salaire.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};

constexpr Date ymd(int y, unsigned m, unsigned d) {
    return sys_days{year{y} / month{m} / day{d}};
}

/// Une personne en emploi privé continu depuis `start`, salaire annuel `wage`
/// (euros de 2020), vivante au 1er janvier 2020.
struct Worker {
    Date birth;
    Date start;
    Cents wage;
};

Population replay(const std::vector<Worker>& workers, const legislation::ContexteRg& ctx = reference_legislation()) {
    Population pop{2020y};
    for (const Worker& w : workers) {
        const PersonId p = add_person(pop, add_household(pop), w.birth, std::nullopt, Sex::Male);
        add_episode(pop, p, w.start, std::nullopt, EpisodeState::EmploymentPrivate, w.wage);
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, ctx, EngineParams{},
                            rng::Seed{0}, rng::Replication{0});
    REQUIRE(r.has_value());
    return std::move(*r);
}

std::optional<Date> planned(const Population& pop, PersonId p) {
    return pop.get<persons::PlannedRetirement>()[p];
}

/// Paramètres sans aucun événement aléatoire ; décès certain à `omega` ans.
EngineParams quiet_with_omega(years omega) {
    EngineParams p = quiet_params();
    p.mortality.omega = omega;
    REQUIRE(check_params(p).has_value());
    return p;
}

/// Simule 2020 avec la législation de référence et contrôle tout : validate,
/// validate_droits, audit de l'année, journal législatif vide.
void simulate_2020(Population& pop, const EngineParams& params) {
    const legislation::ContexteRg& ctx = reference_legislation();
    const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
    const auto r = simulate(pop, scheduler,
                            SimulationOptions{.seed = kSeed, .last_year = 2020y, .validate = ValidateEachYear::Yes,
                                              .audit = &ctx});
    INFO((r ? std::string{"ok"} : describe(r.error().violations)));
    REQUIRE(r.has_value());
    CHECK(legislation::audit_legislation(pop, ctx).empty());
}

/// Durée requise pour une génération, lue dans la législation (liquidation d'essai).
Trimestres duree_requise(Date birth, Date effet) {
    legislation::LotLiquidationRg liq;
    liq.ouvrir(PersonId{0}, birth, effet, {});
    liq.fermer();
    REQUIRE(liq.executer(reference_legislation()).has_value());
    return liq.duree_requise(0);
}

}  // namespace

TEST_CASE("départ : âge d'ouverture, né le 1er du mois ou en cours de mois", "[fast][engine]") {
    // Carrières complètes depuis 1978, 168 trimestres à la fin de 2019 : taux plein par la durée
    // dès l'âge d'ouverture (62 ans pour cette génération). Quatre trimestres seulement
    // avant 20 ans : pas de carrière longue.
    const Population pop = replay({{ymd(1958, 3, 1), ymd(1978, 1, 1), Cents{3'000'000}},
                                   {ymd(1958, 3, 15), ymd(1978, 1, 1), Cents{3'000'000}}});
    // Né le 1er : droit ouvert le jour même des 62 ans.
    CHECK(planned(pop, PersonId{0}) == ymd(2020, 3, 1));
    // Né le 15 : 1er du mois suivant.
    CHECK(planned(pop, PersonId{1}) == ymd(2020, 4, 1));
}

TEST_CASE("départ : taux plein atteint par la durée en cours d'année", "[fast][engine]") {
    // Né le 1/1/1958, droit ouvert le 1/1/2020. Salaire 9 300 € : 4 trimestres par
    // année pleine ; 1978 (depuis le 1/10, 92 jours, 2 344 €) en donne 1. Au
    // 31/12/2019 : 1 + 41 × 4 = 165 trimestres, il en manque 2.
    // En 2020 (366 jours), le compte s'arrête au trimestre civil de d (R. 351-1) :
    //   d = 1/4 à 1/6 : [1/1, 1/4), 91 jours, 2 312 € → 1 trimestre. Au 1/5, le
    //     salaire de [1/1, 1/5) (121 jours, 3 074 €) en donnerait 2 : pas retenu ;
    //   d = 1/7 : 182 jours, 4 625 € → 3 trimestres : taux plein.
    const Date birth = ymd(1958, 1, 1);
    REQUIRE(duree_requise(birth, ymd(2020, 1, 1)) == Trimestres{167});
    Population pop = replay({{birth, ymd(1978, 10, 1), Cents{930'000}}});
    CHECK(planned(pop, PersonId{0}) == ymd(2020, 7, 1));

    // Puis le départ effectif, liquidé sans décote.
    const EngineParams params = quiet_params();
    simulate_2020(pop, params);
    REQUIRE(pop.size<Pensions>() == 2);  // régime général et Agirc-Arrco, à la même date
    CHECK(pop.get<pensions::Start>()[PensionId{0}] == ymd(2020, 7, 1));
    CHECK(pop.get<pensions::Start>()[PensionId{1}] == ymd(2020, 7, 1));
}

TEST_CASE("départ : les droits projetés suivent le profil des salaires", "[fast][engine]") {
    // Le même cas, avec un profil de moitié à 62 ans, l'âge atteint en 2020 : 4 650 € cette année-là. Le
    // 1er semestre (2 312 €) ne donne plus qu'un trimestre ; il en faut deux, acquis au 1/10 (3 481 €).
    SalaireParams loi;
    loi.profil_ages = {16, 22, 32, 45, 61, 62};
    loi.profil = {1.0, 1.0, 1.0, 1.0, 1.0, 0.5};
    loi.structure.fill(1.0);
    legislation::ContexteRg ctx = reference_legislation();
    ctx.salaires = &loi;
    const std::vector<Worker> carriere{{ymd(1958, 1, 1), ymd(1978, 10, 1), Cents{930'000}}};
    CHECK(planned(replay(carriere, ctx), PersonId{0}) == ymd(2020, 10, 1));
}

TEST_CASE("départ : pas le jour où commence la situation en cours", "[fast][engine]") {
    // Né le 1/1/1959, 62 ans le 1/1/2021, plus de 167 trimestres : taux plein dès
    // le 1er janvier. Un changement d'emploi tiré le 31/12/2020 prend effet ce même
    // 1/1/2021 : partir ce jour-là laisserait un épisode vide (EpisodeEmpty).
    const auto plan = [](Date changement) {
        Population pop = replay({{ymd(1959, 1, 1), ymd(1977, 1, 1), Cents{3'000'000}}});
        pop.get_mut<episodes::End>()[EpisodeId{0}] = changement;
        add_episode(pop, PersonId{0}, changement, std::nullopt, EpisodeState::EmploymentPrivate, Cents{3'000'000});
        const DepartureParams params;
        TauxPlein{params, reference_legislation()}.run(View<TauxPlein::access>{pop},
                                                       YearContext{2020y, kSeed});
        return planned(pop, PersonId{0});
    };
    CHECK(plan(ymd(2020, 12, 31)) == ymd(2021, 1, 1));
    CHECK(plan(ymd(2021, 1, 1)) == ymd(2021, 2, 1));
}

TEST_CASE("départ : taux plein par l'âge d'annulation de la décote", "[fast][engine]") {
    // Né le 15/12/1953, carrière courte (depuis 2000) : la durée n'est jamais atteinte. Génération
    // 1953 : 61 ans et 2 mois, plus cinq ans, soit 66 ans et 2 mois le 15/2/2020 ; taux plein au
    // 1er du mois suivant.
    const Population pop = replay({{ymd(1953, 12, 15), ymd(2000, 1, 1), Cents{3'000'000}}});
    CHECK(planned(pop, PersonId{0}) == ymd(2020, 3, 1));
}

TEST_CASE("départ : décès le jour du départ, ou le lendemain", "[fast][engine]") {
    // Départ planifié à la main au 1/6/2020 ; décès certain à 65 ans (ω).
    const auto run = [](Date birth) {
        Population pop = replay({{birth, ymd(1975, 1, 1), Cents{3'000'000}}});
        pop.get_mut<persons::PlannedRetirement>()[PersonId{0}] = ymd(2020, 6, 1);
        pop.get_mut<persons::PlannedEffetRg>()[PersonId{0}] = ymd(2020, 6, 1);
        const EngineParams params = quiet_with_omega(years{65});
        simulate_2020(pop, params);
        return pop;
    };
    SECTION("décès le jour du départ : pas de départ") {
        const Population pop = run(ymd(1955, 6, 1));
        CHECK(pop.get<persons::DeathDate>()[PersonId{0}] == ymd(2020, 6, 1));
        CHECK(std::ranges::none_of(pop.get<episodes::State>(),
                                   [](EpisodeState s) { return s == EpisodeState::Retirement; }));
        CHECK(pop.size<Pensions>() == 0);
    }
    SECTION("décès le lendemain : départ, pension, puis décès") {
        const Population pop = run(ymd(1955, 6, 2));
        CHECK(pop.get<persons::DeathDate>()[PersonId{0}] == ymd(2020, 6, 2));
        const auto last_episode = EpisodeId{static_cast<EpisodeId::rep>(pop.size<Episodes>() - 1)};
        CHECK(pop.get<episodes::State>()[last_episode] == EpisodeState::Retirement);
        CHECK(pop.get<episodes::Start>()[last_episode] == ymd(2020, 6, 1));
        CHECK(pop.get<episodes::End>()[last_episode] == ymd(2020, 6, 2));
        REQUIRE(pop.size<Pensions>() == 2);  // régime général et Agirc-Arrco
        CHECK(pop.get<pensions::Start>()[PensionId{0}] == ymd(2020, 6, 1));
        CHECK(pop.get<pensions::Start>()[PensionId{1}] == ymd(2020, 6, 1));
        // Décédé avant le 1/1/2021 : pas de revalorisation (montant figé).
    }
}

TEST_CASE("départ : âge d'examen sous l'âge d'ouverture de toutes les générations", "[fast][engine][omp]") {
    // DepartureParams::age_examen est un filtre de coût : il ne doit écarter
    // personne qui pourrait partir. Âge d'ouverture lu dans la législation, pour
    // une date d'effet avant et après la bascule du 1/9/2026.
    const DepartureParams params;
    legislation::LotLiquidationRg liq;
    for (int y = 1950; y <= 2010; ++y) {
        for (const unsigned m : {1U, 2U, 3U, 9U, 12U}) {
            for (const unsigned d : {1U, 15U, 28U}) {
                // Premier 1er du mois à partir de l'âge d'examen, et onze mois plus tard.
                const Date birth = ymd(y, m, d);
                const Date effet = first_of_month_on_or_after(add_years(birth, params.age_examen));
                for (const int k : {0, 11}) {
                    liq.ouvrir(PersonId{0}, birth, first_of_month_plus(effet, months{k}), {});
                    liq.fermer();
                }
            }
        }
    }
    REQUIRE(liq.executer(reference_legislation()).has_value());
    // Droit non ouvert : l'âge d'ouverture est postérieur à ces dates, donc à
    // l'âge d'examen.
    for (std::size_t i = 0; i < liq.size(); ++i) {
        INFO("ligne " << i);
        CHECK(liq.statut(i) == legislation::StatutLiquidation::DroitNonOuvert);
    }
}

TEST_CASE("départ : le module égale un balayage complet des 12 mois", "[fast][long][engine][omp]") {
    // Propriété P de departure.hpp : seul décembre est essayé pour tous. On
    // compare à la recherche naïve (12 essais par candidat), planifiant 2020,
    // 2026 (bascule du 1/9/2026) et 2027, sur une population générée rejouée.
    // Puis sous la réforme de la tâche 11 (AOD + 12 mois, nés à compter de 1965,
    // effet à compter du 1/1/2028) : 2027 (sans effet) et 2028 (avec effet). Ses
    // leviers sont constants dans chaque année civile, P doit tenir.
    //
    // 2023 : réforme du 1er septembre, durée requise, âges abaissés des carrières longues et clause
    // de sauvegarde (J4 bis, tâche 3). Puis la même année avec un levier qui abaisse la durée
    // requise : la clause l'ignore, septembre peut refermer un droit, et décembre n'écarte pas les
    // générations concernées.
    legislation::ReformeRg aod;
    aod.decalage_age_ouverture_droits = months{12};
    aod.decalage_aod_nes_a_partir_du = ymd(1965, 1, 1);
    aod.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    const TestLegislation reforme{aod};
    legislation::ReformeRg duree;
    duree.decalage_duree_requise = Trimestres{-8};
    const TestLegislation duree_abaissee{duree};
    const legislation::ContexteRg& reference = reference_legislation();
    //
    // Beaucoup de carrières publiques, dont celles qui atteignent deux ans de services dans
    // l'année : leur essai change de régime d'un mois à l'autre, et P ne vaut pas pour elles.
    const Population initial = population_avec_agents(kSeed, 90);
    const DepartureParams dp;
    const EssaiNaif naif{initial};
    std::size_t gouvernes = 0;  // départs d'inaptes et d'invalides, que le module ne choisit pas
    std::size_t inaptes_publics = 0;  // inaptes à qui seule la carrière longue ouvre la pension publique
    std::size_t publics = 0;    // départs avec une pension publique
    std::size_t radies = 0;     // départs avec deux ans de services, mais finis avant 2011 : aucun droit public
    std::size_t traversees = 0; // deux ans de services atteints dans l'année
    std::size_t perdus = 0;     // parmi eux, départ avant décembre, où le taux plein est perdu
    std::size_t longues = 0;    // départs pour carrière longue
    std::size_t clauses = 0;    // parmi eux, générations et dates de la clause de sauvegarde
    std::size_t refermes = 0;   // carrières longues d'avant septembre 2023, fermées en décembre
    std::size_t prives = 0;     // anciens agents en emploi privé, partis pour carrière longue

    const std::vector<std::pair<const legislation::ContexteRg*, Year>> runs{
        {&reference, 2020y}, {&reference, 2023y}, {&duree_abaissee.context(), 2023y},
        {&reference, 2026y}, {&reference, 2027y}, {&reforme.context(), 2027y},
        {&reforme.context(), 2028y}};
    for (const auto& [ctx_ptr, annee] : runs) {
        const legislation::ContexteRg& ctx = *ctx_ptr;
        // Module.
        Population pop = initial;
        const TauxPlein module{dp, ctx};
        module.run(View<TauxPlein::access>{pop}, YearContext{annee - years{1}, kSeed});
        REQUIRE(pop.size<LegislationLog>() == 0);

        // Balayage naïf, personne par personne.
        std::size_t candidates = 0;
        std::size_t departures = 0;
        std::size_t avec_enfants = 0;  // départs planifiés avec des trimestres pour enfants
        for (const PersonId p : initial.table<Persons>().row_ids()) {
            std::optional<Date> expected;
            bool longue = false;
            if (naif.candidat(p, annee, dp.age_examen) && naif.gouverne(p, annee)) {
                expected = naif.depart_gouverne(ctx, p, annee, dp.delai_inaptes, kSeed, rng::Replication{0});
                gouvernes += expected ? 1U : 0U;
                if (expected) {
                    const auto mois = std::chrono::year_month_day{*expected}.month();
                    longue = naif.essayer(ctx, p, annee, static_cast<int>(static_cast<unsigned>(mois)) - 1).carriere_longue;
                }
            } else if (naif.candidat(p, annee, dp.age_examen)) {
                ++candidates;
                for (int m = 0; m < 12 && !expected; ++m) {
                    const Date d = first_of_month_plus(first_day_of(annee), months{m});
                    const IssueNaive issue = naif.essayer(ctx, p, annee, m);
                    if (issue.ouvert && issue.decote == Trimestres{0} && naif.situation_commencee(p, d)) {
                        expected = d;
                        longue = issue.carriere_longue;
                        publics += issue.publique ? 1U : 0U;
                    }
                }
                const IssueNaive decembre = naif.essayer(ctx, p, annee, 11);
                const bool traverse = decembre.publique && !naif.essayer(ctx, p, annee, 0).publique;
                traversees += traverse ? 1U : 0U;
                const bool ferme_en_decembre = !decembre.ouvert || decembre.decote > Trimestres{0};
                if (longue) {
                    const Date naissance = initial.get<persons::BirthDate>()[p];
                    ++longues;
                    clauses += *expected >= ymd(2023, 9, 1) && naissance >= ymd(1961, 9, 1) &&
                                       naissance <= ymd(1963, 12, 31) ? 1U : 0U;
                    refermes += !traverse && ferme_en_decembre ? 1U : 0U;
                    prives += decembre.publique && naif.en_emploi_prive(p) ? 1U : 0U;
                }
                perdus += traverse && expected && ferme_en_decembre ? 1U : 0U;
            }
            departures += expected ? 1U : 0U;
            inaptes_publics += longue && initial.get<persons::Inaptitude>()[p] == Inaptitude::Inapte &&
                                       *expected >= add_years(initial.get<persons::BirthDate>()[p], years{62})
                                   ? 1U : 0U;
            avec_enfants +=
                expected && naif.enfants(ctx, p, *expected).nombre > NombreEnfants{0} ? 1U : 0U;
            INFO("année " << static_cast<int>(annee) << ", personne " << p.value());
            CHECK(pop.get<persons::PlannedRetirement>()[p] == expected);
            // Partie avant T0 : la condition remplie à son départ reste inscrite.
            const bool deja_longue = initial.get<persons::DateDepart>()[p].has_value() &&
                                     initial.get<persons::DepartAnticipe>()[p].has_value();
            CHECK(pop.get<persons::DepartAnticipe>()[p].has_value() == (longue || deja_longue));
            // Avec une pension publique : voir test_effet_rg.cpp.
            if (expected && !naif.droit_public(p, annee, *expected)) {
                radies += naif.services(p, annee, *expected) >= Jours{730} ? 1U : 0U;
                CHECK(pop.get<persons::PlannedEffetRg>()[p] == expected);
            }
        }
        INFO("année " << static_cast<int>(annee) << (ctx_ptr == &reference ? ", référence" : ", réforme"));
        CHECK(candidates > 0);
        CHECK(departures > 0);
        CHECK(avec_enfants > 0);
    }
    INFO(publics << " départs publics, " << radies << " radiés avant 2011, " << traversees
                 << " franchissements, " << perdus << " taux pleins perdus, "
                 << longues << " carrières longues, dont " << clauses << " de la clause, " << refermes << " refermées, "
                 << prives << " en emploi privé");
    CHECK(longues > 0);
    CHECK(clauses > 0);
    CHECK(refermes > 0);
    CHECK(prives > 0);
    CHECK(publics > 0);
    CHECK(radies > 0);
    CHECK(traversees > 0);
    CHECK(perdus > 0);
    CHECK(gouvernes > 40);
    CHECK(inaptes_publics > 3);
}

TEST_CASE("départ : nombres aléatoires communs sous « âge d'ouverture + 1 an »", "[fast][long][engine]") {
    // Même population à T0 (rejouée avec la référence), deux législations pour la
    // simulation. Les décès ne dépendent pas du marché du travail : identiques.
    // Pour chaque personne, la trajectoire est identique avant son premier départ
    // dans l'une ou l'autre simulation.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{12};
    const TestLegislation age_plus_un{reforme};
    const Population initial = replayed_population(kSeed, 200);
    const EngineParams params;

    const auto run = [&](const legislation::ContexteRg& ctx) {
        Population pop = initial;
        // Les départs de 2020 ont été planifiés avec la référence : sous la
        // réforme, on les replanifie avec elle, comme le ferait l'étape f de 2019.
        TauxPlein{params.departure, ctx}.run(View<TauxPlein::access>{pop}, YearContext{2019y, kSeed});
        const AnnualScheduler scheduler = make_annual_scheduler(params, ctx);
        REQUIRE(simulate(pop, scheduler,
                         SimulationOptions{.seed = kSeed, .last_year = 2023y, .validate = ValidateEachYear::No})
                    .has_value());
        return pop;
    };
    const Population ref = run(reference_legislation());
    const Population reform = run(age_plus_un.context());

    REQUIRE(ref.size<Persons>() == reform.size<Persons>());
    CHECK(std::ranges::equal(ref.get<persons::DeathDate>(), reform.get<persons::DeathDate>()));
    const auto ta = trajectories(ref);
    const auto tb = trajectories(reform);
    const auto first_departure = [](const Trajectory& t) {
        for (const auto& [start, end, state, wage] : t.episodes) {
            if (state == EpisodeState::Retirement) {
                return std::optional<Date>{start};
            }
        }
        return std::optional<Date>{};
    };
    const auto before = [](const Trajectory& t, std::optional<Date> limit) {
        std::vector<std::tuple<Date, EpisodeState, Cents>> out;
        for (const auto& [start, end, state, wage] : t.episodes) {
            if (!limit || start < *limit) {
                out.emplace_back(start, state, wage);
            }
        }
        return out;
    };
    std::size_t differing = 0;
    for (std::size_t i = 0; i < ta.size(); ++i) {
        const std::optional<Date> da = first_departure(ta[i]);
        const std::optional<Date> db = first_departure(tb[i]);
        // Départ antérieur à 2020 (rejeu) : commun ; sinon, le plus tôt des deux.
        std::optional<Date> limit = da;
        if (!limit || (db && *db < *limit)) {
            limit = db;
        }
        INFO("personne " << i);
        CHECK(before(ta[i], limit) == before(tb[i], limit));
        differing += da != db ? 1U : 0U;
    }
    CHECK(differing > 0);
}
