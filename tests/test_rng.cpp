#include "microsim/rng/philox.hpp"
#include "microsim/rng/streams.hpp"

#include <catch2/catch_test_macros.hpp>

#include <Random123/philox.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::rng;

// --- Identifiants de flux : unicité et exhaustivité, à la compilation --------

constexpr bool all_values_distinct_and_nonzero() {
    for (std::size_t i = 0; i < kAllStreams.size(); ++i) {
        if (static_cast<std::uint16_t>(kAllStreams[i]) == 0) {
            return false;
        }
        for (std::size_t j = i + 1; j < kAllStreams.size(); ++j) {
            if (kAllStreams[i] == kAllStreams[j]) {
                return false;
            }
        }
    }
    return true;
}

constexpr bool all_names_distinct_and_nonempty() {
    for (std::size_t i = 0; i < kAllStreams.size(); ++i) {
        if (stream_name(kAllStreams[i]).empty()) {
            return false;
        }
        for (std::size_t j = i + 1; j < kAllStreams.size(); ++j) {
            if (stream_name(kAllStreams[i]) == stream_name(kAllStreams[j])) {
                return false;
            }
        }
    }
    return true;
}

// Nombre de valeurs de 16 bits auxquelles stream_name donne un nom, c'est-à-dire
// nombre de « case » du switch. Égal à kAllStreams.size() : la liste est exhaustive.
constexpr std::size_t count_named_values() {
    std::size_t n = 0;
    for (std::uint32_t v = 0; v <= 0xFFFFU; ++v) {
        if (!stream_name(static_cast<StreamId>(v)).empty()) {
            ++n;
        }
    }
    return n;
}

static_assert(all_values_distinct_and_nonzero(), "deux flux partagent une valeur, ou un flux vaut 0");
static_assert(all_names_distinct_and_nonempty(), "deux flux partagent un nom, ou un nom est vide");
static_assert(count_named_values() == kAllStreams.size(), "kAllStreams n'est pas exhaustive");

// --- Entiers forts : pas d'arithmétique, pas d'arguments intervertis ----------

template <class A, class B>
concept Addable = requires(A a, B b) { a + b; };

template <class... Args>
concept UniformCallable = requires(Args... args) { uniform(args...); };

static_assert(!Addable<EventRank, std::uint32_t>, "un rang n'a pas d'arithmétique");
static_assert(!Addable<DrawIndex, DrawIndex>);
static_assert(!std::is_convertible_v<std::uint32_t, EventRank>);
static_assert(!std::is_convertible_v<std::uint32_t, Seed>);
static_assert(UniformCallable<StreamKey, PersonId, EventRank, DrawIndex>);
static_assert(UniformCallable<StreamKey, HouseholdId, EventRank>);
static_assert(!UniformCallable<StreamKey, PersonId, DrawIndex, EventRank>, "rang et tirage intervertis");
static_assert(!UniformCallable<StreamKey, std::uint32_t, EventRank>, "identifiant nu");
static_assert(!UniformCallable<StreamKey, PersonId, std::uint32_t>, "rang nu");
static_assert(std::is_trivially_copyable_v<StreamKey>, "clé passée par valeur aux threads");

// --- Disposition des bits, aux bords des champs ------------------------------

using detail::CtrWords;
using detail::KeyWords;
using detail::make_counter;
using detail::make_key;
using detail::to_open_unit;

static_assert(make_key(Seed{0xDEADBEEFU}, StreamId::Mortalite, Year{2020}) ==
              KeyWords{0xDEADBEEFU, (2U << 16U) | 2020U});
static_assert(make_key(Seed{0}, StreamId::Mortalite, Year{0}) == KeyWords{0U, 0x0002'0000U});
static_assert(make_key(Seed{0xFFFF'FFFFU}, static_cast<StreamId>(0xFFFFU), Year::max()) ==
              KeyWords{0xFFFF'FFFFU, 0xFFFF'7FFFU});
static_assert(make_key(Seed{0}, StreamId::PopulationSynthetique, Year::max()) ==
              KeyWords{0U, 0x0001'7FFFU}, "l'année ne déborde pas sur le module");
static_assert(static_cast<int>(Year::max()) <= 0xFFFF, "toute année positive tient sur 16 bits");
static_assert(make_counter(EntityKind::Person, 0U, EventRank{0}, 0U) == CtrWords{0U, 0U, 0U, 0U});
static_assert(make_counter(EntityKind::Union, 0xFFFF'FFFEU, EventRank{0xFFFF'FFFFU}, 0x7FFF'FFFFU) ==
              CtrWords{0xFFFF'FFFEU, 0xFFFF'FFFFU, 0x7FFF'FFFFU, 2U});
static_assert(make_counter(EntityKind::Household, 7U, EventRank{3}, 1U) == CtrWords{7U, 3U, 1U, 1U});

// --- Conversion en uniforme --------------------------------------------------

static_assert(to_open_unit(0U, 0U) == 0x1p-53, "plus petite valeur : 2⁻⁵³");
static_assert(to_open_unit(0xFFFF'FFFFU, 0xFFFF'FFFFU) == 1.0 - 0x1p-53, "plus grande : 1 − 2⁻⁵³");
static_assert(to_open_unit(0U, 0U) > 0.0 && to_open_unit(0xFFFF'FFFFU, 0xFFFF'FFFFU) < 1.0);
static_assert(to_open_unit(0x8000'0000U, 0U) == 0.5 + 0x1p-53, "grille (2m + 1) · 2⁻⁵³");
static_assert(to_open_unit(0U, 0xFFFU) == 0x1p-53, "les 12 bits de poids faible sont ignorés");
static_assert(to_open_unit(0U, 0x1000U) == 3 * 0x1p-53);

// Pourquoi 52 bits et pas 53 : la variante naïve (m + 1/2) · 2⁻⁵³ avec m sur
// 53 bits demande 54 bits de mantisse, et s'arrondit à 1.0 pour m = 2⁵³ − 1.
constexpr double naive_53(std::uint64_t m) { return (static_cast<double>(m) + 0.5) * 0x1p-53; }
static_assert(naive_53((std::uint64_t{1} << 53U) - 1U) == 1.0, "la variante naïve atteint 1");

// --- Vecteurs de référence de Random123 ---------------------------------------

// Source : tests/kat_vectors de Random123 v1.14.0 (commit 726a093), lignes 27 à 29,
// au format « philox4x32 10 ctr[0..3] key[0..1] → sortie[0..3] ».
struct Kat {
    CtrWords ctr;
    KeyWords key;
    CtrWords expected;
};
constexpr std::array kPhilox4x32_10{
    Kat{{0x00000000U, 0x00000000U, 0x00000000U, 0x00000000U},
        {0x00000000U, 0x00000000U},
        {0x6627e8d5U, 0xe169c58dU, 0xbc57ac4cU, 0x9b00dbd8U}},
    Kat{{0xffffffffU, 0xffffffffU, 0xffffffffU, 0xffffffffU},
        {0xffffffffU, 0xffffffffU},
        {0x408f276dU, 0x41c83b0eU, 0xa20bc7c6U, 0x6d5451fdU}},
    Kat{{0x243f6a88U, 0x85a308d3U, 0x13198a2eU, 0x03707344U},
        {0xa4093822U, 0x299f31d0U},
        {0xd16cfe09U, 0x94fdccebU, 0x5001e420U, 0x24126ea1U}},
};

std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }

const StreamKey kKey{Seed{20'201'231}, StreamId::Mortalite, Year{2020}};

}  // namespace

TEST_CASE("Philox : vecteurs de référence de Random123", "[fast][rng]") {
    for (const Kat& kat : kPhilox4x32_10) {
        // Random123 appelé directement : l'intégration est correcte.
        const r123::Philox4x32 gen;
        const r123::Philox4x32::ctr_type c = {{kat.ctr[0], kat.ctr[1], kat.ctr[2], kat.ctr[3]}};
        const r123::Philox4x32::key_type k = {{kat.key[0], kat.key[1]}};
        const auto r = gen(c, k);
        CHECK(CtrWords{r.v[0], r.v[1], r.v[2], r.v[3]} == kat.expected);
        // Notre enveloppe : l'ordre des mots de la clé et du compteur est respecté.
        CHECK(detail::philox_block(kat.key, kat.ctr) == kat.expected);
    }
}

TEST_CASE("Philox : valeur figée de la disposition des bits", "[fast][rng]") {
    // Si ce test échoue, toutes les simulations changent : la disposition des
    // bits, la conversion ou la version de Random123 a été modifiée. On ne met
    // ces valeurs à jour que par une décision explicite, consignée dans le commit.
    // Valeurs recalculées indépendamment (Philox4x32-10 réécrit en Python, validé
    // sur les vecteurs de référence, puis disposition et conversion documentées
    // dans philox.hpp), et non recopiées de la sortie de ce test.
    CHECK(bits(uniform(kKey, PersonId{42}, EventRank{3})) == 0x3fec'bd83'a765'62fdU);
    CHECK(bits(uniform(kKey, PersonId{42}, EventRank{3}, DrawIndex{1})) == 0x3fe3'47e9'7548'ecf7U);
    CHECK(bits(uniform(kKey, HouseholdId{42}, EventRank{3})) == 0x3fe4'8fd4'f698'4db1U);
}

TEST_CASE("Philox : réplication dans ctr[3] 31..8, la réplication 0 inchangée", "[fast][rng]") {
    // Réplication 0 explicite : mêmes tirages que la clé sans réplication, donc
    // que toutes les simulations d'avant la tâche 10 (valeur figée ci-dessus).
    const StreamKey rep0{Seed{20'201'231}, StreamId::Mortalite, Year{2020}, Replication{0}};
    CHECK(rep0 == kKey);
    CHECK(bits(uniform(rep0, PersonId{42}, EventRank{3})) == 0x3fec'bd83'a765'62fdU);

    // Réplication r : ctr[3] = r << 8 | type d'entité, le reste inchangé.
    const StreamKey rep5{Seed{20'201'231}, StreamId::Mortalite, Year{2020}, Replication{5}};
    const CtrWords ctr{42U, 3U, 0U, (5U << 8U) | 1U};  // ménage 42, rang 3, bloc 0
    const auto w = detail::philox_block(kKey.words(), ctr);
    CHECK(bits(uniform(rep5, HouseholdId{42}, EventRank{3})) == bits(detail::lane(w, 0U)));
    CHECK(bits(uniform(rep5, HouseholdId{42}, EventRank{3}, DrawIndex{1})) == bits(detail::lane(w, 1U)));

    // Plus grande réplication admise : 2²⁴ − 1, sans empiéter sur le type d'entité.
    const StreamKey last{Seed{20'201'231}, StreamId::Mortalite, Year{2020}, Replication{kReplicationCount - 1U}};
    CHECK(last.replication_bits() == 0xFFFF'FF00U);
}

TEST_CASE("Philox : déterminisme et absence d'état", "[fast][rng]") {
    constexpr std::uint32_t kN = 1'000;
    std::vector<std::uint64_t> forward(kN);
    std::vector<std::uint64_t> backward(kN);
    for (std::uint32_t i = 0; i < kN; ++i) {
        forward[i] = bits(uniform(kKey, PersonId{i}, EventRank{0}, DrawIndex{i % 5}));
    }
    for (std::uint32_t i = kN; i-- > 0;) {
        backward[i] = bits(uniform(kKey, PersonId{i}, EventRank{0}, DrawIndex{i % 5}));
    }
    CHECK(forward == backward);

    // Une clé reconstruite à l'identique donne les mêmes tirages.
    const StreamKey same{Seed{20'201'231}, StreamId::Mortalite, Year{2020}};
    CHECK(same == kKey);
    CHECK(bits(uniform(same, PersonId{7}, EventRank{2})) == bits(uniform(kKey, PersonId{7}, EventRank{2})));
}

TEST_CASE("Philox : uniforms<N> coïncide avec uniform tirage par tirage", "[fast][rng]") {
    const auto five = uniforms<5>(kKey, PersonId{123}, EventRank{4});
    const auto four = uniforms<4>(kKey, PersonId{123}, EventRank{4});
    for (std::uint32_t j = 0; j < 5; ++j) {
        CHECK(bits(five[j]) == bits(uniform(kKey, PersonId{123}, EventRank{4}, DrawIndex{j})));
    }
    for (std::uint32_t j = 0; j < 4; ++j) {
        CHECK(bits(four[j]) == bits(five[j]));
    }
}

TEST_CASE("Philox : un champ différent donne une suite différente", "[fast][rng]") {
    // Pour chaque champ, deux suites de 1 000 tirages qui ne diffèrent que par
    // ce champ n'ont aucune valeur commune à la même position. Sur une grille de
    // 2⁵² valeurs, une coïncidence fortuite a une probabilité d'environ
    // 1 000 / 2⁵² ≈ 2·10⁻¹⁰ par champ.
    constexpr std::uint32_t kN = 1'000;
    auto no_common_position = [&](auto a, auto b) {
        for (std::uint32_t i = 0; i < kN; ++i) {
            if (bits(a(i)) == bits(b(i))) {
                return false;
            }
        }
        return true;
    };
    const StreamKey other_seed{Seed{20'201'232}, StreamId::Mortalite, Year{2020}};
    const StreamKey other_module{Seed{20'201'231}, StreamId::Naissances, Year{2020}};
    const StreamKey other_year{Seed{20'201'231}, StreamId::Mortalite, Year{2021}};
    auto base = [&](std::uint32_t i) { return uniform(kKey, PersonId{i}, EventRank{0}); };

    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(other_seed, PersonId{i}, EventRank{0}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(other_module, PersonId{i}, EventRank{0}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(other_year, PersonId{i}, EventRank{0}); }));
    const StreamKey other_replication{Seed{20'201'231}, StreamId::Mortalite, Year{2020}, Replication{1}};
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(other_replication, PersonId{i}, EventRank{0}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, HouseholdId{i}, EventRank{0}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, UnionId{i}, EventRank{0}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, PersonId{i}, EventRank{1}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, PersonId{i}, EventRank{0}, DrawIndex{1}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, PersonId{i}, EventRank{0}, DrawIndex{2}); }));
    CHECK(no_common_position(base, [&](std::uint32_t i) { return uniform(kKey, PersonId{i + 1}, EventRank{0}); }));
    // Identifiant fixé, rang variable : personne 1 contre personne 2.
    CHECK(no_common_position([&](std::uint32_t r) { return uniform(kKey, PersonId{1}, EventRank{r}); },
                             [&](std::uint32_t r) { return uniform(kKey, PersonId{2}, EventRank{r}); }));
}

TEST_CASE("Philox : aucune collision sur une grille de combinaisons", "[fast][rng]") {
    // 3 graines × 3 modules × 3 années × 2 types d'entité × 100 identifiants
    // × 4 rangs × 4 tirages = 86 400 valeurs, valeurs extrêmes des champs incluses.
    // Pour un générateur correct, la probabilité d'une collision fortuite sur la
    // grille de 2⁵² valeurs est d'environ n² / 2⁵³ ≈ 8·10⁻⁷.
    constexpr std::array seeds{Seed{0}, Seed{1}, Seed{0xFFFF'FFFFU}};
    constexpr std::array modules{StreamId::Mortalite, StreamId::Naissances, static_cast<StreamId>(0xFFFFU)};
    constexpr std::array years{Year{0}, Year{2020}, Year::max()};
    constexpr std::array ranks{EventRank{0}, EventRank{1}, EventRank{2}, EventRank{0xFFFF'FFFFU}};
    constexpr std::array draws{DrawIndex{0}, DrawIndex{1}, DrawIndex{2}, DrawIndex{0xFFFF'FFFFU}};
    std::vector<std::uint32_t> ids;
    for (std::uint32_t i = 0; i < 99; ++i) {
        ids.push_back(i);
    }
    ids.push_back(0xFFFF'FFFEU);  // plus grand identifiant valide

    std::vector<std::uint64_t> all;
    all.reserve(86'400);
    for (const Seed s : seeds) {
        for (const StreamId m : modules) {
            for (const Year y : years) {
                const StreamKey key{s, m, y};
                for (const std::uint32_t id : ids) {
                    for (const EventRank r : ranks) {
                        for (const DrawIndex d : draws) {
                            all.push_back(bits(uniform(key, PersonId{id}, r, d)));
                            all.push_back(bits(uniform(key, HouseholdId{id}, r, d)));
                        }
                    }
                }
            }
        }
    }
    REQUIRE(all.size() == 86'400);
    std::ranges::sort(all);
    CHECK(std::ranges::adjacent_find(all) == all.end());
}

namespace {

// Quantile de la loi du χ² à `df` degrés de liberté pour un quantile normal `z`,
// par l'approximation de Wilson–Hilferty (erreur relative < 1 % pour df ≈ 100).
double chi2_quantile(double df, double z) {
    const double a = 2.0 / (9.0 * df);
    const double c = 1.0 - a + z * std::sqrt(a);
    return df * c * c * c;
}

// Quantile normal 1 − 10⁻⁶. Tous les seuils ci-dessous laissent à un générateur
// correct une probabilité d'échec d'environ 10⁻⁶ (unilatéral) ou 2·10⁻⁶
// (bilatéral). La graine étant fixée, le test est déterministe : il passe ou
// échoue toujours, et le seuil a été fixé avant de voir le résultat.
constexpr double kZ = 4.753424;
// Pour les écarts à la moyenne, 5 écarts types (≈ 5,7·10⁻⁷ bilatéral).
constexpr double kSigmas = 5.0;

}  // namespace

TEST_CASE("Philox : contrôle statistique léger", "[fast][rng]") {
    // N = 2²⁰ uniformes : 2¹⁹ personnes × 2 tirages (les deux voies d'un même bloc).
    constexpr std::uint32_t kPersons = 1U << 19U;
    constexpr std::size_t kN = 2 * std::size_t{kPersons};
    const StreamKey key{Seed{1}, StreamId::MarcheTravail, Year{2030}};

    std::vector<double> lane0(kPersons);
    std::vector<double> lane1(kPersons);
    for (std::uint32_t i = 0; i < kPersons; ++i) {
        const auto u = uniforms<2>(key, PersonId{i}, EventRank{0});
        lane0[i] = u[0];
        lane1[i] = u[1];
    }
    const double n = static_cast<double>(kN);

    // Moyenne : E = 1/2, Var(U) = 1/12, écart type de la moyenne √(1/(12N)).
    double sum = 0.0;
    for (std::uint32_t i = 0; i < kPersons; ++i) {
        sum += lane0[i] + lane1[i];
    }
    const double mean = sum / n;
    CHECK(std::abs(mean - 0.5) < kSigmas * std::sqrt(1.0 / (12.0 * n)));

    // Variance : E[s²] = 1/12, Var(s²) ≈ (μ₄ − σ⁴)/N = (1/80 − 1/144)/N = 1/(180N).
    double ss = 0.0;
    for (std::uint32_t i = 0; i < kPersons; ++i) {
        ss += (lane0[i] - mean) * (lane0[i] - mean) + (lane1[i] - mean) * (lane1[i] - mean);
    }
    const double var = ss / (n - 1.0);
    CHECK(std::abs(var - 1.0 / 12.0) < kSigmas * std::sqrt(1.0 / (180.0 * n)));

    // χ² sur 100 classes, ddl = 99, bilatéral : la borne basse rejette une sortie
    // trop régulière (compteur mal mélangé), la borne haute une sortie non uniforme.
    {
        constexpr std::size_t kBins = 100;
        std::array<double, kBins> counts{};
        auto bin = [](double u) { return static_cast<std::size_t>(u * static_cast<double>(kBins)); };
        for (std::uint32_t i = 0; i < kPersons; ++i) {
            counts[bin(lane0[i])] += 1.0;
            counts[bin(lane1[i])] += 1.0;
        }
        const double expected = n / static_cast<double>(kBins);
        double chi2 = 0.0;
        for (const double c : counts) {
            chi2 += (c - expected) * (c - expected) / expected;
        }
        const double df = static_cast<double>(kBins - 1);
        INFO("χ² 1D = " << chi2);
        CHECK(chi2 > chi2_quantile(df, -kZ));
        CHECK(chi2 < chi2_quantile(df, kZ));
    }

    // χ² 10 × 10 sur les couples (voie 0, voie 1) d'un même appel Philox :
    // indépendance des deux uniformes d'un bloc. ddl = 99.
    {
        constexpr std::size_t kSide = 10;
        std::array<double, kSide * kSide> counts{};
        auto bin = [](double u) { return static_cast<std::size_t>(u * static_cast<double>(kSide)); };
        for (std::uint32_t i = 0; i < kPersons; ++i) {
            counts[bin(lane0[i]) * kSide + bin(lane1[i])] += 1.0;
        }
        const double expected = static_cast<double>(kPersons) / static_cast<double>(kSide * kSide);
        double chi2 = 0.0;
        for (const double c : counts) {
            chi2 += (c - expected) * (c - expected) / expected;
        }
        const double df = static_cast<double>(kSide * kSide - 1);
        INFO("χ² 2D = " << chi2);
        CHECK(chi2 > chi2_quantile(df, -kZ));
        CHECK(chi2 < chi2_quantile(df, kZ));
    }

    // Corrélation entre personnes voisines (i, i + 1) : sous indépendance,
    // r suit approximativement N(0, 1/n), d'où |r| < 5/√n.
    {
        const std::size_t pairs = kPersons - 1;
        double sxy = 0.0;
        double sxx = 0.0;
        double syy = 0.0;
        for (std::size_t i = 0; i < pairs; ++i) {
            const double x = lane0[i] - 0.5;
            const double y = lane0[i + 1] - 0.5;
            sxy += x * y;
            sxx += x * x;
            syy += y * y;
        }
        const double r = sxy / std::sqrt(sxx * syy);
        INFO("r = " << r);
        CHECK(std::abs(r) < kSigmas / std::sqrt(static_cast<double>(pairs)));
    }
}
