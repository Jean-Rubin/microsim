#pragma once

// Vue d'un module sur le stockage, construite à partir de sa déclaration d'accès.
//
// Un module ne reçoit que cette vue, jamais la Population : il ne peut atteindre
// que ce qu'il a déclaré. Toute autre demande est une erreur de compilation.
//
//   v.read<C>()           ColumnView<const V> ; C dans Reads, ReadsLagged ou Writes
//   v.write<C>()          ColumnView<V>       ; C dans Writes
//   v.append<T>(Field…)   identifiant de la nouvelle ligne ; T dans Appends
//   v.rows<T>()           identifiants des lignes de T ; une colonne de T déclarée,
//                         ou T dans Appends
//   v.restreindre<B>()    la même vue, limitée à une déclaration B que A contient
//
// Une vue ne contient qu'un pointeur : elle se copie et se passe par valeur.
//
// Ajouts et vues de colonnes : un append peut réallouer les colonnes de la table.
// Ne jamais conserver un ColumnView (ni un span) d'une table au-delà d'un append
// sur cette même table : redemander v.read<C>() après l'ajout, ce qui ne coûte
// qu'une lecture de pointeur. Ce point n'est pas vérifié à la compilation ;
// ASan (preset dev) détecte l'usage après réallocation. Les ajouts ne sont pas
// sûrs en multi-thread : ils se font en série, dans l'ordre des identifiants.

#include "microsim/engine/access.hpp"
#include "microsim/population/population.hpp"

#include <utility>

namespace microsim {

template <class A, class Store = Population>
class View {
    static_assert(is_access_v<A>, "View<A> : A doit être un Access<…>");

public:
    using access = A;
    using store_type = Store;

    constexpr explicit View(Store& store) noexcept : store_{&store} {}

    /// Lecture d'une colonne déclarée (Reads, ReadsLagged ou Writes).
    template <ColumnTag C>
        requires access_reads_v<A, C>
    [[nodiscard]] auto read() const noexcept {
        return std::as_const(*store_).template get<C>();
    }
    // Accès refusé : le compilateur cite la ligne `= delete`, d'où le commentaire
    // sur cette même ligne. Corriger la déclaration `access` du module.
    template <class C>
        requires(!access_reads_v<A, C>)
    void read() const = delete;  // ERREUR : colonne C absente de Reads, ReadsLagged et Writes du module

    /// Écriture d'une colonne déclarée dans Writes.
    template <ColumnTag C>
        requires access_writes_v<A, C>
    [[nodiscard]] auto write() const noexcept {
        return store_->template get_mut<C>();
    }
    template <class C>
        requires(!access_writes_v<A, C>)
    void write() const = delete;  // ERREUR : colonne C absente de Writes du module (lecture seule ?)

    /// Ajout d'une ligne à une table déclarée dans Appends (voir Table::append).
    template <class Tag, class... Fs>
        requires access_appends_v<A, Tag> &&
                 requires(typename Store::template table_type<Tag>& t, const Fs&... fs) { t.append(fs...); }
    typename Store::template table_type<Tag>::row_id append(const Fs&... fields) const {
        return store_->template table<Tag>().append(fields...);
    }
    template <class Tag, class... Fs>
        requires(!access_appends_v<A, Tag>)
    void append(const Fs&...) const = delete;  // ERREUR : table Tag absente de Appends du module

    /// Identifiants des lignes d'une table dont le module déclare une colonne ou un ajout.
    template <class Tag>
        requires access_sees_table_v<A, Tag>
    [[nodiscard]] auto rows() const noexcept {
        return std::as_const(*store_).template table<Tag>().row_ids();
    }
    template <class Tag>
        requires(!access_sees_table_v<A, Tag>)
    void rows() const = delete;  // ERREUR : aucune colonne de la table Tag dans l'accès du module

    /// Vue plus étroite, pour du code commun à des modules qui déclarent davantage que lui.
    template <class B>
        requires is_access_v<B> && access_within_v<B, A>
    [[nodiscard]] View<B, Store> restreindre() const noexcept {
        return View<B, Store>{*store_};
    }

private:
    Store* store_;
};

}  // namespace microsim
