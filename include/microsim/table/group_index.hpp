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

#include <algorithm>
#include <array>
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

    /// Même index, limité aux clés de `premiere` à `premiere` + `n_keys` - 1 : son coût suit cette plage, pas le
    /// nombre total de clés. Lire une clé hors de la plage est une erreur (assertion).
    [[nodiscard]] static GroupIndex from_keys(ColumnView<const KeyId, RowId> keys, KeyId premiere, std::size_t n_keys) {
        GroupIndex index;
        index.premiere_ = premiere.value();
        index.offsets_.assign(n_keys + 1, 0);
        // Une clé inférieure à la première donne un rang immense, hors de la plage.
        const auto rang = [&](KeyId k) { return std::size_t{k.value()} - index.premiere_; };
        for (const KeyId k : keys) {
            if (k.is_valid() && rang(k) < n_keys) {
                ++index.offsets_[rang(k) + 1];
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
            if (k.is_valid() && rang(k) < n_keys) {
                index.rows_[cursor[rang(k)]++] = row;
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
        // Les lignes retenues sont d'abord relevées par petits blocs, sans branchement : les clés
        // se suivent sans ordre, et une ligne sur quelques-unes est gardée. Une clé invalide ou
        // hors bornes tombe sur la case de plus, qui n'est jamais retenue.
        retenues.push_back(0);
        const auto pour_chaque_ligne = [&](auto&& f) {
            constexpr std::size_t kBloc = 1024;
            std::array<RowId, kBloc> lignes;
            for (std::size_t debut = 0; debut < keys.size(); debut += kBloc) {
                const std::size_t fin = std::min(debut + kBloc, keys.size());
                std::size_t m = 0;
                for (std::size_t r = debut; r < fin; ++r) {
                    const RowId row{static_cast<typename RowId::rep>(r)};
                    lignes[m] = row;
                    m += retenues[std::min<std::size_t>(keys[row].value(), n_keys)] != 0 ? 1U : 0U;
                }
                for (const RowId row : std::span{lignes}.first(m)) {
                    f(row, keys[row].value());
                }
            }
        };
        pour_chaque_ligne([&](RowId, std::size_t k) { ++index.offsets_[k + 1]; });
        for (std::size_t k = 0; k < n_keys; ++k) {
            index.offsets_[k + 1] += index.offsets_[k];
        }
        index.rows_.resize(index.offsets_[n_keys]);
        std::vector<std::size_t> cursor(index.offsets_.begin(), index.offsets_.end() - 1);
        pour_chaque_ligne([&](RowId row, std::size_t k) { index.rows_[cursor[k]++] = row; });
        retenues.pop_back();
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
        const std::size_t rang = std::size_t{k.value()} - premiere_;
        assert(k.is_valid() && rang < key_count());
        assert(retenues_.empty() || retenues_[rang] != 0);
        const std::size_t first = offsets_[rang];
        const std::size_t last = offsets_[rang + 1];
        return std::span<const RowId>{rows_}.subspan(first, last - first);
    }

    [[nodiscard]] std::size_t key_count() const noexcept { return offsets_.size() - 1; }
    [[nodiscard]] std::size_t entry_count() const noexcept { return rows_.size(); }

private:
    GroupIndex() = default;

    std::size_t premiere_ = 0;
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
