#pragma once

// Registre des modules de la boucle annuelle (SPEC.md § 2 et § 11).
//
//     using S = Schedule<Initial<colonnes fournies à T0…>,
//                        Step<Stage::Transitions, ModuleA, ModuleB>,
//                        Step<Stage::DatedEvents, ModuleC>, …>;
//     Scheduler<S> sched{};          // vérifie S à la compilation
//     sched.run_year(pop, ctx);      // appels directs, dans l'ordre
//
// Étapes : celles de SPEC.md § 2, dans l'ordre strict (a, b1, b1 bis, b2, c à f), chacune
// au plus une fois (une étape peut manquer).
//
// Contrat d'une étape : ses modules sont indépendants. Leur ordre ne change pas
// le résultat, et ils pourraient tourner en parallèle. En J1, ils tournent en
// série, dans l'ordre de déclaration ; le parallélisme est à l'intérieur des
// modules (OpenMP sur les colonnes).
//
// Colonnes initiales (Initial<…>) : celles dont la population initiale fournit
// une valeur significative à T0. Une colonne lue sans producteur doit l'être.
//
// Règles vérifiées (premier manquement signalé, avec ses types) :
//   - StagesOutOfOrder        étapes hors de l'ordre a…f, ou répétées ;
//   - DuplicateDeclaration    colonne (ou table) déclarée deux fois par un module ;
//   - WriteToWriteOnce        Writes<C> sur une colonne WriteOnce ;
//   - WriteConflict           deux modules d'une étape écrivent la même colonne ;
//   - ReadWriteSameStep       un module lit ce qu'un autre de la même étape écrit ;
//   - AppendConflict          un module ajoute à une table qu'un autre module de
//                             la même étape déclare (colonne ou ajout) ;
//   - ImplicitLaggedRead      Reads<C> alors que C n'est produite que plus tard
//                             dans l'année : déclarer ReadsLagged<C> si voulu ;
//   - LaggedButProducedEarlier ReadsLagged<C> alors que C est déjà produite
//                             plus tôt dans l'année : c'est un Reads<C> ;
//   - LaggedWithoutWriter     ReadsLagged<C> alors qu'aucun module n'écrit C ;
//   - LaggedNotInitial        ReadsLagged<C> alors que la population initiale ne
//                             fournit pas C (pas de valeur la première année) ;
//   - NeverProduced           Reads<C> alors que ni un module ni la population
//                             initiale ne produit C.
//
// Les lignes ajoutées ne sont pas soumises à l'analyse de décalage : les tables
// ne font que croître et un module voit toutes les lignes ajoutées avant lui.
// Au plus un module ajoute à une table donnée par étape : identifiants déterministes.
//
// Mise en œuvre : diagnose<S>() est une fonction consteval sur des tableaux de
// déclarations (types comparés par adresse d'une variable gabarit), sans erreur
// dure : ValidSchedule<S> s'en sert. Scheduler<S> instancie, en cas de manquement,
// une struct schedule_error::<Manquement><Colonne, Module…> dont le static_assert
// nomme le problème ; les types fautifs apparaissent dans le contexte d'instanciation.

#include "microsim/engine/access.hpp"
#include "microsim/engine/hazard_scales.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>

namespace microsim {

/// Étapes de la boucle annuelle, a à f de SPEC.md § 2 (b compte trois étapes).
enum class Stage : std::uint8_t {
    Transitions = 0,    // a. transitions en temps continu
    Unions = 1,         // b1. marché matrimonial : vie et fin des unions
    Matching = 2,       // b1 bis. marché matrimonial : formation des unions (appariement)
    DatedEvents = 3,    // b2. événements démographiques datés (naissances)
    Households = 4,     // b3. ménages : couples, séparations, départ des enfants, orphelins
    Alignment = 5,      // c. alignement démographique
    AnnualSummary = 6,  // d. bilan annuel, couche d'adaptation légale
    Legislation = 7,    // e. appels législatifs
    Retirement = 8,     // f. décision de départ
};

/// Colonnes fournies par la population initiale.
template <ColumnTag... Cs>
struct Initial {
    using columns = TypeList<Cs...>;
};

/// Étape du registre : ses modules, indépendants entre eux.
template <Stage S, class... Ms>
struct Step {
    static constexpr Stage stage = S;
    using modules = TypeList<Ms...>;
};

/// Contexte d'une année simulée, passé à chaque module.
struct YearContext {
    Year year;
    rng::Seed seed;
    /// Multiplicateurs exogènes de risque par cellule (engine/hazard_scales.hpp). Jamais nul.
    const HazardScales* scales = &kUnitScales;
    /// Réplication du scénario (rng/philox.hpp, ctr[3]) : 0 par défaut.
    rng::Replication replication{0};
};

/// Un module : `using access = Access<…>;` et `run(View<access, Store>, const YearContext&) const noexcept`.
template <class M, class Store>
concept SimulationModule = requires { typename M::access; } && is_access_v<typename M::access> &&
                           requires(const M& m, View<typename M::access, Store> v, const YearContext& ctx) {
                               { m.run(v, ctx) } noexcept;
                           };

template <class InitialList, class... Steps>
struct Schedule;

namespace detail {

template <class T>
inline constexpr bool is_step_v = false;
template <Stage S, class... Ms>
inline constexpr bool is_step_v<Step<S, Ms...>> = true;

template <class StepT>
inline constexpr std::size_t step_size_v = list_size_v<typename StepT::modules>;

}  // namespace detail

template <ColumnTag... Init, class... Steps>
struct Schedule<Initial<Init...>, Steps...> {
    static_assert((detail::is_step_v<Steps> && ...), "Schedule<Initial<…>, Step<…>…>");

    using initial = TypeList<Init...>;
    using steps = TypeList<Steps...>;
    /// Tous les modules, étape par étape, dans l'ordre d'exécution.
    using modules = detail::concat_t<typename Steps::modules...>;

    static constexpr std::size_t module_count = (detail::step_size_v<Steps> + ... + 0);
    /// Étapes déclarées, dans l'ordre.
    static constexpr std::array<Stage, sizeof...(Steps)> stages{Steps::stage...};
    /// Étape de chaque module.
    static constexpr auto module_stages = [] {
        std::array<Stage, module_count> out{};
        std::size_t k = 0;
        (void)k;  // registre vide
        ((void)([&] {
             for (std::size_t i = 0; i < detail::step_size_v<Steps>; ++i) {
                 out[k++] = Steps::stage;
             }
         }()),
         ...);
        return out;
    }();
};

// --- Diagnostic --------------------------------------------------------------

enum class DiagnosticKind : std::uint8_t {
    Ok,
    StagesOutOfOrder,
    DuplicateDeclaration,
    WriteToWriteOnce,
    WriteConflict,
    ReadWriteSameStep,
    AppendConflict,
    ImplicitLaggedRead,
    LaggedButProducedEarlier,
    LaggedWithoutWriter,
    LaggedNotInitial,
    NeverProduced,
};

/// Premier manquement du registre. decl_a et decl_b indexent les déclarations
/// (detail::schedule_decls) ; step indexe les étapes (StagesOutOfOrder).
struct Diagnostic {
    DiagnosticKind kind = DiagnosticKind::Ok;
    std::size_t decl_a = 0;
    std::size_t decl_b = 0;
    std::size_t step = 0;
};

namespace detail {

/// Identité d'un type dans une évaluation constante : son indice (première
/// occurrence) dans l'univers du registre, liste de tous les types qu'il
/// mentionne. L'adresse d'une variable gabarit serait plus simple, mais GCC
/// refuse de comparer deux adresses à la compilation sous -fsanitize=undefined.
using TypeId = std::size_t;

template <class List>
struct tables_of;
template <class... Cs>
struct tables_of<TypeList<Cs...>> {
    using type = TypeList<typename Cs::table...>;
};
template <class List>
using tables_of_t = typename tables_of<List>::type;

/// Types mentionnés par une déclaration d'accès : colonnes, tables ajoutées,
/// tables des colonnes.
template <class A>
using access_types_t = concat_t<typename A::reads, typename A::lagged, typename A::writes, typename A::appends,
                                tables_of_t<typename A::reads>, tables_of_t<typename A::lagged>,
                                tables_of_t<typename A::writes>>;

template <class Init, class Modules>
struct universe_of;
template <class Init, class... Ms>
struct universe_of<Init, TypeList<Ms...>> {
    using type = concat_t<Init, access_types_t<typename Ms::access>...>;
};

template <class T, class U>
struct type_index;
template <class T, class... Us>
struct type_index<T, TypeList<Us...>> {
    static constexpr TypeId value = index_of<T, Us...>();
};
template <class T, class U>
inline constexpr TypeId type_id = type_index<T, U>::value;

enum class DeclKind : std::uint8_t { Read, Lagged, Write, Append };

struct Decl {
    DeclKind kind = DeclKind::Read;
    TypeId item = 0;   // colonne, ou étiquette de table pour Append
    TypeId table = 0;  // étiquette de table
    bool write_once = false;
    std::size_t module = 0;  // indice global du module
    std::size_t pos = 0;     // position dans la liste de sa sorte
};

template <class A>
inline constexpr std::size_t decl_count_v = list_size_v<typename A::reads> + list_size_v<typename A::lagged> +
                                            list_size_v<typename A::writes> + list_size_v<typename A::appends>;

template <DeclKind K, class U, std::size_t N, class... Cs>
constexpr void push_columns(std::array<Decl, N>& out, std::size_t& k, std::size_t m, TypeList<Cs...>) {
    std::size_t pos = 0;
    (void)m;  // liste vide : m et pos inutilisés
    (void)pos;
    ((out[k++] = Decl{K, type_id<Cs, U>, type_id<typename Cs::table, U>, is_write_once_v<Cs>, m, pos++}), ...);
}

template <class U, std::size_t N, class... Ts>
constexpr void push_tables(std::array<Decl, N>& out, std::size_t& k, std::size_t m, TypeList<Ts...>) {
    std::size_t pos = 0;
    (void)m;
    (void)pos;
    ((out[k++] = Decl{DeclKind::Append, type_id<Ts, U>, type_id<Ts, U>, false, m, pos++}), ...);
}

template <class U, class... Ms>
constexpr auto collect_decls(TypeList<Ms...>) {
    std::array<Decl, (decl_count_v<typename Ms::access> + ... + 0)> out{};
    std::size_t k = 0;
    std::size_t m = 0;
    (void)k;  // registre vide : k et m inutilisés
    (void)m;
    (
        [&] {
            using A = typename Ms::access;
            push_columns<DeclKind::Read, U>(out, k, m, typename A::reads{});
            push_columns<DeclKind::Lagged, U>(out, k, m, typename A::lagged{});
            push_columns<DeclKind::Write, U>(out, k, m, typename A::writes{});
            push_tables<U>(out, k, m, typename A::appends{});
            ++m;
        }(),
        ...);
    return out;
}

template <class U, class... Cs>
constexpr auto collect_ids(TypeList<Cs...>) {
    return std::array<TypeId, sizeof...(Cs)>{type_id<Cs, U>...};
}

template <class S>
using universe_t = typename universe_of<typename S::initial, typename S::modules>::type;

/// Toutes les déclarations du registre, module par module.
template <class S>
inline constexpr auto schedule_decls = collect_decls<universe_t<S>>(typename S::modules{});

/// Colonnes initiales du registre.
template <class S>
inline constexpr auto initial_ids = collect_ids<universe_t<S>>(typename S::initial{});

}  // namespace detail

namespace detail {

/// Calcul du premier manquement. Coût : linéaire en nombre de déclarations D et
/// en taille de l'univers, plus la somme des carrés des déclarations par étape
/// (comparaisons deux à deux à l'intérieur d'une étape). Les déclarations sont
/// rangées module par module, et les modules étape par étape : un module, ou une
/// étape, occupe une plage contiguë. L'évaluateur constexpr des compilateurs est
/// lent (GCC surtout) : une version naïve en O(D²) coûtait plusieurs secondes
/// de compilation à 60 modules.
template <class S>
consteval Diagnostic compute_diagnostic() {
    const auto& decls = schedule_decls<S>;
    const auto& stage_of = S::module_stages;
    const std::size_t n = decls.size();
    constexpr std::size_t kUniverse = list_size_v<universe_t<S>>;
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    const auto is_read = [](DeclKind k) { return k == DeclKind::Read || k == DeclKind::Lagged; };
    const auto stage_at = [&](std::size_t decl) { return stage_of[decls[decl].module]; };

    // 1. Étapes dans l'ordre strict. Ensuite, une étape = une plage contiguë.
    for (std::size_t i = 1; i < S::stages.size(); ++i) {
        if (!(S::stages[i - 1] < S::stages[i])) {
            return {DiagnosticKind::StagesOutOfOrder, 0, 0, i};
        }
    }

    // 2. Chaque module pris seul : doublons à l'intérieur de sa plage.
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n && decls[j].module == decls[i].module; ++j) {
            if (decls[j].item == decls[i].item) {
                return {DiagnosticKind::DuplicateDeclaration, i, j, 0};
            }
        }
        if (decls[i].kind == DeclKind::Write && decls[i].write_once) {
            return {DiagnosticKind::WriteToWriteOnce, i, i, 0};
        }
    }

    // 3. Modules d'une même étape, deux à deux, à l'intérieur de la plage de l'étape.
    for (std::size_t begin = 0; begin < n;) {
        std::size_t end = begin;
        while (end < n && stage_at(end) == stage_at(begin)) {
            ++end;
        }
        for (std::size_t i = begin; i < end; ++i) {
            for (std::size_t j = begin; j < end; ++j) {
                const auto& a = decls[i];
                const auto& b = decls[j];
                if (a.module == b.module) {
                    continue;
                }
                if (a.kind == DeclKind::Write && b.kind == DeclKind::Write && a.item == b.item && i < j) {
                    return {DiagnosticKind::WriteConflict, i, j, 0};
                }
                if (is_read(a.kind) && b.kind == DeclKind::Write && a.item == b.item) {
                    return {DiagnosticKind::ReadWriteSameStep, i, j, 0};
                }
                if (a.kind == DeclKind::Append && b.table == a.table) {
                    return {DiagnosticKind::AppendConflict, i, j, 0};
                }
            }
        }
        begin = end;
    }

    // 4. Lectures et production dans l'année. Par type : premier écrivain de la
    //    première étape et premier écrivain de la dernière étape qui l'écrivent.
    std::array<bool, kUniverse> initial{};
    for (const auto id : initial_ids<S>) {
        initial[id] = true;
    }
    std::array<std::size_t, kUniverse> first_writer{};
    std::array<std::size_t, kUniverse> last_writer{};
    first_writer.fill(kNone);
    last_writer.fill(kNone);
    for (std::size_t j = 0; j < n; ++j) {
        if (decls[j].kind != DeclKind::Write) {
            continue;
        }
        const auto id = decls[j].item;
        if (first_writer[id] == kNone) {
            first_writer[id] = j;  // les déclarations sont dans l'ordre des étapes
        }
        if (last_writer[id] == kNone || stage_at(last_writer[id]) < stage_at(j)) {
            last_writer[id] = j;
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto& r = decls[i];
        if (!is_read(r.kind)) {
            continue;
        }
        const Stage s = stage_at(i);
        const std::size_t first = first_writer[r.item];
        const std::size_t last = last_writer[r.item];
        // Un écrivain de la même étape a déjà été refusé (3.) : il ne reste que
        // des écrivains strictement antérieurs ou strictement postérieurs.
        const bool earlier = first != kNone && stage_at(first) < s;
        const bool later = last != kNone && s < stage_at(last);
        if (r.kind == DeclKind::Read) {
            if (earlier) {
                continue;
            }
            if (later) {
                return {DiagnosticKind::ImplicitLaggedRead, i, last, 0};
            }
            if (!initial[r.item]) {
                return {DiagnosticKind::NeverProduced, i, i, 0};
            }
        } else {
            if (earlier) {
                return {DiagnosticKind::LaggedButProducedEarlier, i, first, 0};
            }
            if (!later) {
                return {DiagnosticKind::LaggedWithoutWriter, i, i, 0};
            }
            if (!initial[r.item]) {
                return {DiagnosticKind::LaggedNotInitial, i, i, 0};
            }
        }
    }
    return {};
}

/// Évalué une fois par registre.
template <class S>
inline constexpr Diagnostic diagnostic_v = compute_diagnostic<S>();

}  // namespace detail

/// Premier manquement du registre S, ou DiagnosticKind::Ok. Sans erreur dure.
template <class S>
consteval Diagnostic diagnose() {
    return detail::diagnostic_v<S>;
}

/// Registre sans manquement. Faux, sans erreur dure, pour un registre fautif :
/// c'est ce qu'utilisent les tests négatifs.
template <class S>
concept ValidSchedule = (diagnose<S>().kind == DiagnosticKind::Ok);

namespace detail {

/// Type désigné par une déclaration : colonne, ou étiquette de table pour Append.
template <class S, std::size_t I>
struct decl_types {
    static constexpr Decl d = schedule_decls<S>[I];
    using module = type_at_t<d.module, typename S::modules>;
    using access = typename module::access;
    using list = std::conditional_t<
        d.kind == DeclKind::Read, typename access::reads,
        std::conditional_t<d.kind == DeclKind::Lagged, typename access::lagged,
                           std::conditional_t<d.kind == DeclKind::Write, typename access::writes,
                                              typename access::appends>>>;
    using item = type_at_t<d.pos, list>;
};

template <class...>
inline constexpr bool always_false_v = false;

}  // namespace detail

// --- Messages d'erreur -------------------------------------------------------
// Chaque struct porte un manquement ; ses paramètres nomment la colonne et les
// modules en cause dans le contexte d'instanciation affiché par le compilateur.

namespace schedule_error {

template <Stage Previous, Stage Next>
struct StagesOutOfOrder {
    static_assert(detail::always_false_v<std::integral_constant<Stage, Next>>,
                  "registre : etapes hors de l'ordre de SPEC.md 2 (a a f) ou repetees. "
                  "Ranger les Step<Stage::…> dans l'ordre, une fois chacune.");
};
template <class Column, class Module>
struct DuplicateDeclaration {
    static_assert(detail::always_false_v<Column, Module>,
                  "registre : colonne (ou table) declaree deux fois par un meme module. "
                  "Writes<C> donne deja la lecture : ne garder qu'une declaration.");
};
template <class Column, class Writer>
struct WriteToWriteOnce {
    static_assert(detail::always_false_v<Column, Writer>,
                  "registre : Writes sur une colonne WriteOnce. Sa valeur est fixee a l'ajout "
                  "de la ligne : ajouter une nouvelle ligne plutot que modifier celle-ci.");
};
template <class Column, class Writer1, class Writer2>
struct WriteConflict {
    static_assert(detail::always_false_v<Column, Writer1, Writer2>,
                  "registre : conflit d'ecriture, deux modules de la meme etape ecrivent la meme "
                  "colonne. Une colonne n'a qu'un ecrivain par etape.");
};
template <class Column, class Reader, class Writer>
struct ReadWriteSameStep {
    static_assert(detail::always_false_v<Column, Reader, Writer>,
                  "registre : un module lit une colonne qu'un autre module de la meme etape ecrit. "
                  "Les modules d'une etape sont independants : les placer dans des etapes differentes.");
};
template <class Table, class Appender, class Other>
struct AppendConflict {
    static_assert(detail::always_false_v<Table, Appender, Other>,
                  "registre : un module ajoute des lignes a une table qu'un autre module de la "
                  "meme etape lit, ecrit ou complete aussi.");
};
template <class Column, class Reader, class LaterWriter>
struct ImplicitLaggedRead {
    static_assert(detail::always_false_v<Column, Reader, LaterWriter>,
                  "registre : colonne lue avant d'etre produite dans l'annee (lecture implicitement "
                  "decalee). Declarer ReadsLagged<C> si la valeur de l'annee precedente est voulue, "
                  "sinon placer le lecteur apres le producteur.");
};
template <class Column, class Reader, class EarlierWriter>
struct LaggedButProducedEarlier {
    static_assert(detail::always_false_v<Column, Reader, EarlierWriter>,
                  "registre : ReadsLagged sur une colonne deja produite plus tot dans l'annee : "
                  "le module lirait la valeur de l'annee en cours. Declarer Reads<C>.");
};
template <class Column, class Reader>
struct LaggedWithoutWriter {
    static_assert(detail::always_false_v<Column, Reader>,
                  "registre : ReadsLagged sur une colonne qu'aucun module n'ecrit : "
                  "la valeur ne change jamais. Declarer Reads<C>.");
};
template <class Column, class Reader>
struct LaggedNotInitial {
    static_assert(detail::always_false_v<Column, Reader>,
                  "registre : ReadsLagged sur une colonne que la population initiale ne fournit "
                  "pas : la premiere annee n'aurait pas de valeur. L'ajouter a Initial<…> ou "
                  "lire apres le producteur.");
};
template <class Column, class Reader>
struct NeverProduced {
    static_assert(detail::always_false_v<Column, Reader>,
                  "registre : colonne lue mais produite ni par un module ni par la population "
                  "initiale. Ajouter son producteur, ou l'ajouter a Initial<…>.");
};
template <class Module>
struct NotAModule {
    static_assert(detail::always_false_v<Module>,
                  "registre : un module doit declarer `using access = Access<…>;` et "
                  "`void run(View<access, Store>, const YearContext&) const noexcept`.");
};

}  // namespace schedule_error

namespace detail {

/// Instancie le message du manquement de S, s'il y en a un.
template <class S>
consteval bool enforce() {
    constexpr Diagnostic d = diagnose<S>();
    constexpr auto K = d.kind;
    if constexpr (K == DiagnosticKind::Ok) {
        return true;
    } else if constexpr (K == DiagnosticKind::StagesOutOfOrder) {
        return sizeof(schedule_error::StagesOutOfOrder<S::stages[d.step - 1], S::stages[d.step]>) == 0;
    } else {
        using A = decl_types<S, d.decl_a>;
        using B = decl_types<S, d.decl_b>;
        using Col = typename A::item;
        using MA = typename A::module;
        using MB = typename B::module;
        if constexpr (K == DiagnosticKind::DuplicateDeclaration) {
            return sizeof(schedule_error::DuplicateDeclaration<Col, MA>) == 0;
        } else if constexpr (K == DiagnosticKind::WriteToWriteOnce) {
            return sizeof(schedule_error::WriteToWriteOnce<Col, MA>) == 0;
        } else if constexpr (K == DiagnosticKind::WriteConflict) {
            return sizeof(schedule_error::WriteConflict<Col, MA, MB>) == 0;
        } else if constexpr (K == DiagnosticKind::ReadWriteSameStep) {
            return sizeof(schedule_error::ReadWriteSameStep<Col, MA, MB>) == 0;
        } else if constexpr (K == DiagnosticKind::AppendConflict) {
            return sizeof(schedule_error::AppendConflict<Col, MA, MB>) == 0;
        } else if constexpr (K == DiagnosticKind::ImplicitLaggedRead) {
            return sizeof(schedule_error::ImplicitLaggedRead<Col, MA, MB>) == 0;
        } else if constexpr (K == DiagnosticKind::LaggedButProducedEarlier) {
            return sizeof(schedule_error::LaggedButProducedEarlier<Col, MA, MB>) == 0;
        } else if constexpr (K == DiagnosticKind::LaggedWithoutWriter) {
            return sizeof(schedule_error::LaggedWithoutWriter<Col, MA>) == 0;
        } else if constexpr (K == DiagnosticKind::LaggedNotInitial) {
            return sizeof(schedule_error::LaggedNotInitial<Col, MA>) == 0;
        } else {
            static_assert(K == DiagnosticKind::NeverProduced);
            return sizeof(schedule_error::NeverProduced<Col, MA>) == 0;
        }
    }
}

template <class M, class Store>
consteval bool enforce_module() {
    if constexpr (SimulationModule<M, Store>) {
        return true;
    } else {
        return sizeof(schedule_error::NotAModule<M>) == 0;
    }
}

}  // namespace detail

/// Exécuteur d'un registre vérifié. Contient les modules (construits une fois,
/// hors de la boucle) et les appelle directement : ni virtuel, ni allocation, ni
/// effacement de type.
template <class S, class Store = Population, class Modules = typename S::modules>
class Scheduler;

template <class S, class Store, class... Ms>
class Scheduler<S, Store, TypeList<Ms...>> {
    // Une erreur ici signale un module mal formé : voir schedule_error::NotAModule.
    static_assert((detail::enforce_module<Ms, Store>() && ...));
    // Une erreur ici signale un registre fautif : voir le schedule_error::… cité.
    static_assert(detail::enforce<S>());

public:
    using schedule = S;

    constexpr Scheduler() noexcept((std::is_nothrow_default_constructible_v<Ms> && ...)) = default;
    template <class = void>
        requires(sizeof...(Ms) > 0)
    constexpr explicit Scheduler(Ms... modules) noexcept((std::is_nothrow_move_constructible_v<Ms> && ...))
        : modules_{std::move(modules)...} {}

    /// Simule une année : chaque étape dans l'ordre, chaque module de l'étape dans
    /// l'ordre de déclaration.
    void run_year(Store& store, const YearContext& ctx) const noexcept {
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (std::get<I>(modules_).run(View<typename Ms::access, Store>{store}, ctx), ...);
        }(std::index_sequence_for<Ms...>{});
    }

    /// Module par type, pour les tests et le paramétrage.
    template <class M>
    [[nodiscard]] const M& module() const noexcept {
        return std::get<M>(modules_);
    }

private:
    std::tuple<Ms...> modules_;
};

}  // namespace microsim
