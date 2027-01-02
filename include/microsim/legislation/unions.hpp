#pragma once

// Mariages et unions d'une population, tels que la législation les lit : réversions, et foyer fiscal du
// coefficient de solidarité.

#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <optional>

namespace microsim::legislation {

/// Unions vues d'une personne.
struct UnionsColumns {
    ColumnView<const PersonId, UnionId> a;
    ColumnView<const PersonId, UnionId> b;
    ColumnView<const Date, UnionId> start;
    ColumnView<const std::optional<Date>, UnionId> end;
    ColumnView<const std::optional<Date>, UnionId> marriage;
};

/// Faits lus pour dater les réversions. Les vues et l'index doivent survivre à la valeur.
struct FaitsMariages {
    ColumnView<const Date, PersonId> birth;
    ColumnView<const std::optional<Date>, PersonId> death;
    UnionsColumns unions;
    const GroupIndex<PersonId, UnionId>& unions_de;  ///< clés : les deux partenaires
};

}  // namespace microsim::legislation
