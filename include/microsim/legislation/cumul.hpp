#pragma once

// Réduction des pensions d'un retraité qui travaille (J4 bis, tâche 6) : couche d'adaptation et
// lot, partagés par le module LegislationRg et l'audit. Règle :
// legislation/commun/cumul.catala_fr.
//
// Une ligne par personne et par année civile, si un emploi commencé après le départ touche
// l'année et qu'une pension de base a pris effet avant la fin de l'année.
//   - Revenus : salaires de ces seuls emplois, mois par mois, par le même décompte du temps que
//     les droits (engine/bilan.hpp), en euros courants. Aucun arrondi ne se perd : les douze
//     mois font exactement le revenu de l'année.
//   - Pensions : montants mensuels de l'année, majorations comprises. Une pension qui prend effet
//     plus tard, ou un droit connu et non demandé, sont NonDemandee.
//   - RAFP : une rente à venir et un capital sont SansDroit. Le capital n'est pas une pension en
//     service, et la rente n'est pas attendue (cumul.catala_fr, « Toutes les pensions prises »).
//   - Dernier salaire d'avant la retraite : celui du dernier emploi commencé avant le départ,
//     ramené à un temps complet, en euros de l'année où il finit, puis revalorisé comme les
//     salaires portés au compte.

#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Pension de droit propre d'une personne ; `effet` et `montant` valent si Prise.
struct PensionDuRetraite {
    EtatPension etat = EtatPension::SansDroit;
    Date effet{};
    Cents montant{0};  ///< mensuel, de l'année calculée
};

/// Pension dont le service peut être suspendu pendant un cumul (reductions_cumul::MoisSuspendus). La
/// suspension vise une pension de base prise avant la dernière ; celle du régime général est
/// toujours prise en dernier, avec l'Agirc-Arrco.
[[nodiscard]] constexpr bool pension_suspendable(Regime regime, PensionKind kind) noexcept {
    return kind == PensionKind::DroitPropre && is_public_base(regime);
}

struct RetraiteEnEmploi {
    PersonId person;
    Date naissance;
    std::optional<Date> deces;
    Date depart;  ///< persons::DateDepart
    ParPension<PensionDuRetraite> pensions;
    /// pensions::TrimestresManquants ; le plus petit si la personne a deux pensions de base. Toutes
    /// comptent tous les régimes, mais la durée requise des services actifs est plus courte
    /// (EAD-061).
    Trimestres trimestres_manquants;
};

/// Situation d'un retraité l'année où `propres` donne ses pensions. Sans pension du régime
/// général, il ne l'a pas demandée s'il en relève (affilie_au_rg) ; l'Agirc-Arrco suit la même
/// date (droits_propres.hpp). Lit ses lignes de droits, à défaut de pension du régime général
/// seulement.
[[nodiscard]] RetraiteEnEmploi retraite_en_emploi(PersonId p, Date depart, std::optional<Date> deces,
                                                  const PensionsPropresRg& propres, const FaitsDroitsPropres& faits);

/// Un emploi commencé après le départ touche l'année. `eps` : épisodes de la personne, dans
/// l'ordre chronologique.
[[nodiscard]] bool travaille_apres_le_depart(const EpisodeColumns& ep, std::span<const EpisodeId> eps, Date depart,
                                             Year annee) noexcept;

/// Salaires des emplois commencés après le départ, de janvier à décembre, en euros courants.
/// `indice_salaire` = I_w de l'année.
[[nodiscard]] RevenusMensuels revenus_mensuels_du_retraite(const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                                                           Date depart, Year annee, double indice_salaire);

/// Ce qui n'est pas versé dans l'année à une personne.
struct ResultatCumul {
    RegleCumul regle;
    Cents revenu;                    ///< de l'année
    ParPension<Cents> reductions;
    ParPension<Cents> suspensions;   ///< nulles pour les complémentaires
    MoisCivils mois_suspendus;
    std::optional<Date> cumul_integral;

    [[nodiscard]] Cents reduction_base() const noexcept {
        return reductions[PensionPropre::Publique] + reductions[PensionPropre::RegimeGeneral];
    }
    [[nodiscard]] Cents reduction_complementaire() const noexcept {
        return reductions[PensionPropre::AgircArrco] + reductions[PensionPropre::Rafp];
    }
    [[nodiscard]] Cents suspension_base() const noexcept {
        return suspensions[PensionPropre::Publique] + suspensions[PensionPropre::RegimeGeneral];
    }

    friend bool operator==(const ResultatCumul&, const ResultatCumul&) = default;
};

/// Usage : commencer, ajouter chaque personne, executer.
class LotCumul {
public:
    void commencer(const ContexteRg& ctx, Year annee);
    /// Sans effet si la personne n'a pas de ligne (voir en tête). `eps` : tous ses épisodes, dans
    /// l'ordre chronologique.
    void ajouter(const RetraiteEnEmploi& r, const EpisodeColumns& ep, std::span<const EpisodeId> eps);
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx);

    [[nodiscard]] std::size_t size() const noexcept { return person_.size(); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return person_[i]; }
    [[nodiscard]] ResultatCumul resultat(std::size_t i) const;

private:
    struct Colonnes {
        std::vector<EtatPension> etat;
        std::vector<Date> effet;
        std::vector<Cents> montant;
        std::vector<Cents> reduction;
        std::vector<Cents> suspension;
    };

    /// Coefficient du 1er janvier de l'année pour un salaire de `annee_salaire`.
    [[nodiscard]] Coefficient revalorisation(Year annee_salaire);

    Year annee_{};
    const macro::IndicesMacro* indices_ = nullptr;
    double indice_salaire_ = 1.0;
    bool couvert_ = true;  ///< faux : une année sort des indices, tout le lot échoue

    std::vector<PersonId> person_;
    std::vector<Date> naissance_;
    std::vector<std::optional<Date>> deces_;
    ParPension<Colonnes> pensions_;
    std::vector<std::uint32_t> emplois_offsets_{0};
    std::vector<Date> emploi_debut_;
    std::vector<std::optional<Date>> emploi_fin_;
    std::vector<RevenusMensuels> revenus_;
    std::vector<Trimestres> manquants_;
    std::vector<Cents> dernier_salaire_;
    std::vector<Coefficient> coefficient_;
    std::vector<std::optional<Date>> progressive_;

    std::vector<RegleCumul> regle_;
    std::vector<std::optional<Date>> integral_;
    std::vector<MoisCivils> suspendus_;
};

}  // namespace microsim::legislation
