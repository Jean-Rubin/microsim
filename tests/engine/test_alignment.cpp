// Alignement démographique (tâche 7, engine/alignment.hpp) : solveur, totaux
// exacts recomptés dans la population, nombres aléatoires communs, cellules
// impossibles, θ = 1 retrouvé quand la cible est l'espérance, dérive de θ.
// Indépendance au nombre de threads : test_simulate_threads.cpp.

#include "microsim/calendar.hpp"
#include "microsim/engine/alignment.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/rng/philox.hpp"
#include "support/engine_support.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <tuple>
#include <variant>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20201};
constexpr double kInf = std::numeric_limits<double>::infinity();

/// Paramètres par défaut, cibles fictives sur [first, last], taux multipliés par `scale`.
EngineParams aligned_params(Year first, Year last, double scale = 1.0) {
    EngineParams p;
    p.alignment = fictive_alignment(p, first, last);
    for (TargetBand& t : p.alignment.targets) {
        std::get<TargetRate>(t.value).per_head *= scale;
    }
    REQUIRE(check_params(p).has_value());
    return p;
}

std::expected<void, YearFailure> run(Population& pop, const EngineParams& params, Year last,
                                     const HazardScales& scales = kUnitScales,
                                     AlignmentCheck check = AlignmentCheck::Report,
                                     ValidateEachYear v = ValidateEachYear::No) {
    const AnnualScheduler scheduler = make_annual_scheduler(params, reference_legislation());
    return simulate(pop, scheduler,
                    SimulationOptions{.seed = kSeed, .last_year = last, .scales = &scales, .validate = v,
                                      .alignment_check = check});
}

using CellKey = std::tuple<int, DemographicEvent, Sex, int>;  // année, événement, sexe, âge atteint

/// Événements recomptés dans la population, sans lire le journal : décès de
/// l'année t (date d'effet dans ]1er janvier t, 1er janvier t+1]) par sexe et âge
/// atteint ; naissances de l'année t par âge atteint de la mère (premier parent
/// enregistré de l'enfant : Births ajoute la mère d'abord).
std::map<CellKey, std::int64_t> recount(const Population& pop, Year first, Year last) {
    std::map<CellKey, std::int64_t> out;
    const auto birth = pop.get<persons::BirthDate>();
    const auto sex = pop.get<persons::Sex>();
    const auto death = pop.get<persons::DeathDate>();
    const auto year_of_event = [&](Date d) -> std::optional<Year> {
        const Year y = year_of(d - days{1});  // ]1er janvier t, 1er janvier t+1] → t
        if (y < first || y > last) {
            return std::nullopt;
        }
        return y;
    };
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (death[p]) {
            if (const auto y = year_of_event(*death[p])) {
                ++out[{static_cast<int>(*y), DemographicEvent::Death, sex[p], age_reached(*y, birth[p])}];
            }
        }
    }
    std::vector<PersonId> mother(pop.size<Persons>());
    const auto parent = pop.get<filiations::Parent>();
    const auto child = pop.get<filiations::Child>();
    for (const FiliationId f : pop.table<Filiations>().row_ids()) {
        if (!mother[child[f].value()].is_valid()) {
            mother[child[f].value()] = parent[f];
        }
    }
    for (const PersonId c : pop.table<Persons>().row_ids()) {
        if (mother[c.value()].is_valid()) {
            if (const auto y = year_of_event(birth[c])) {
                const PersonId m = mother[c.value()];
                ++out[{static_cast<int>(*y), DemographicEvent::Birth, sex[m], age_reached(*y, birth[m])}];
            }
        }
    }
    return out;
}

struct LogRow {
    int year;
    DemographicEvent event;
    Sex sex;
    int age_min, age_max;
    std::int64_t exposed, target, realized;
    double theta;
    AlignmentStatus status;
};

std::vector<LogRow> log_rows(const Population& pop) {
    std::vector<LogRow> out;
    for (const AlignmentLogId r : pop.table<AlignmentLog>().row_ids()) {
        out.push_back(LogRow{static_cast<int>(pop.get<alignment_log::Year>()[r]), pop.get<alignment_log::Event>()[r],
                             pop.get<alignment_log::Sex>()[r], pop.get<alignment_log::AgeMin>()[r],
                             pop.get<alignment_log::AgeMax>()[r], pop.get<alignment_log::Exposed>()[r].value(),
                             pop.get<alignment_log::Target>()[r].value(),
                             pop.get<alignment_log::Realized>()[r].value(), pop.get<alignment_log::Theta>()[r],
                             pop.get<alignment_log::Status>()[r]});
    }
    return out;
}

std::int64_t recounted(const std::map<CellKey, std::int64_t>& counts, const LogRow& r) {
    std::int64_t n = 0;
    for (int a = r.age_min; a <= r.age_max; ++a) {
        if (const auto it = counts.find({r.year, r.event, r.sex, a}); it != counts.end()) {
            n += it->second;
        }
    }
    return n;
}

Threshold thr(double t, std::uint32_t w, std::size_t i) {
    return Threshold{t, w, threshold_key(i, 0)};
}

}  // namespace

// --- Solveur --------------------------------------------------------------------

TEST_CASE("alignement : solveur, k seuils retenus exactement, θ intérieur au palier", "[fast][alignment]") {
    const rng::StreamKey key{kSeed, rng::StreamId::Mortalite, 2020y};
    std::vector<Threshold> t;
    for (std::uint32_t i = 0; i < 1000; ++i) {
        const double e = hazard::unit_exponential(rng::uniform(key, PersonId{i}, rng::EventRank{0}));
        t.push_back(thr(e / 0.3, 1, i));  // seuils entre 0 et ~30 : la cible 137 est dans les bornes
    }
    const CellSolution s = solve_cell(t, Count{137}, ThetaBounds{});
    CHECK(s.status == AlignmentStatus::Aligned);
    CHECK(s.realized == Count{137});
    REQUIRE(s.selected == 137);
    // Les retenus sont en tête (sans être triés : poids unitaires, sélection en O(n)).
    const double kth = std::ranges::max(std::span{t}.first(137), {}, &Threshold::t).t;
    const double next = std::ranges::min(std::span{t}.subspan(137), {}, &Threshold::t).t;
    CHECK(kth < s.theta);
    CHECK(s.theta < next);
    // θ décide les mêmes événements que la sélection.
    CHECK(std::ranges::count_if(t, [&](const Threshold& x) { return x.t <= s.theta; }) == 137);
}

TEST_CASE("alignement : solveur, égalités, seuils nuls et infinis, poids 2, bornes", "[fast][alignment]") {
    const ThetaBounds b{};
    SECTION("égalités départagées par la clé") {
        std::vector<Threshold> t{thr(0.5, 1, 4), thr(0.5, 1, 2), thr(0.5, 1, 3), thr(0.5, 1, 0)};
        const CellSolution s = solve_cell(t, Count{2}, b);
        CHECK(s.status == AlignmentStatus::Aligned);
        REQUIRE(s.selected == 2);
        CHECK(threshold_index(t[0].key) == 0);
        CHECK(threshold_index(t[1].key) == 2);
        CHECK(s.theta == 0.5);
    }
    SECTION("seuils nuls (forcés) et infinis (jamais)") {
        std::vector<Threshold> t{thr(0.0, 1, 0), thr(kInf, 1, 1), thr(0.0, 1, 2), thr(kInf, 1, 3)};
        const CellSolution low = solve_cell(t, Count{1}, b);
        CHECK(low.status == AlignmentStatus::CappedLow);
        CHECK(low.realized == Count{2});
        CHECK(low.theta == b.min);
        const CellSolution high = solve_cell(t, Count{3}, b);
        CHECK(high.status == AlignmentStatus::CappedHigh);
        CHECK(high.realized == Count{2});
        CHECK(high.theta == b.max);
        const CellSolution exact = solve_cell(t, Count{2}, b);
        CHECK(exact.status == AlignmentStatus::Aligned);
        CHECK(exact.theta == std::sqrt(b.min * b.max));
    }
    SECTION("aucune exposition") {
        std::vector<Threshold> none{thr(kInf, 1, 0)};
        CHECK(solve_cell(none, Count{1}, b).status == AlignmentStatus::NoExposure);
        CHECK(solve_cell(std::span<Threshold>{}, Count{1}, b).status == AlignmentStatus::NoExposure);
        const CellSolution zero = solve_cell(std::span<Threshold>{}, Count{0}, b);
        CHECK(zero.status == AlignmentStatus::Aligned);
        CHECK(zero.theta == 1.0);
    }
    SECTION("seuil marginal de poids 2 : écart de 1, valeur inférieure") {
        std::vector<Threshold> t{thr(0.5, 2, 0), thr(1.0, 1, 1), thr(2.0, 2, 2)};
        CHECK(solve_cell(t, Count{3}, b).status == AlignmentStatus::Aligned);
        const CellSolution four = solve_cell(t, Count{4}, b);
        CHECK(four.status == AlignmentStatus::AlignedOffByJump);
        CHECK(four.realized == Count{3});
        CHECK(four.selected == 2);
        CHECK((four.theta > 1.0 && four.theta < 2.0));
        const CellSolution one = solve_cell(t, Count{1}, b);
        CHECK(one.status == AlignmentStatus::AlignedOffByJump);
        CHECK(one.realized == Count{0});
        CHECK((one.theta >= b.min && one.theta < 0.5));
    }
    SECTION("seuil au-delà de θmax") {
        std::vector<Threshold> t{thr(20.0, 1, 0)};
        const CellSolution s = solve_cell(t, Count{1}, b);
        CHECK(s.status == AlignmentStatus::CappedHigh);
        CHECK(s.realized == Count{0});
    }
}

TEST_CASE("alignement : θ = 1 retrouvé quand la cible est l'espérance (solveur, 10⁵ seuils)", "[fast][alignment]") {
    // Λᵢ de type Gompertz (âges 0 à 100), Eᵢ exponentielles unité par Philox. Avec
    // la cible T = round(Σ pᵢ), pᵢ = 1 − exp(−Λᵢ), la statistique d'ordre θ̂ vérifie
    // N(θ̂) = T où N(θ) = Σ 1{Eᵢ <= θΛᵢ}. Méthode delta : θ̂ − 1 ≈ (T − N(1)) / N'(1),
    // avec Var N(1) = Σ pᵢ(1 − pᵢ) et E N'(1) = Σ Λᵢ exp(−Λᵢ). D'où
    // σθ = √(Σ pᵢ(1 − pᵢ)) / Σ Λᵢ exp(−Λᵢ) ; on exige |θ̂ − 1| <= 4σθ (le palier
    // et l'arrondi de T ajoutent moins de 1/Σ Λᵢ exp(−Λᵢ), négligeable).
    const rng::StreamKey key{kSeed, rng::StreamId::Mortalite, 2020y};
    constexpr std::uint32_t n = 100'000;
    std::vector<Threshold> t;
    t.reserve(n);
    double expected = 0.0, var = 0.0, slope = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const double age = 100.0 * static_cast<double>(i) / n;
        const double lambda = 4e-5 * std::exp(0.095 * age);
        const double p = 1.0 - std::exp(-lambda);
        expected += p;
        var += p * (1.0 - p);
        slope += lambda * std::exp(-lambda);
        const double e = hazard::unit_exponential(rng::uniform(key, PersonId{i}, rng::EventRank{0}));
        t.push_back(thr(activation_threshold(e, lambda), 1, i));
    }
    const CellSolution s = solve_cell(t, Count{std::llround(expected)}, ThetaBounds{});
    const double sigma = std::sqrt(var) / slope;
    INFO("θ = " << s.theta << ", σθ = " << sigma << ", cible " << std::llround(expected));
    CHECK(s.status == AlignmentStatus::Aligned);
    CHECK(std::abs(s.theta - 1.0) <= 4.0 * sigma);
}

TEST_CASE("alignement : paramètres incohérents refusés", "[fast][alignment]") {
    EngineParams p = aligned_params(2020y, 2021y);
    CHECK(check_params(p).has_value());
    SECTION("bandes chevauchantes") {
        p.alignment.targets.push_back(TargetBand{2020y, DemographicEvent::Death, Sex::Male, 50, 52, Count{1}});
        CHECK(!check_params(p).has_value());
    }
    SECTION("naissances d'un père") {
        p.alignment.targets.push_back(TargetBand{2025y, DemographicEvent::Birth, Sex::Male, 30, 30, Count{1}});
        CHECK(!check_params(p).has_value());
    }
    SECTION("bornes de θ") {
        p.alignment.theta = ThetaBounds{1.5, 10.0};
        CHECK(!check_params(p).has_value());
    }
    SECTION("taux négatif") {
        p.alignment.targets.push_back(TargetBand{2025y, DemographicEvent::Death, Sex::Male, 30, 30, TargetRate{-0.1}});
        CHECK(!check_params(p).has_value());
    }
}

// --- Moteur ---------------------------------------------------------------------

namespace {

/// Cibles fictives regroupées en bandes de `width` âges (moyenne des taux des âges
/// de la bande) : sur une petite population, une cellule d'un seul âge compte une
/// poignée de personnes, sa cible en taux s'arrondit à 0 et elle se retrouve
/// plafonnée (CappedLow) dès qu'un seuil passe sous θmin. Le regroupement déclaré
/// est la parade prévue (engine/alignment.hpp).
AlignmentParams pooled(const AlignmentParams& fine, int death_width, int birth_width) {
    AlignmentParams out;
    out.theta = fine.theta;
    std::map<std::tuple<int, DemographicEvent, Sex, int>, std::pair<double, int>> acc;  // somme, nombre
    for (const TargetBand& t : fine.targets) {
        const int w = t.event == DemographicEvent::Death ? death_width : birth_width;
        const int lo = t.age_min - t.age_min % w;
        auto& [sum, n] = acc[{static_cast<int>(t.year), t.event, t.sex, lo}];
        sum += std::get<TargetRate>(t.value).per_head;
        ++n;
    }
    for (const auto& [k, v] : acc) {
        const auto& [y, e, s, lo] = k;
        const int w = e == DemographicEvent::Death ? death_width : birth_width;
        out.targets.push_back(TargetBand{Year{y}, e, s, lo, std::min(lo + w - 1, kMaxAlignmentAge),
                                         TargetRate{v.first / v.second}});
    }
    return out;
}

}  // namespace

// [omp] : 1 000 foyers, la génération synthétique passe par sa région parallèle.
TEST_CASE("alignement : totaux exacts, recomptés dans la population, 2020-2021", "[fast][long][alignment][omp]") {
    // Bandes de 10 ans (décès) et de 5 ans (naissances), deux jeux de cibles : les
    // taux fictifs sans jumeaux, et les mêmes × 1,3 (cible loin de l'espérance de
    // base) avec jumeaux. Sans
    // jumeaux, toute ligne a réalisé = cible ; avec jumeaux (proportion forcée à
    // 20 % pour en avoir sur une petite population), |écart| <= 1, et seulement
    // si l'accouchement marginal est gémellaire (AlignedOffByJump). Le réalisé du
    // journal est toujours celui que l'on recompte dans la population.
    //
    // Seuls plafonnements admis, dans les bandes qui attendent moins d'un événement (par exemple 20-29 ans),
    // où l'arrondi donne 0 ou 1 : une cible nulle n'est pas atteignable dès qu'une personne de la bande a un
    // seuil Eᵢ/Λᵢ sous θmin (CappedLow, réalisé au plus juste : une ou deux personnes) ; une cible de 1 ne l'est
    // pas si toutes ont un seuil au-dessus de θmax (CappedHigh, personne).
    std::size_t off_total = 0;
    const Population initial = replayed_population(kSeed, 1'000);
    for (const auto& [scale, twins] : {std::pair{1.0, 0.0}, std::pair{1.3, 0.2}}) {
        {
            EngineParams params = aligned_params(2020y, 2021y, scale);
            params.alignment = pooled(params.alignment, 10, 5);
            params.fertility.p_twins = twins;
            REQUIRE(check_params(params).has_value());
            Population pop = initial;
            // validate (dont les invariants du journal) sur l'un des quatre jeux : coût.
            const auto r = run(pop, params, 2021y, kUnitScales, AlignmentCheck::Report,
                               scale == 1.0 && twins == 0.0 ? ValidateEachYear::Yes : ValidateEachYear::No);
            INFO("échelle " << scale << ", jumeaux " << twins);
            REQUIRE(r.has_value());

            const auto counts = recount(pop, 2020y, 2021y);
            std::size_t aligned = 0, capped = 0, off = 0;
            std::int64_t deaths = 0, births = 0;
            for (const LogRow& row : log_rows(pop)) {
                INFO("année " << row.year << ", âges " << row.age_min << "-" << row.age_max << ", exposés "
                              << row.exposed << ", cible " << row.target << ", θ " << row.theta);
                CHECK(recounted(counts, row) == row.realized);
                (row.event == DemographicEvent::Death ? deaths : births) += row.realized;
                switch (row.status) {
                    case AlignmentStatus::Aligned:
                        ++aligned;
                        CHECK(row.realized == row.target);
                        break;
                    case AlignmentStatus::AlignedOffByJump:
                        ++off;
                        CHECK(row.event == DemographicEvent::Birth);
                        CHECK(twins > 0.0);
                        CHECK(std::abs(row.realized - row.target) == 1);
                        break;
                    case AlignmentStatus::NoExposure:
                    case AlignmentStatus::CappedHigh:
                    case AlignmentStatus::CappedLow:
                        ++capped;
                        if (row.status == AlignmentStatus::CappedHigh) {
                            CHECK(row.target == 1);
                            CHECK(row.realized == 0);
                            CHECK(row.theta == params.alignment.theta.max);
                        } else {
                            CHECK(row.status == AlignmentStatus::CappedLow);
                            CHECK(row.target == 0);
                            CHECK(row.realized <= 2);
                            CHECK(row.theta == params.alignment.theta.min);
                        }
                        break;
                }
            }
            off_total += off;
            // Toutes les bandes visées sont journalisées, chaque année.
            CHECK(pop.size<AlignmentLog>() == params.alignment.targets.size());
            WARN("échelle " << scale << ", jumeaux " << twins << " : " << aligned << " bandes alignées, " << off
                            << " à un jumeau près, " << capped << " plafonnées ; " << deaths << " décès, "
                            << births << " naissances");
            CHECK(capped <= 2);
            CHECK(deaths > 50);
            CHECK(births > 25);
        }
    }
    CHECK(off_total > 0);  // le cas des jumeaux marginaux est bien exercé
}

TEST_CASE("alignement : nombres aléatoires communs, réforme du marché du travail", "[fast][long][alignment][omp]") {
    // Décès et naissances alignés ; la réforme divise par deux l'entrée en chômage
    // indemnisé. Les Λ de décès et de naissances ne dépendent pas du marché du
    // travail, les tirages sont les mêmes : θ, décès, naissances et journal
    // identiques.
    const EngineParams params = aligned_params(2020y, 2022y);
    const Population initial = replayed_population(kSeed, 250);
    Population reference = initial;
    Population reform = initial;
    HazardScales scales;
    scales.set_family(labour_family(EpisodeState::UnemploymentCompensated), 0.5);
    REQUIRE(run(reference, params, 2022y).has_value());
    REQUIRE(run(reform, params, 2022y, scales).has_value());

    CHECK(reference.size<Episodes>() != reform.size<Episodes>());  // la réforme agit
    REQUIRE(reference.size<Persons>() == reform.size<Persons>());
    CHECK(std::ranges::equal(reference.get<persons::DeathDate>(), reform.get<persons::DeathDate>()));
    CHECK(std::ranges::equal(reference.get<persons::BirthDate>(), reform.get<persons::BirthDate>()));
    CHECK(std::ranges::equal(reference.get<filiations::Parent>(), reform.get<filiations::Parent>()));
    CHECK(std::ranges::equal(reference.get<filiations::Child>(), reform.get<filiations::Child>()));
    CHECK(std::ranges::equal(reference.get<alignment_log::Theta>(), reform.get<alignment_log::Theta>()));
    CHECK(std::ranges::equal(reference.get<alignment_log::Realized>(), reform.get<alignment_log::Realized>()));
}

TEST_CASE("alignement : changer la cible d'une cellule ne change aucun décès hors de cette cellule",
          "[fast][long][alignment][omp]") {
    // Une seule année (sinon les décès changent les effectifs, donc les cibles en
    // taux, des années suivantes). Cellule modifiée : hommes d'âge atteint 70 à 79.
    const EngineParams base = aligned_params(2020y, 2020y);
    EngineParams changed = base;
    for (TargetBand& t : changed.alignment.targets) {
        if (t.event == DemographicEvent::Death && t.sex == Sex::Male && t.age_min >= 70 && t.age_max <= 79) {
            std::get<TargetRate>(t.value).per_head *= 1.5;
        }
    }
    // 1 500 foyers : une vingtaine d'hommes de cet âge meurent dans l'année.
    const Population initial = replayed_population(kSeed, 1'500);
    Population a = initial;
    Population b = initial;
    REQUIRE(run(a, base, 2020y).has_value());
    REQUIRE(run(b, changed, 2020y).has_value());
    std::size_t inside_differ = 0, outside_differ = 0;
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        const int age = age_reached(2020y, initial.get<persons::BirthDate>()[p]);
        const bool inside = initial.get<persons::Sex>()[p] == Sex::Male && age >= 70 && age <= 79;
        const bool differ = a.get<persons::DeathDate>()[p] != b.get<persons::DeathDate>()[p];
        (inside ? inside_differ : outside_differ) += differ ? 1U : 0U;
    }
    INFO("décès différents dans la cellule : " << inside_differ);
    CHECK(inside_differ > 0);
    CHECK(outside_differ == 0);
}

TEST_CASE("alignement : cellules impossibles plafonnées, signalées, et erreur en mode strict",
          "[fast][long][alignment][omp]") {
    // 2020 seulement, trois cibles impossibles :
    //   - hommes 40-49 ans, 1,5 décès par tête : plus que d'exposés → CappedHigh ;
    //   - femmes d'âge atteint 0 : nées en 2020, exposées à aucun risque l'année
    //     de leur naissance → NoExposure ;
    //   - femmes 60-99 ans, aucun décès, θ >= 1 : les décès au risque de base
    //     suffisent à dépasser la cible → CappedLow.
    EngineParams params;
    params.alignment.theta = ThetaBounds{1.0, 10.0};
    params.alignment.targets = {
        TargetBand{2020y, DemographicEvent::Death, Sex::Male, 40, 49, TargetRate{1.5}},
        TargetBand{2020y, DemographicEvent::Death, Sex::Female, 0, 0, Count{3}},
        TargetBand{2020y, DemographicEvent::Death, Sex::Female, 60, 99, Count{0}},
    };
    REQUIRE(check_params(params).has_value());
    const Population initial = replayed_population(kSeed, 250);

    Population reported = initial;
    REQUIRE(run(reported, params, 2020y).has_value());
    const auto rows = log_rows(reported);
    REQUIRE(rows.size() == 3);
    const auto find = [&](Sex s, int age_min) {
        return *std::ranges::find_if(rows, [&](const LogRow& r) { return r.sex == s && r.age_min == age_min; });
    };
    const LogRow high = find(Sex::Male, 40);
    CHECK(high.status == AlignmentStatus::CappedHigh);
    CHECK(high.theta == 10.0);
    CHECK(high.realized <= high.exposed);
    CHECK(high.target > high.exposed);
    const LogRow none = find(Sex::Female, 0);
    CHECK(none.status == AlignmentStatus::NoExposure);
    CHECK(none.exposed == 0);
    CHECK(none.realized == 0);
    const LogRow low = find(Sex::Female, 60);
    CHECK(low.status == AlignmentStatus::CappedLow);
    CHECK(low.theta == 1.0);
    CHECK(low.realized > 0);
    CHECK(validate(reported).empty());

    Population strict = initial;
    const auto r = run(strict, params, 2020y, kUnitScales, AlignmentCheck::Fail);
    REQUIRE(!r.has_value());
    CHECK(r.error().year == 2020y);
    CHECK(r.error().violations.empty());
    CHECK(r.error().alignment.size() == 3);
}

// --- Tests lents ----------------------------------------------------------------

namespace {

/// Λᵢ de décès sur 2020, recalculé hors du moteur (Gompertz par âge exact, coupé à
/// l'anniversaire, certain à ω), pour fixer des cibles égales à l'espérance.
double death_lambda(const MortalityParams& m, Sex sex, Date birth, Date from, Date to) {
    const Date omega = add_years(birth, m.omega);
    const auto rate_at = [&](Date d) {
        return d >= omega ? hazard::kInfinite : hazard::per_day(m.gompertz(sex, age_on(birth, d)));
    };
    const auto pieces =
        hazard::date_pieces(from, to, std::array<Date, 2>{next_birthday_after(birth, from), omega}, rate_at);
    return hazard::cumulative(pieces.view());
}

}  // namespace

// [full_size] : à 10⁴ personnes, aucune cellule n'atteint 20 décès attendus et le
// test n'a plus de puissance ; écarté sous sanitizers (support/test_scale.hpp).
TEST_CASE("alignement : θ = 1 retrouvé par cellule, cible = espérance sans alignement, 10⁵ personnes",
          "[slow][alignment][omp][full_size]") {
    if constexpr (kSanitizedBuild) {
        SKIP("statistique à 10⁵ personnes : vérifiée dans les builds sans sanitizers");
    }
    // Cible de chaque cellule (sexe × âge atteint) de décès en 2020 : T = round(Σ pᵢ).
    // Par cellule, zc = (θc − 1)/σc avec σc de la méthode delta (voir le test du
    // solveur). On ne garde que les cellules d'au moins 20 décès attendus (loi de
    // θc proche de la normale) ; Σ zc² suit alors à peu près un χ² à C degrés de
    // liberté, et on exige Σ zc² sous son quantile 99,9 % (Wilson-Hilferty). Un
    // test à 4σ cellule par cellule multiplierait les faux positifs.
    const Population initial = replayed_population(kSeed, 45'000);
    const EngineParams base{};
    const Date jan1 = first_day_of(2020y);
    const Date next = first_day_of(2021y);
    struct Acc {
        double expected = 0.0, var = 0.0, slope = 0.0;
    };
    std::map<std::pair<Sex, int>, Acc> cells;
    for (const PersonId p : initial.table<Persons>().row_ids()) {
        if (initial.get<persons::DeathDate>()[p]) {
            continue;
        }
        const Sex s = initial.get<persons::Sex>()[p];
        const Date b = initial.get<persons::BirthDate>()[p];
        const double lambda = death_lambda(base.mortality, s, b, jan1, next);
        Acc& a = cells[{s, age_reached(2020y, b)}];
        const double q = lambda == hazard::kInfinite ? 1.0 : 1.0 - std::exp(-lambda);
        a.expected += q;
        a.var += q * (1.0 - q);
        a.slope += lambda == hazard::kInfinite ? 0.0 : lambda * std::exp(-lambda);
    }
    EngineParams params;
    for (const auto& [cell, a] : cells) {
        if (a.expected >= 20.0) {
            params.alignment.targets.push_back(TargetBand{2020y, DemographicEvent::Death, cell.first, cell.second,
                                                          cell.second, Count{std::llround(a.expected)}});
        }
    }
    REQUIRE(check_params(params).has_value());
    Population pop = initial;
    REQUIRE(run(pop, params, 2020y).has_value());
    double chi2 = 0.0;
    std::size_t c = 0;
    for (const LogRow& r : log_rows(pop)) {
        REQUIRE(r.status == AlignmentStatus::Aligned);
        const Acc& a = cells.at({r.sex, r.age_min});
        const double z = (r.theta - 1.0) / (std::sqrt(a.var) / a.slope);
        chi2 += z * z;
        ++c;
    }
    const double k = static_cast<double>(c);
    const double q999 = k * std::pow(1.0 - 2.0 / (9.0 * k) + 3.09 * std::sqrt(2.0 / (9.0 * k)), 3.0);
    WARN(c << " cellules ; Σ z² = " << chi2 << ", quantile 99,9 % : " << q999);
    REQUIRE(c >= 30);
    CHECK(chi2 <= q999);
}

TEST_CASE("alignement : dérive de θ sous les cibles fictives, 10⁵ personnes, 2020-2070, temps mesuré",
          "[slow][alignment][omp]") {
    // Les cibles fictives de décès baissent de 1 % par an (fictive_alignment) : à
    // risque de base inchangé, θ d'une cellule suit 0,99^(t − 2020) à une constante
    // de cellule près (âges <= 80 : quotients petits, θ ∝ cible). Régression de
    // log θ sur l'année avec un effet fixe par cellule, pondérée par les décès
    // réalisés (Var log θ ≈ 1/k) : pente attendue log 0,99 ≈ −0,01005. Tolérance
    // 4 erreurs-types de la pente, calculées sur les résidus.
    // Seules comptent les cellules qui attendent au moins un décès : leur cible n'est jamais arrondie à 0. En
    // dessous, les années sans décès n'ont pas de log θ, et les écarter tire la pente vers 0 (à 10⁴ personnes,
    // −0,004 à −0,007 au lieu de −0,010).
    const EngineParams params = aligned_params(2020y, 2070y);
    std::map<std::tuple<int, Sex, int>, double> death_rates;  // (année, sexe, âge) → taux visé
    for (const TargetBand& band : params.alignment.targets) {
        if (band.event == DemographicEvent::Death) {
            death_rates[{static_cast<int>(band.year), band.sex, band.age_min}] =
                std::get<TargetRate>(band.value).per_head;
        }
    }
    const EngineParams plain{};
    // 10⁴ personnes sous sanitizers (support/test_scale.hpp) : la tolérance
    // s'étalonne sur l'erreur-type de la pente.
    const Population initial = replayed_population(kSeed, slow_test_size(45'000));

    Population unaligned = initial;
    auto t = steady_clock::now();
    REQUIRE(run(unaligned, plain, 2070y).has_value());
    const double t_plain = duration<double>(steady_clock::now() - t).count();

    Population pop = initial;
    t = steady_clock::now();
    REQUIRE(run(pop, params, 2070y).has_value());
    const double t_aligned = duration<double>(steady_clock::now() - t).count();
    CHECK(validate(pop).empty());

    std::map<std::pair<Sex, int>, std::vector<std::tuple<double, double, double>>> series;  // (t, log θ, poids)
    std::size_t capped = 0;
    std::map<std::tuple<DemographicEvent, AlignmentStatus, bool>, std::size_t> capped_by;  // (…, cible nulle)
    for (const LogRow& r : log_rows(pop)) {
        if (is_alignment_failure(r.status)) {
            ++capped;
            ++capped_by[{r.event, r.status, r.target == 0}];
            continue;
        }
        if (r.event == DemographicEvent::Death && r.age_max <= 80 &&
            death_rates.at({r.year, r.sex, r.age_min}) * static_cast<double>(r.exposed) >= 1.0) {
            REQUIRE(r.realized > 0);
            series[{r.sex, r.age_min}].emplace_back(r.year - 2020, std::log(r.theta),
                                                    static_cast<double>(r.realized));
        }
    }
    double sxy = 0.0, sxx = 0.0;
    for (auto& [cell, obs] : series) {
        double w = 0.0, mx = 0.0, my = 0.0;
        for (const auto& [x, y, wt] : obs) {
            w += wt;
            mx += wt * x;
            my += wt * y;
        }
        mx /= w;
        my /= w;
        for (auto& [x, y, wt] : obs) {
            x -= mx;
            y -= my;
            sxy += wt * x * y;
            sxx += wt * x * x;
        }
    }
    const double slope = sxy / sxx;
    double rss = 0.0, n_obs = 0.0;
    for (const auto& [cell, obs] : series) {
        for (const auto& [x, y, wt] : obs) {
            rss += wt * (y - slope * x) * (y - slope * x);
            n_obs += 1.0;
        }
    }
    const double se = std::sqrt(rss / (n_obs - static_cast<double>(series.size()) - 1.0) / sxx);
    WARN("pente de log θ : " << slope << " (attendu " << std::log(0.99) << "), erreur-type " << se << " ; "
                             << capped << " cellules plafonnées sur " << pop.size<AlignmentLog>()
                             << "\nmoteur sans alignement " << t_plain << " s, avec " << t_aligned << " s");
    for (const auto& [k, count] : capped_by) {
        const auto& [event, status, zero] = k;
        WARN("plafonnées : " << (event == DemographicEvent::Death ? "décès" : "naissances") << ", statut "
                             << static_cast<int>(status) << (zero ? ", cible nulle" : ", cible > 0") << " : " << count);
    }
    CHECK(std::abs(slope - std::log(0.99)) <= 4.0 * se);
}

TEST_CASE("alignement : arrondi des cibles réparti entre les bandes et les années", "[fast][alignment]") {
    // Vingt bandes qui attendent chacune 0,3 décès : aucune n'en aurait si l'on arrondissait bande par bande.
    AlignmentParams p;
    for (int y = 2020; y < 2070; ++y) {
        for (const Sex s : {Sex::Male, Sex::Female}) {
            for (int a = 1; a <= 20; ++a) {
                p.targets.push_back(TargetBand{Year{y}, DemographicEvent::Death, s, a, a, TargetRate{0.003}});
            }
        }
        p.targets.push_back(TargetBand{Year{y}, DemographicEvent::Death, Sex::Male, 21, 21, Count{7}});
    }
    std::array<std::int64_t, 20> par_bande{};
    std::int64_t cumul = 0;
    for (int y = 2020; y < 2070; ++y) {
        const YearTargets t{p, Year{y}, DemographicEvent::Death};
        const std::vector<Count> exposed(t.bands().size(), Count{100});
        const std::vector<Count> n = round_targets(t, exposed);
        REQUIRE(n.size() == 41);
        std::int64_t hommes = 0, femmes = 0;
        for (std::size_t b = 0; b < 20; ++b) {
            REQUIRE((n[b] == Count{0} || n[b] == Count{1}));  // à moins d'une unité de 0,3
            hommes += n[b].value();
            femmes += n[21 + b].value();
            par_bande[b] += n[b].value();
        }
        // Une bande ne dépend pas des autres : leur somme s'écarte un peu de 6, jamais de plus de 2.
        CHECK(std::abs(hommes - 6) <= 2);
        CHECK(std::abs(femmes - 6) <= 2);
        cumul += hommes + femmes;
        CHECK(n[20] == Count{7});  // une cible en compte reste telle quelle
    }
    CHECK(std::abs(cumul - 600) <= 5);  // 600 décès attendus : les écarts se compensent
    // En 50 ans, 15 décès attendus dans chaque bande : aucune n'est oubliée.
    for (const std::int64_t n : par_bande) {
        CHECK(n >= 13);
        CHECK(n <= 17);
    }
}
