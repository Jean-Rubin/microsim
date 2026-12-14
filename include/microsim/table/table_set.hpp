#pragma once

// Ensemble de tables, accessibles par étiquette de table ou par colonne.
//
// C'est le stockage de Population, et aussi celui des registres de test, qui
// travaillent sur leurs propres tables. Les vues de modules (engine/view.hpp)
// s'appuient sur cette interface : table<Tag>(), get<C>(), get_mut<C>().

#include "microsim/table/table.hpp"

#include <concepts>
#include <cstddef>
#include <tuple>
#include <type_traits>

namespace microsim {

namespace detail {

/// Table de la liste dont l'étiquette est Tag (void si absente).
template <class Tag, class... Tables>
struct find_table {
    using type = void;
};
template <class Tag, class First, class... Rest>
struct find_table<Tag, First, Rest...> {
    using type = std::conditional_t<std::same_as<typename First::tag, Tag>, First,
                                    typename find_table<Tag, Rest...>::type>;
};

}  // namespace detail

template <class TableList>
class TableSet;

template <class... Tables>
class TableSet<TypeList<Tables...>> {
    static_assert(((detail::count_v<typename Tables::tag, typename Tables::tag...> == 1) && ...),
                  "deux tables de même étiquette");

public:
    using tables = TypeList<Tables...>;

    /// Type de table d'une étiquette (void si absente).
    template <class Tag>
    using table_type = typename detail::find_table<Tag, Tables...>::type;

    /// Vrai si l'ensemble contient une table d'étiquette Tag.
    template <class Tag>
    static constexpr bool has_table = (std::same_as<typename Tables::tag, Tag> || ...);

    /// Table par étiquette : set.table<Persons>().
    template <class Tag>
        requires has_table<Tag>
    [[nodiscard]] table_type<Tag>& table() noexcept {
        return std::get<table_type<Tag>>(tables_);
    }
    template <class Tag>
        requires has_table<Tag>
    [[nodiscard]] const table_type<Tag>& table() const noexcept {
        return std::get<table_type<Tag>>(tables_);
    }

    template <class Tag>
        requires has_table<Tag>
    [[nodiscard]] std::size_t size() const noexcept {
        return table<Tag>().size();
    }

    /// Colonne par étiquette, quelle que soit sa table : set.get<persons::BirthDate>().
    template <ColumnTag C>
        requires has_table<typename C::table>
    [[nodiscard]] auto get() const noexcept {
        return table<typename C::table>().template get<C>();
    }
    template <ColumnTag C>
        requires has_table<typename C::table>
    [[nodiscard]] auto get_mut() noexcept {
        return table<typename C::table>().template get_mut<C>();
    }

private:
    std::tuple<Tables...> tables_;
};

}  // namespace microsim
