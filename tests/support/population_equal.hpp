#pragma once

// Égalité de deux populations : même date d'observation, mêmes tables, colonne par
// colonne (toutes les colonnes de AllTables, énumérées à la compilation).

#include "microsim/population/population.hpp"
#include "microsim/population/schema.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <typeinfo>

namespace microsim::testing {

namespace detail {

template <class C>
bool column_equal(const Population& a, const Population& b) {
    const auto x = a.get<C>();
    const auto y = b.get<C>();
    return std::ranges::equal(x, y);
}

template <class Cols>
struct TableEqual;
template <class... Cs>
struct TableEqual<TypeList<Cs...>> {
    static bool run(const Population& a, const Population& b, std::string& first_diff) {
        bool ok = true;
        (
            [&] {
                if (ok && !column_equal<Cs>(a, b)) {
                    ok = false;
                    first_diff = typeid(Cs).name();
                }
            }(),
            ...);
        return ok;
    }
};

template <class Tables>
struct AllEqual;
template <class... Ts>
struct AllEqual<TypeList<Ts...>> {
    static bool run(const Population& a, const Population& b, std::string& first_diff) {
        bool ok = true;
        (
            [&] {
                if (!ok) {
                    return;
                }
                if (a.size<typename Ts::tag>() != b.size<typename Ts::tag>()) {
                    ok = false;
                    first_diff = std::string{"taille de "} + typeid(typename Ts::tag).name();
                    return;
                }
                ok = TableEqual<typename Ts::columns>::run(a, b, first_diff);
            }(),
            ...);
        return ok;
    }
};

}  // namespace detail

/// Vide si les populations sont identiques ; sinon, la première différence.
[[nodiscard]] inline std::string first_difference(const Population& a, const Population& b) {
    if (a.first_unsimulated_year() != b.first_unsimulated_year()) {
        return "date d'observation";
    }
    std::string diff;
    detail::AllEqual<AllTables>::run(a, b, diff);
    return diff;
}

}  // namespace microsim::testing
