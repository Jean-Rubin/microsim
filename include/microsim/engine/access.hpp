#pragma once

// Déclarations d'accès d'un module (SPEC.md § 11).
//
// Un module déclare ce qu'il lit, écrit et ajoute :
//
//     using access = Access<Reads<persons::BirthDate>, Writes<persons::DeathDate>,
//                           ReadsLagged<persons::Household>, Appends<Episodes>>;
//
//   - Reads<C…>       : lecture de la valeur de l'année en cours. Le producteur de
//                       C (s'il y en a un) tourne dans une étape antérieure ;
//                       sinon C est une colonne initiale, constante.
//   - ReadsLagged<C…> : lecture voulue de la valeur de l'année précédente : le
//                       producteur de C tourne dans une étape postérieure.
//   - Writes<C…>      : écriture, et lecture de l'état antérieur de C (le module
//                       écrivain voit sa propre colonne). Jamais une colonne WriteOnce.
//   - Appends<T…>     : ajout de lignes aux tables d'étiquettes T.
//
// Les listes sont facultatives et dans n'importe quel ordre ; une même sorte peut
// apparaître plusieurs fois (les listes sont alors concaténées). Une colonne ne
// figure qu'une fois en tout : Writes donne déjà la lecture.
//
// Le registre (schedule.hpp) vérifie ces déclarations ; la vue (view.hpp) les impose.

#include "microsim/table/table.hpp"

#include <cstddef>
#include <tuple>
#include <type_traits>

namespace microsim {

template <ColumnTag... Cs>
struct Reads {};
template <ColumnTag... Cs>
struct Writes {};
template <ColumnTag... Cs>
struct ReadsLagged {};
template <class... TableTags>
struct Appends {};

namespace detail {

/// Concaténation de TypeList.
template <class... Ls>
struct concat {
    using type = TypeList<>;
};
template <class... A>
struct concat<TypeList<A...>> {
    using type = TypeList<A...>;
};
template <class... A, class... B, class... Rest>
struct concat<TypeList<A...>, TypeList<B...>, Rest...> : concat<TypeList<A..., B...>, Rest...> {};
template <class... Ls>
using concat_t = typename concat<Ls...>::type;

/// Répartition d'une liste de déclarations selon sa sorte.
template <class L>
struct access_part {
    static constexpr bool valid = false;
    using reads = TypeList<>;
    using writes = TypeList<>;
    using lagged = TypeList<>;
    using appends = TypeList<>;
};
template <ColumnTag... Cs>
struct access_part<Reads<Cs...>> : access_part<void> {
    static constexpr bool valid = true;
    using reads = TypeList<Cs...>;
};
template <ColumnTag... Cs>
struct access_part<Writes<Cs...>> : access_part<void> {
    static constexpr bool valid = true;
    using writes = TypeList<Cs...>;
};
template <ColumnTag... Cs>
struct access_part<ReadsLagged<Cs...>> : access_part<void> {
    static constexpr bool valid = true;
    using lagged = TypeList<Cs...>;
};
template <class... Ts>
struct access_part<Appends<Ts...>> : access_part<void> {
    static constexpr bool valid = true;
    using appends = TypeList<Ts...>;
};

template <class T, class List>
inline constexpr bool in_list_v = false;
template <class T, class... Ts>
inline constexpr bool in_list_v<T, TypeList<Ts...>> = (std::same_as<T, Ts> || ...);

template <class List>
inline constexpr std::size_t list_size_v = 0;
template <class... Ts>
inline constexpr std::size_t list_size_v<TypeList<Ts...>> = sizeof...(Ts);

/// I-ième type d'une TypeList.
template <std::size_t I, class List>
struct type_at;
template <std::size_t I, class... Ts>
struct type_at<I, TypeList<Ts...>> {
    using type = std::tuple_element_t<I, std::tuple<Ts...>>;
};
template <std::size_t I, class List>
using type_at_t = typename type_at<I, List>::type;

/// Vrai si une colonne de la liste appartient à la table Tag.
template <class Tag, class List>
inline constexpr bool has_column_of_v = false;
template <class Tag, class... Cs>
inline constexpr bool has_column_of_v<Tag, TypeList<Cs...>> = (std::same_as<typename Cs::table, Tag> || ...);

}  // namespace detail

/// Déclaration d'accès complète d'un module.
template <class... Lists>
struct Access {
    static_assert((detail::access_part<Lists>::valid && ...),
                  "Access n'accepte que Reads<…>, Writes<…>, ReadsLagged<…> et Appends<…>");

    using reads = detail::concat_t<typename detail::access_part<Lists>::reads...>;
    using writes = detail::concat_t<typename detail::access_part<Lists>::writes...>;
    using lagged = detail::concat_t<typename detail::access_part<Lists>::lagged...>;
    using appends = detail::concat_t<typename detail::access_part<Lists>::appends...>;
};

template <class T>
inline constexpr bool is_access_v = false;
template <class... Ls>
inline constexpr bool is_access_v<Access<Ls...>> = true;

/// Colonne lisible : déclarée dans Reads, ReadsLagged ou Writes.
template <class A, class C>
inline constexpr bool access_reads_v = detail::in_list_v<C, typename A::reads> ||
                                       detail::in_list_v<C, typename A::lagged> ||
                                       detail::in_list_v<C, typename A::writes>;

/// Colonne modifiable : déclarée dans Writes.
template <class A, class C>
inline constexpr bool access_writes_v = detail::in_list_v<C, typename A::writes>;

/// Table complétable : déclarée dans Appends.
template <class A, class Tag>
inline constexpr bool access_appends_v = detail::in_list_v<Tag, typename A::appends>;

/// Table dont le module voit les lignes : une colonne déclarée, ou un ajout.
template <class A, class Tag>
inline constexpr bool access_sees_table_v = detail::has_column_of_v<Tag, typename A::reads> ||
                                            detail::has_column_of_v<Tag, typename A::lagged> ||
                                            detail::has_column_of_v<Tag, typename A::writes> ||
                                            access_appends_v<A, Tag>;

namespace detail {
template <class B, class A, class Reads, class Writes, class Appends>
inline constexpr bool access_within = false;
template <class B, class A, class... Rs, class... Ws, class... Ts>
inline constexpr bool access_within<B, A, TypeList<Rs...>, TypeList<Ws...>, TypeList<Ts...>> =
    (access_reads_v<A, Rs> && ...) && (access_writes_v<A, Ws> && ...) && (access_appends_v<A, Ts> && ...);
}  // namespace detail

/// Tout ce que B déclare, A le déclare aussi (les lectures décalées de B comme des lectures).
template <class B, class A>
inline constexpr bool access_within_v =
    detail::access_within<B, A, detail::concat_t<typename B::reads, typename B::lagged>, typename B::writes,
                          typename B::appends>;

}  // namespace microsim
