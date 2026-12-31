#pragma once

// Population : les tables d'état (SPEC.md § 4.1, DroitsReversion depuis J2, DroitsAgircArrco et
// Allocations depuis J3, DroitsFp depuis J4, ReductionsCumul et DroitsCumul depuis J4 bis), les
// journaux de diagnostic et la date d'observation.
//
// La date d'observation est le 1er janvier de la première année non encore
// simulée : T0 = 2020 donne le 1er janvier 2020, et après la simulation de
// l'année t elle devient le 1er janvier t + 1. Tout ce qui est enregistré dans
// la population est antérieur ou égal à cette date (voir validate.hpp).

#include "microsim/calendar.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/table_set.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <utility>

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

    /// Marque l'année first_unsimulated_year() comme simulée : la date
    /// d'observation passe au 1er janvier suivant. Réservé au pilote de
    /// simulation (engine/simulate.hpp), après l'exécution de toutes les étapes.
    void advance_year() noexcept { year_ += std::chrono::years{1}; }

private:
    Year year_;
};

/// Population dont les droits et les pensions n'ont pas encore été rejoués
/// (SPEC.md § 4.3) : sortie du générateur synthétique (tâche 5), entrée du rejeu
/// de l'acquisition et de la liquidation (tâche 9).
///
/// Le type distingue les deux phases sans affaiblir aucun invariant :
///   - validate(const PopulationBeforeReplay&) contrôle le socle commun ET exige
///     des tables de droits, de pensions et d'allocations vides (validate.hpp) ;
///   - validate(const Population&) contrôle le socle commun, et recevra à la
///     tâche 9 la cohérence des droits et des pensions avec les épisodes ;
///   - le moteur (Scheduler, run_year) ne prend qu'une Population : une
///     population non rejouée ne peut pas être simulée.
class PopulationBeforeReplay {
public:
    explicit PopulationBeforeReplay(Population pop) noexcept : pop_{std::move(pop)} {}

    [[nodiscard]] const Population& population() const noexcept { return pop_; }

    /// Réservé au rejeu des droits (tâche 9), qui complète les droits, les pensions
    /// et les allocations.
    [[nodiscard]] Population into_population_for_replay() && noexcept { return std::move(pop_); }

private:
    Population pop_;
};

/// Population avant le rejeu dont les carrières vont jusqu'à T0, ou au décès, comme si personne
/// n'était parti en retraite : sortie du générateur synthétique (J5, tâche 6). Un type à part, pour
/// que le rejeu ne puisse pas oublier de tirer les départs passés (population/replay.hpp).
class PopulationSansDeparts : public PopulationBeforeReplay {
public:
    using PopulationBeforeReplay::PopulationBeforeReplay;
};

/// Population dont le passé est rejoué, mais sans rien de T0 : ni allocataire de l'ASPA, ni départ
/// planifié. C'est là que se placent le calage et la duplication (J5, tâche 9 ; calibration/calage.hpp) :
/// les copies partagent leur passé et divergent dès T0. Un type à part, pour que le moteur ne puisse pas
/// simuler une population à qui il manque les départs de T0 (ouvrir_t0, population/replay.hpp).
class PopulationPasseRejoue {
public:
    explicit PopulationPasseRejoue(Population pop) noexcept : pop_{std::move(pop)} {}

    [[nodiscard]] const Population& population() const noexcept { return pop_; }

    /// Réservé à ouvrir_t0 et à la duplication, qui rend le même type.
    [[nodiscard]] Population into_population() && noexcept { return std::move(pop_); }

private:
    Population pop_;
};

}  // namespace microsim
