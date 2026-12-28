#pragma once

// Tables de sortie d'une exécution (SPEC.md § 10, tâche 10). Toutes commencent
// par les colonnes `scenario` et `replication` : la tâche 11 ajoutera les lignes
// du scénario de réforme dans les mêmes fichiers, et les écarts appariés dans
// paired/.
//
//   aggregates      une ligne par (année, sexe, génération, diplôme) concernée :
//                   effectifs et sommes exactes, jamais de moyennes ;
//   states          personnes vivantes au 1er janvier suivant, par état de leur
//                   dernier épisode (cellules : année, sexe, génération, diplôme, état) ;
//   alignment       journal AlignmentLog (θ de la tâche 7) ;
//   matching        journal MatchingLog : appariés et restants de l'année (J2, tâche 4) ;
//   panel/<table>   tables de l'état du monde en fin de simulation, en option ;
//   pensions_annual montant de chaque pension en service au 1er janvier suivant,
//                   par année (seule colonne d'état qui change sans ajout), avec
//                   son régime et son type, si le panel contient les pensions.
//
// Lignes produites dans un ordre canonique (tableaux indexés, aucune table de
// hachage) : le contenu ne dépend que de la population.

#include "microsim/output/table_data.hpp"
#include "microsim/population/population.hpp"
#include "microsim/scenario/scenario.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace microsim::output {

struct RunKeys {
    std::string scenario;
    std::uint32_t replication = 0;
    /// Dictionnaire de la colonne `scenario` : vide, {scenario} seul (`run`) ;
    /// `compare` y met les deux noms, pour réunir les deux scénarios dans une table.
    std::vector<std::string> scenarios = {};
};

/// Tables annuelles, alimentées après chaque année simulée.
class YearlyTables {
public:
    YearlyTables(RunKeys keys, bool pensions_annual);

    /// Avant de simuler l'année : montants des pensions en vigueur pendant celle-ci.
    void before_year(const Population& pop);
    /// À appeler après la simulation de l'année y (pop.first_unsimulated_year() == y + 1), et après
    /// before_year.
    void add_year(const Population& pop, Year y);

    [[nodiscard]] const TableData& aggregates() const noexcept { return aggregates_; }
    [[nodiscard]] const TableData& states() const noexcept { return states_; }
    [[nodiscard]] const TableData& pensions_annual() const noexcept { return pensions_annual_; }

private:
    void update_states(const Population& pop);

    RunKeys keys_;
    bool with_pensions_annual_;
    TableData aggregates_;
    TableData states_;
    TableData pensions_annual_;
    /// État du dernier épisode de chaque personne (0 : aucun), mis à jour avec
    /// les seuls épisodes ajoutés depuis l'appel précédent (tables en ajout seul,
    /// épisodes chronologiques par personne).
    std::vector<std::uint8_t> last_state_;
    std::size_t episodes_seen_ = 0;
    /// Montants mensuels au 1er janvier de l'année, par pension (before_year).
    std::vector<Cents> montants_;
    bool montants_lus_ = false;
};

[[nodiscard]] TableData alignment_table(const Population& pop, const RunKeys& keys);
[[nodiscard]] TableData matching_table(const Population& pop, const RunKeys& keys);

/// Nom de fichier d'une table du panel (« persons », « droits_rg »…).
[[nodiscard]] std::string_view panel_table_name(scenario::PanelTable t) noexcept;

/// Table de l'état du monde, toutes colonnes, précédée de scenario, replication et id.
[[nodiscard]] TableData panel_table(const Population& pop, scenario::PanelTable t, const RunKeys& keys);

}  // namespace microsim::output
