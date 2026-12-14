#pragma once

// Population : les sept tables de SPEC.md § 4.1 et la date d'observation.
//
// La date d'observation est le 1er janvier de la première année non encore
// simulée : T0 = 2020 donne le 1er janvier 2020, et après la simulation de
// l'année t elle devient le 1er janvier t + 1. Tout ce qui est enregistré dans
// la population est antérieur ou égal à cette date (voir validate.hpp).

#include "microsim/calendar.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table_set.hpp"
#include "microsim/types.hpp"

namespace microsim {

/// Les tables de AllTables (accès table<Tag>(), get<C>(), get_mut<C>() hérités
/// de TableSet) et la date d'observation.
class Population : public TableSet<AllTables> {
public:
    explicit Population(Year first_unsimulated_year) noexcept : year_{first_unsimulated_year} {}

    /// Première année non simulée.
    [[nodiscard]] Year first_unsimulated_year() const noexcept { return year_; }
    /// Date d'observation : 1er janvier de first_unsimulated_year().
    [[nodiscard]] Date as_of() const noexcept { return first_day_of(year_); }

private:
    Year year_;
};

}  // namespace microsim
