#pragma once

// Registre de production de la boucle annuelle (SPEC.md § 2).
//
// Chaque nouveau module s'ajoute ici, dans son étape (procédure : skill
// new-module). Le registre est vérifié à la compilation dès qu'un
// Scheduler<AnnualSchedule> est instancié ; tests/engine/test_registry.cpp le fait.
//
// Tâche 6 : Transitions (a) puis Births (b). Births lit les décès et les fins
// d'union écrits à l'étape a.

#include "microsim/engine/births.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/schema.hpp"

namespace microsim {

namespace detail {

template <class TableList>
struct initial_of_tables;
template <class... Tables>
struct initial_of_tables<TypeList<Tables...>> {
    template <class Cols>
    struct to_initial;
    template <class... Cs>
    struct to_initial<TypeList<Cs...>> {
        using type = Initial<Cs...>;
    };
    using type = typename to_initial<concat_t<typename Tables::columns...>>::type;
};

}  // namespace detail

/// Initial<…> de toutes les colonnes d'une liste de tables.
template <class TableList>
using AllColumns = typename detail::initial_of_tables<TableList>::type;

/// Colonnes fournies par la population initiale : celles des tables d'état.
/// Le générateur synthétique (population/synthetic.hpp) remplit Persons,
/// Households, Unions, Filiations et Episodes ; le rejeu des droits (tâche 9)
/// remplit DroitsRg et Pensions. Une future colonne annuelle (bilan) n'en fera pas
/// partie : l'en exclure ici. Le journal d'alignement (AlignmentLog) est vide à T0
/// et n'est qu'ajouté : il n'en fait pas partie.
using InitialColumns = AllColumns<StateTables>;

using AnnualSchedule =
    Schedule<InitialColumns, Step<Stage::Transitions, Transitions>, Step<Stage::DatedEvents, Births>>;

/// Exécuteur du registre de production.
using AnnualScheduler = Scheduler<AnnualSchedule>;

/// Exécuteur de production pour un jeu de paramètres (qui doit lui survivre).
[[nodiscard]] inline AnnualScheduler make_annual_scheduler(const EngineParams& params,
                                                           const ValidationBounds& bounds = {}) noexcept {
    return AnnualScheduler{Transitions{params}, Births{params, bounds}};
}

}  // namespace microsim
