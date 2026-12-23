#pragma once

// Registre jouet pour les tests du registre des modules (tâche 4).
//
// Deux tables : People (âge, vie, revenu, prime) et Ledger (lignes ajoutées par
// le bilan). Quatre modules, sur trois étapes :
//
//   Transitions    Aging      Writes<Age>                    âge + 1
//                  Earnings   ReadsLagged<Alive>, Writes<Income>
//                                                            revenu + 100 si vivant l'an dernier
//   DatedEvents    Mortality  Reads<Age>, Writes<Alive>      décès à 3 ans
//   AnnualSummary  Summary    Reads<Income, Alive>, Appends<Ledger>
//                                                            une ligne par vivant
//
// Earnings lit Alive avant Mortality, son producteur : c'est voulu et déclaré
// (ReadsLagged). Bonus n'est ni initiale ni produite : elle sert aux cas négatifs.

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/table/table.hpp"
#include "microsim/table/table_set.hpp"
#include "microsim/types.hpp"

#include <cstdint>

namespace microsim::toy {

using Years = Quantity<struct ToyYearsTag, std::int32_t>;
using LedgerId = Id<struct ToyLedgerTag>;
enum class Vital : std::uint8_t { Alive, Dead };

struct People {
    using row_id = PersonId;
};
struct Ledger {
    using row_id = LedgerId;
};

struct Age : Column<People, Years> {};
struct Alive : Column<People, Vital> {};
struct Income : Column<People, Cents> {};
struct Bonus : Column<People, Cents> {};  // ni initiale, ni écrite

namespace ledger {
struct Person : Column<Ledger, PersonId>, WriteOnce {};
struct Amount : Column<Ledger, Cents>, WriteOnce {};
}  // namespace ledger

using PeopleTable = Table<People, Age, Alive, Income, Bonus>;
using LedgerTable = Table<Ledger, ledger::Person, ledger::Amount>;
using Store = TableSet<TypeList<PeopleTable, LedgerTable>>;

template <class A>
using ToyView = View<A, Store>;

inline constexpr Years kDeathAge{3};
inline constexpr Cents kRaise{100};

struct Aging {
    using access = Access<Writes<Age>>;
    void run(ToyView<access> v, const YearContext&) const noexcept {
        for (auto& age : v.write<Age>()) {
            age += Years{1};
        }
    }
};

struct Earnings {
    using access = Access<ReadsLagged<Alive>, Writes<Income>>;
    void run(ToyView<access> v, const YearContext&) const noexcept {
        const auto alive = v.read<Alive>();
        const auto income = v.write<Income>();
        for (const auto p : v.rows<People>()) {
            income[p] = alive[p] == Vital::Alive ? income[p] + kRaise : Cents{0};
        }
    }
};

struct Mortality {
    using access = Access<Reads<Age>, Writes<Alive>>;
    void run(ToyView<access> v, const YearContext&) const noexcept {
        const auto age = v.read<Age>();
        const auto alive = v.write<Alive>();
        for (const auto p : v.rows<People>()) {
            if (kDeathAge <= age[p]) {
                alive[p] = Vital::Dead;
            }
        }
    }
};

struct Summary {
    using access = Access<Reads<Income, Alive>, Appends<Ledger>>;
    void run(ToyView<access> v, const YearContext&) const noexcept {
        for (const auto p : v.rows<People>()) {
            // Relire les colonnes à chaque tour est inutile ici (Ledger n'est pas
            // People), mais c'est la règle quand on ajoute à la table que l'on lit.
            if (v.read<Alive>()[p] == Vital::Alive) {
                (void)v.append<Ledger>(Field<ledger::Person>{p}, Field<ledger::Amount>{v.read<Income>()[p]});
            }
        }
    }
};

/// Variante d'Aging pour les emplacements OneOf : mêmes accès, deux ans par an.
struct FastAging {
    using access = Access<Writes<Age>>;
    void run(ToyView<access> v, const YearContext&) const noexcept {
        for (auto& age : v.write<Age>()) {
            age += Years{2};
        }
    }
};

using ToyInitial = Initial<Age, Alive, Income>;

/// Registre jouet valide.
using ToySchedule = Schedule<ToyInitial,                                 //
                             Step<Stage::Transitions, Aging, Earnings>,  //
                             Step<Stage::DatedEvents, Mortality>,        //
                             Step<Stage::AnnualSummary, Summary>>;

/// Même registre, modules de chaque étape en ordre inverse : même résultat attendu.
using ToyScheduleReversed = Schedule<ToyInitial,                                 //
                                     Step<Stage::Transitions, Earnings, Aging>,  //
                                     Step<Stage::DatedEvents, Mortality>,        //
                                     Step<Stage::AnnualSummary, Summary>>;

/// Registre jouet dont le vieillissement est un emplacement à variantes.
using ToyAgingSlot = OneOf<Aging, FastAging>;
template <class AgingModule>
using ToyScheduleWith = Schedule<ToyInitial,                                       //
                                 Step<Stage::Transitions, AgingModule, Earnings>,  //
                                 Step<Stage::DatedEvents, Mortality>,              //
                                 Step<Stage::AnnualSummary, Summary>>;

}  // namespace microsim::toy
