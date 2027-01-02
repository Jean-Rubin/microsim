#pragma once

// Backend natif de la législation (SPEC.md § 7.3, décision de la tâche 12) :
// la liquidation du régime général (LiquidationRg) et celle de la pension publique
// (LiquidationFp ; J4, tâche 6) réécrites en C++ avec des entiers, ainsi que l'acquisition
// des points Agirc-Arrco (AcquisitionPoints ; J4, tâche 1 ; AcquisitionPointsAvant2019 ; J5, tâche 5) et le montant annuel de ces
// pensions (ServicePoints ; J3, tâche 6), et la revalorisation des pensions de base
// (RevalorisationRg ; J4, tâche 7), et les points et les rentes de la RAFP (AcquisitionRafp,
// ServiceRafp ; J4, tâche 7), et le début d'activité (DebutActivite ; J4 bis, tâche 2), et la réduction des
// pensions d'un retraité qui travaille (Cumul ; J4 bis, tâche 6), et la réversion du régime général
// (ReversionRg ; J5, tâche 8 bis), et l'acquisition annuelle du régime général (AcquisitionAnnuelle ;
// J5, tâche 11) ; l'ASPA n'écarte que les foyers sans droit (J3,
// tâche 10) ; toutes les autres familles sont déléguées au backend Catala.
//
// Catala reste la source du droit : legislation/regime_general/ (rg_acquisition.catala_fr, rg_liquidation.catala_fr, rg_carriere_longue.catala_fr,
// rg_retraite_progressive.catala_fr pour `OuvertureProgressive`, rg_parametres.catala_fr, rg_service.catala_fr, rg_reversion.catala_fr), legislation/fonction_publique/ (fp_liquidation.catala_fr, fp_rafp.catala_fr) et
// legislation/agirc_arrco/ (aa_acquisition.catala_fr, aa_avant_2019.catala_fr, aa_liquidation.catala_fr). Ce code les
// suit règle par règle, et doit donner exactement les mêmes sorties et les mêmes échecs (tests
// différentiels tests/legislation/test_native_backend.cpp, test_native_liquidation_fp.cpp,
// test_native_reversion.cpp, test_carriere_longue.cpp,
// test_rafp.cpp, test_cumul.cpp et test_agirc_arrco.cpp). Toute modification du droit se fait d'abord en Catala, avec ses cas
// types.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"

namespace microsim::legislation {

class NativeBackend {
public:
    explicit NativeBackend(BaremesRg baremes, ReformeRg reforme = {}, ReformeAgircArrco reforme_aa = {},
                           ReformeAspa reforme_aspa = {}, ReformeFp reforme_fp = {},
                           ReformeCumul reforme_cumul = {}) noexcept
        : catala_{std::move(baremes), std::move(reforme), reforme_aa, reforme_aspa, reforme_fp, reforme_cumul} {}

    /// Native (src/legislation/native_acquisition.cpp) ; mêmes résultats et mêmes erreurs que Catala, à
    /// qui un lot dont une ligne sort du domaine de la règle est confié en entier.
    [[nodiscard]] BatchResult acquisition_rg(Year annee, const AcquisitionRgIn& in, const AcquisitionRgOut& out) const;

    /// Native (src/legislation/native_agirc_arrco.cpp) ; mêmes résultats et mêmes erreurs
    /// que Catala, à qui la valeur d'achat du point est demandée une fois par lot. Un lot dont
    /// une ligne sort du domaine de la règle lui est confié en entier.
    [[nodiscard]] BatchResult acquisition_agirc_arrco(Year annee, const AcquisitionAgircArrcoIn& in,
                                                      const AcquisitionAgircArrcoOut& out) const;

    /// Déléguée au backend Catala : au plus une ligne par nombre de jours distinct.
    [[nodiscard]] BatchResult acquisition_fp(Year annee, const AcquisitionFpIn& in, const AcquisitionFpOut& out) const {
        return catala_.acquisition_fp(annee, in, out);
    }
    /// Déléguées au backend Catala.
    [[nodiscard]] BatchResult droit_pension_fp(const DroitPensionFpIn& in, const DroitPensionFpOut& out) const {
        return catala_.droit_pension_fp(in, out);
    }
    [[nodiscard]] BatchResult retablissement_rg(const RetablissementRgIn& in, const RetablissementRgOut& out) const {
        return catala_.retablissement_rg(in, out);
    }
    [[nodiscard]] BatchResult enfants_fp(const EnfantsFpIn& in, const EnfantsFpOut& out) const {
        return catala_.enfants_fp(in, out);
    }
    /// Native (src/legislation/native_liquidation_fp.cpp) ; mêmes résultats et mêmes erreurs que
    /// Catala, à qui une ligne hors du domaine ordinaire est confiée.
    [[nodiscard]] BatchResult liquidation_fp(const LiquidationFpIn& in, const LiquidationFpOut& out) const;

    /// Points et rentes de la RAFP : natifs (src/legislation/native_rafp.cpp) ; un lot dont une
    /// ligne sort du domaine de la règle est confié en entier à Catala.
    [[nodiscard]] BatchResult acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                               const AcquisitionRafpOut& out) const;
    [[nodiscard]] BatchResult service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const;
    /// Déléguée au backend Catala : une ligne par prestation.
    [[nodiscard]] BatchResult liquidation_rafp(const LiquidationRafpIn& in, const LiquidationRafpOut& out) const {
        return catala_.liquidation_rafp(in, out);
    }
    /// Déléguées au backend Catala : une ligne par décès ou par ouverture.
    [[nodiscard]] BatchResult condition_mariage_fp(const ConditionMariageFpIn& in,
                                                   const ConditionMariageFpOut& out) const {
        return catala_.condition_mariage_fp(in, out);
    }
    [[nodiscard]] BatchResult reversion_fp(const ReversionFpIn& in, const ReversionFpOut& out) const {
        return catala_.reversion_fp(in, out);
    }
    [[nodiscard]] BatchResult reversion_rafp(const ReversionRafpIn& in, const ReversionRafpOut& out) const {
        return catala_.reversion_rafp(in, out);
    }

    /// Déléguée au backend Catala.
    [[nodiscard]] BatchResult liquidation_agirc_arrco(const LiquidationAgircArrcoIn& in,
                                                      const LiquidationAgircArrcoOut& out) const {
        return catala_.liquidation_agirc_arrco(in, out);
    }
    /// Native (src/legislation/native_agirc_arrco.cpp) ; mêmes résultats et mêmes erreurs
    /// que Catala, à qui la valeur du point est demandée une fois par lot. Un lot dont une
    /// ligne sort du domaine de la règle lui est confié en entier.
    [[nodiscard]] BatchResult service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                                  const ServiceAgircArrcoOut& out) const;
    /// Déléguée à Catala : une ligne par départ au taux plein.
    [[nodiscard]] BatchResult coefficient_temporaire(const CoefficientTemporaireIn& in,
                                                     const CoefficientTemporaireOut& out) const {
        return catala_.coefficient_temporaire(in, out);
    }
    /// Tri natif (src/legislation/native_minimum.cpp) : une pension avec décote, ou déjà au montant majoré entier, n'a
    /// pas de complément. Le calcul des autres est délégué à Catala.
    [[nodiscard]] BatchResult minimum_rg(const MinimumRgIn& in, const MinimumRgOut& out) const;
    [[nodiscard]] BatchResult majoration_exceptionnelle_rg(const MajorationExceptionnelleIn& in,
                                                           std::span<Cents> majoration) const {
        return catala_.majoration_exceptionnelle_rg(in, majoration);
    }
    /// Déléguée à Catala : une ligne par ouverture.
    [[nodiscard]] BatchResult reversion_agirc_arrco(const ReversionAgircArrcoIn& in,
                                                    const ReversionAgircArrcoOut& out) const {
        return catala_.reversion_agirc_arrco(in, out);
    }
    /// Native pour les seuls foyers sans droit évident, dont l'allocation est nulle
    /// (src/legislation/native_aspa.cpp) ; tous les autres sont confiés à Catala.
    [[nodiscard]] BatchResult aspa(const AspaIn& in, const AspaOut& out) const;
    /// Native (src/legislation/native_cumul.cpp) ; mêmes résultats et mêmes erreurs que Catala, à
    /// qui une ligne hors du domaine de la règle est confiée.
    [[nodiscard]] BatchResult cumul(Year annee, const CumulIn& in, const CumulOut& out) const;
    /// Déléguée à Catala : une ligne par nouvelle pension, ou par décès avant elle.
    [[nodiscard]] BatchResult nouvelle_pension_rg(const NouvellePensionRgIn& in,
                                                  const NouvellePensionRgOut& out) const {
        return catala_.nouvelle_pension_rg(in, out);
    }
    /// Déléguée à Catala : une ligne par pension provisoire, à sa liquidation et chaque année.
    [[nodiscard]] BatchResult fraction_progressive(const FractionProgressiveIn& in,
                                                   const FractionProgressiveOut& out) const {
        return catala_.fraction_progressive(in, out);
    }
    /// Déléguée au backend Catala.
    [[nodiscard]] BatchResult enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const {
        return catala_.enfants_rg(in, out);
    }

    /// Native (src/legislation/native_carriere_longue.cpp) ; mêmes résultats que Catala. Le rejeu
    /// de la population initiale l'appelle pour chaque personne.
    [[nodiscard]] BatchResult debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const;

    /// Native ; mêmes résultats et mêmes erreurs que CatalaBackend::liquidation_rg.
    /// Une ligne dont un calcul intermédiaire dépasse 128 bits (leviers hors de
    /// toute valeur plausible) est confiée à Catala, qui calcule en précision
    /// arbitraire : le résultat reste celui de Catala.
    /// Sûre en parallèle : aucun état partagé, hors ce repli.
    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const;

    /// Native (src/legislation/native_reversion.cpp) ; mêmes résultats et mêmes erreurs que Catala, à
    /// qui une ligne hors du domaine ordinaire, ou que la règle refuse, est confiée.
    [[nodiscard]] BatchResult reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const;

    /// Native (src/legislation/native_service.cpp) ; mêmes résultats et mêmes erreurs que
    /// Catala, à qui un lot dont une ligne sort du domaine de la règle est confié en entier.
    [[nodiscard]] BatchResult service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const;

    [[nodiscard]] const BaremesRg& baremes() const noexcept { return catala_.baremes(); }
    [[nodiscard]] const ReformeRg& reforme() const noexcept { return catala_.reforme(); }
    [[nodiscard]] const ReformeAgircArrco& reforme_agirc_arrco() const noexcept { return catala_.reforme_agirc_arrco(); }
    [[nodiscard]] const ReformeFp& reforme_fp() const noexcept { return catala_.reforme_fp(); }
    [[nodiscard]] const ReformeCumul& reforme_cumul() const noexcept { return catala_.reforme_cumul(); }

private:
    CatalaBackend catala_;
};

static_assert(LegislationBackend<NativeBackend>);

}  // namespace microsim::legislation
