#pragma once

// Générateur aléatoire à compteur : Philox4x32-10 (Random123), SPEC.md § 9.
//
// Un tirage est une fonction pure de (graine, module, année, entité, rang,
// indice de tirage) : ni état, ni variable globale, ni allocation, ni
// exception. On peut l'appeler depuis n'importe quel thread, dans n'importe
// quel ordre : les résultats ne dépendent pas du nombre de threads.
//
// Disposition des bits (clé 2 × 32 bits, compteur 4 × 32 bits) :
//
//   key[0]          graine                     Seed       (32 bits)
//   key[1] 31..16   module                     StreamId   (16 bits)
//   key[1] 15..0    année                      0..32767   (16 bits ; 32767 = year::max())
//   ctr[0]          identifiant de l'entité    PersonId…  (32 bits, invalide refusé)
//   ctr[1]          rang de l'événement        EventRank  (32 bits)
//   ctr[2]          bloc = tirage / 2          DrawIndex  (31 bits utiles)
//   ctr[3]  7..0    type d'entité              EntityKind (8 bits)
//   ctr[3] 31..8    réplication                Replication (24 bits, tâche 10)
//
// La réplication 0 laisse ctr[3] 31..8 à 0 : ses tirages sont exactement ceux
// d'avant la tâche 10. Placée dans le compteur plutôt que dérivée de la graine
// (graine + r), elle ne peut pas collisionner avec une autre graine.
//
// Chaque champ occupe une plage de bits disjointe, de largeur au moins égale
// à son domaine : deux combinaisons distinctes donnent un couple (clé,
// compteur) distinct, ou le même couple avec une voie différente. Un appel
// Philox rend 4 mots, soit 2 uniformes : le tirage d est la voie d % 2 du bloc
// d / 2 (voie 0 : mots 0 et 1 ; voie 1 : mots 2 et 3).
//
// Discipline d'appel (la seule source de répétition possible) : au sein d'un
// module et d'une année, un même (entité, rang, tirage) ne sert qu'à un seul
// besoin. Convention du moteur temporel : le tirage est l'indice du risque
// concurrent, le rang compte les réalisations de ce risque dans l'année
// (SPEC.md § 3.2 et § 9, engine/draws.hpp).

#include "microsim/rng/streams.hpp"
#include "microsim/types.hpp"

#include <Random123/philox.h>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace microsim::rng {

/// Graine du scénario. Entier fort, sans arithmétique.
enum class Seed : std::uint32_t {};
/// Rang de l'événement de l'individu dans l'année.
enum class EventRank : std::uint32_t {};
/// Indice du tirage quand un événement demande plusieurs uniformes.
enum class DrawIndex : std::uint32_t {};
/// Réplication d'un scénario (flux indépendants, même graine). 24 bits.
enum class Replication : std::uint32_t {};
inline constexpr std::uint32_t kReplicationCount = 1U << 24U;

/// Type d'entité porté par le compteur : la personne 5 et le ménage 5 d'un
/// même module ont des flux différents.
enum class EntityKind : std::uint8_t { Person = 0, Household = 1, Union = 2 };

template <class IdT>
inline constexpr bool kIsRngEntity = false;
template <>
inline constexpr bool kIsRngEntity<PersonId> = true;
template <>
inline constexpr bool kIsRngEntity<HouseholdId> = true;
template <>
inline constexpr bool kIsRngEntity<UnionId> = true;

/// Identifiants pour lesquels on peut tirer un flux.
template <class IdT>
concept RngEntity = kIsRngEntity<IdT>;

template <RngEntity IdT>
inline constexpr EntityKind kEntityKind = EntityKind::Person;
template <>
inline constexpr EntityKind kEntityKind<HouseholdId> = EntityKind::Household;
template <>
inline constexpr EntityKind kEntityKind<UnionId> = EntityKind::Union;

namespace detail {

using KeyWords = std::array<std::uint32_t, 2>;
using CtrWords = std::array<std::uint32_t, 4>;

inline constexpr int kMinYear = 0;
// std::chrono::year ne dépasse pas 32767 : le champ de 16 bits couvre tout son domaine positif.
inline constexpr int kMaxYear = static_cast<int>(Year::max());

[[nodiscard]] constexpr KeyWords make_key(Seed seed, StreamId stream, Year year) noexcept {
    const int y = static_cast<int>(year);
    assert(y >= kMinYear && y <= kMaxYear && "année négative");
    return {static_cast<std::uint32_t>(seed),
            (static_cast<std::uint32_t>(stream) << 16U) | static_cast<std::uint32_t>(y)};
}

[[nodiscard]] constexpr CtrWords make_counter(EntityKind kind, std::uint32_t id, EventRank rank,
                                              std::uint32_t block, std::uint32_t replication_bits = 0) noexcept {
    return {id, static_cast<std::uint32_t>(rank), block, replication_bits | static_cast<std::uint32_t>(kind)};
}

/// Deux mots de 32 bits → uniforme dans ]0, 1[, exacte, sur la grille
/// (2m + 1) · 2⁻⁵³ avec m sur 52 bits : 2⁻⁵³ ≤ u ≤ 1 − 2⁻⁵³.
/// 2m + 1 < 2⁵³ est représentable exactement, et la multiplication par une
/// puissance de 2 n'arrondit pas : ni 0 ni 1 ne peuvent sortir. La grille est
/// symétrique, donc 1 − u est lui aussi dans ]0, 1[.
[[nodiscard]] constexpr double to_open_unit(std::uint32_t hi, std::uint32_t lo) noexcept {
    const std::uint64_t x = (static_cast<std::uint64_t>(hi) << 32U) | lo;
    const std::uint64_t m = x >> 12U;
    return static_cast<double>(2U * m + 1U) * 0x1p-53;
}

/// Un appel Philox4x32-10 : le seul endroit où les types de Random123 apparaissent.
[[nodiscard]] inline CtrWords philox_block(const KeyWords& key, const CtrWords& ctr) noexcept {
    const r123::Philox4x32 gen;
    const r123::Philox4x32::ctr_type c = {{ctr[0], ctr[1], ctr[2], ctr[3]}};
    const r123::Philox4x32::key_type k = {{key[0], key[1]}};
    const r123::Philox4x32::ctr_type r = gen(c, k);
    return {r.v[0], r.v[1], r.v[2], r.v[3]};
}

[[nodiscard]] constexpr double lane(const CtrWords& w, std::uint32_t l) noexcept {
    return to_open_unit(w[2U * l], w[2U * l + 1U]);
}

}  // namespace detail

/// Clé d'un flux (graine, module, année, réplication), à construire une fois par
/// passe d'un module sur une année, hors de la boucle chaude. La réplication
/// n'entre pas dans la clé Philox mais dans le compteur (ctr[3] 31..8).
/// Préconditions : année ≥ 0 (la borne haute est celle de std::chrono::year,
/// 32767), réplication < 2²⁴ (assertions).
class StreamKey {
public:
    constexpr StreamKey(Seed seed, StreamId stream, Year year, Replication replication = Replication{0}) noexcept
        : words_{detail::make_key(seed, stream, year)},
          replication_bits_{static_cast<std::uint32_t>(replication) << 8U} {
        assert(static_cast<std::uint32_t>(replication) < kReplicationCount && "réplication hors de 24 bits");
    }

    [[nodiscard]] constexpr const detail::KeyWords& words() const noexcept { return words_; }
    /// Réplication décalée en place dans ctr[3].
    [[nodiscard]] constexpr std::uint32_t replication_bits() const noexcept { return replication_bits_; }

    friend constexpr bool operator==(const StreamKey&, const StreamKey&) noexcept = default;

private:
    detail::KeyWords words_;
    std::uint32_t replication_bits_;
};

/// Uniforme dans ]0, 1[ pour le tirage `draw` de l'événement `rank` de l'entité `id`.
/// Précondition : `id` valide (assertion).
template <RngEntity IdT>
[[nodiscard]] inline double uniform(const StreamKey& key, IdT id, EventRank rank,
                                    DrawIndex draw = DrawIndex{0}) noexcept {
    assert(id.is_valid() && "tirage pour un identifiant invalide");
    const auto d = static_cast<std::uint32_t>(draw);
    const auto w = detail::philox_block(
        key.words(), detail::make_counter(kEntityKind<IdT>, id.value(), rank, d >> 1U, key.replication_bits()));
    return detail::lane(w, d & 1U);
}

/// Les N premiers tirages de l'événement : uniforms<N>(k, id, r)[j] == uniform(k, id, r, DrawIndex{j}).
/// ⌈N/2⌉ appels Philox, sans perte.
template <std::size_t N, RngEntity IdT>
[[nodiscard]] inline std::array<double, N> uniforms(const StreamKey& key, IdT id,
                                                    EventRank rank) noexcept {
    static_assert(N > 0 && N <= 0xFFFF'FFFFU, "nombre de tirages hors bornes");
    assert(id.is_valid() && "tirage pour un identifiant invalide");
    std::array<double, N> out{};
    for (std::size_t b = 0; 2 * b < N; ++b) {
        const auto w = detail::philox_block(
            key.words(), detail::make_counter(kEntityKind<IdT>, id.value(), rank,
                                              static_cast<std::uint32_t>(b), key.replication_bits()));
        out[2 * b] = detail::lane(w, 0U);
        if (2 * b + 1 < N) {
            out[2 * b + 1] = detail::lane(w, 1U);
        }
    }
    return out;
}

}  // namespace microsim::rng
