// Registre des modules (tâche 4) : garanties de compilation et exécution.
//
// Les garanties se testent par des static_assert sur des concepts :
//   - ValidSchedule<S> vaut false, sans erreur dure, pour chaque manquement, et
//     diagnose<S>().kind désigne le bon ;
//   - CanRead / CanWrite / CanAppendTo / CanSeeRows valent false hors déclaration.
// Les messages d'erreur eux-mêmes sont vérifiés par tests/compile_fail/.

#include "engine/toy_modules.hpp"
#include "support/engine_support.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/schedule.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <concepts>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::toy;
using namespace std::chrono;

// --- Vue d'un module ---------------------------------------------------------

template <class V, class C>
concept CanRead = requires(const V v) { v.template read<C>(); };
template <class V, class C>
concept CanWrite = requires(const V v) { v.template write<C>(); };
template <class V, class T, class... Fs>
concept CanAppendTo = requires(const V v, const Fs&... fs) { v.template append<T>(fs...); };
template <class V, class T>
concept CanSeeRows = requires(const V v) { v.template rows<T>(); };
template <class CV>
concept CanAssignElement = requires(CV cv, typename CV::row_id r, typename CV::value_type x) { cv[r] = x; };

using EarningsView = ToyView<Earnings::access>;
using MortalityView = ToyView<Mortality::access>;
using SummaryView = ToyView<Summary::access>;

// Lecture : Reads, ReadsLagged et Writes ; rien d'autre.
static_assert(CanRead<MortalityView, Age>);
static_assert(CanRead<EarningsView, Alive>, "ReadsLagged donne la lecture");
static_assert(CanRead<EarningsView, Income>, "Writes donne la lecture");
static_assert(!CanRead<EarningsView, Age>, "colonne non déclarée");
static_assert(!CanRead<MortalityView, Income>, "colonne non déclarée");
static_assert(!CanRead<MortalityView, ledger::Amount>, "colonne d'une table non déclarée");
// La lecture rend une vue constante.
static_assert(!CanAssignElement<decltype(std::declval<MortalityView>().read<Age>())>);
static_assert(CanAssignElement<decltype(std::declval<MortalityView>().write<Alive>())>);

// Écriture : Writes seulement.
static_assert(CanWrite<MortalityView, Alive>);
static_assert(!CanWrite<MortalityView, Age>, "colonne déclarée en lecture seule");
static_assert(!CanWrite<EarningsView, Alive>, "colonne déclarée en lecture décalée");
static_assert(!CanWrite<EarningsView, Bonus>, "colonne non déclarée");

// Ajout : Appends seulement, avec une ligne complète.
using FPerson = Field<ledger::Person>;
using FAmount = Field<ledger::Amount>;
static_assert(CanAppendTo<SummaryView, Ledger, FPerson, FAmount>);
static_assert(!CanAppendTo<SummaryView, Ledger, FPerson>, "ligne incomplète");
static_assert(!CanAppendTo<MortalityView, Ledger, FPerson, FAmount>, "table non déclarée dans Appends");
static_assert(!CanAppendTo<SummaryView, People, Field<Age>, Field<Alive>, Field<Income>, Field<Bonus>>,
              "lire une table ne permet pas d'y ajouter");

// Lignes : seulement des tables touchées par la déclaration.
static_assert(CanSeeRows<MortalityView, People>);
static_assert(CanSeeRows<SummaryView, Ledger>, "Appends donne les lignes");
static_assert(!CanSeeRows<MortalityView, Ledger>);

// Vue sans coût : un pointeur, copiable par memcpy.
static_assert(sizeof(MortalityView) == sizeof(void*));
static_assert(std::is_trivially_copyable_v<MortalityView>);

// Écriture unique : les colonnes clés du schéma sont marquées.
static_assert(is_write_once_v<episodes::Person> && is_write_once_v<droits_rg::Person> &&
              is_write_once_v<unions::PartnerA> && is_write_once_v<filiations::Child> &&
              is_write_once_v<pensions::Person>);
static_assert(!is_write_once_v<persons::DeathDate> && !is_write_once_v<episodes::End>);

// --- Registre valide ---------------------------------------------------------

static_assert(ValidSchedule<ToySchedule>);
static_assert(ValidSchedule<ToyScheduleReversed>);
static_assert(ValidSchedule<AnnualSchedule>, "registre de production");
static_assert(ToySchedule::module_count == 4);
static_assert(ToySchedule::module_stages ==
              std::array{Stage::Transitions, Stage::Transitions, Stage::DatedEvents, Stage::AnnualSummary});
static_assert(SimulationModule<Aging, Store> && SimulationModule<Earnings, Store> &&
              SimulationModule<Mortality, Store> && SimulationModule<Summary, Store>);

using ToyScheduler = Scheduler<ToySchedule, Store>;
static_assert(!std::is_polymorphic_v<ToyScheduler>, "aucun appel virtuel");
static_assert(noexcept(std::declval<const ToyScheduler&>().run_year(std::declval<Store&>(),
                                                                     std::declval<const YearContext&>())));
static_assert(std::is_empty_v<Aging> && sizeof(ToyScheduler) == 1, "modules sans état : exécuteur vide");
// Le registre de production s'instancie (vérification complète).
static_assert(sizeof(AnnualScheduler) >= 1);
static_assert(SimulationModule<Transitions, Population> && SimulationModule<Births, Population>);

// --- Registres fautifs : un par manquement -----------------------------------

template <class S>
constexpr DiagnosticKind kind_of = diagnose<S>().kind;

// Modules fautifs, chacun ne diffère d'un module valide que par sa déclaration.
template <class A>
struct Fake {
    using access = A;
    void run(ToyView<access>, const YearContext&) const noexcept {}
};
using AgingTwin = Fake<Access<Writes<Age>>>;
using ReadsAgeNow = Fake<Access<Reads<Age>>>;
using EarningsNoLag = Fake<Access<Reads<Alive>, Writes<Income>>>;
using LagsAge = Fake<Access<ReadsLagged<Age>>>;
using LagsBonus = Fake<Access<ReadsLagged<Bonus>>>;
using ReadsBonus = Fake<Access<Reads<Bonus>>>;
using ReadsLedger = Fake<Access<Reads<ledger::Amount>>>;
using AppendsLedger = Fake<Access<Appends<Ledger>>>;
using RewritesLedger = Fake<Access<Writes<ledger::Person>>>;
using ReadsAndWritesAge = Fake<Access<Reads<Age>, Writes<Age>>>;
using AppendsTwice = Fake<Access<Appends<Ledger>, Appends<Ledger>>>;

// Deux écrivains d'une colonne dans une étape.
using WriteConflictS = Schedule<ToyInitial, Step<Stage::Transitions, Aging, AgingTwin>>;
static_assert(!ValidSchedule<WriteConflictS>);
static_assert(kind_of<WriteConflictS> == DiagnosticKind::WriteConflict);
// Deux écrivains dans des étapes différentes : permis.
static_assert(ValidSchedule<Schedule<ToyInitial, Step<Stage::Transitions, Aging>, Step<Stage::Alignment, AgingTwin>>>);

// Lecture d'une colonne écrite par un autre module de la même étape.
using ReadWriteS = Schedule<ToyInitial, Step<Stage::Transitions, Aging, ReadsAgeNow>>;
static_assert(!ValidSchedule<ReadWriteS>);
static_assert(kind_of<ReadWriteS> == DiagnosticKind::ReadWriteSameStep);
// Même chose avec une lecture décalée : toujours refusé (les modules d'une étape sont indépendants).
using LaggedSameStepS = Schedule<ToyInitial, Step<Stage::Transitions, Aging, LagsAge>>;
static_assert(kind_of<LaggedSameStepS> == DiagnosticKind::ReadWriteSameStep);

// Ajout à une table qu'un autre module de l'étape lit, ou complète aussi.
using AppendReadS = Schedule<Initial<Age, Alive, Income, ledger::Amount>,
                             Step<Stage::AnnualSummary, Summary, ReadsLedger>>;
static_assert(kind_of<AppendReadS> == DiagnosticKind::AppendConflict);
using AppendAppendS = Schedule<ToyInitial, Step<Stage::AnnualSummary, Summary, AppendsLedger>>;
static_assert(kind_of<AppendAppendS> == DiagnosticKind::AppendConflict);
// Lire Ledger à l'étape suivante : permis.
static_assert(ValidSchedule<Schedule<Initial<Age, Alive, Income, ledger::Amount>,
                                     Step<Stage::AnnualSummary, Summary>, Step<Stage::Legislation, ReadsLedger>>>);

// Lecture implicitement décalée : Alive est lue avant Mortality, son producteur.
using ImplicitLagS = Schedule<ToyInitial, Step<Stage::Transitions, Aging, EarningsNoLag>,
                              Step<Stage::DatedEvents, Mortality>>;
static_assert(!ValidSchedule<ImplicitLagS>);
static_assert(kind_of<ImplicitLagS> == DiagnosticKind::ImplicitLaggedRead);

// Lecture décalée déclarée alors que la colonne est déjà produite plus tôt dans l'année.
using LagTooLateS = Schedule<ToyInitial, Step<Stage::Transitions, Aging>, Step<Stage::Retirement, LagsAge>>;
static_assert(kind_of<LagTooLateS> == DiagnosticKind::LaggedButProducedEarlier);

// Lecture décalée d'une colonne que personne n'écrit.
using LagNoWriterS = Schedule<Initial<Bonus>, Step<Stage::Transitions, LagsBonus>>;
static_assert(kind_of<LagNoWriterS> == DiagnosticKind::LaggedWithoutWriter);

// Lecture décalée d'une colonne que la population initiale ne fournit pas.
using LagNotInitialS = Schedule<Initial<Age, Income>, Step<Stage::Transitions, Aging, Earnings>,
                                Step<Stage::DatedEvents, Mortality>>;
static_assert(kind_of<LagNotInitialS> == DiagnosticKind::LaggedNotInitial);

// Colonne lue que rien ne produit ; la même, déclarée initiale, est une entrée constante.
using NeverProducedS = Schedule<ToyInitial, Step<Stage::Transitions, ReadsBonus>>;
static_assert(kind_of<NeverProducedS> == DiagnosticKind::NeverProduced);
static_assert(ValidSchedule<Schedule<Initial<Bonus>, Step<Stage::Transitions, ReadsBonus>>>);

// Écriture d'une colonne WriteOnce, dans le registre jouet et sur le schéma réel.
using WriteOnceS = Schedule<ToyInitial, Step<Stage::Transitions, RewritesLedger>>;
static_assert(kind_of<WriteOnceS> == DiagnosticKind::WriteToWriteOnce);
struct ClosesEpisodes {
    using access = Access<Writes<episodes::End>>;
};
struct MovesEpisodes {
    using access = Access<Writes<episodes::Person>>;
};
static_assert(ValidSchedule<Schedule<InitialColumns, Step<Stage::Transitions, ClosesEpisodes>>>);
static_assert(kind_of<Schedule<InitialColumns, Step<Stage::Transitions, MovesEpisodes>>> ==
              DiagnosticKind::WriteToWriteOnce);

// Déclarations en double dans un module.
static_assert(kind_of<Schedule<ToyInitial, Step<Stage::Transitions, ReadsAndWritesAge>>> ==
              DiagnosticKind::DuplicateDeclaration);
static_assert(kind_of<Schedule<ToyInitial, Step<Stage::Transitions, AppendsTwice>>> ==
              DiagnosticKind::DuplicateDeclaration);

// Étapes hors d'ordre ou répétées.
using OutOfOrderS = Schedule<ToyInitial, Step<Stage::DatedEvents, Mortality>, Step<Stage::Transitions, Aging>>;
static_assert(kind_of<OutOfOrderS> == DiagnosticKind::StagesOutOfOrder);
using RepeatedS = Schedule<ToyInitial, Step<Stage::Transitions, Aging>, Step<Stage::Transitions, Earnings>>;
static_assert(kind_of<RepeatedS> == DiagnosticKind::StagesOutOfOrder);

// --- Emplacements à variantes (J3, tâche 3) ----------------------------------
// Chaque combinaison de variantes est vérifiée comme si elle était seule.

using WritesBonus = Fake<Access<Writes<Bonus>>>;
using Idle = Fake<Access<Reads<Income>>>;

static_assert(ValidSchedule<ToyScheduleWith<ToyAgingSlot>>);
// Deux variantes écrivent la même colonne : pas de conflit, une seule tourne.
static_assert(ValidSchedule<Schedule<ToyInitial, Step<Stage::Transitions, OneOf<Aging, AgingTwin>>>>);
// Un registre sans emplacement ne représente que lui-même ; sinon, le produit des choix.
static_assert(std::same_as<detail::combinations<ToySchedule>::type, TypeList<ToySchedule>>);
static_assert(std::same_as<detail::combinations<ToyScheduleWith<ToyAgingSlot>>::type,
                           TypeList<ToyScheduleWith<Aging>, ToyScheduleWith<FastAging>>>);

// Une seule variante fautive suffit, quel que soit son rang.
template <class Slot>
using EarningsSlotS = Schedule<ToyInitial, Step<Stage::Transitions, Aging, Slot>, Step<Stage::DatedEvents, Mortality>>;
static_assert(ValidSchedule<EarningsSlotS<OneOf<Earnings>>>);
static_assert(!ValidSchedule<EarningsSlotS<OneOf<Earnings, EarningsNoLag>>>);
static_assert(kind_of<EarningsSlotS<OneOf<Earnings, EarningsNoLag>>> == DiagnosticKind::ImplicitLaggedRead);
static_assert(kind_of<EarningsSlotS<OneOf<EarningsNoLag, Earnings>>> == DiagnosticKind::ImplicitLaggedRead);
// Conflit entre une variante et un autre module de l'étape.
static_assert(kind_of<EarningsSlotS<OneOf<Earnings, AgingTwin>>> == DiagnosticKind::WriteConflict);

// Une variante ne profite pas de ce qu'une autre produit : si Idle est choisi,
// personne ne fournit Bonus. Réunir les déclarations des variantes l'accepterait.
template <class Slot>
using BonusSlotS = Schedule<ToyInitial, Step<Stage::Transitions, Slot>, Step<Stage::DatedEvents, ReadsBonus>>;
static_assert(ValidSchedule<BonusSlotS<WritesBonus>>);
static_assert(kind_of<BonusSlotS<OneOf<WritesBonus, Idle>>> == DiagnosticKind::NeverProduced);

// Deux emplacements : trois combinaisons sur quatre conviennent, seule celle des deux
// secondes variantes est fautive.
using WritesIncome = Fake<Access<Writes<Income>>>;
template <class First, class Second>
using PairS = Schedule<ToyInitial, Step<Stage::Transitions, First, Second>>;
static_assert(ValidSchedule<PairS<WritesIncome, AppendsLedger>> && ValidSchedule<PairS<WritesIncome, AgingTwin>> &&
              ValidSchedule<PairS<Aging, AppendsLedger>>);
static_assert(kind_of<PairS<OneOf<WritesIncome, Aging>, OneOf<AppendsLedger, AgingTwin>>> ==
              DiagnosticKind::WriteConflict);

using ToySlotScheduler = Scheduler<ToyScheduleWith<ToyAgingSlot>, Store>;
static_assert(!std::is_polymorphic_v<ToySlotScheduler>, "aucun appel virtuel");
static_assert(noexcept(std::declval<const ToySlotScheduler&>().run_year(std::declval<Store&>(),
                                                                         std::declval<const YearContext&>())));

// --- Exécution ---------------------------------------------------------------

/// Trois personnes : 0 an vivante, 2 ans vivante avec 5 € de revenu, 5 ans décédée.
Store make_store() {
    Store s;
    auto& people = s.table<People>();
    (void)people.append(Field<Age>{Years{0}}, Field<Alive>{Vital::Alive}, Field<Income>{Cents{0}},
                        Field<Bonus>{Cents{0}});
    (void)people.append(Field<Age>{Years{2}}, Field<Alive>{Vital::Alive}, Field<Income>{Cents{500}},
                        Field<Bonus>{Cents{0}});
    (void)people.append(Field<Age>{Years{5}}, Field<Alive>{Vital::Dead}, Field<Income>{Cents{0}},
                        Field<Bonus>{Cents{0}});
    return s;
}

template <class S>
Store simulate(int years, const Scheduler<S, Store>& sched = {}) {
    Store store = make_store();
    for (int k = 0; k < years; ++k) {
        sched.run_year(store, YearContext{Year{2020 + k}, rng::Seed{1}});
    }
    return store;
}

template <class C>
std::vector<typename C::value_type> column(const Store& s) {
    const auto view = s.get<C>();
    return {view.begin(), view.end()};
}

}  // namespace

TEST_CASE("Registre jouet : trois années calculées à la main", "[fast][engine]") {
    const Store s = simulate<ToySchedule>(3);

    // Âges : +1 par an.
    CHECK(column<Age>(s) == std::vector{Years{3}, Years{5}, Years{8}});
    // Personne 0 meurt à 3 ans (année 3), personne 1 à 3 ans (année 1).
    CHECK(column<Alive>(s) == std::vector{Vital::Dead, Vital::Dead, Vital::Dead});
    // Revenus : Earnings lit la vie de l'année précédente (ReadsLagged). La
    // personne 1, morte en année 1 après Earnings, a été augmentée en année 1
    // (600) puis remise à zéro en année 2. La personne 0 a été augmentée trois
    // fois, y compris l'année de son décès.
    CHECK(column<Income>(s) == std::vector{Cents{300}, Cents{0}, Cents{0}});
    // Bilan : une ligne par vivant en fin d'année, soit la personne 0 en années 1 et 2.
    CHECK(column<ledger::Person>(s) == std::vector{PersonId{0}, PersonId{0}});
    CHECK(column<ledger::Amount>(s) == std::vector{Cents{100}, Cents{200}});
}

TEST_CASE("Registre jouet : l'ordre des modules d'une étape ne change rien", "[fast][engine]") {
    const Store a = simulate<ToySchedule>(4);
    const Store b = simulate<ToyScheduleReversed>(4);
    CHECK(column<Age>(a) == column<Age>(b));
    CHECK(column<Alive>(a) == column<Alive>(b));
    CHECK(column<Income>(a) == column<Income>(b));
    CHECK(column<ledger::Person>(a) == column<ledger::Person>(b));
    CHECK(column<ledger::Amount>(a) == column<ledger::Amount>(b));
}

TEST_CASE("Registre jouet : un emplacement exécute la variante choisie, et elle seule", "[fast][engine]") {
    using SlotS = ToyScheduleWith<ToyAgingSlot>;
    const auto run = [](ToyAgingSlot slot) {
        return simulate<SlotS>(3, Scheduler<SlotS, Store>{slot, Earnings{}, Mortality{}, Summary{}});
    };
    const auto same = [](const Store& a, const Store& b) {
        CHECK(column<Age>(a) == column<Age>(b));
        CHECK(column<Alive>(a) == column<Alive>(b));
        CHECK(column<Income>(a) == column<Income>(b));
        CHECK(column<ledger::Person>(a) == column<ledger::Person>(b));
        CHECK(column<ledger::Amount>(a) == column<ledger::Amount>(b));
    };
    const ToyAgingSlot slow{Aging{}};
    const ToyAgingSlot fast{FastAging{}};
    CHECK((slow.holds<Aging>() && !slow.holds<FastAging>()));
    CHECK((fast.holds<FastAging>() && !fast.holds<Aging>()));

    // Même résultat que le registre où la variante est écrite en dur.
    same(run(slow), simulate<ToyScheduleWith<Aging>>(3));
    same(run(fast), simulate<ToyScheduleWith<FastAging>>(3));
    // À la main : deux ans par an ; la personne 0 atteint 3 ans dès l'année 2.
    CHECK(column<Age>(run(fast)) == std::vector{Years{6}, Years{8}, Years{11}});
    CHECK(column<ledger::Person>(run(fast)) == std::vector{PersonId{0}});
    // Sans argument : la première variante.
    same(simulate<SlotS>(3), simulate<ToyScheduleWith<Aging>>(3));
}

TEST_CASE("Départ : l'emplacement contient le module choisi par les paramètres", "[fast][engine]") {
    EngineParams params;  // departure.module : taux_plein par défaut
    REQUIRE(params.departure.module == DepartureModule::TauxPlein);
    const legislation::ContexteRg& ctx = microsim::testing::reference_legislation();
    CHECK(make_departure(params, ctx).holds<TauxPlein>());
    params.departure.module = DepartureModule::HasardCale;
    CHECK(make_departure(params, ctx).holds<HasardCale>());
    params.departure.module = DepartureModule::ValeurOption;
    CHECK(make_departure(params, ctx).holds<ValeurOption>());
}
