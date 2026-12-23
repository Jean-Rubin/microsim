#pragma once

// Index de regroupement au format CSR (« compressed sparse row »).
//
// Les tables de longueur variable par personne (épisodes, unions, filiations,
// droits) sont en ajout seul, dans l'ordre d'insertion. Pour parcourir les
// lignes d'une personne, on construit un index dérivé :
//   - offsets_[k] .. offsets_[k + 1] délimitent, dans rows_, les lignes de la clé k ;
//   - à l'intérieur d'un groupe, les lignes sont dans l'ordre des identifiants
//     (tri par dénombrement stable).
// Construction en O(n_clés + n_lignes), sans tri par comparaison.
//
// L'index est une valeur dérivée : il n'est pas mis à jour quand la table change.
// Le reconstruire après tout ajout ou toute modification d'une colonne clé.

#include "microsim/table/table.hpp"

#include <cassert>
#include <concepts>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace microsim {

template <class KeyId, class RowId>
class GroupIndex {
public:
    /// Regroupe les lignes de `table` selon une ou plusieurs colonnes clés de type
    /// KeyId (Unions : PartnerA et PartnerB ; une ligne figure alors dans le groupe
    /// de chacune de ses clés). Les clés invalides ou >= n_keys sont ignorées.
    template <ColumnTag... KeyCols, class Tbl>
        requires(sizeof...(KeyCols) >= 1) &&
                (std::same_as<typename KeyCols::value_type, KeyId> && ...) &&
                std::same_as<typename Tbl::row_id, RowId>
    [[nodiscard]] static GroupIndex build(const Tbl& table, std::size_t n_keys) {
        GroupIndex index;
        index.offsets_.assign(n_keys + 1, 0);

        const auto in_range = [n_keys](KeyId k) { return k.is_valid() && k.value() < n_keys; };

        // 1. Comptage par clé.
        (
            [&] {
                for (const KeyId k : table.template get<KeyCols>()) {
                    if (in_range(k)) {
                        ++index.offsets_[k.value() + 1];
                    }
                }
            }(),
            ...);

        // 2. Sommes cumulées.
        for (std::size_t k = 0; k < n_keys; ++k) {
            index.offsets_[k + 1] += index.offsets_[k];
        }

        // 3. Placement stable : lignes parcourues dans l'ordre des identifiants.
        index.rows_.resize(index.offsets_[n_keys]);
        std::vector<std::size_t> cursor(index.offsets_.begin(), index.offsets_.end() - 1);
        for (const RowId r : table.row_ids()) {
            (
                [&] {
                    const KeyId k = table.template get<KeyCols>()[r];
                    if (in_range(k)) {
                        index.rows_[cursor[k.value()]++] = r;
                    }
                }(),
                ...);
        }
        return index;
    }

    /// Regroupe les lignes d'après une seule colonne clé, donnée par sa vue (un
    /// module n'a accès qu'à des vues, jamais à la table).
    [[nodiscard]] static GroupIndex from_keys(ColumnView<const KeyId, RowId> keys, std::size_t n_keys) {
        GroupIndex index;
        index.offsets_.assign(n_keys + 1, 0);
        for (const KeyId k : keys) {
            if (k.is_valid() && k.value() < n_keys) {
                ++index.offsets_[k.value() + 1];
            }
        }
        for (std::size_t k = 0; k < n_keys; ++k) {
            index.offsets_[k + 1] += index.offsets_[k];
        }
        index.rows_.resize(index.offsets_[n_keys]);
        std::vector<std::size_t> cursor(index.offsets_.begin(), index.offsets_.end() - 1);
        for (std::size_t r = 0; r < keys.size(); ++r) {
            const RowId row{static_cast<typename RowId::rep>(r)};
            const KeyId k = keys[row];
            if (k.is_valid() && k.value() < n_keys) {
                index.rows_[cursor[k.value()]++] = row;
            }
        }
        return index;
    }

    /// Regroupe les seules lignes des clés retenues (`retenues[k]` non nul), dans le même
    /// ordre que l'index complet. À préférer quand peu de clés sont lues : le placement,
    /// qui écrit en ordre dispersé, domine le coût sur les grandes tables. Lire une clé
    /// écartée est une erreur (assertion), pas un groupe vide.
    [[nodiscard]] static GroupIndex from_keys(ColumnView<const KeyId, RowId> keys,
                                              std::vector<unsigned char> retenues) {
        const std::size_t n_keys = retenues.size();
        GroupIndex index;
        index.offsets_.assign(n_keys + 1, 0);
        const auto garde = [&](KeyId k) {
            return k.is_valid() && k.value() < n_keys && retenues[k.value()] != 0;
        };
        for (const KeyId k : keys) {
            if (garde(k)) {
                ++index.offsets_[k.value() + 1];
            }
        }
        for (std::size_t k = 0; k < n_keys; ++k) {
            index.offsets_[k + 1] += index.offsets_[k];
        }
        index.rows_.resize(index.offsets_[n_keys]);
        std::vector<std::size_t> cursor(index.offsets_.begin(), index.offsets_.end() - 1);
        for (std::size_t r = 0; r < keys.size(); ++r) {
            const RowId row{static_cast<typename RowId::rep>(r)};
            if (const KeyId k = keys[row]; garde(k)) {
                index.rows_[cursor[k.value()]++] = row;
            }
        }
        index.retenues_ = std::move(retenues);
        return index;
    }

    /// Même index que build<A, B>, à partir des vues de deux colonnes clés.
    [[nodiscard]] static GroupIndex from_keys(ColumnView<const KeyId, RowId> a, ColumnView<const KeyId, RowId> b,
                                              std::size_t n_keys) {
        GroupIndex index;
        index.offsets_.assign(n_keys + 1, 0);
        const auto in_range = [n_keys](KeyId k) { return k.is_valid() && k.value() < n_keys; };
        for (const auto& keys : {a, b}) {
            for (const KeyId k : keys) {
                if (in_range(k)) {
                    ++index.offsets_[k.value() + 1];
                }
            }
        }
        for (std::size_t k = 0; k < n_keys; ++k) {
            index.offsets_[k + 1] += index.offsets_[k];
        }
        index.rows_.resize(index.offsets_[n_keys]);
        std::vector<std::size_t> cursor(index.offsets_.begin(), index.offsets_.end() - 1);
        for (std::size_t r = 0; r < a.size(); ++r) {
            const RowId row{static_cast<typename RowId::rep>(r)};
            for (const KeyId k : {a[row], b[row]}) {
                if (in_range(k)) {
                    index.rows_[cursor[k.value()]++] = row;
                }
            }
        }
        return index;
    }

    /// Lignes de la clé k, dans l'ordre croissant des identifiants.
    [[nodiscard]] std::span<const RowId> operator[](KeyId k) const noexcept {
        assert(k.is_valid() && k.value() < key_count());
        assert(retenues_.empty() || retenues_[k.value()] != 0);
        const std::size_t first = offsets_[k.value()];
        const std::size_t last = offsets_[k.value() + 1];
        return std::span<const RowId>{rows_}.subspan(first, last - first);
    }

    [[nodiscard]] std::size_t key_count() const noexcept { return offsets_.size() - 1; }
    [[nodiscard]] std::size_t entry_count() const noexcept { return rows_.size(); }

private:
    GroupIndex() = default;

    std::vector<std::size_t> offsets_;  // n_keys + 1 valeurs croissantes
    std::vector<RowId> rows_;
    std::vector<unsigned char> retenues_;  // clés regroupées ; vide : toutes
};

/// Raccourci : `group_by<episodes::Person>(episodes, n_personnes)`.
template <ColumnTag KeyCol, ColumnTag... MoreKeyCols, class Tbl>
[[nodiscard]] auto group_by(const Tbl& table, std::size_t n_keys) {
    return GroupIndex<typename KeyCol::value_type, typename Tbl::row_id>::template build<KeyCol, MoreKeyCols...>(
        table, n_keys);
}

}  // namespace microsim
