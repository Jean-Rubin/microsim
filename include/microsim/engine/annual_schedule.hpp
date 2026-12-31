#pragma once

// Registre de production de la boucle annuelle (SPEC.md § 2).
//
// Chaque nouveau module s'ajoute ici, dans son étape (procédure : skill
// new-module). Le registre est vérifié à la compilation dès qu'un
// Scheduler<AnnualSchedule> est instancié ; tests/engine/test_registry.cpp le fait.
//
// Tâche 6 : Transitions (a) puis Births (b2). J2, tâche 3 : MarcheMatrimonial (b1)
// entre les deux : il lit les décès écrits à l'étape a, et Births lit les fins
// d'union qu'il écrit. Tâche 4 : PartnerMatching (b1 bis) forme les unions, après
// les fins d'union de l'année et avant les naissances. Tâche 5 : HouseholdDynamics
// (b3) déplace les personnes d'un ménage à l'autre, une fois connus tous les
// événements de l'année ; Births lit les ménages du 1er janvier (ReadsLagged).
// Tâche 9 : LegislationRg (e) et le module de départ (f). Les étapes c et d sont vides :
// le bilan annuel est une fonction pure (engine/bilan.hpp), appelée avec trois
// fenêtres différentes, pas une colonne. Le module de départ écrit à l'étape f de t le
// départ planifié que Transitions lit à l'étape a de t+1 (ReadsLagged) : la date
// de départ de l'année est fixée avec les droits au 31 décembre précédent, puis
// programmée, parce que les tables ne font que croître (on ne pourrait pas
// retirer après coup les épisodes postérieurs à un départ découvert à l'étape e).
// J4, tâche 4 : il écrit aussi la date d'effet au régime général (PlannedEffetRg), que
// LegislationRg lit à l'étape e de t+1 ; elle peut suivre le départ de plusieurs années.
// J3, tâche 3 : l'étape f est un emplacement à variantes (DepartureSlot), choisi par
// departure.module du scénario.
// J3, tâche 10 : AllocationsAspa (e bis) lit les pensions que LegislationRg vient d'écrire.
// Aucun module ne lit la table Allocations.
// J5, tâche 10 : NetImmigration (e ter) ajoute les personnes présentes à partir du 1er janvier t+1. Après la
// législation de l'année, qui ne doit pas les voir ; avant l'étape f, qui prépare l'année t+1 pour elles aussi.

#include "microsim/engine/births.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/households.hpp"
#include "microsim/engine/immigration.hpp"
#include "microsim/engine/matching.hpp"
#include "microsim/engine/matrimonial.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/module_aspa.hpp"
#include "microsim/legislation/module_rg.hpp"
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
/// remplit DroitsRg, Pensions, persons::PlannedRetirement et persons::PlannedEffetRg. Les journaux
/// (AlignmentLog, LegislationLog, MatchingLog) sont vides à T0 et ne sont qu'ajoutés : ils
/// n'en font pas partie.
using InitialColumns = AllColumns<StateTables>;

using AnnualSchedule =
    Schedule<InitialColumns, Step<Stage::Transitions, Transitions>, Step<Stage::Unions, MarcheMatrimonial>,
             Step<Stage::Matching, PartnerMatching>,
             Step<Stage::DatedEvents, Births>, Step<Stage::Households, HouseholdDynamics>,
             Step<Stage::Legislation, legislation::LegislationRg>,
             Step<Stage::Allocations, legislation::AllocationsAspa>, Step<Stage::Arrivals, NetImmigration>,
             Step<Stage::Retirement, DepartureSlot>>;

/// Exécuteur du registre de production.
using AnnualScheduler = Scheduler<AnnualSchedule>;

/// Exécuteur de production pour un jeu de paramètres et une législation (qui
/// doivent lui survivre). Les barèmes et les indices de `legislation` doivent
/// couvrir la dernière année simulée + 1 (départs planifiés l'année suivante).
[[nodiscard]] inline AnnualScheduler make_annual_scheduler(const EngineParams& params,
                                                           const legislation::ContexteRg& legislation,
                                                           const ValidationBounds& bounds = {}) noexcept {
    return AnnualScheduler{Transitions{params}, MarcheMatrimonial{params},
                           PartnerMatching{params, bounds}, Births{params, bounds},
                           HouseholdDynamics{params, bounds},
                           legislation::LegislationRg{legislation}, legislation::AllocationsAspa{legislation},
                           NetImmigration{params, bounds},
                           make_departure(params.departure, legislation)};
}

}  // namespace microsim
