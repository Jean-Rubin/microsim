// Moteur temporel : conformité statistique des durées simulées (tâche 6).
//
// Populations construites à la main : N personnes identiques, toutes dans le même
// état depuis le 1er janvier 2020, sans décès ni naissance (quiet_params). Les
// tirages sont à graine fixée : chaque test est déterministe ; les seuils disent
// la probabilité qu'une graine prise au hasard échoue.
//
// Convention de dates (engine/hazard.hpp) : la durée en jours d'un épisode,
// fin − début, vaut ⌈τ⌉ où τ est le premier passage continu. Comme toutes les
// coupures tombent sur des débuts de jour, P(durée > n) = exp(−H(n)) exactement
// aux jours entiers : les comparaisons ci-dessous sont exactes, sans correction
// de discrétisation.

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/population/validate.hpp"
#include "support/engine_support.hpp"
#include "support/ks.hpp"
#include "support/population_gen.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr Date kJan2020 = sys_days{2020y / January / 1};
constexpr rng::Seed kSeed{20201};

/// N hommes nés le même jour, chacun seul dans son ménage, dans l'état `state`
/// depuis le 1er janvier 2020.
Population cohort(std::size_t n, Date birth, EpisodeState state) {
    Population pop{2020y};
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = add_person(pop, add_household(pop), birth, std::nullopt, Sex::Male);
        add_episode(pop, p, kJan2020, std::nullopt, state, Cents{0});
    }
    return pop;
}

void run(Population& pop, const EngineParams& params, Year last_year) {
    REQUIRE(check_params(params).has_value());
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, scheduler,
                            SimulationOptions{.seed = kSeed, .last_year = last_year, .validate = ValidateEachYear::No});
    REQUIRE(r.has_value());
}

/// Premier épisode de chaque personne (celui du 1er janvier 2020) : durée en
/// jours et état suivant ; durée absente si l'épisode est toujours en cours.
struct FirstSpell {
    std::optional<std::int64_t> days;
    std::optional<EpisodeState> next;
};

std::vector<FirstSpell> first_spells(const Population& pop) {
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::vector<FirstSpell> out;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        const EpisodeId first = g.front();
        FirstSpell s;
        if (const auto end = pop.get<episodes::End>()[first]) {
            s.days = (*end - pop.get<episodes::Start>()[first]).count();
            s.next = pop.get<episodes::State>()[g[1]];
        }
        out.push_back(s);
    }
    return out;
}

/// Trois sorties de l'inactivité, de risques proportionnels à 1, 2 et 3 ; risque
/// total 1/400 par jour. Horizon 2020-2029 (3 653 jours) : la survie y vaut
/// exp(−9,13) ≈ 1,1·10⁻⁴, soit environ 0,4 censure attendue. Les états d'arrivée
/// sont absorbants (aucun risque). N = 4 000 : sous le seuil de parallélisme du
/// moteur, pour garder le fichier sous la seconde avec ASan.
constexpr std::size_t kN = 4'000;
constexpr double kTotalPerDay = 1.0 / 400.0;
constexpr std::array kDestinations{EpisodeState::EmploymentPrivate, EpisodeState::UnemploymentUncompensated,
                                   EpisodeState::SicknessDisability};

/// Simulation partagée par le test KS et le test du χ² (calculée une fois).
const std::vector<FirstSpell>& competing_risks_run() {
    static const std::vector<FirstSpell> spells = [] {
        EngineParams params = quiet_params();
    const double unit = kTotalPerDay * hazard::kDaysPerYear / 6.0;  // risque annuel de la cause 1
    for (std::size_t k = 0; k < kDestinations.size(); ++k) {
        params.labour.annual_rates[career_index(EpisodeState::Inactivity)][career_index(kDestinations[k])] =
            unit * static_cast<double>(k + 1);
    }
    Population pop = cohort(kN, sys_days{1980y / March / 1}, EpisodeState::Inactivity);
    run(pop, params, 2029y);
    return first_spells(pop);
    }();
    return spells;
}

}  // namespace

TEST_CASE("moteur : risque constant, durées exponentielles (Kolmogorov-Smirnov)", "[fast][engine]") {
    // La durée en jours N vérifie P(N <= n) = 1 − exp(−λn) aux entiers (voir en
    // tête). Statistique D = sup_n |F_N(n) − G(n)| sur les entiers n <= 3 652 ;
    // les censures (en cours fin 2029) comptent au-delà. Pour une loi discrète, la
    // valeur critique continue de KS est conservatrice : seuil 1,95 / √N ≈ 0,031
    // (α = 0,001). Le test traverse dix 1er janvier : il valide aussi la reprise
    // des tirages d'une année à l'autre (risque markovien, plan D7).
    const std::vector<FirstSpell>& spells = competing_risks_run();
    std::vector<std::int64_t> n;
    for (const FirstSpell& s : spells) {
        if (s.days) {
            n.push_back(*s.days);
        }
    }
    std::ranges::sort(n);
    REQUIRE(n.front() >= 1);
    const auto g = [](std::int64_t x) { return 1.0 - std::exp(-kTotalPerDay * static_cast<double>(x)); };
    const double d = ks_distance(n, spells.size(), g);
    INFO("D = " << d << ", censurés : " << spells.size() - n.size());
    CHECK(spells.size() - n.size() < 10);
    CHECK(d < ks_threshold(spells.size()));
}

TEST_CASE("moteur : risques concurrents, part de la cause k = λk / Σλ (χ²)", "[fast][engine]") {
    // Parts attendues 1/6, 2/6, 3/6. Statistique du χ² à 2 degrés de liberté ;
    // seuil 13,8 (α = 0,001).
    const std::vector<FirstSpell>& spells = competing_risks_run();
    std::array<double, 3> observed{};
    double total = 0.0;
    std::size_t unexpected = 0;
    for (const FirstSpell& s : spells) {
        if (!s.next) {
            continue;
        }
        const auto it = std::ranges::find(kDestinations, *s.next);
        if (it == kDestinations.end()) {
            ++unexpected;
            continue;
        }
        observed[static_cast<std::size_t>(it - kDestinations.begin())] += 1.0;
        total += 1.0;
    }
    REQUIRE(unexpected == 0);
    double chi2 = 0.0;
    for (std::size_t k = 0; k < 3; ++k) {
        const double expected = total * static_cast<double>(k + 1) / 6.0;
        chi2 += (observed[k] - expected) * (observed[k] - expected) / expected;
    }
    INFO("observés " << observed[0] << ", " << observed[1] << ", " << observed[2] << " ; χ² = " << chi2);
    CHECK(chi2 < 13.8);
}

TEST_CASE("moteur : risque par morceaux, survie simulée = survie analytique aux coupures", "[fast][engine]") {
    // Chômage indemnisé → emploi, risque annuel 0,5, multiplié :
    //   - par 2 à partir de 41 ans (anniversaire le 1er juillet 2020, jour 182) ;
    //   - par 3 au-delà de 500 jours d'ancienneté (seuil d'ancienneté) ;
    // et le 1er janvier 2021 (jour 366) coupe aussi le calcul.
    // S(n) = exp(−H(n)), H par morceaux. Tolérance : 4 écarts-types binomiaux
    // √(S(1 − S)/N) en chaque point (risque d'échec ≈ 6·10⁻⁵ par point ; avec
    // N = 4 000, la tolérance reste sous 0,032).
    EngineParams params = quiet_params();
    const std::size_t from = career_index(EpisodeState::UnemploymentCompensated);
    const std::size_t to = career_index(EpisodeState::EmploymentPrivate);
    params.labour.annual_rates[from][to] = 0.5;
    params.labour.age_cuts = {41, 200, 200};
    params.labour.age_multiplier = {1.0, 2.0, 2.0, 2.0};
    params.labour.duration_threshold[from] = days{500};
    params.labour.after_threshold[from][to] = 3.0;

    Population pop = cohort(kN, sys_days{1979y / July / 1}, EpisodeState::UnemploymentCompensated);
    run(pop, params, 2021y);  // censure au 1er janvier 2022, jour 731
    const std::vector<FirstSpell> spells = first_spells(pop);

    const double lambda = 0.5 / hazard::kDaysPerYear;
    const auto h = [&](double n) {
        double acc = lambda * std::min(n, 182.0);
        acc += 2.0 * lambda * std::clamp(n - 182.0, 0.0, 500.0 - 182.0);
        acc += 6.0 * lambda * std::max(n - 500.0, 0.0);
        return acc;
    };
    for (const std::int64_t cut : {182, 366, 500, 700}) {
        std::size_t survivors = 0;
        for (const FirstSpell& s : spells) {
            survivors += !s.days || *s.days > cut ? 1U : 0U;
        }
        const double s_sim = static_cast<double>(survivors) / static_cast<double>(kN);
        const double s_th = std::exp(-h(static_cast<double>(cut)));
        const double tol = 4.0 * std::sqrt(s_th * (1.0 - s_th) / static_cast<double>(kN));
        INFO("jour " << cut << " : simulée " << s_sim << ", analytique " << s_th << ", tolérance " << tol);
        CHECK(std::abs(s_sim - s_th) < tol);
    }
}

TEST_CASE("sorties des seniors : portée du multiplicateur", "[fast][engine]") {
    SortiesSeniorsParams s;
    s.multiplicateur = {{{2.0, 3.0}, {5.0, 7.0}}};
    using enum EpisodeState;
    // Bornes d'âge de chaque tranche, par sexe.
    for (const auto& [age, homme, femme] : {std::tuple{54, 1.0, 1.0}, std::tuple{55, 2.0, 5.0}, std::tuple{59, 2.0, 5.0},
                                            std::tuple{60, 3.0, 7.0}, std::tuple{80, 3.0, 7.0}}) {
        INFO("âge " << age);
        CHECK(s(EmploymentPrivate, Inactivity, Sex::Male, age) == homme);
        CHECK(s(EmploymentPrivate, Inactivity, Sex::Female, age) == femme);
    }
    // Toute sortie d'un emploi, public compris ; ni changement d'emploi, ni accès, ni passage entre états sans emploi.
    for (std::size_t i = 0; i < kCareerStateCount; ++i) {
        for (std::size_t j = 0; j < kCareerStateCount; ++j) {
            const EpisodeState de = career_state(i);
            const EpisodeState vers = career_state(j);
            CHECK(s(de, vers, Sex::Male, 62) == (is_employment(de) && !is_employment(vers) ? 3.0 : 1.0));
        }
    }
    // Neutre par défaut : aucun risque changé.
    CHECK(SortiesSeniorsParams{}(EmploymentPrivate, Inactivity, Sex::Female, 62) == 1.0);
}

TEST_CASE("sorties des seniors : survie en emploi simulée = analytique", "[fast][engine][omp]") {
    // Hommes de 54 ans, en emploi le 1er janvier 2020, 55 ans le 1er juillet 2020 (jour 182) et 56 ans le
    // 1er juillet 2021 (jour 547). Risque annuel de sortie 0,4 : multiplié par 3 dans la première tranche,
    // par 0,5 dans la seconde. Un changement d'emploi aussi probable ne doit pas être multiplié : il part dans
    // un emploi public, sans risque de sortie. Tolérance : 4 écarts types binomiaux, comme ci-dessus.
    EngineParams params = quiet_params();
    const std::size_t prive = career_index(EpisodeState::EmploymentPrivate);
    params.labour.annual_rates[prive][career_index(EpisodeState::Inactivity)] = 0.4;
    params.labour.annual_rates[prive][career_index(EpisodeState::EmploymentFpSedentaire)] = 0.4;
    params.sorties_seniors.ages = {55, 56};
    params.sorties_seniors.multiplicateur = {{{3.0, 0.5}, {9.0, 9.0}}};  // les femmes ne comptent pas ici

    Population pop = cohort(kN, sys_days{1965y / July / 1}, EpisodeState::EmploymentPrivate);
    run(pop, params, 2022y);
    const std::vector<FirstSpell> spells = first_spells(pop);

    const double lambda = 0.4 / hazard::kDaysPerYear;
    const auto sortie = [&](double n) {
        return lambda * (std::min(n, 182.0) + 3.0 * std::clamp(n - 182.0, 0.0, 365.0) + 0.5 * std::max(n - 547.0, 0.0));
    };
    for (const std::int64_t cut : {182, 366, 547, 900}) {
        std::size_t survivors = 0;
        for (const FirstSpell& s : spells) {
            survivors += !s.days || *s.days > cut ? 1U : 0U;
        }
        const double s_sim = static_cast<double>(survivors) / static_cast<double>(kN);
        const double s_th = std::exp(-sortie(static_cast<double>(cut)) - lambda * static_cast<double>(cut));
        const double tol = 4.0 * std::sqrt(s_th * (1.0 - s_th) / static_cast<double>(kN));
        INFO("jour " << cut << " : simulée " << s_sim << ", analytique " << s_th << ", tolérance " << tol);
        CHECK(std::abs(s_sim - s_th) < tol);
    }
}

TEST_CASE("moteur : risque extrême, un événement par jour, épisodes jamais vides", "[fast][engine]") {
    // Va-et-vient inactivité ↔ chômage non indemnisé à 5 par jour : environ un
    // événement par jour (P(aucun) ≈ e⁻⁵). 366 tours au plus en 2020 (bissextile),
    // puisque chaque événement avance d'au moins un jour.
    EngineParams params = quiet_params();
    const double rate = 5.0 * hazard::kDaysPerYear;
    params.labour.annual_rates[career_index(EpisodeState::Inactivity)]
                              [career_index(EpisodeState::UnemploymentUncompensated)] = rate;
    params.labour.annual_rates[career_index(EpisodeState::UnemploymentUncompensated)]
                              [career_index(EpisodeState::Inactivity)] = rate;
    Population pop = cohort(20, sys_days{1980y / March / 1}, EpisodeState::Inactivity);
    run(pop, params, 2020y);

    INFO(describe(validate(pop)));
    REQUIRE(validate(pop).empty());  // dont EpisodeEmpty, EpisodeGap, EpisodeOverlap
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    std::size_t min_events = 1000;
    std::size_t max_events = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::size_t events = groups[p].size() - 1;
        min_events = std::min(min_events, events);
        max_events = std::max(max_events, events);
    }
    INFO("événements par personne : " << min_events << " à " << max_events);
    CHECK(min_events >= 350);
    CHECK(max_events <= 366);
}

namespace {

constexpr EpisodeState kI = EpisodeState::Inactivity;
constexpr EpisodeState kU = EpisodeState::UnemploymentUncompensated;
constexpr EpisodeState kS = EpisodeState::SicknessDisability;
constexpr EpisodeState kE = EpisodeState::EmploymentPrivate;

/// Impose le risque par jour de l'état `from` vers l'état `to`.
void set_daily_rate(EngineParams& params, EpisodeState from, EpisodeState to, double per_day) {
    params.labour.annual_rates[career_index(from)][career_index(to)] = per_day * hazard::kDaysPerYear;
}

}  // namespace

TEST_CASE("moteur : après un événement, durées et destinations suivent toujours leur loi", "[fast][engine]") {
    // Horloges reprises après un événement (SPEC.md § 3.2). Les tests précédents ne
    // regardent que le premier épisode, où aucune horloge n'a encore été
    // interrompue. Ici, trois états en cycle, deux sorties chacun, risques différents
    // selon l'origine : la loi exige que chaque épisode, quel que soit son rang, ait
    // une durée exponentielle de risque Λ (somme des deux sorties) et des
    // destinations au prorata, sans mémoire de ce qui précède.
    //
    // Épisodes de rang 2 à 5, regroupés par état. Durée moyenne d'environ 30 jours :
    // ils tiennent presque tous dans 2020, l'année où les horloges sont reprises. À
    // rang fixe et sans censure notable avant fin 2021, pas de biais de longueur.
    //
    // Seuils : KS, 1,95 / √n (α = 0,001 par état, n ≈ 5 000) ; χ² à 1 degré de
    // liberté, 10,8 (α = 0,001 par état). Défaut volontaire (horloge reprise à zéro
    // avec le même tirage) : voir plan-J3, tâche 1.
    struct Exit {
        EpisodeState from;
        EpisodeState to;
        double rate;
    };
    constexpr std::array<Exit, 6> kExits{{{kI, kU, 1.0 / 60.0},
                                          {kI, kS, 1.0 / 90.0},
                                          {kU, kI, 1.0 / 80.0},
                                          {kU, kS, 1.0 / 50.0},
                                          {kS, kI, 1.0 / 40.0},
                                          {kS, kU, 1.0 / 120.0}}};
    EngineParams params = quiet_params();
    for (const Exit& x : kExits) {
        set_daily_rate(params, x.from, x.to, x.rate);
    }
    Population pop = cohort(kN, sys_days{1980y / March / 1}, kI);
    run(pop, params, 2021y);

    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    const auto start = pop.get<episodes::Start>();
    const auto end = pop.get<episodes::End>();
    const auto state = pop.get<episodes::State>();
    for (std::size_t s = 0; s < 3; ++s) {
        const Exit& a = kExits[2 * s];
        const Exit& b = kExits[2 * s + 1];
        const double total_rate = a.rate + b.rate;
        std::vector<std::int64_t> durations;
        std::size_t total = 0;
        std::size_t to_a = 0;
        for (const PersonId p : pop.table<Persons>().row_ids()) {
            const auto g = groups[p];
            for (std::size_t k = 1; k < std::min<std::size_t>(5, g.size()); ++k) {
                if (state[g[k]] != a.from) {
                    continue;
                }
                ++total;
                if (end[g[k]]) {
                    durations.push_back((*end[g[k]] - start[g[k]]).count());
                    to_a += state[g[k + 1]] == a.to ? 1U : 0U;
                }
            }
        }
        const auto cdf = [&](std::int64_t n) { return 1.0 - std::exp(-total_rate * static_cast<double>(n)); };
        const double d = ks_distance(durations, total, cdf);
        const double n = static_cast<double>(durations.size());
        const double expected = n * a.rate / total_rate;
        const double gap = static_cast<double>(to_a) - expected;
        const double chi2 = gap * gap / expected + gap * gap / (n - expected);
        INFO("état " << static_cast<int>(a.from) << " : n = " << total << ", D = " << d << " (seuil "
                     << ks_threshold(total) << "), χ² = " << chi2);
        CHECK(total > 3'000);
        CHECK(total - durations.size() < 10);
        CHECK(d < ks_threshold(total));
        CHECK(chi2 < 10.8);
    }
}

TEST_CASE("moteur : un événement de plus ne décale ni les autres horloges ni le salaire", "[fast][engine]") {
    // Nombres aléatoires communs dans l'année. Le risque d'entrer en emploi est le
    // même en inactivité et au chômage. La référence fait des allers-retours entre
    // les deux, la réforme les supprime : l'horloge de l'emploi doit sonner le même
    // jour, et la première embauche avoir le même salaire.
    // Seule exception admise : l'horloge de l'emploi sonne le jour où prend effet un
    // aller-retour survenu plus tôt dans la même journée (un événement par jour).
    EngineParams reference = quiet_params();
    set_daily_rate(reference, kI, kE, 1.0 / 150.0);
    set_daily_rate(reference, kU, kE, 1.0 / 150.0);
    EngineParams reform = reference;
    set_daily_rate(reference, kI, kU, 1.0 / 60.0);
    set_daily_rate(reference, kU, kI, 1.0 / 40.0);

    constexpr Date kBirth = sys_days{1980y / March / 1};
    Population a = cohort(kN, kBirth, kI);
    Population b = cohort(kN, kBirth, kI);
    run(a, reference, 2020y);
    run(b, reform, 2020y);
    const std::vector<Trajectory> ta = trajectories(a);
    const std::vector<Trajectory> tb = trajectories(b);

    std::size_t shifted_ranks = 0;  // embauches précédées d'au moins un aller-retour
    std::size_t same_day = 0;
    std::size_t errors = 0;
    for (std::size_t i = 0; i < kN; ++i) {
        const auto& ea = ta[i].episodes;
        const auto& eb = tb[i].episodes;  // inactivité, puis emploi s'il y a embauche
        const bool hired_a = std::get<2>(ea.back()) == kE;
        const bool hired_b = eb.size() == 2;
        if (hired_a == hired_b && (!hired_a || ea.back() == eb.back())) {
            shifted_ranks += hired_a && ea.size() > 2 ? 1U : 0U;
            continue;
        }
        const bool collision = hired_b && std::ranges::any_of(ea, [&](const auto& e) {
            return std::get<0>(e) == std::get<0>(eb.back()) && std::get<2>(e) != kE;
        });
        (collision ? same_day : errors) += 1;
    }
    INFO("embauches après un aller-retour : " << shifted_ranks << ", même jour : " << same_day << ", écarts : "
                                              << errors);
    CHECK(errors == 0);
    CHECK(shifted_ranks > 1'000);
    // Attendu : environ N × 0,9 embauche × P(aller-retour plus tôt le même jour, ≈ 1/100).
    CHECK(same_day < 80);
}
