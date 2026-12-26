#pragma once

// Barèmes des transitions entre emploi et retraite (J4 bis, tâche 1) : carrières longues, cumul
// emploi-retraite, retraite progressive. Données et non droit, comme baremes_rg.hpp ; chargées
// depuis params/{carriere_longue,duree_requise_avant_2023,cumul_emploi_retraite,
// retraite_progressive}.csv. Règles, sources, projection et cas types : docs/sources-J4bis.md.
// Les carrières longues sont lues par les deux liquidations, une fois ces barèmes attachés à ceux
// du régime général (brancher_carrieres_longues). Les tâches 6, 7 et 8 de J4 bis branchent le reste.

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

/// Année de la valeur publiée du seuil de cumul (D. 161-2-8 CSS).
inline constexpr Year kReferenceSeuilCumul{2027};

struct ParametresCumul {
    Date nouvelles_regles_debut;  ///< date d'effet de la première pension de base, à partir de laquelle elles valent
    Cents seuil_annuel;           ///< en kReferenceSeuilCumul
    Taux part_avant_age_legal;    ///< du revenu, sans seuil
    Taux part_apres_age_legal;    ///< du revenu au-delà du seuil
    // Anciennes règles.
    Taux plafond_smic;                       ///< du SMIC mensuel, plancher du plafond de cumul
    std::chrono::hours plafond_smic_heures;  ///< par an, pour convertir le SMIC horaire
    Taux part_revenu_csg;                    ///< part du salaire brut comparée au plafond
    // Seconde pension.
    Date droits_nouveaux_debut;               ///< premiers emplois de cumul intégral qui ouvrent des droits
    Date seconde_pension_debut;               ///< première date d'effet possible au régime de base
    Taux seconde_pension_plafond;             ///< du PASS annuel, par pension de base
    Date seconde_pension_plafond_abrogation;  ///< pas de plafond pour un effet à cette date ou après
};

struct ParametresRetraiteProgressive {
    std::chrono::months age_minimum;
    Date age_minimum_debut;  ///< première date d'effet où cet âge s'applique
    Trimestres duree_minimale;  ///< tous régimes de base
    Taux quotite_minimale;
    Taux quotite_maximale;
    Taux minoration_maximale;  ///< du taux plein
};

struct BaremesCarriereLongue {
    std::vector<LigneCarriereLongue> carriere_longue;  ///< par rédaction, début, puis naissance croissants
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
