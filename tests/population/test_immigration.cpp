// Volumes d'arrivées tirés du solde migratoire de l'Insee (J5, tâche 10, population/immigration.hpp).

#include "microsim/calibration/moments.hpp"
#include "microsim/population/immigration.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using Catch::Approx;

double somme(const FluxMigratoires::Annee& a) {
    double t = 0.0;
    for (const auto& par_age : a) {
        t = std::accumulate(par_age.begin(), par_age.end(), t);
    }
    return t;
}

std::vector<Moment> cibles_insee() {
    auto r = charger_moments(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cibles/population_insee.csv");
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Écart quadratique entre deux cumuls.
double distance(const std::vector<double>& cumul, const std::vector<double>& autre) {
    double d = 0.0;
    for (std::size_t i = 0; i < cumul.size(); ++i) {
        d += (cumul[i] - autre[i]) * (cumul[i] - autre[i]);
    }
    return d;
}

std::vector<double> cumuls(const std::vector<double>& x) {
    std::vector<double> c(x.size());
    std::partial_sum(x.begin(), x.end(), c.begin());
    return c;
}

}  // namespace

TEST_CASE("immigration : soldes négatifs compensés dans la génération", "[fast][immigration]") {
    using V = std::vector<double>;
    CHECK(arrivees_positives(V{}).empty());
    CHECK(arrivees_positives(V{0.0, 0.0}) == V{0.0, 0.0});
    CHECK(arrivees_positives(V{3.0, 0.0, 2.0}) == V{3.0, 0.0, 2.0});  // rien à compenser
    // Cumuls 3, 1, 4 : les deux premiers prennent leur moyenne, 2.
    CHECK(arrivees_positives(V{3.0, -2.0, 3.0}) == V{2.0, 0.0, 2.0});
    // Cumuls −5, 1 : le premier est ramené à zéro.
    CHECK(arrivees_positives(V{-5.0, 6.0}) == V{0.0, 1.0});
    CHECK(arrivees_positives(V{-1.0, -1.0}) == V{0.0, 0.0});  // total négatif : personne

    // Positives, et cumul au plus près : aucune autre suite positive ne fait mieux.
    CHECK(rc::check("projection sur les cumuls croissants", [] {
        const auto n = *rc::gen::inRange<std::size_t>(1, 12);
        const auto reels = [n] {
            const auto e = *rc::gen::container<std::vector<int>>(n, rc::gen::inRange(-100, 101));
            return std::vector<double>(e.begin(), e.end());
        };
        const std::vector<double> soldes = reels();
        const std::vector<double> x = arrivees_positives(soldes);
        RC_ASSERT(x.size() == n);
        RC_ASSERT(std::ranges::all_of(x, [](double v) { return v >= 0.0; }));
        std::vector<double> autre = reels();
        std::ranges::transform(autre, autre.begin(), [](double v) { return std::max(0.0, v); });
        RC_ASSERT(distance(cumuls(soldes), cumuls(x)) <= distance(cumuls(soldes), cumuls(autre)) + 1e-6);
    }));
}

TEST_CASE("immigration : volumes de l'Insee", "[fast][immigration]") {
    const auto cibles = cibles_insee();
    const auto f = flux_migratoires(cibles, Year{2020});
    REQUIRE(f.has_value());
    CHECK_FALSE(f->vide());
    CHECK(f->population_t0() == Approx(67'439'393.0).margin(20.0));

    double total = 0.0;
    for (int y = 2020; y < 2070; ++y) {
        for (const auto& par_age : f->de(Year{y})) {
            CHECK(std::ranges::all_of(par_age, [](double v) { return v >= 0.0; }));
        }
        total += somme(f->de(Year{y}));
    }
    // Soldes publiés de 2020 à 2069 : 7,73 millions ; 3 % de plus après la compensation par génération, parce que
    // le déficit des générations nées avant T0 l'est en partie par des arrivées antérieures. Calcul refait à part,
    // en Python, à partir du classeur : 7,96 millions.
    CHECK(total == Approx(7.96e6).epsilon(0.002));
    // La dernière année publiée vaut pour toutes les suivantes.
    CHECK(f->de(Year{2400}) == f->de(Year{2300}));
    // Aucune arrivée de 18 à 22 ans, où l'Insee voit des départs.
    for (const auto& par_age : f->de(Year{2040})) {
        CHECK(std::accumulate(par_age.begin() + 18, par_age.begin() + 23, 0.0) == 0.0);
    }
}

TEST_CASE("immigration : années sans détail, et cibles incomplètes", "[fast][immigration]") {
    const auto ligne = [](const char* nom, int annee, std::optional<Sex> sexe, int age, int valeur) {
        return Moment{.usage = UsageMoment::Entree,
                      .nom = nom,
                      .annee = Year{annee},
                      .sexe = sexe,
                      .age_min = age,
                      .age_max = age,
                      .valeur = Count{valeur},
                      .tolerance = Count{1},
                      .source = ""};
    };
    // 2020 : seul le total ; 2021 : trois hommes de 30 ans pour une femme de 40 ans.
    std::vector<Moment> m{ligne("population_1er_janvier", 2020, Sex::Male, 0, 600),
                          ligne("population_1er_janvier", 2020, Sex::Female, 0, 400),
                          ligne("population_1er_janvier", 2030, Sex::Female, 0, 999),
                          ligne("solde_migratoire", 2020, std::nullopt, 0, 8),
                          ligne("solde_migratoire", 2021, Sex::Male, 30, 3),
                          ligne("solde_migratoire", 2021, Sex::Female, 40, 1)};
    const auto f = flux_migratoires(m, Year{2020});
    REQUIRE(f.has_value());
    CHECK(f->population_t0() == 1000.0);
    CHECK(f->de(Year{2020})[0][30] == Approx(6.0));
    CHECK(f->de(Year{2020})[1][40] == Approx(2.0));
    CHECK(f->de(Year{2021})[0][30] == Approx(3.0));
    CHECK(somme(f->de(Year{2050})) == Approx(4.0));

    CHECK_FALSE(flux_migratoires(m, Year{2019}).has_value());  // ni population, ni solde
    auto sans_total = m;
    sans_total.erase(sans_total.begin() + 3);
    CHECK_FALSE(flux_migratoires(sans_total, Year{2020}).has_value());
    const std::vector<Moment> sans_detail(m.begin(), m.begin() + 4);
    CHECK_FALSE(flux_migratoires(sans_detail, Year{2020}).has_value());
    auto trop_vieux = m;
    trop_vieux.push_back(ligne("solde_migratoire", 2021, Sex::Male, 111, 1));
    CHECK_FALSE(flux_migratoires(trop_vieux, Year{2020}).has_value());
}
