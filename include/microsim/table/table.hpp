#pragma once

// Tables en colonnes (SPEC.md § 4.1, § 11).
//
// Une colonne est un TYPE étiquette, qui porte sa table et le type de ses valeurs :
//
//     namespace persons { struct BirthDate : Column<Persons, Date> {}; }
//
// Une table est un ensemble de colonnes de même longueur. On accède à une colonne
// par son type (`table.get<persons::BirthDate>()`), et on l'indexe par
// l'identifiant de la table (`PersonId`), jamais par un entier nu.
//
// Longueur commune : elle est garantie par l'API, pas vérifiée à l'exécution.
//   - Les vecteurs sont privés ; `get` / `get_mut` renvoient des vues de longueur
//     fixe (on modifie des valeurs, jamais la taille).
//   - La seule façon d'agrandir une table est `append`, qui exige chaque colonne
//     exactement une fois, sous forme de `Field<Colonne>{valeur}`.
// Ces garanties sont testées par des concepts dans tests/test_table.cpp.

#include "microsim/types.hpp"

#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <ranges>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace microsim {

/// Liste de types, sans valeur.
template <class... Ts>
struct TypeList {};

namespace detail {

/// Nombre d'occurrences de T dans Ts.
template <class T, class... Ts>
inline constexpr std::size_t count_v = (std::size_t{std::same_as<T, Ts>} + ... + 0);

/// Position de T dans Ts (sizeof...(Ts) si absent).
template <class T, class... Ts>
consteval std::size_t index_of() {
    constexpr bool matches[] = {std::same_as<T, Ts>..., false};
    for (std::size_t i = 0; i < sizeof...(Ts); ++i) {
        if (matches[i]) {
            return i;
        }
    }
    return sizeof...(Ts);
}

}  // namespace detail

/// Base des étiquettes de colonnes. `TableTag` doit déclarer `using row_id = …;`.
template <class TableTag, class V>
struct Column {
    using table = TableTag;
    using value_type = V;

    static_assert(!std::same_as<V, bool>,
                  "std::vector<bool> n'est pas un conteneur de bool : utiliser un enum class");
    static_assert(std::is_nothrow_copy_constructible_v<V> && std::is_nothrow_move_constructible_v<V>,
                  "append ajoute sans pouvoir lever une fois la capacité réservée");
};

/// Marqueur des colonnes en écriture unique : leur valeur est fixée à l'ajout de
/// la ligne (append) et ne change plus. Exemples : clés de regroupement
/// (episodes::Person), attributs qui définissent la ligne (episodes::Start).
///
///     struct Person : Column<Episodes, PersonId>, WriteOnce {};
///
/// Un module ne peut pas déclarer une telle colonne dans Writes (engine/schedule.hpp).
/// Table::get_mut reste permis hors des modules : générateur, tests.
struct WriteOnce {};

/// Étiquette de colonne : un type dérivé de Column<Table, Valeur>.
template <class C>
concept ColumnTag = requires {
    typename C::table;
    typename C::value_type;
} && std::derived_from<C, Column<typename C::table, typename C::value_type>>;

/// Vrai pour une colonne en écriture unique.
template <class C>
inline constexpr bool is_write_once_v = std::derived_from<C, WriteOnce>;

/// Valeur d'une colonne nommée par son type, pour Table::append.
template <ColumnTag C>
struct Field {
    using column = C;
    typename C::value_type value;
};

namespace detail {

template <class F>
inline constexpr bool is_field_v = false;
template <class C>
inline constexpr bool is_field_v<Field<C>> = true;

/// Premier champ de la liste qui concerne la colonne C.
template <class C, class F, class... Rest>
constexpr const auto& pick(const F& f, const Rest&... rest) noexcept {
    if constexpr (std::same_as<typename F::column, C>) {
        return f;
    } else {
        return pick<C>(rest...);
    }
}

}  // namespace detail

/// Vue de longueur fixe sur une colonne, indexée par l'identifiant de sa table.
/// V est `const T` pour une lecture, `T` pour une écriture.
template <class V, class RowId>
class ColumnView {
public:
    using value_type = std::remove_const_t<V>;
    using row_id = RowId;

    constexpr ColumnView() noexcept = default;
    constexpr explicit ColumnView(std::span<V> values) noexcept : values_{values} {}

    [[nodiscard]] constexpr V& operator[](RowId id) const noexcept {
        assert(id.is_valid() && id.value() < values_.size());
        return values_[id.value()];
    }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return values_.size(); }
    [[nodiscard]] constexpr auto begin() const noexcept { return values_.begin(); }
    [[nodiscard]] constexpr auto end() const noexcept { return values_.end(); }

    /// Accès brut, pour les boucles vectorisées sur toute la colonne.
    [[nodiscard]] constexpr std::span<V> span() const noexcept { return values_; }

private:
    std::span<V> values_;
};

/// Table en colonnes. Tag déclare `using row_id = …;` ; chaque colonne de Cols
/// appartient à Tag et n'apparaît qu'une fois.
template <class Tag, ColumnTag... Cols>
class Table {
    static_assert((std::same_as<typename Cols::table, Tag> && ...),
                  "toute colonne d'une table doit déclarer cette table");
    static_assert(((detail::count_v<Cols, Cols...> == 1) && ...), "colonne en double");

public:
    using tag = Tag;
    using row_id = typename Tag::row_id;
    using columns = TypeList<Cols...>;

    /// Nombre maximal de lignes : la valeur maximale de row_id est l'identifiant invalide.
    static constexpr std::size_t kMaxRows = std::numeric_limits<typename row_id::rep>::max();

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    /// Réserve de la place pour n lignes dans toutes les colonnes.
    void reserve(std::size_t n) {
        if (n <= capacity_) {
            return;
        }
        std::apply([n](auto&... cols) { (cols.reserve(n), ...); }, columns_);
        capacity_ = n;
    }

    /// Ajoute une ligne. Chaque colonne de la table doit être fournie exactement
    /// une fois, dans n'importe quel ordre : `append(Field<C1>{v1}, Field<C2>{v2})`.
    template <class... Fs>
        requires(sizeof...(Fs) == sizeof...(Cols)) &&
                (detail::is_field_v<std::remove_cvref_t<Fs>> && ...) &&
                ((detail::count_v<Cols, typename std::remove_cvref_t<Fs>::column...> == 1) && ...)
    row_id append(const Fs&... fields) {
        if (size_ >= kMaxRows) [[unlikely]] {
            std::fputs("microsim: table pleine (identifiants épuisés)\n", stderr);
            std::abort();
        }
        if (size_ == capacity_) {
            // On agrandit toutes les colonnes avant d'en toucher une : si une
            // allocation échoue, la table reste intacte. Ensuite, push_back ne
            // réalloue pas et ne lève pas (valeurs nothrow).
            reserve(std::min(kMaxRows, std::max<std::size_t>(16, 2 * capacity_)));
        }
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (std::get<I>(columns_).push_back(detail::pick<Cols>(fields...).value), ...);
        }(std::index_sequence_for<Cols...>{});
        const row_id id{static_cast<typename row_id::rep>(size_)};
        ++size_;
        return id;
    }

    /// Ne garde que les n premières lignes. Réservé au rejeu des droits (population/replay.hpp), avant
    /// que la population n'existe pour quiconque : ensuite, une ligne n'est jamais retirée.
    void truncate(std::size_t n) noexcept {
        assert(n <= size_);
        std::apply([n](auto&... cols) { (cols.erase(cols.begin() + static_cast<std::ptrdiff_t>(n), cols.end()), ...); },
                   columns_);
        size_ = n;
    }

    /// Lecture d'une colonne.
    template <class C>
        requires(detail::count_v<C, Cols...> == 1)
    [[nodiscard]] ColumnView<const typename C::value_type, row_id> get() const noexcept {
        return ColumnView<const typename C::value_type, row_id>{
            std::span<const typename C::value_type>{std::get<detail::index_of<C, Cols...>()>(columns_)}};
    }

    /// Écriture des valeurs d'une colonne (sa longueur reste celle de la table).
    template <class C>
        requires(detail::count_v<C, Cols...> == 1)
    [[nodiscard]] ColumnView<typename C::value_type, row_id> get_mut() noexcept {
        return ColumnView<typename C::value_type, row_id>{
            std::span<typename C::value_type>{std::get<detail::index_of<C, Cols...>()>(columns_)}};
    }

    /// Identifiants de toutes les lignes, dans l'ordre.
    [[nodiscard]] auto row_ids() const noexcept {
        using rep = typename row_id::rep;
        return std::views::iota(rep{0}, static_cast<rep>(size_)) |
               std::views::transform([](rep v) { return row_id{v}; });
    }

private:
    std::size_t size_ = 0;      // explicite : une table peut n'avoir aucune colonne
    std::size_t capacity_ = 0;  // capacité garantie de chaque colonne
    std::tuple<std::vector<typename Cols::value_type>...> columns_;
};

}  // namespace microsim
