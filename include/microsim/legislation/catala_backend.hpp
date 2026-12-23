#pragma once

// Backend Catala de la législation (SPEC.md § 7.3) : le régime général simplifié
// de legislation/regime_general/ et l'Agirc-Arrco de legislation/agirc_arrco/,
// compilés en C. Rien de propre à Catala dans cet
// en-tête : les conversions vivent dans src/legislation/.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include <string_view>

namespace microsim::legislation {

class CatalaBackend {
public:
    explicit CatalaBackend(BaremesRg baremes, ReformeRg reforme = {}) noexcept
        : baremes_{std::move(baremes)}, reforme_{std::move(reforme)} {}

    /// Acquisition de l'année `annee` (R. 351-9, R. 351-12, R. 351-29 CSS) avec le
    /// PASS et le SMIC horaire au 1er janvier de cette année. Année absente des
    /// barèmes : toutes les lignes échouent avec MissingBareme.
    [[nodiscard]] BatchResult acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                             const AcquisitionRgOut& out) const;

    /// Points Agirc-Arrco de l'année `annee` (ANI du 17/11/2017, art. 32, 35, 51 et 60),
    /// avec le PASS et la valeur d'achat au 1er janvier de cette année. Valeur absente
    /// des barèmes : toutes les lignes échouent avec MissingBareme.
    [[nodiscard]] BatchResult acquisition_agirc_arrco(Year annee, const AcquisitionAgircArrcoIn& in,
                                                      const AcquisitionAgircArrcoOut& out) const;

    /// Trimestres pour enfants, une ligne par (parent, enfant) (L. 351-4 CSS).
    [[nodiscard]] BatchResult enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const;

    /// Liquidation à la date d'effet de chaque ligne. Les salaires sont revalorisés
    /// avec la table de coefficients de la date d'effet ; une date d'effet sans
    /// table, ou une année de carrière antérieure à celle de la date d'effet et
    /// absente de la table, donne MissingBareme pour cette personne seulement. Les
    /// lignes de l'année de la date d'effet, exclues du salaire annuel moyen
    /// (R. 351-29, I, C, 2°), reçoivent un coefficient sans objet.
    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const;

    /// Revalorisation au 1er janvier de `annee`, avec le coefficient de cette année
    /// (BaremesRg::revalorisation_pensions). Année absente : toutes les lignes
    /// échouent avec MissingBareme.
    [[nodiscard]] BatchResult reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const;
    [[nodiscard]] BatchResult service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const;

    [[nodiscard]] const BaremesRg& baremes() const noexcept { return baremes_; }
    [[nodiscard]] const ReformeRg& reforme() const noexcept { return reforme_; }

private:
    BaremesRg baremes_;
    ReformeRg reforme_;
};

static_assert(LegislationBackend<CatalaBackend>);

/// Versions du compilateur Catala (vérifiée par cmake/catala.cmake) et de GMP,
/// pour le manifeste des exécutions.
[[nodiscard]] std::string_view catala_version() noexcept;
[[nodiscard]] std::string_view gmp_library_version() noexcept;

}  // namespace microsim::legislation
