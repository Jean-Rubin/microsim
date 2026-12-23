#pragma once

// Contrat C++ de la législation (SPEC.md § 7.2) : appels par lot, sur des vues de
// colonnes, avec les types du modèle. Rien ici n'est propre à Catala : un backend
// natif doit pouvoir remplacer CatalaBackend sans toucher aux appelants.
//
// Familles couvertes au J1 : acquisition et liquidation au régime général
// (tâche 8), service des pensions en cours, réduit à la revalorisation (tâche 9).
// Ajout de J2 : trimestres pour enfants (tâche 6).

#include "microsim/population/enums.hpp"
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
    /// Liquidation demandée à une date où le droit n'est pas ouvert. Le backend ne
    /// la renvoie jamais (c'est un statut, StatutLiquidation::DroitNonOuvert) : le
    /// journal législatif l'emploie quand un départ effectif n'est pas liquidable.
    DroitNonOuvert,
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

// --- Régime général : trimestres pour enfants ------------------------------------

/// Place d'un parent auprès d'un enfant, pour l'attribution des trimestres
/// (L. 351-4 CSS). « Mère » : celle qui a accouché.
enum class QualiteParent : std::uint8_t {
    Mere,                 ///< l'autre parent est un homme, ou n'est pas connu
    Pere,                 ///< l'autre parent est une femme, ou n'est pas connu
    MereCoupleMemeSexe,   ///< a accouché ; l'autre parent est une femme
    AutreParentMemeSexe,  ///< parents de même sexe ; n'a pas accouché
};

/// Une ligne par (parent, enfant).
struct EnfantsRgIn {
    std::span<const PersonId> person;  ///< le parent
    std::span<const Date> date_effet;  ///< de la pension du parent
    std::span<const Date> naissance_enfant;
    std::span<const QualiteParent> qualite;
    std::span<const Upbringing> upbringing;  ///< enfant élevé par ce parent, ou non
    std::span<const std::optional<Date>> deces_autre_parent;
};

struct EnfantsRgOut {
    std::span<Trimestres> trimestres;  ///< maternité et éducation ; 0 : aucune majoration
    std::span<NombreEnfants> eus;      ///< 1 si l'enfant est né avant la date d'effet, sinon 0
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
    std::span<const Trimestres> trimestres_enfants;  ///< total des majorations pour enfants
    /// Enfants au titre desquels la personne a au moins un trimestre de majoration.
    std::span<const NombreEnfants> nombre_enfants_majoration;
    std::span<const NombreEnfants> nombre_enfants_eus;  ///< élevés ou non (majoration de 10 %)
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
    std::span<Cents> pension_mensuelle;  ///< 0 si le droit n'est pas ouvert, comme les suivants
    // Montants mensuels conservés pour la réversion (circulaire CNAV n° 2018-04, § 5).
    std::span<Cents> pension_base;             ///< avant maximum, sans surcote ni majoration de 10 %
    std::span<Cents> montant_surcote;          ///< calculé sur la pension ramenée au maximum
    std::span<Cents> pension_base_taux_plein;  ///< pension_base sans décote (R. 353-6)
};

// --- Régime général : service (revalorisation au 1er janvier) ------------------

struct ServiceRgIn {
    std::span<const PersonId> person;
    std::span<const Cents> pension_mensuelle;  ///< montant avant la revalorisation
    std::span<const Date> date_effet;          ///< date d'effet de la pension
};

struct ServiceRgOut {
    std::span<Cents> pension_mensuelle;  ///< montant revalorisé (inchangé si non concerné)
};

// --- Réformes ----------------------------------------------------------------

/// Leviers de réforme paramétrique du régime général (SPEC.md § 7.5). Absent, un
/// levier laisse la valeur du droit en vigueur ; présent, il la remplace.
struct ReformeRg {
    // Acquisition.
    std::optional<std::chrono::hours> heures_smic_par_trimestre;  ///< 150 h (R. 351-9)
    std::optional<Jours> jours_chomage_par_trimestre;             ///< 50 jours (R. 351-12)
    std::optional<Trimestres> trimestres_max_par_annee;           ///< 4

    // Trimestres pour enfants (L. 351-4), par enfant.
    std::optional<Trimestres> trimestres_maternite;  ///< 4
    std::optional<Trimestres> trimestres_education;  ///< 4

    // Liquidation.
    std::optional<std::chrono::months> decalage_age_ouverture_droits;  ///< ajouté au barème légal
    /// Champ d'application du décalage (tâche 11) : nés à compter de cette date,
    /// et pensions prenant effet à compter de la suivante. Absentes : tous.
    std::optional<Date> decalage_aod_nes_a_partir_du;
    std::optional<Date> decalage_aod_effet_a_partir_du;
    std::optional<Trimestres> decalage_duree_requise;                  ///< ajouté au barème légal
    std::optional<std::chrono::months> age_annulation_decote;          ///< remplace 67 ans
    std::optional<Taux> taux_plein;                                    ///< 50 %
    std::optional<Taux> coefficient_minoration_par_trimestre;          ///< 1,25 % (R. 351-27)
    std::optional<Taux> taux_surcote_par_trimestre;                    ///< 1,25 % (L. 351-1-2)
    std::optional<std::chrono::months> age_ouverture_surcote_parentale;  ///< 63 ans (L. 351-1-2-1)
    std::optional<std::chrono::months> anticipation_surcote_parentale;   ///< 12 mois
    std::optional<Taux> taux_maximum_pension;                          ///< 50 % du PASS (arrêté du 9/10/1986)
    std::optional<NombreEnfants> nombre_enfants_majoration_pension;    ///< 3 (L. 351-12)
    std::optional<Taux> taux_majoration_enfants;                       ///< 10 % (R. 351-30)
    std::optional<std::chrono::years> nombre_annees_sam;               ///< 25 ans (R. 173-3-2)
    /// Années retranchées aux précédentes, effet à compter du 1er septembre 2026.
    std::optional<std::chrono::years> reduction_annees_sam_un_enfant;          ///< 1 (24 ans)
    std::optional<std::chrono::years> reduction_annees_sam_plusieurs_enfants;  ///< 2 (23 ans)

    // Service.
    std::optional<Taux> sous_indexation;  ///< points retranchés au coefficient de revalorisation (0)
};

/// Backend de la législation. Chaque appel traite un lot ; une erreur sur une
/// ligne n'interrompt ni le lot ni le processus.
///
/// Les appels peuvent être simultanés (lots_rg.hpp les envoie par tranches
/// depuis les threads OpenMP), sur des tranches disjointes : un backend doit le
/// supporter, quitte à les sérialiser (CatalaBackend, verrou du runtime).
///
/// service_rg(annee, …) revalorise au 1er janvier de `annee` les pensions qui ont
/// pris effet avant cette date ; les autres sont recopiées.
template <class B>
concept LegislationBackend =
    requires(const B& b, Year annee, const AcquisitionRgIn& acq_in, const AcquisitionRgOut& acq_out,
             const EnfantsRgIn& enf_in, const EnfantsRgOut& enf_out, const LiquidationRgIn& liq_in,
             const LiquidationRgOut& liq_out, const ServiceRgIn& srv_in, const ServiceRgOut& srv_out) {
        { b.acquisition_rg(annee, acq_in, acq_out) } -> std::same_as<BatchResult>;
        { b.enfants_rg(enf_in, enf_out) } -> std::same_as<BatchResult>;
        { b.liquidation_rg(liq_in, liq_out) } -> std::same_as<BatchResult>;
        { b.service_rg(annee, srv_in, srv_out) } -> std::same_as<BatchResult>;
    };

/// Référence non propriétaire à un backend quelconque, pour les modules et le
/// rejeu, compilés une fois pour toutes dans microsim_core. L'indirection coûte un
/// appel par LOT, jamais par individu (.claude/rules/core.md). Le backend
/// désigné doit survivre à la référence.
class LegislationBackendRef {
public:
    template <LegislationBackend B>
        requires(!std::same_as<B, LegislationBackendRef>)
    explicit LegislationBackendRef(const B& backend) noexcept
        : backend_{&backend},
          acquisition_{[](const void* b, Year a, const AcquisitionRgIn& in, const AcquisitionRgOut& out) {
              return static_cast<const B*>(b)->acquisition_rg(a, in, out);
          }},
          enfants_{[](const void* b, const EnfantsRgIn& in, const EnfantsRgOut& out) {
              return static_cast<const B*>(b)->enfants_rg(in, out);
          }},
          liquidation_{[](const void* b, const LiquidationRgIn& in, const LiquidationRgOut& out) {
              return static_cast<const B*>(b)->liquidation_rg(in, out);
          }},
          service_{[](const void* b, Year a, const ServiceRgIn& in, const ServiceRgOut& out) {
              return static_cast<const B*>(b)->service_rg(a, in, out);
          }} {}

    [[nodiscard]] BatchResult acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                             const AcquisitionRgOut& out) const {
        return acquisition_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const {
        return enfants_(backend_, in, out);
    }
    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
        return liquidation_(backend_, in, out);
    }
    [[nodiscard]] BatchResult service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
        return service_(backend_, annee, in, out);
    }

private:
    const void* backend_;
    BatchResult (*acquisition_)(const void*, Year, const AcquisitionRgIn&, const AcquisitionRgOut&);
    BatchResult (*enfants_)(const void*, const EnfantsRgIn&, const EnfantsRgOut&);
    BatchResult (*liquidation_)(const void*, const LiquidationRgIn&, const LiquidationRgOut&);
    BatchResult (*service_)(const void*, Year, const ServiceRgIn&, const ServiceRgOut&);
};

static_assert(LegislationBackend<LegislationBackendRef>);

}  // namespace microsim::legislation
