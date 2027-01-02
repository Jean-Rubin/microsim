#pragma once

// ASPA d'un ensemble de foyers, à une date commune (J3, tâche 10). Le module (étape
// Allocations) et l'audit remplissent ce lot, chacun par sa propre traversée.
//
// Traitement des ressources (EAD-035) : pensions mensuelles de la date de calcul, et
// revenus d'activité de l'année civile écoulée, pour le foyer entier.
//
// Le lot calcule d'abord ce que chacun aurait si chacun demandait, puis tire qui renonce (non_recours_aspa.hpp).
// Dans un couple où un seul demande, la loi est rappelée avec un seul allocataire.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/non_recours_aspa.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

struct FoyerAspa {
    PersonId person;
    PersonId partenaire;  ///< invalide : personne seule
    Date naissance;
    std::optional<Date> naissance_partenaire;  ///< absente : personne seule
    std::optional<Date> carriere_longue;       ///< effet_carriere_longue()
    std::optional<Date> carriere_longue_partenaire;
    std::optional<Date> inaptitude{};          ///< effet_inaptitude()
    std::optional<Date> inaptitude_partenaire{};
    Cents pensions;                            ///< mensuelles, du foyer
    Cents revenus_activite;                    ///< de l'année écoulée, du foyer
};

/// La personne a l'âge à partir duquel son foyer est examiné à la date `calcul`.
[[nodiscard]] constexpr bool age_examen_aspa(Date naissance, Date calcul) noexcept {
    return add_years(naissance, kAgeExamenAspa) <= calcul;
}

/// Effet de la retraite anticipée pour carrière longue d'une personne partie le `depart` ; absent
/// si elle est partie par une autre voie. Un départ seulement planifié ne compte pas.
[[nodiscard]] constexpr std::optional<Date> effet_carriere_longue(const std::optional<DepartAnticipe>& voie,
                                                                  const std::optional<Date>& depart) noexcept {
    return voie == DepartAnticipe::CarriereLongue ? depart : std::nullopt;
}

/// Effet de la pension du régime général d'un inapte au travail ou d'un ex-invalide, qui a alors l'âge de
/// l'article L. 351-1-5 ; absent pour les autres, sans cette pension, ou si elle a été prise plus tôt, pour
/// carrière longue : ceux-là ont l'allocation à l'âge de cette voie (EAD-035).
[[nodiscard]] constexpr std::optional<Date> effet_inaptitude(const std::optional<Date>& debut,
                                                             const std::optional<DepartAnticipe>& voie,
                                                             const std::optional<Date>& effet_rg) noexcept {
    return debut && effet_rg && *debut <= *effet_rg && !voie ? effet_rg : std::nullopt;
}

/// Salaires d'une personne pendant l'année civile `annee`, en euros courants.
[[nodiscard]] Cents revenus_activite_aspa(const ContexteRg& ctx, const EpisodeColumns& ep,
                                          std::span<const EpisodeId> eps, Year annee);

class LotAspa {
public:
    explicit LotAspa(Date calcul) noexcept : calcul_{calcul} {}

    void ajouter(const FoyerAspa& f);
    /// `cle` : tirages du non-recours, sans effet si `ctx.non_recours_aspa` est nul.
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx, const CleNonRecours& cle);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    /// Montants mensuels, nuls sans droit ou sans demande.
    [[nodiscard]] Cents allocation(std::size_t i) const noexcept { return allocation_[i]; }
    [[nodiscard]] Cents allocation_partenaire(std::size_t i) const noexcept { return partenaire_[i]; }

private:
    /// Appelle le backend sur tout le lot, avec les demandes données.
    [[nodiscard]] BatchResult calculer(const ContexteRg& ctx);

    Date calcul_;
    std::vector<PersonId> person_;
    std::vector<PersonId> id_partenaire_;
    std::vector<Date> naissance_;
    std::vector<std::optional<Date>> naissance_partenaire_;
    std::vector<std::optional<Date>> carriere_longue_;
    std::vector<std::optional<Date>> carriere_longue_partenaire_;
    std::vector<std::optional<Date>> inaptitude_;
    std::vector<std::optional<Date>> inaptitude_partenaire_;
    std::vector<Cents> pensions_;
    std::vector<Cents> revenus_;
    std::vector<std::uint8_t> demande_;
    std::vector<std::uint8_t> demande_partenaire_;
    std::vector<Cents> allocation_;
    std::vector<Cents> partenaire_;
};

}  // namespace microsim::legislation
