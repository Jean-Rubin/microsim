#pragma once

// Backend Catala de la législation (SPEC.md § 7.3) : le régime général simplifié
// de legislation/regime_general/, l'Agirc-Arrco de legislation/agirc_arrco/, la fonction
// publique de legislation/fonction_publique/, l'ASPA et le cumul de legislation/commun/, compilés en C.
// Rien de propre à Catala dans cet en-tête : les conversions vivent dans src/legislation/.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include <string_view>

namespace microsim::legislation {

class CatalaBackend {
public:
    explicit CatalaBackend(BaremesRg baremes, ReformeRg reforme = {}, ReformeAgircArrco reforme_aa = {},
                           ReformeAspa reforme_aspa = {}, ReformeFp reforme_fp = {},
                           ReformeCumul reforme_cumul = {}) noexcept
        : baremes_{std::move(baremes)},
          reforme_{std::move(reforme)},
          reforme_aa_{reforme_aa},
          reforme_aspa_{reforme_aspa},
          reforme_fp_{reforme_fp},
          reforme_cumul_{reforme_cumul} {}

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

    /// Trimestres de services de l'année dans la fonction publique (R. 26 et R. 26 bis du
    /// CPCMR ; catala_fonction_publique.cpp). Aucun barème.
    [[nodiscard]] BatchResult acquisition_fp(Year annee, const AcquisitionFpIn& in, const AcquisitionFpOut& out) const;
    /// Coordination de la fonction publique et du régime général (catala_coordination.cpp).
    /// Le rétablissement lit le plafond de l'année de chaque ligne ; absent : MissingBareme.
    [[nodiscard]] BatchResult droit_pension_fp(const DroitPensionFpIn& in, const DroitPensionFpOut& out) const;
    [[nodiscard]] BatchResult retablissement_rg(const RetablissementRgIn& in, const RetablissementRgOut& out) const;
    [[nodiscard]] BatchResult enfants_fp(const EnfantsFpIn& in, const EnfantsFpOut& out) const;
    /// Pension publique à la date d'effet de chaque ligne, avec le barème de sa génération
    /// (catala_liquidation_fp.cpp). Si la pension ne suit pas la cessation des services, le
    /// traitement est revalorisé avec la table de coefficients de la date d'effet ; année ou
    /// table absente : MissingBareme pour cette personne.
    [[nodiscard]] BatchResult liquidation_fp(const LiquidationFpIn& in, const LiquidationFpOut& out) const;

    /// RAFP (catala_rafp.cpp). Les points et les rentes d'une année sont au barème de son 1er
    /// janvier ; valeur absente : toutes les lignes échouent avec MissingBareme. La liquidation
    /// lit les valeurs et les coefficients de la date d'effet de chaque ligne.
    [[nodiscard]] BatchResult acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                               const AcquisitionRafpOut& out) const;
    [[nodiscard]] BatchResult liquidation_rafp(const LiquidationRafpIn& in, const LiquidationRafpOut& out) const;
    [[nodiscard]] BatchResult service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const;

    /// Réversion de la fonction publique et de la RAFP (catala_reversion_fp.cpp). Seule la RAFP
    /// lit des barèmes, à la date d'effet de chaque ligne ; valeur absente : MissingBareme.
    [[nodiscard]] BatchResult condition_mariage_fp(const ConditionMariageFpIn& in,
                                                   const ConditionMariageFpOut& out) const;
    [[nodiscard]] BatchResult reversion_fp(const ReversionFpIn& in, const ReversionFpOut& out) const;
    [[nodiscard]] BatchResult reversion_rafp(const ReversionRafpIn& in, const ReversionRafpOut& out) const;

    /// Valeur d'achat du point de l'année `annee`, levier de réforme compris ; calculée une
    /// fois par lot d'acquisition. Valeur absente des barèmes : MissingBareme.
    [[nodiscard]] std::expected<ValeurPoint, LegislationError> valeur_achat_appliquee(Year annee) const;

    /// Coefficient d'anticipation et points de majoration à la date d'effet de chaque ligne
    /// (ANI, art. 84, 85, 93 et 94), avec la valeur du point et le plafond en vigueur ce
    /// jour-là, sans levier de réforme. Valeur absente des barèmes : MissingBareme pour cette personne.
    [[nodiscard]] BatchResult liquidation_agirc_arrco(const LiquidationAgircArrcoIn& in,
                                                      const LiquidationAgircArrcoOut& out) const;
    /// Montants servis pendant l'année `annee` (ANI, art. 92), à la valeur
    /// valeur_service_appliquee(annee). Valeur absente : toutes les lignes échouent.
    [[nodiscard]] BatchResult service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                                  const ServiceAgircArrcoOut& out) const;
    /// Coefficient de solidarité ou majorant (ANI, art. 98 à 100), avec les seuils de CSG en vigueur à la
    /// date d'effet et un an plus tôt. Valeur absente des barèmes : MissingBareme pour cette personne.
    [[nodiscard]] BatchResult coefficient_temporaire(const CoefficientTemporaireIn& in,
                                                     const CoefficientTemporaireOut& out) const;
    /// Minimum contributif (catala_minimum.cpp).
    [[nodiscard]] BatchResult minimum_rg(const MinimumRgIn& in, const MinimumRgOut& out) const;
    /// Nulle sans barème de septembre 2023.
    [[nodiscard]] BatchResult majoration_exceptionnelle_rg(const MajorationExceptionnelleIn& in,
                                                           std::span<Cents> majoration) const;
    /// Points de la réversion Agirc-Arrco (catala_reversion_agirc_arrco.cpp).
    [[nodiscard]] BatchResult reversion_agirc_arrco(const ReversionAgircArrcoIn& in,
                                                    const ReversionAgircArrcoOut& out) const;
    /// ASPA d'un foyer, avec les montants en vigueur à la date de calcul et le SMIC du
    /// 1er janvier de son année (catala_aspa.cpp). Barème absent : MissingBareme pour ce foyer.
    [[nodiscard]] BatchResult aspa(const AspaIn& in, const AspaOut& out) const;
    /// Pensions non versées en `annee` à un retraité qui travaille, avec les paramètres, le seuil,
    /// le SMIC et le minimum garanti du 1er janvier (catala_cumul.cpp). Valeur absente : toutes les
    /// lignes échouent avec MissingBareme.
    [[nodiscard]] BatchResult cumul(Year annee, const CumulIn& in, const CumulOut& out) const;
    /// Nouvelle pension d'un retraité en cumul intégral, avec le PASS de chaque année et les
    /// coefficients de la date d'effet (catala_nouvelle_pension.cpp). Valeur absente :
    /// MissingBareme pour cette personne seulement.
    [[nodiscard]] BatchResult nouvelle_pension_rg(const NouvellePensionRgIn& in, const NouvellePensionRgOut& out) const;
    /// Part versée d'une pension provisoire (catala_retraite_progressive.cpp).
    [[nodiscard]] BatchResult fraction_progressive(const FractionProgressiveIn& in,
                                                   const FractionProgressiveOut& out) const;
    /// Valeur de service du point servie pendant l'année `annee`, leviers compris.
    [[nodiscard]] std::expected<ValeurPoint, LegislationError> valeur_service_appliquee(Year annee) const;

    /// Trimestres pour enfants, une ligne par (parent, enfant) (L. 351-4 CSS).
    [[nodiscard]] BatchResult enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const;

    /// Début d'activité, une ligne par personne (D. 351-1-3 CSS ; catala_carriere_longue.cpp).
    [[nodiscard]] BatchResult debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const;

    /// Liquidation à la date d'effet de chaque ligne. Les salaires sont revalorisés
    /// avec la table de coefficients de la date d'effet ; une date d'effet sans
    /// table, ou une année de carrière antérieure à celle de la date d'effet et
    /// absente de la table, donne MissingBareme pour cette personne seulement. Les
    /// lignes de l'année de la date d'effet, exclues du salaire annuel moyen
    /// (R. 351-29, I, C, 2°), reçoivent un coefficient sans objet.
    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const;

    [[nodiscard]] BatchResult reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const;
    /// Revalorisation au 1er janvier de `annee`, avec le produit des revalorisations qui suivent le
    /// 1er janvier précédent et la date d'effet (BaremesRg::revalorisation). Année absente de la
    /// série : toutes les lignes échouent avec MissingBareme.
    [[nodiscard]] BatchResult service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const;

    [[nodiscard]] const BaremesRg& baremes() const noexcept { return baremes_; }
    [[nodiscard]] const ReformeRg& reforme() const noexcept { return reforme_; }
    [[nodiscard]] const ReformeAgircArrco& reforme_agirc_arrco() const noexcept { return reforme_aa_; }
    [[nodiscard]] const ReformeAspa& reforme_aspa() const noexcept { return reforme_aspa_; }
    [[nodiscard]] const ReformeFp& reforme_fp() const noexcept { return reforme_fp_; }
    [[nodiscard]] const ReformeCumul& reforme_cumul() const noexcept { return reforme_cumul_; }

private:
    BaremesRg baremes_;
    ReformeRg reforme_;
    ReformeAgircArrco reforme_aa_;
    ReformeAspa reforme_aspa_;
    ReformeFp reforme_fp_;
    ReformeCumul reforme_cumul_;
};

static_assert(LegislationBackend<CatalaBackend>);

/// Versions du compilateur Catala (vérifiée par cmake/catala.cmake) et de GMP,
/// pour le manifeste des exécutions.
[[nodiscard]] std::string_view catala_version() noexcept;
[[nodiscard]] std::string_view gmp_library_version() noexcept;

}  // namespace microsim::legislation
