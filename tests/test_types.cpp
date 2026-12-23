#include "microsim/types.hpp"

#include <catch2/catch_test_macros.hpp>

#include <type_traits>

namespace {

using namespace microsim;

template <class A, class B>
concept Addable = requires(A a, B b) { a + b; };

template <class A, class B>
concept Comparable = requires(A a, B b) { a < b; };

// Garanties de compilation : ce sont elles qui comptent.
static_assert(Addable<Cents, Cents>);
static_assert(!Addable<Cents, Trimestres>, "euros et trimestres ne s'additionnent pas");
static_assert(!Addable<Cents, CentiPoints>, "euros et points ne s'additionnent pas");
static_assert(!Addable<Trimestres, Jours>, "trimestres et jours ne s'additionnent pas");
static_assert(!Addable<Taux, Trimestres>, "un taux n'est pas une durée");
static_assert(!Addable<Taux, Cents>, "un taux n'est pas un montant");
static_assert(!std::is_convertible_v<std::int32_t, Taux>);
static_assert(!Addable<Coefficient, Taux>, "millièmes et cent-millièmes ne s'additionnent pas");
static_assert(!std::is_convertible_v<std::int32_t, Jours>);
static_assert(!Addable<Trimestres, NombreEnfants>, "trimestres et enfants ne s'additionnent pas");
static_assert(!std::is_convertible_v<std::int32_t, NombreEnfants>);
static_assert(!Addable<Cents, std::int64_t>, "pas de conversion implicite depuis un entier nu");
static_assert(!Addable<PersonId, PersonId>, "un identifiant n'a pas d'arithmétique");
static_assert(!Comparable<PersonId, HouseholdId>, "identifiants d'entités différentes");
static_assert(!std::is_convertible_v<std::int64_t, Cents>);
static_assert(!std::is_convertible_v<Cents, std::int64_t>);
static_assert(std::is_trivially_copyable_v<Cents>, "colonnes copiables par memcpy");
static_assert(sizeof(Cents) == sizeof(std::int64_t), "aucun surcoût mémoire");
static_assert(sizeof(PersonId) == sizeof(std::uint32_t), "aucun surcoût mémoire");

}  // namespace

TEST_CASE("Cents : arithmétique exacte", "[fast][types]") {
    constexpr Cents a{1'234};
    constexpr Cents b{66};
    STATIC_REQUIRE(a + b == Cents{1'300});
    STATIC_REQUIRE(a - b == Cents{1'168});
    STATIC_REQUIRE(-a == Cents{-1'234});
    STATIC_REQUIRE(a * 3 == Cents{3'702});
    STATIC_REQUIRE(3 * a == a * 3);
    STATIC_REQUIRE(b < a);
}

TEST_CASE("Trimestres : cumul", "[fast][types]") {
    Trimestres total{};
    for (int annee = 0; annee < 10; ++annee) {
        total += Trimestres{4};
    }
    REQUIRE(total == Trimestres{40});
}

TEST_CASE("Id : invalide par défaut", "[fast][types]") {
    constexpr PersonId inconnu{};
    STATIC_REQUIRE_FALSE(inconnu.is_valid());
    STATIC_REQUIRE(inconnu == PersonId::invalid());
    STATIC_REQUIRE(PersonId{0}.is_valid());
    STATIC_REQUIRE(PersonId{1} < PersonId{2});
}
