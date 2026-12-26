// Emploi après le départ (J4 bis, tâche 5) : lois des deux risques, quotité et salaire, et absence
// d'effet sur tout ce qui précède le départ, sur les départs et sur les pensions propres.
//
// Lois : cohortes de personnes identiques, sans autre événement (quiet_params), graine fixée. La
// durée d'une situation, en jours, vérifie P(durée <= n) = 1 − exp(−H(n)) aux entiers, coupures
// comprises (engine/hazard.hpp) : la distance de Kolmogorov-Smirnov se compare à 1,95 / √N, soit
// α = 0,001 par test. Une situation en cours à l'horizon compte au-delà de toutes les autres.

#include "support/engine_support.hpp"
#include "support/ks.hpp"
#include "support/person_trajectory.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <omp.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;

constexpr rng::Seed kSeed{20'205};
constexpr auto kPrive = EpisodeState::EmploymentPrivate;
constexpr auto kRetraite = EpisodeState::Retirement;
/// Dernier salaire d'activité ; impair, pour que l'arrondi à la quotité compte.
constexpr Cents kSalaire{2'400'033};
constexpr std::size_t kN = 1'500;

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Retraités seuls dans leur ménage, nés le même jour, salariés du privé jusqu'à leur départ.
/// Avec `en_emploi`, ils ont repris un emploi le 1er janvier 2020.
Population retraites(std::size_t n, Date birth, Date depart, Diploma diploma = Diploma::Secondary,
                     bool en_emploi = false) {
    const Date t0 = ymd(2020, 1, 1);
    Population pop{2020y};
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p = add_person(pop, add_household(pop), birth, std::nullopt, Sex::Male);
        pop.get_mut<persons::Diploma>()[p] = diploma;
        add_episode(pop, p, depart - days{1'000}, depart, kPrive, kSalaire);
        add_episode(pop, p, depart, en_emploi ? std::optional{t0} : std::nullopt, kRetraite, Cents{0});
        if (en_emploi) {
            add_episode(pop, p, t0, std::nullopt, kPrive, Cents{1'200'000}, Quotite{50});
        }
    }
    return pop;
}

/// Risques constants, sans effet d'âge, d'ancienneté ni de diplôme.
EngineParams risques_constants(double reprise_par_jour, double arret_par_jour) {
    EngineParams p = quiet_params();
    p.cumul_emploi.reprise_annual_rates.fill(reprise_par_jour * hazard::kDaysPerYear);
    p.cumul_emploi.arret_annual_rates.fill(arret_par_jour * hazard::kDaysPerYear);
    p.cumul_emploi.anciennete_multiplier.fill(1.0);
    p.cumul_emploi.diploma_multiplier.fill(1.0);
    return p;
}

void simuler(Population& pop, const EngineParams& params, Year last_year, bool controles = false) {
    REQUIRE(check_params(params).has_value());
    const AnnualScheduler registre = make_annual_scheduler(params, reference_legislation());
    const auto r = simulate(pop, registre,
                            SimulationOptions{.seed = kSeed,
                                              .last_year = last_year,
                                              .validate = controles ? ValidateEachYear::Yes : ValidateEachYear::No,
                                              .audit = controles ? &reference_legislation() : nullptr});
    INFO((r ? std::string{"ok"} : std::to_string(static_cast<int>(r.error().year)) + " : " +
                                      describe(r.error().violations) + ", " + std::to_string(r.error().audit.size()) +
                                      " écarts d'audit"));
    REQUIRE(r.has_value());
}

/// Durées, en jours, d'une série d'épisodes ; une fin absente : épisode en cours.
struct Durees {
    std::vector<std::int64_t> finies;
    std::size_t total = 0;

    void ajouter(Date debut, std::optional<Date> fin) {
        ++total;
        if (fin) {
            finies.push_back((*fin - debut).count());
        }
    }
};

/// Épisodes commencés le jour `debut` ; durées comptées de `origine`, où commence l'exposition.
Durees durees_depuis(const Population& pop, Date debut, Date origine) {
    Durees d;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        if (pop.get<episodes::Start>()[e] == debut) {
            d.ajouter(origine, pop.get<episodes::End>()[e]);
        }
    }
    return d;
}

/// Compare des durées à la loi de risque cumulé `h`.
template <class RisqueCumule>
void verifier_loi(const Durees& d, RisqueCumule&& h) {
    const double ks = ks_distance(d.finies, d.total, [&](std::int64_t n) {
        return 1.0 - std::exp(-h(static_cast<double>(n)));
    });
    INFO("n = " << d.total << ", en cours : " << d.total - d.finies.size() << ", D = " << ks << " (seuil "
                << ks_threshold(d.total) << ")");
    CHECK(d.finies.size() > d.total * 9 / 10);
    CHECK(ks < ks_threshold(d.total));
}

/// Risque cumulé jusqu'au jour n d'un risque constant par morceaux : (début du morceau, risque par jour).
double cumul(const std::vector<std::pair<double, double>>& morceaux, double n) {
    double h = 0.0;
    for (std::size_t k = 0; k < morceaux.size(); ++k) {
        const double fin = k + 1 < morceaux.size() ? std::min(morceaux[k + 1].first, n) : n;
        h += morceaux[k].second * std::max(fin - morceaux[k].first, 0.0);
    }
    return h;
}

}  // namespace

TEST_CASE("emploi après le départ : loi de la reprise, par âge, ancienneté et diplôme",
          "[fast][engine][cumul_emploi]") {
    // Départ le 1/1/2019, exposition depuis le 1/1/2020, à 56 ans. Risque de base 1/500 par jour
    // avant 58 ans, 1/250 ensuite (jour 731). Ancienneté : × 2 avant deux ans (jours 0 à 365), × 0,5
    // jusqu'à quatre ans (jour 1 096), × 1 après. Diplôme : × 0,5, × 1 et × 1,5. Horizon : neuf ans,
    // avant l'âge de l'ASPA.
    const auto [diploma, m] = GENERATE(std::pair{Diploma::None, 0.5}, std::pair{Diploma::Secondary, 1.0},
                                       std::pair{Diploma::Higher, 1.5});
    const double jeune = 1.0 / 500.0;
    EngineParams params = risques_constants(jeune, 0.0);
    CumulEmploiParams& c = params.cumul_emploi;
    c.age_cuts = {years{58}, years{90}, years{91}};
    c.reprise_annual_rates[1] = 2.0 * jeune * hazard::kDaysPerYear;
    c.anciennete_cuts = {years{2}, years{4}};
    c.anciennete_multiplier = {2.0, 0.5, 1.0};
    c.diploma_multiplier = {0.5, 1.0, 1.5};
    const Date depart = ymd(2019, 1, 1);
    Population pop = retraites(kN, ymd(1964, 1, 1), depart, diploma);
    simuler(pop, params, 2028y);
    const std::vector<std::pair<double, double>> morceaux{
        {0.0, 2.0 * jeune * m}, {366.0, 0.5 * jeune * m}, {731.0, 0.5 * 2.0 * jeune * m}, {1096.0, 2.0 * jeune * m}};
    verifier_loi(durees_depuis(pop, depart, ymd(2020, 1, 1)), [&](double n) { return cumul(morceaux, n); });
}

TEST_CASE("emploi après le départ : loi de l'arrêt, par âge", "[fast][engine][cumul_emploi]") {
    // En emploi depuis le 1/1/2020 ; 56 ans le 1/7/2020 (jour 182), 61 ans le 1/7/2025 (jour 2 008).
    // Risques par jour : 1/2 000, 1/600, puis 1/200 ; ceux de la reprise, tous différents, ne
    // jouent pas. Horizon : neuf ans.
    EngineParams params = risques_constants(1.0 / 50.0, 0.0);
    params.cumul_emploi.age_cuts = {years{56}, years{61}, years{90}};
    params.cumul_emploi.arret_annual_rates = {hazard::kDaysPerYear / 2'000.0, hazard::kDaysPerYear / 600.0,
                                              hazard::kDaysPerYear / 200.0, 0.0};
    Population pop = retraites(kN, ymd(1964, 7, 1), ymd(2019, 8, 1), Diploma::Secondary, true);
    simuler(pop, params, 2028y);
    const std::vector<std::pair<double, double>> morceaux{
        {0.0, 1.0 / 2'000.0}, {182.0, 1.0 / 600.0}, {2'008.0, 1.0 / 200.0}};
    verifier_loi(durees_depuis(pop, ymd(2020, 1, 1), ymd(2020, 1, 1)), [&](double n) { return cumul(morceaux, n); });
}

TEST_CASE("emploi après le départ : reprises et arrêts successifs, sans mémoire", "[fast][engine][cumul_emploi]") {
    // Durées moyennes de 60 et 25 jours : plusieurs reprises dans la même année, donc plusieurs
    // rangs. Chaque épisode de rang 2 à 7 suit la loi de son état, quoi qu'il se soit passé avant.
    EngineParams params = risques_constants(1.0 / 60.0, 1.0 / 25.0);
    Population pop = retraites(kN, ymd(1958, 3, 1), ymd(2019, 12, 1));
    simuler(pop, params, 2022y);
    CHECK(describe(validate(pop)) == describe({}));
    const auto groups = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    Durees retraite;
    Durees emploi;
    std::size_t annee_max = 0;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const auto g = groups[p];
        std::size_t reprises_2020 = 0;
        for (std::size_t k = 1; k < g.size(); ++k) {
            const Date debut = pop.get<episodes::Start>()[g[k]];
            // Emploi, retraite, emploi, retraite… depuis la carrière et le premier épisode de retraite.
            REQUIRE(pop.get<episodes::State>()[g[k]] == (k % 2 == 1 ? kRetraite : kPrive));
            reprises_2020 += k % 2 == 0 && year_of(debut) == 2020y ? 1U : 0U;
            if (k >= 2 && k <= 7) {
                (k % 2 == 1 ? retraite : emploi).ajouter(debut, pop.get<episodes::End>()[g[k]]);
            }
        }
        annee_max = std::max(annee_max, reprises_2020);
    }
    CHECK(annee_max >= 6);
    verifier_loi(retraite, [](double n) { return n / 60.0; });
    verifier_loi(emploi, [](double n) { return n / 25.0; });
}

TEST_CASE("emploi après le départ : le risque court dès le jour du départ", "[fast][engine][cumul_emploi][omp]") {
    // 67 ans le 15/6/2020 : départ planifié au 1/7/2020 par le rejeu. Risque 1/100 par jour depuis
    // ce jour-là, une seconde horloge au 1er janvier 2021.
    Population avant{2020y};
    for (std::size_t i = 0; i < kN; ++i) {
        const PersonId p = add_person(avant, add_household(avant), ymd(1953, 6, 15), std::nullopt, Sex::Male);
        add_episode(avant, p, ymd(2019, 1, 1), std::nullopt, kPrive, kSalaire);
    }
    auto rejouee = rejouer_droits(PopulationBeforeReplay{std::move(avant)}, reference_legislation(), DepartureParams{},
                                  kSeed, rng::Replication{0});
    REQUIRE(rejouee.has_value());
    simuler(*rejouee, risques_constants(1.0 / 100.0, 0.0), 2022y);
    const Durees d = durees_depuis(*rejouee, ymd(2020, 7, 1), ymd(2020, 7, 1));
    REQUIRE(d.total == kN);
    CHECK(std::ranges::min(d.finies) >= 1);
    verifier_loi(d, [](double n) { return n / 100.0; });
}

TEST_CASE("emploi après le départ : quotité tirée, salaire du dernier emploi avant le départ",
          "[fast][engine][cumul_emploi]") {
    EngineParams params = risques_constants(1.0 / 30.0, 1.0 / 60.0);
    params.cumul_emploi.p_temps_partiel = 0.4;
    params.cumul_emploi.quotite_partielle = QuotiteRange{Quotite{35}, Quotite{74}};
    Population pop = retraites(kN, ymd(1958, 3, 1), ymd(2019, 12, 1));
    // Un agent public, au chômage avant son départ, et qui a déjà repris un emploi : son salaire
    // de référence reste celui de son dernier emploi d'avant le départ.
    const PersonId agent = add_person(pop, add_household(pop), ymd(1955, 5, 5));
    const Cents traitement{3'100'001};
    add_episode(pop, agent, ymd(1990, 1, 1), ymd(2000, 1, 1), kPrive, Cents{9'000'000});
    add_episode(pop, agent, ymd(2000, 1, 1), ymd(2017, 1, 1), EpisodeState::EmploymentFpSedentaire, traitement);
    add_episode(pop, agent, ymd(2017, 1, 1), ymd(2018, 1, 1), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, agent, ymd(2018, 1, 1), ymd(2018, 6, 4), kRetraite, Cents{0});
    add_episode(pop, agent, ymd(2018, 6, 4), std::nullopt, kPrive, Cents{500'000}, Quotite{20});
    // Qui n'a jamais travaillé n'a pas de salaire à reprendre.
    const PersonId inactif = add_person(pop, add_household(pop), ymd(1955, 5, 5));
    add_episode(pop, inactif, ymd(1980, 1, 1), ymd(2018, 1, 1), EpisodeState::Inactivity, Cents{0});
    add_episode(pop, inactif, ymd(2018, 1, 1), std::nullopt, kRetraite, Cents{0});

    simuler(pop, params, 2022y);
    std::vector<std::int64_t> partielles;
    std::size_t emplois = 0;
    std::size_t emplois_agent = 0;
    for (const EpisodeId e : pop.table<Episodes>().row_ids()) {
        const PersonId p = pop.get<episodes::Person>()[e];
        if (pop.get<episodes::Start>()[e] < ymd(2020, 1, 2)) {
            continue;
        }
        REQUIRE(p != inactif);
        if (pop.get<episodes::State>()[e] != kPrive) {
            continue;
        }
        ++emplois;
        emplois_agent += p == agent ? 1U : 0U;
        const std::int64_t q = pop.get<episodes::Quotite>()[e].value();
        const std::int64_t w = (p == agent ? traitement : kSalaire).value();
        CHECK(pop.get<episodes::Wage>()[e] == Cents{(w * q + 50) / 100});
        if (q != 100) {
            partielles.push_back(q);
        }
    }
    CHECK(emplois_agent > 3);
    // Part du temps partiel à quatre écarts-types binomiaux près (échec ≈ 6·10⁻⁵).
    const double n = static_cast<double>(emplois);
    const double part = static_cast<double>(partielles.size()) / n;
    INFO("emplois " << emplois << ", part à temps partiel " << part);
    CHECK(std::abs(part - 0.4) < 4.0 * std::sqrt(0.4 * 0.6 / n));
    // Uniforme sur 35, …, 74.
    CHECK(std::ranges::min(partielles) == 35);
    CHECK(std::ranges::max(partielles) == 74);
    const double d = ks_distance(partielles, partielles.size(), [](std::int64_t q) {
        return static_cast<double>(std::clamp<std::int64_t>(q - 34, 0, 40)) / 40.0;
    });
    CHECK(d < ks_threshold(partielles.size()));
}

TEST_CASE("emploi après le départ : résultats identiques avec 1 et 4 threads",
          "[fast][engine][cumul_emploi][omp]") {
    // Plus de 4 096 retraités : les tours passent par la région parallèle.
    const Population initial = retraites(5'000, ymd(1958, 3, 1), ymd(2019, 12, 1));
    const EngineParams params = risques_constants(1.0 / 100.0, 1.0 / 50.0);
    const int saved = omp_get_max_threads();
    omp_set_num_threads(1);
    Population one = initial;
    simuler(one, params, 2020y);
    omp_set_num_threads(4);
    Population four = initial;
    simuler(four, params, 2020y);
    omp_set_num_threads(saved);
    REQUIRE(one.size<Episodes>() > 2 * initial.size<Episodes>());
    CHECK(first_difference(one, four) == "");
}

namespace {

/// Ce que comptent les comparaisons avec et sans emploi après le départ.
struct Ecarts {
    std::size_t cumulants = 0;     ///< personnes qui ont repris un emploi
    std::size_t effets_tardifs = 0;  ///< dont : effet au régime général postérieur à la reprise
    std::size_t deces_en_emploi = 0;
    std::size_t aides = 0;         ///< personnes dont la réversion ou l'ASPA change
};

/// Même simulation avec les risques de `params`, puis sans : mêmes décès, départs, carrières d'avant
/// le départ, droits et pensions propres. Invariants et audit chaque année. Seules la réversion et
/// l'ASPA changent, et seulement pour qui travaille après son départ, ou dont un conjoint le fait.
/// Le salaire d'un emploi repris est celui du dernier emploi d'avant le départ, à la quotité.
Ecarts comparer_sans_emploi(EngineParams params, std::uint32_t households, Year last_year) {
    Population avec = replayed_population(kSeed, households, params);
    Population sans = avec;
    simuler(avec, params, last_year, true);
    sans_emploi_de_retraite(params);
    simuler(sans, params, last_year);
    const auto a = person_records(avec);
    const auto b = person_records(sans);
    REQUIRE(a.size() == b.size());

    std::vector<unsigned char> travaille(a.size(), 0);
    Ecarts out;
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("personne " << i);
        CHECK(a[i].person == b[i].person);
        CHECK(a[i].droits == b[i].droits);
        CHECK(a[i].points == b[i].points);
        CHECK(a[i].services_fp == b[i].services_fp);
        CHECK(a[i].legislation_log == b[i].legislation_log);
        const auto propres = [](const PersonRecord& r) {
            auto x = r.pensions;
            std::erase_if(x, [](const auto& y) { return std::get<1>(y) != PensionKind::DroitPropre; });
            return x;
        };
        CHECK(propres(a[i]) == propres(b[i]));

        const std::optional<Date> depart = std::get<11>(a[i].person);
        if (!depart) {
            CHECK(a[i].episodes == b[i].episodes);
            continue;
        }
        const std::size_t k = b[i].episodes.size() - 1;  // la retraite, un seul épisode sans emploi
        REQUIRE(a[i].episodes.size() > k);
        REQUIRE(std::get<0>(b[i].episodes[k]) == *depart);
        CHECK(std::equal(b[i].episodes.begin(), b[i].episodes.end() - 1, a[i].episodes.begin()));
        CHECK(std::get<0>(a[i].episodes[k]) == *depart);
        CHECK(std::get<1>(a[i].episodes.back()) == std::get<1>(b[i].episodes[k]));  // décès, ou en cours
        for (std::size_t j = k; j < a[i].episodes.size(); ++j) {
            CHECK(std::get<2>(a[i].episodes[j]) == ((j - k) % 2 == 0 ? kRetraite : kPrive));
        }
        if (a[i].episodes.size() == k + 1) {
            continue;
        }
        const auto emploi = std::find_if(b[i].episodes.rbegin() + 1, b[i].episodes.rend(),
                                         [](const auto& e) { return is_employment(std::get<2>(e)); });
        REQUIRE(emploi != b[i].episodes.rend());
        for (std::size_t j = k + 1; j < a[i].episodes.size(); j += 2) {
            const std::int64_t q = std::get<4>(a[i].episodes[j]).value();
            CHECK(std::get<3>(a[i].episodes[j]) == Cents{(std::get<3>(*emploi).value() * q + 50) / 100});
        }
        travaille[i] = 1;
        ++out.cumulants;
        out.deces_en_emploi += std::get<3>(a[i].person) && std::get<2>(a[i].episodes.back()) == kPrive ? 1U : 0U;
        out.effets_tardifs += std::ranges::any_of(propres(a[i]), [&](const auto& x) {
            return std::get<0>(x) == Regime::Rg && std::get<3>(x) > std::get<0>(a[i].episodes[k + 1]);
        }) ? 1U : 0U;
    }

    std::vector<unsigned char> concerne = travaille;
    for (const UnionId u : avec.table<Unions>().row_ids()) {
        const std::size_t x = avec.get<unions::PartnerA>()[u].value();
        const std::size_t y = avec.get<unions::PartnerB>()[u].value();
        concerne[x] |= travaille[y];
        concerne[y] |= travaille[x];
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].pensions != b[i].pensions || a[i].droits_reversion != b[i].droits_reversion ||
            a[i].allocations != b[i].allocations) {
            INFO("personne " << i);
            CHECK(concerne[i] != 0);
            ++out.aides;
        }
    }
    return out;
}

}  // namespace

TEST_CASE("emploi après le départ : rien d'autre ne change que la réversion et l'ASPA",
          "[fast][engine][cumul_emploi][omp]") {
    // Risques forts, pour que presque chaque retraité travaille un temps.
    EngineParams params;
    params.cumul_emploi.reprise_annual_rates.fill(0.8);
    params.cumul_emploi.arret_annual_rates.fill(0.8);
    const Ecarts e = comparer_sans_emploi(params, 100, 2027y);
    CHECK(e.cumulants > 60);
    CHECK(e.deces_en_emploi > 5);
    CHECK(e.aides > 0);
}
