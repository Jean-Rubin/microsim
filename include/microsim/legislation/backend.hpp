#pragma once

// Contrat C++ de la législation (SPEC.md § 7.2) : appels par lot, sur des vues de
// colonnes, avec les types du modèle. Rien ici n'est propre à Catala : un backend
// natif doit pouvoir remplacer CatalaBackend sans toucher aux appelants.
//
// Familles couvertes au J1 (tâche 8) : acquisition et liquidation au régime
// général. Le service (revalorisation des pensions en cours) viendra ensuite.

#include "microsim/types.hpp"

#include <chrono>
#include <concepts>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace microsim::legislation {

/// Cause de l'échec d'un calcul législatif.
enum class LegislationError : std::uint8_t {
    SizeMismatch,      ///< colonnes d'un même lot de longueurs différentes
    AssertionFailed,   ///< une `assertion` du code législatif est fausse
    NoValue,           ///< aucune définition ne s'applique
    Conflict,          ///< plusieurs définitions s'appliquent à la fois
    DivisionByZero,
    Overflow,          ///< un résultat ne tient pas dans le type du modèle
    MissingBareme,     ///< valeur de barème absente (année, date d'effet) : jamais extrapolée
    NonRepresentable,  ///< résultat exact non représentable dans le type du modèle (taux…)
    InvalidInput,      ///< entrée hors du domaine accepté par l'adaptateur (carrière mal formée…)
    Other,
};

/// Échec d'une ligne d'un lot. `person` est invalide (PersonId::invalid()) quand
/// l'échec concerne le lot entier (SizeMismatch).
struct LegislationFailure {
    PersonId person;
    LegislationError error;

    friend bool operator==(const LegislationFailure&, const LegislationFailure&) = default;
};

/// Résultat d'un lot. Les lignes en échec sont listées dans l'ordre du lot ; leurs
/// sorties sont indéterminées. Les autres lignes sont calculées normalement.
using BatchResult = std::expected<void, std::vector<LegislationFailure>>;

// --- Régime général : acquisition annuelle ------------------------------------

/// Bilan d'une année civile, une ligne par personne.
struct AcquisitionRgIn {
    std::span<const PersonId> person;
    std::span<const Cents> salaire_annuel;            ///< salaire brut de l'année, nominal
    std::span<const Jours> jours_chomage_indemnise;   ///< jours indemnisés dans l'année
};

struct AcquisitionRgOut {
    std::span<Cents> salaire_porte_au_compte;
    std::span<Trimestres> trimestres_cotises;
    std::span<Trimestres> trimestres_assimiles;
};

// --- Régime général : liquidation ---------------------------------------------

/// Carrières du lot au format CSR : les lignes de la personne i sont
/// [offsets[i], offsets[i + 1]) dans les colonnes plates, par année croissante.
/// offsets.size() == nombre de personnes + 1, offsets.front() == 0.
struct CarriereRg {
    std::span<const std::uint32_t> offsets;
    std::span<const Year> annee;
    std::span<const Cents> salaire_porte_au_compte;  ///< nominal, écrêté au PASS de l'année
    std::span<const Trimestres> trimestres_cotises;
    std::span<const Trimestres> trimestres_assimiles;
};

struct LiquidationRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;  ///< 1er jour d'un mois
    CarriereRg carriere;
};

/// « Droit non ouvert » (date d'effet avant l'âge d'ouverture des droits) est un
/// résultat de droit, pas une erreur.
enum class StatutLiquidation : std::uint8_t { Liquidee, DroitNonOuvert };

struct LiquidationRgOut {
    std::span<StatutLiquidation> statut;
    std::span<Date> date_ouverture_droits;
    std::span<Trimestres> duree_requise;
    std::span<Trimestres> duree_assurance;
    std::span<Cents> sam;
    std::span<Trimestres> trimestres_decote;
    std::span<Trimestres> trimestres_surcote;
    std::span<Taux> taux;
    std::span<Cents> pension_mensuelle;  ///< 0 si le droit n'est pas ouvert
};

// --- Réformes ----------------------------------------------------------------

/// Leviers de réforme paramétrique du régime général (SPEC.md § 7.5). Absent, un
/// levier laisse la valeur du droit en vigueur ; présent, il la remplace.
struct ReformeRg {
    // Acquisition.
    std::optional<std::chrono::hours> heures_smic_par_trimestre;  ///< 150 h (R. 351-9)
    std::optional<Jours> jours_chomage_par_trimestre;             ///< 50 jours (R. 351-12)
    std::optional<Trimestres> trimestres_max_par_annee;           ///< 4

    // Liquidation.
    std::optional<std::chrono::months> decalage_age_ouverture_droits;  ///< ajouté au barème légal
    std::optional<Trimestres> decalage_duree_requise;                  ///< ajouté au barème légal
    std::optional<std::chrono::months> age_annulation_decote;          ///< remplace 67 ans
    std::optional<Taux> taux_plein;                                    ///< 50 %
    std::optional<Taux> coefficient_minoration_par_trimestre;          ///< 1,25 % (R. 351-27)
    std::optional<Taux> taux_surcote_par_trimestre;                    ///< 1,25 % (L. 351-1-2)
    std::optional<std::chrono::years> nombre_annees_sam;               ///< 25 ans (R. 351-29)
};

/// Backend de la législation. Chaque appel traite un lot ; une erreur sur une
/// ligne n'interrompt ni le lot ni le processus.
template <class B>
concept LegislationBackend =
    requires(const B& b, Year annee, const AcquisitionRgIn& acq_in, const AcquisitionRgOut& acq_out,
             const LiquidationRgIn& liq_in, const LiquidationRgOut& liq_out) {
        { b.acquisition_rg(annee, acq_in, acq_out) } -> std::same_as<BatchResult>;
        { b.liquidation_rg(liq_in, liq_out) } -> std::same_as<BatchResult>;
    };

}  // namespace microsim::legislation
