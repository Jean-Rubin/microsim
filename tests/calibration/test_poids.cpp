// Calage à rapports bornés et arrondi systématique (calibration/poids.hpp ; J5, tâche 9).

#include "microsim/calibration/poids.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/rng/streams.hpp"
#include "microsim/types.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <vector>

namespace {

using namespace microsim;

/// Uniformes reproductibles de ces tests.
double tirage(std::uint32_t graine, std::size_t unite, std::uint32_t rang) {
    const rng::StreamKey cle{rng::Seed{graine}, rng::StreamId::Calage, Year{2020}, rng::Replication{0}};
    return rng::uniform(cle, HouseholdId{static_cast<std::uint32_t>(unite)}, rng::EventRank{rang});
}

struct Probleme {
    Contributions z;
    std::vector<double> cibles;
    std::vector<double> echelle;  // somme des |z| de chaque marge
};

/// n unités, m marges creuses de signes mêlés, chacune `rarete` fois plus rare que la précédente, plus la taille.
/// Les cibles sont celles de rapports tirés dans l'intérieur des bornes : une solution existe.
Probleme probleme(std::uint32_t graine, std::size_t n, std::uint32_t m, const BornesRapport& b, double etalement,
                  double rarete = 1.0) {
    Probleme p{.z = {}, .cibles = std::vector<double>(m + 1, 0.0), .echelle = std::vector<double>(m + 1, 0.0)};
    const double bas = 1.0 - etalement * (1.0 - b.min);
    const double haut = 1.0 + etalement * (b.max - 1.0);
    for (std::size_t u = 0; u < n; ++u) {
        const double g = bas + (haut - bas) * tirage(graine, u, 0);
        const auto ajouter = [&](std::uint32_t j, double v) {
            p.z.ajouter(j, v);
            p.cibles[j] += g * v;
            p.echelle[j] += std::abs(v);
        };
        for (std::uint32_t j = 0; j < m; ++j) {
            if (tirage(graine, u, 1 + 2 * j) < 0.3 / std::pow(rarete, j)) {
                ajouter(j, 1000.0 * tirage(graine, u, 2 + 2 * j) - 400.0);
            }
        }
        ajouter(m, 1.0 + std::floor(4.0 * tirage(graine, u, 1000)));
        p.z.fermer_unite();
    }
    return p;
}

std::vector<double> sommes(const Probleme& p, const std::vector<double>& g) {
    std::vector<double> s(p.cibles.size(), 0.0);
    for (std::size_t u = 0; u < p.z.unites(); ++u) {
        for (const auto& [j, v] : p.z.de(u)) {
            s[j] += g[u] * v;
        }
    }
    return s;
}

}  // namespace

TEST_CASE("poids : marges vérifiées exactement, rapports dans leurs bornes", "[fast][calibration]") {
    rc::check("problème soluble : résolu, dans les bornes", [](std::uint32_t g) {
        const BornesRapport b{.min = 0.8 * tirage(g, 0, 2000), .max = 1.5 + 20.0 * tirage(g, 0, 2001)};
        const Probleme p = probleme(g, 300, 6, b, 0.5);
        const auto r = caler_rapports(p.z, p.cibles, b);
        RC_ASSERT(r.has_value());
        RC_ASSERT(std::ranges::all_of(r->rapports, [&](double x) { return x > b.min && x < b.max; }));
        const std::vector<double> s = sommes(p, r->rapports);
        for (std::size_t j = 0; j < s.size(); ++j) {
            RC_ASSERT(std::abs(s[j] - p.cibles[j]) <= 1e-9 * p.echelle[j]);
        }
    });
}

TEST_CASE("poids : marges déjà tenues, tous les rapports valent un", "[fast][calibration]") {
    Contributions z;
    std::vector<double> cibles(2, 0.0);
    for (std::size_t u = 0; u < 50; ++u) {
        const double v = tirage(7, u, 0);
        z.ajouter(0, v);
        z.ajouter(1, 1.0);
        z.fermer_unite();
        cibles[0] += v;
        cibles[1] += 1.0;
    }
    const auto r = caler_rapports(z, cibles, {0.2, 5.0});
    REQUIRE(r.has_value());
    CHECK(r->iterations == 0);
    for (const double g : r->rapports) {
        CHECK(g == Catch::Approx(1.0).epsilon(1e-12));
    }
}

TEST_CASE("poids : deux groupes, solution connue ; une marge répétée ne gêne pas", "[fast][calibration]") {
    // 30 unités du groupe A et 70 du groupe B. A doit peser 45, le total rester à 100 : 1,5 et 55/70.
    Contributions z;
    for (std::size_t u = 0; u < 100; ++u) {
        if (u < 30) {
            z.ajouter(0, 1.0);
            z.ajouter(1, 1.0);
        }
        z.ajouter(2, 1.0);
        z.fermer_unite();
    }
    const auto r = caler_rapports(z, std::vector{45.0, 45.0, 100.0}, {0.2, 5.0});
    REQUIRE(r.has_value());
    CHECK(r->rapports.front() == Catch::Approx(1.5).epsilon(1e-8));
    CHECK(r->rapports.back() == Catch::Approx(55.0 / 70.0).epsilon(1e-8));
}

TEST_CASE("poids : une marge impossible ou des marges incompatibles sont nommées", "[fast][calibration]") {
    Contributions z;
    for (std::size_t u = 0; u < 100; ++u) {
        if (u < 30) {
            z.ajouter(0, 1.0);
            z.ajouter(1, 1.0);
        }
        z.ajouter(2, 1.0);
        z.fermer_unite();
    }
    const auto echec = [&](std::vector<double> cibles, BornesRapport b) {
        const auto r = caler_rapports(z, cibles, b);
        REQUIRE_FALSE(r.has_value());
        return r.error();
    };
    // 30 unités à cinq fois leur poids au plus : 151 est hors d'atteinte.
    const EchecPoids seule = echec({151.0, 45.0, 100.0}, {0.2, 5.0});
    CHECK(seule.kind == EchecPoidsKind::MargeImpossible);
    CHECK(seule.marges == std::vector<std::uint32_t>{0});
    // Une marge sans aucune unité.
    const EchecPoids vide = echec({45.0, 45.0, 100.0, 1.0}, {0.2, 5.0});
    CHECK(vide.kind == EchecPoidsKind::MargeImpossible);
    CHECK(vide.marges == std::vector<std::uint32_t>{3});
    // Le même groupe ne peut pas peser à la fois 40 et 50.
    const EchecPoids deux = echec({40.0, 50.0, 100.0}, {0.2, 5.0});
    CHECK(deux.kind == EchecPoidsKind::NonConvergence);
    CHECK_FALSE(deux.marges.empty());

    CHECK_FALSE(bornes_valides({1.0, 5.0}));
    CHECK_FALSE(bornes_valides({-0.1, 5.0}));
    CHECK_FALSE(bornes_valides({0.2, 1.0}));
    CHECK(bornes_valides({0.0, 1.1}));
}

TEST_CASE("poids : 43 000 unités, convergence rapide quelles que soient les bornes", "[fast][long][calibration]") {
    // Taille de 10⁵ personnes, avec des marges de plus en plus rares, comme les âges élevés. L'objectif est une
    // somme de 43 000 termes : sans compensation, son bruit dépasse la baisse du dernier pas de Newton. La
    // recherche linéaire refuse alors ce pas : 48, 32 et 65 itérations pour ces trois graines, et un échec sur
    // une population réelle. Compensée, neuf itérations au plus, sur trente graines.
    for (const std::uint32_t graine : {14U, 18U, 30U}) {
        const Probleme p = probleme(graine, 43'000, 12, {0.2, 5.0}, 0.3, 1.6);
        for (const BornesRapport& b : {BornesRapport{0.2, 5.0}, BornesRapport{0.0, 100.0}}) {
            INFO("graine " << graine << ", rapport de " << b.min << " à " << b.max);
            const auto r = caler_rapports(p.z, p.cibles, b);
            REQUIRE(r.has_value());
            CHECK(r->iterations < 15);
        }
    }
}

TEST_CASE("arrondi : entiers qui encadrent le poids, total et espérance exacts", "[fast][calibration]") {
    constexpr std::size_t kUnites = 200;
    std::vector<double> poids(kUnites);
    for (std::size_t i = 0; i < kUnites; ++i) {
        poids[i] = i % 10 == 0 ? static_cast<double>(i % 4) : 3.0 * tirage(11, i, 0);  // des entiers aussi
    }
    const double total = std::accumulate(poids.begin(), poids.end(), 0.0);
    std::vector<std::uint32_t> ordre(kUnites);
    std::iota(ordre.begin(), ordre.end(), 0U);
    std::ranges::sort(ordre, {}, [](std::uint32_t i) { return tirage(12, i, 0); });

    // u parcourt une grille régulière : la moyenne des copies est l'intégrale en u, au pas de la grille près.
    // Chaque unité change de valeur au plus deux fois sur ]0, 1[ : erreur d'un pas par changement au plus.
    constexpr int kGrille = 2000;
    std::vector<double> moyenne(kUnites, 0.0);
    for (int k = 0; k < kGrille; ++k) {
        const auto copies = arrondi_systematique(poids, ordre, (k + 0.5) / kGrille);
        double somme = 0.0;
        for (std::size_t i = 0; i < kUnites; ++i) {
            REQUIRE(static_cast<double>(copies[i]) >= std::floor(poids[i]));
            REQUIRE(static_cast<double>(copies[i]) <= std::ceil(poids[i]));
            somme += copies[i];
            moyenne[i] += static_cast<double>(copies[i]) / kGrille;
        }
        REQUIRE(somme >= std::floor(total));
        REQUIRE(somme <= std::ceil(total));
    }
    for (std::size_t i = 0; i < kUnites; ++i) {
        INFO("unité " << i);
        CHECK(std::abs(moyenne[i] - poids[i]) <= 2.0 / kGrille);
    }
}
