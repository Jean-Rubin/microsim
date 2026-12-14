#pragma once

// Séries annuelles du régime général, données et non droit (plan tâche 8, § 3) :
// PASS, SMIC horaire au 1er janvier, coefficients de revalorisation des salaires.
// Chargées depuis legislation/baremes/*.csv, chaque ligne citant sa source.
// Une valeur absente n'est jamais extrapolée : l'adaptateur renvoie MissingBareme.

#include "microsim/macro/hypotheses.hpp"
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

/// Coefficient de revalorisation des pensions en cours de service au 1er janvier
/// de `annee` (L. 161-23-1 et L. 161-25 CSS), en millièmes.
struct RevalorisationPensionsRg {
    Year annee;
    Coefficient coefficient;
};

struct BaremesRg {
    std::vector<ValeursAnnuellesRg> annuel;      ///< années strictement croissantes
    std::vector<TableCoefficientsRg> coefficients;  ///< périodes d'effet disjointes
    std::vector<RevalorisationPensionsRg> revalorisation_pensions;  ///< années strictement croissantes

    [[nodiscard]] const ValeursAnnuellesRg* valeurs(Year annee) const noexcept;
    [[nodiscard]] const TableCoefficientsRg* table(Date date_effet) const noexcept;
    [[nodiscard]] std::optional<Coefficient> revalorisation(Year annee) const noexcept;
};

/// Coefficient de l'année de salaire `annee`, absent hors de la table.
[[nodiscard]] std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept;

struct BaremeLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

/// Barèmes de simulation construits à partir des hypothèses macro (EAD-015),
/// pour les années [premiere, derniere] :
///   - PASS(y) et SMIC(y) = valeurs publiées de l'année de base × I_w(y), au centime ;
///   - pour chaque année d'effet E de ]premiere, derniere], une table de
///     coefficients des salaires des années [premiere, E − 1] : produit des
///     revalorisations annuelles des années y + 1 à E, c'est-à-dire
///     I_p(E − 1) / I_p(y − 1), en millièmes ;
///   - revalorisation des pensions au 1er janvier de chaque année de
///     ]premiere + 1, derniere] : I_p(t − 1) / I_p(t − 2), en millièmes.
/// Jusqu'à l'année de base, tout est en euros de l'année de base constants.
/// Les indices doivent couvrir [premiere − 1, derniere]. Erreur si l'année de base
/// est absente des valeurs publiées.
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> baremes_depuis_hypotheses(
    const BaremesRg& publies, const macro::IndicesMacro& indices, Year premiere, Year derniere);

/// Charge pass_smic.csv et coefficients_salaires.csv depuis `dossier`.
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier);

}  // namespace microsim::legislation
