#pragma once

// Ce que les liquidations lisent pour un départ pour carrière longue (J4 bis, tâche 3) : le début
// d'activité de la personne et, pour la clause de sauvegarde de 2023, ses trimestres de cette
// année-là. Une seule définition, partagée par les essais du module de départ, la liquidation des
// départs et l'audit. La règle est dans rg_carriere_longue.catala_fr.
//
// Les liquidations d'un assuré décédé, pour la réversion, n'en ont pas besoin : son droit est
// ouvert et au taux plein d'office (R. 353-6 CSS), ou bien sa pension est déjà liquidée et seule
// sa durée est relue.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Personne à liquider, pour les trimestres de 2023 qu'elle avait avant la réforme.
struct DemandeCarriereLongue {
    PersonId person;
    Date effet;  ///< de la pension ; essai de toute une année : la dernière date essayée
    /// Départ planifié, sans épisode Retirement encore : rien ne s'acquiert ensuite.
    std::optional<Date> depart = std::nullopt;
};

/// Faits de carrière longue d'une population. Les vues et les index doivent survivre à l'objet,
/// et donner les lignes de toutes les personnes demandées.
class CarrieresLongues {
public:
    CarrieresLongues(ColumnView<const Date, PersonId> naissance,
                     ColumnView<const std::optional<DebutAvant>, PersonId> debut_activite, const DroitsRgColumns& dr,
                     const GroupIndex<PersonId, DroitsRgId>& droits_de, const FamillesRg& familles,
                     const ServicesPublics& publics) noexcept
        : naissance_{naissance},
          debut_{debut_activite},
          dr_{dr},
          droits_de_{&droits_de},
          familles_{&familles},
          publics_{&publics} {}

    /// Trimestres de 2023 des personnes que la clause de sauvegarde peut concerner, avec le compte
    /// d'un effet au 1er août 2023, dernière date avant la réforme : régime général jusqu'au 30
    /// juin, services publics jusqu'au 31 juillet. La situation en cours se prolonge. Remplace
    /// les personnes de l'appel précédent. Un échec les laisse sans trimestre de 2023.
    [[nodiscard]] BatchResult compter_2023(const ContexteRg& ctx, std::span<const DemandeCarriereLongue> demandes);

    [[nodiscard]] FaitsDepart operator[](PersonId p) const noexcept {
        const std::size_t i = std::size_t{p.value()} - premiere_2023_;  // immense avant la première
        return {.debut = debut_[p],
                .annee_2023 = i < annee_2023_.size() ? annee_2023_[i] : std::nullopt,
                .debut_inaptitude = familles_->colonnes().debut_inaptitude[p]};
    }

private:
    ColumnView<const Date, PersonId> naissance_;
    ColumnView<const std::optional<DebutAvant>, PersonId> debut_;
    DroitsRgColumns dr_;
    const GroupIndex<PersonId, DroitsRgId>* droits_de_;
    const FamillesRg* familles_;
    const ServicesPublics* publics_;
    /// Par personne, à partir de premiere_2023_ ; absent hors de cette plage, qui couvre les personnes du dernier
    /// appel qui en ont besoin.
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    std::size_t premiere_2023_ = 0;
};

}  // namespace microsim::legislation
