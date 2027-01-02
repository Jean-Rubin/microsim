#pragma once

// Barèmes des transitions entre emploi et retraite (J4 bis, tâche 1) : carrières longues, cumul
// emploi-retraite, retraite progressive. Données et non droit, comme baremes_rg.hpp ; chargées
// depuis params/{carriere_longue,duree_requise_avant_2023,cumul_emploi_retraite,
// retraite_progressive}.csv. Règles, sources, projection et cas types : docs/sources-J4bis.md.
// Les carrières longues et la retraite progressive sont lues par les deux liquidations, le cumul par
// la réduction des pensions, une fois ces barèmes attachés à ceux du régime général
// (brancher_carrieres_longues, BaremesRg::cumul, BaremesRg::progressive). Aucun scénario n'attache
// encore la retraite progressive (J4 bis, tâche 9).

#include "microsim/legislation/baremes_cumul.hpp"
#include "microsim/legislation/baremes_progressive.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

struct BaremesCarriereLongue {
    std::vector<LigneCarriereLongue> carriere_longue;  ///< par rédaction, début, voie, puis naissance croissants
    std::vector<DureeRequise> duree_avant_2023;        ///< naissances strictement croissantes
};

struct BaremesTransitions : BaremesCarriereLongue {
    ParametresCumul cumul;
    ParametresRetraiteProgressive progressive;
};

/// Charge les quatre fichiers depuis `dossier` (params/).
[[nodiscard]] std::expected<BaremesTransitions, BaremeLoadError> charger_baremes_transitions(
    const std::filesystem::path& dossier);

/// Charge les deux premiers, chacun à son emplacement.
[[nodiscard]] std::expected<BaremesCarriereLongue, BaremeLoadError> charger_carrieres_longues(
    const std::filesystem::path& ages, const std::filesystem::path& durees_avant_2023);

/// Charge le troisième, à son emplacement.
[[nodiscard]] std::expected<ParametresCumul, BaremeLoadError> charger_cumul(const std::filesystem::path& fichier);

/// Charge le quatrième, à son emplacement.
[[nodiscard]] std::expected<ParametresRetraiteProgressive, BaremeLoadError> charger_progressive(
    const std::filesystem::path& fichier);

/// Attache à `baremes` les âges de carrière longue et la durée requise d'avant le 01/09/2023 :
/// les liquidations les lisent là. Sans cela, un assuré qui a un début d'activité échoue
/// (MissingBareme), et la durée requise de 2023 s'applique à toutes les dates d'effet.
void brancher_carrieres_longues(BaremesRg& baremes, const BaremesCarriereLongue& carrieres_longues);

/// Seuil annuel de cumul au 1er janvier de chaque année de [premiere, derniere], sans valeur avant
/// kReferenceSeuilCumul : le seuil n'existait pas. Il suit le PASS du modèle, donc I_w (EAD-015) :
/// valeur publiée × I_w(y) / I_w(2027), au centime. Erreur si les indices ne couvrent pas la plage
/// ou l'année de référence.
[[nodiscard]] std::expected<std::vector<MontantDateRg>, BaremeLoadError> projeter_seuil_cumul(
    Cents seuil_annuel, const macro::IndicesMacro& indices, Year premiere, Year derniere);

}  // namespace microsim::legislation
