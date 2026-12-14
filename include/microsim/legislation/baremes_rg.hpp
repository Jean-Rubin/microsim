#pragma once

// Séries annuelles du régime général, données et non droit (plan tâche 8, § 3) :
// PASS, SMIC horaire au 1er janvier, coefficients de revalorisation des salaires.
// Chargées depuis legislation/baremes/*.csv, chaque ligne citant sa source.
// Une valeur absente n'est jamais extrapolée : l'adaptateur renvoie MissingBareme.

#include "microsim/types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace microsim::legislation {

struct ValeursAnnuellesRg {
    Year annee;
    Cents plafond_annuel;            ///< PASS de l'année
    Cents smic_horaire_1er_janvier;  ///< SMIC horaire en vigueur au 1er janvier
};

/// Coefficients applicables aux pensions dont la date d'effet est dans
/// [effet_debut, effet_fin], pour les salaires des années
/// [premiere_annee, premiere_annee + coefficients.size()).
struct TableCoefficientsRg {
    Date effet_debut;
    Date effet_fin;
    Year premiere_annee;
    std::vector<Coefficient> coefficients;
};

struct BaremesRg {
    std::vector<ValeursAnnuellesRg> annuel;      ///< années strictement croissantes
    std::vector<TableCoefficientsRg> coefficients;  ///< périodes d'effet disjointes

    [[nodiscard]] const ValeursAnnuellesRg* valeurs(Year annee) const noexcept;
    [[nodiscard]] const TableCoefficientsRg* table(Date date_effet) const noexcept;
};

/// Coefficient de l'année de salaire `annee`, absent hors de la table.
[[nodiscard]] std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept;

struct BaremeLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

/// Charge pass_smic.csv et coefficients_salaires.csv depuis `dossier`.
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier);

}  // namespace microsim::legislation
