// Cas types de l'essai technique, rejoués via l'adaptateur C++.
// Mêmes cas et même calcul à la main que legislation/essais/tests/test_essai_c.catala_fr.

#include "microsim/legislation/essai_c.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace {

using namespace microsim;
using namespace microsim::legislation;

constexpr Cents euros(std::int64_t e) { return Cents{e * 100}; }

TEST_CASE("Essai Catala-C : cas types par lot", "[fast][legislation]") {
    // Cas 1 : 20 000 € × 50 % × 86/172 = 5 000,00 € (exact).
    // Cas 2 : 10 000 € × 100/172 = 5 813,953… € → 5 813,95 € (arrondi au centime).
    // Cas 4 : sam nul → 0 €.
    const std::array sam{euros(20'000), euros(20'000), Cents{0}};
    const std::array trimestres{Trimestres{86}, Trimestres{100}, Trimestres{100}};
    std::array<Cents, 3> pension{};

    const auto r = essai_proratisation(sam, trimestres, EssaiContexte{}, pension);

    REQUIRE(r.has_value());
    CHECK(pension[0] == euros(5'000));
    CHECK(pension[1] == Cents{581'395});
    CHECK(pension[2] == Cents{0});
}

TEST_CASE("Essai Catala-C : redéfinition d'une variable contexte", "[fast][legislation]") {
    // Cas 3 (variante) : duree_requise = 160, taux par défaut 50 %.
    // 30 000 € × 0,5 = 15 000,00 € ; min(200, 160) / 160 = 1 → 15 000,00 €.
    const std::array sam{euros(30'000)};
    const std::array trimestres{Trimestres{200}};
    std::array<Cents, 1> pension{};

    const auto r = essai_proratisation(sam, trimestres, EssaiContexte{Trimestres{160}}, pension);

    REQUIRE(r.has_value());
    CHECK(pension[0] == euros(15'000));
}

TEST_CASE("Essai Catala-C : erreurs remontées sans interrompre le programme",
          "[fast][legislation]") {
    const std::array sam{euros(20'000)};
    const std::array trimestres{Trimestres{86}};
    std::array<Cents, 1> pension{};

    SECTION("division par zéro dans le code Catala") {
        const auto r = essai_proratisation(sam, trimestres, EssaiContexte{Trimestres{0}}, pension);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == LegislationError::DivisionByZero);

        // Le runtime reste utilisable après une erreur.
        REQUIRE(essai_proratisation(sam, trimestres, EssaiContexte{}, pension).has_value());
        CHECK(pension[0] == euros(5'000));
    }

    SECTION("colonnes de longueurs différentes") {
        std::array<Cents, 2> trop_long{};
        const auto r = essai_proratisation(sam, trimestres, EssaiContexte{}, trop_long);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == LegislationError::SizeMismatch);
    }
}

}  // namespace
