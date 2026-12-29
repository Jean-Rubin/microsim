#pragma once

// Pension de la fonction publique, SRE et CNRACL (J4, tâche 6) : lot d'appels à
// LiquidationFp, partagé par les essais du module de départ et par la liquidation des
// pensions propres (droits_propres.hpp), donc par le module LegislationRg et l'audit.
//
// La personne vient d'un lot de carrières (carriere_effective.hpp) ouvert à la date de
// l'effet public : durée des services, droit à pension, enfants et durée tous régimes y sont
// déjà établis. Règle : legislation/fonction_publique/fp_liquidation.catala_fr.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim::legislation {

class LotLiquidationFp {
public:
    void clear() noexcept;
    /// Personne i de `carrieres`, dont le sort est PensionPublique. `cessation` : premier jour
    /// sans service (ServicesPublics::cessation). `deces` : mort sans pension, dont les droits se
    /// liquident pour la réversion, à la date d'effet de celle-ci (reversion_publique.hpp).
    /// `provisoire` : liquidation provisoire d'une retraite progressive, quotité travaillée.
    void ajouter(const LotCarrieresRg& carrieres, std::size_t i, Date naissance, Date effet, Date cessation,
                 const FaitsCarriereLongue& carriere_longue = {}, std::optional<Date> deces = std::nullopt,
                 std::optional<Quotite> provisoire = std::nullopt);
    /// Seul le statut compte (ouverture.hpp) : une année de services sans traitement, aucune
    /// année d'assurance.
    void ajouter_sans_carriere(PersonId p, Date naissance, Date effet, Jours actifs,
                               std::optional<Date> quinze_ans_actifs);

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] StatutLiquidation statut(std::size_t i) const noexcept { return statut_[i]; }
    [[nodiscard]] Trimestres trimestres_decote(std::size_t i) const noexcept { return decote_[i]; }
    [[nodiscard]] Trimestres trimestres_surcote(std::size_t i) const noexcept { return surcote_[i]; }
    /// Tous régimes, à la date d'effet.
    [[nodiscard]] Trimestres duree_assurance(std::size_t i) const noexcept { return duree_assurance_[i]; }
    [[nodiscard]] Trimestres duree_requise(std::size_t i) const noexcept { return duree_requise_[i]; }
    /// Mêmes montants que pour le régime général : `base_taux_plein` est la pension de base sans
    /// décote ; `minimum`, le complément au minimum garanti (L. 17 CPCMR), compris dans `pension`.
    [[nodiscard]] MontantsPensionRg montants(std::size_t i) const noexcept {
        return {pension_[i], base_[i], montant_surcote_[i], base_sans_decote_[i], minimum_garanti_[i]};
    }
    /// Traitement mensuel retenu, revalorisé jusqu'à la date d'effet.
    [[nodiscard]] Cents traitement_mensuel(std::size_t i) const noexcept { return traitement_mensuel_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<Date> effet_;
    std::vector<std::optional<Date>> deces_;
    std::vector<std::optional<DebutAvant>> debut_activite_;
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    ColonneRare<Quotite> provisoire_;
    std::vector<Date> cessation_;
    std::vector<Jours> services_;
    std::vector<Jours> actifs_;
    std::vector<std::optional<Date>> quinze_ans_actifs_;
    std::vector<Trimestres> bonification_;
    std::vector<Trimestres> majoration_;
    std::vector<Trimestres> enfants_rg_;
    std::vector<NombreEnfants> eleves_;
    std::vector<Cents> traitement_;
    std::vector<Jours> jours_derniere_annee_;
    std::vector<std::uint32_t> offsets_{0};
    std::vector<std::uint32_t> offsets_tranches_;
    LignesCarriere lignes_;
    // Années de services : TraitementsFp.
    std::vector<std::uint32_t> offsets_services_{0};
    std::vector<std::uint32_t> offsets_services_tranches_;
    std::vector<Year> annee_services_;
    std::vector<Cents> traitement_services_;
    std::vector<Jours> jours_services_;

    std::vector<StatutLiquidation> statut_;
    std::vector<Date> ouverture_;
    std::vector<Trimestres> duree_requise_;
    std::vector<Trimestres> liquidables_;
    std::vector<Trimestres> duree_assurance_;
    std::vector<Trimestres> decote_;
    std::vector<Trimestres> surcote_;
    std::vector<Cents> pension_;
    std::vector<Cents> base_;
    std::vector<Cents> montant_surcote_;
    std::vector<Cents> base_sans_decote_;
    std::vector<Cents> minimum_garanti_;
    std::vector<Cents> traitement_mensuel_;
};

}  // namespace microsim::legislation
