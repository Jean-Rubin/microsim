#pragma once

// Population : les sept tables de SPEC.md § 4.1 et la date d'observation.
//
// La date d'observation est le 1er janvier de la première année non encore
// simulée : T0 = 2020 donne le 1er janvier 2020, et après la simulation de
// l'année t elle devient le 1er janvier t + 1. Tout ce qui est enregistré dans
// la population est antérieur ou égal à cette date (voir validate.hpp).

#include "microsim/calendar.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <tuple>

namespace microsim {

class Population {
public:
    explicit Population(Year first_unsimulated_year) noexcept : year_{first_unsimulated_year} {}

    /// Première année non simulée.
    [[nodiscard]] Year first_unsimulated_year() const noexcept { return year_; }
    /// Date d'observation : 1er janvier de first_unsimulated_year().
    [[nodiscard]] Date as_of() const noexcept { return first_day_of(year_); }

    /// Table par étiquette : pop.table<Persons>().
    template <class Tag>
    [[nodiscard]] table_t<Tag>& table() noexcept {
        return std::get<table_t<Tag>>(tables_);
    }
    template <class Tag>
    [[nodiscard]] const table_t<Tag>& table() const noexcept {
        return std::get<table_t<Tag>>(tables_);
    }

    template <class Tag>
    [[nodiscard]] std::size_t size() const noexcept {
        return table<Tag>().size();
    }

    /// Colonne par étiquette, quelle que soit sa table : pop.get<persons::BirthDate>().
    template <ColumnTag C>
    [[nodiscard]] auto get() const noexcept {
        return table<typename C::table>().template get<C>();
    }
    template <ColumnTag C>
    [[nodiscard]] auto get_mut() noexcept {
        return table<typename C::table>().template get_mut<C>();
    }

private:
    template <class List>
    struct Storage;
    template <class... Ts>
    struct Storage<TypeList<Ts...>> {
        using type = std::tuple<Ts...>;
    };

    Year year_;
    typename Storage<AllTables>::type tables_;
};

}  // namespace microsim
