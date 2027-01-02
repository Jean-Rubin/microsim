#pragma once

// Contrat C++ de la législation (SPEC.md § 7.2) : appels par lot, sur des vues de
// colonnes, avec les types du modèle. Rien ici n'est propre à Catala : un backend
// natif doit pouvoir remplacer CatalaBackend sans toucher aux appelants.
//
// Familles couvertes au J1 : acquisition et liquidation au régime général
// (tâche 8), service des pensions en cours, réduit à la revalorisation (tâche 9).
// Ajouts de J2 : trimestres pour enfants (tâche 6), réversion (tâche 8).
// Ajouts de J3 : points Agirc-Arrco (tâche 5), leur liquidation et leur service
// (tâche 6). Ajouts de J4 : services de la fonction publique (tâche 3), leur coordination
// avec le régime général (tâche 5), leur liquidation (tâche 6), retraite additionnelle
// (RAFP : points, prestation, rentes en cours ; tâche 7).

#include "microsim/population/enums.hpp"
#include "microsim/population/points_agirc.hpp"
#include "microsim/types.hpp"

#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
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
    /// Trimestres civils de l'année entièrement antérieurs à l'arrêt du compte ; 4 s'il reste ouvert
    /// (adaptation_rg.hpp).
    std::span<const Trimestres> trimestres_avant_arret;
    /// Facultative (vide : aucun) : mois d'affiliation à l'assurance vieillesse des parents au foyer
    /// (AVPF, L. 381-1 CSS ; avpf.hpp).
    std::span<const std::chrono::months> mois_avpf{};
    /// Facultative (vide : aucun) : trimestres civils où une pension d'invalidité est payée (R. 351-12, 3° CSS ;
    /// trimestres_invalidite, adaptation_rg.hpp).
    std::span<const Trimestres> trimestres_invalidite{};
};

struct AcquisitionRgOut {
    std::span<Cents> salaire_porte_au_compte;  ///< assiette de l'AVPF comprise
    std::span<Trimestres> trimestres_cotises;  ///< par le seul salaire
    std::span<Trimestres> trimestres_assimiles;
    /// Trimestres que l'AVPF ajoute aux cotisés. Obligatoire si le lot a des mois d'AVPF.
    std::span<Trimestres> trimestres_avpf{};
};

// --- Agirc-Arrco : acquisition annuelle des points --------------------------------

/// Une année civile, une ligne par personne (J3, tâche 5). Emploi privé, et chômage
/// indemnisé qui suit un emploi privé. Avant 2019, l'année a les règles de l'Arrco et de l'Agirc
/// (Aa_avant_2019 ; J5, tâche 5).
struct AcquisitionAgircArrcoIn {
    std::span<const PersonId> person;
    std::span<const Cents> salaire_annuel;  ///< emploi privé, brut, nominal, non plafonné
    std::span<const Jours> jours_emploi;    ///< jours de cet emploi : le plafond leur est proportionnel
    /// Salaire journalier de référence × jours indemnisés de l'année, nominal.
    std::span<const Cents> salaire_reference_chomage;
    std::span<const Jours> jours_chomage_indemnise;
};

struct AcquisitionAgircArrcoOut {
    std::span<CentiPoints> points_tranche_1;  ///< jusqu'au plafond de la sécurité sociale ; avant 2019, Arrco
    std::span<CentiPoints> points_tranche_2;  ///< au-delà ; avant 2019, points de l'Agirc
};

// --- Fonction publique : services d'une année -------------------------------------------

/// Une année civile (J4, tâche 3). Même règle au SRE et à la CNRACL ; elle ne dépend que
/// des jours : l'appelant peut regrouper les personnes qui en ont le même nombre.
struct AcquisitionFpIn {
    std::span<const PersonId> person;
    std::span<const Jours> jours_services;  ///< emploi public, toutes catégories
};

struct AcquisitionFpOut {
    std::span<Trimestres> trimestres;  ///< durée d'assurance de l'année, 0 à 4
};

// --- Fonction publique : coordination avec le régime général -------------------------

/// Droit à une pension publique (L. 4 et R. 4-1 du CPCMR), selon la durée des services et la date
/// de radiation : deux ans depuis 2011, quinze ans avant.
enum class DroitPensionFp : std::uint8_t { NonOuvert, Ouvert };

struct DroitPensionFpIn {
    std::span<const PersonId> person;
    std::span<const Jours> jours_services;  ///< toute la carrière, jours calendaires
    /// Radiation des cadres : premier jour sans service après le dernier emploi public, au plus
    /// tard la date d'effet, réelle ou supposée (EAD-076).
    std::span<const Date> date_radiation;
};

struct DroitPensionFpOut {
    std::span<DroitPensionFp> droit;
};

/// Une ligne par année civile de services d'une personne sans droit à pension publique :
/// ses services reviennent au régime général (D. 173-16 CSS), sur le seul traitement.
struct RetablissementRgIn {
    std::span<const PersonId> person;
    std::span<const Year> annee;
    /// Compte de l'année au régime général, avant rétablissement.
    std::span<const Cents> salaire_porte_au_compte;
    std::span<const Trimestres> trimestres_cotises;
    std::span<const Trimestres> trimestres_assimiles;
    std::span<const Cents> traitement;  ///< de l'année, sans les primes, euros courants
    std::span<const Trimestres> trimestres_services;
    std::span<const Trimestres> trimestres_avpf{};  ///< facultative (vide : aucun)
};

struct RetablissementRgOut {
    std::span<Cents> salaire_porte_au_compte;
    std::span<Trimestres> trimestres_cotises;
    std::span<Trimestres> trimestres_assimiles;
    std::span<Trimestres> trimestres_avpf{};  ///< obligatoire si l'entrée en a
};

enum class QualiteParent : std::uint8_t;

/// Une ligne par enfant d'une personne qui a droit à une pension publique : ce que chaque
/// régime accorde (R. 173-15 CSS ; L. 12 b et b ter, L. 12 bis du CPCMR).
struct EnfantsFpIn {
    std::span<const PersonId> person;            ///< le parent
    std::span<const Date> date_effet_publique;   ///< de sa pension publique
    std::span<const Date> naissance_enfant;
    std::span<const QualiteParent> qualite;
    std::span<const Date> recrutement;           ///< premier jour de services publics
    std::span<const Trimestres> trimestres_rg;   ///< selon les règles du régime général (EnfantsRgOut)
};

struct EnfantsFpOut {
    std::span<Trimestres> bonification;   ///< compte dans la liquidation et dans la durée
    std::span<Trimestres> majoration;     ///< durée d'assurance seulement, bonification déduite
    std::span<Trimestres> trimestres_rg;  ///< ce que le régime général garde
};

// --- Agirc-Arrco : liquidation et service --------------------------------------------

/// Une ligne par pension de droit propre, à la date d'effet de la pension du régime
/// général (J3, tâche 6). La pension est conservée en points : son montant se calcule
/// chaque année (service_agirc_arrco), sans revalorisation de proche en proche.
///
/// Provisoire : celle d'une retraite progressive (ANI, art. 85 et 88). Elle porte sur tous les
/// points, avec un coefficient temporaire ; la suivante les reprend tous.
enum class NatureLiquidation : std::uint8_t { Definitive, Provisoire };

struct LiquidationAgircArrcoIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;
    std::span<const PointsAcquis> points;            ///< acquis à la date d'effet
    std::span<const Trimestres> trimestres_decote;   ///< sortie de liquidation_rg
    std::span<const NombreEnfants> nombre_enfants_eus;
    std::span<const NatureLiquidation> nature{};  ///< vide : toutes définitives
};
struct LiquidationAgircArrcoOut {
    std::span<CentiPoints> points_total;        ///< en points du régime unifié
    std::span<Taux> coefficient_anticipation;   ///< 1 au taux plein
    std::span<CentiPoints> points_majoration;   ///< pour enfants, sans minoration, après plafond
    /// Effet avant 2019 : montants de l'année d'effet, aux valeurs du point de l'Arrco et de l'Agirc. Nuls
    /// depuis : service_agirc_arrco les donne.
    std::span<Cents> pension_mensuelle;
    std::span<Cents> pension_sans_majoration;
    std::span<Cents> pension_sans_majoration_ni_minoration;
};

/// Coefficient de solidarité ou majorant d'une pension, une année donnée.
struct CoefficientDeLAnnee {
    Taux valeur{100'000};
    std::chrono::months appliques{0};  ///< mois servis avec lui
    std::chrono::months servis{12};    ///< mois servis dans l'année

    friend bool operator==(const CoefficientDeLAnnee&, const CoefficientDeLAnnee&) = default;
};

struct ServiceAgircArrcoIn {
    std::span<const PersonId> person;
    std::span<const CentiPoints> points;
    std::span<const Taux> coefficient_anticipation;
    std::span<const CentiPoints> points_majoration;
    std::span<const CoefficientDeLAnnee> temporaire{};  ///< vide : aucun
};
/// Montants mensuels, à la valeur du point de l'année. Le coefficient temporaire est compris dans les deux
/// premiers.
struct ServiceAgircArrcoOut {
    std::span<Cents> pension_mensuelle;
    std::span<Cents> pension_sans_majoration;
    std::span<Cents> pension_sans_majoration_ni_minoration;
};

// --- Agirc-Arrco : coefficients de solidarité et majorants (Aa_coefficients_temporaires ; J5, tâche 5) ---

/// Quand une personne a rempli les conditions du taux plein : l'accord distingue ces dates (article 100).
enum class TauxPleinRempli : std::uint8_t { AvantJanvier2019, AvantDecembre2023, Ensuite };

/// Une ligne par pension de droit propre, à sa date d'effet.
struct CoefficientTemporaireIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;
    std::span<const Taux> coefficient_anticipation;  ///< 1 au taux plein
    /// Années entières, au plus quatre, écoulées depuis que les conditions du taux plein sont remplies.
    std::span<const std::chrono::years> report;
    std::span<const TauxPleinRempli> rempli;
    /// Revenu fiscal de référence du foyer, de l'avant-dernière année et de celle d'avant.
    std::span<const Cents> revenu_dernier;
    std::span<const Cents> revenu_avant_dernier;
    std::span<const DemiParts> demi_parts_en_plus;  ///< au-delà de la première part
};
struct CoefficientTemporaireOut {
    std::span<Taux> coefficient;  ///< 1 sans coefficient temporaire
    std::span<Date> date_fin;     ///< premier jour sans lui ; la date d'effet s'il n'y en a pas
};

// --- Minimum contributif (Rg_minimum ; J3, tâche 7 ; J4, tâche 8) --------------
//
// Complément de la pension du régime général, à sa date d'effet (L. 351-10 CSS). Une
// ligne par pension du régime général, après toutes les autres pensions personnelles :
// complémentaire, fonction publique et rente additionnelle comptent dans le plafond, pour
// leur montant du mois de cette date. Le complément est nul avec une décote, ou au-dessus du
// minimum.

struct MinimumRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_effet;
    std::span<const Cents> pension_base;             ///< mensuelle, sans surcote ni majoration
    std::span<const Cents> pension_complementaire;   ///< mensuelle, majorations comprises
    /// Pension publique : montant servi, puis ses trois parts sans majoration (nuls sans elle).
    std::span<const Cents> pension_publique;
    std::span<const Cents> pension_publique_base;
    std::span<const Cents> surcote_publique;
    std::span<const Cents> complement_minimum_garanti;
    std::span<const Cents> rente_additionnelle;      ///< RAFP, mensuelle ; un capital ne compte pas
    std::span<const Trimestres> trimestres_decote;
    std::span<const Trimestres> duree_assurance;     ///< au régime général
    std::span<const Trimestres> duree_tous_regimes;
    std::span<const Trimestres> duree_proratisation;  ///< sortie de liquidation_rg
    std::span<const Trimestres> trimestres_cotises;  ///< au régime général, de toute la carrière
    std::span<const Trimestres> trimestres_cotises_tous_regimes;
    std::span<const NombreEnfants> nombre_enfants_eus;
    /// Facultative (vide : nulle) : surcote mensuelle, comptée pour un effet antérieur à avril 2009.
    std::span<const Cents> surcote{};
};

/// Majoration exceptionnelle de septembre 2023 (MajorationExceptionnelle, rg_minimum.catala_fr).
struct MajorationExceptionnelleIn {
    /// Pensions de septembre 2023 et faits de la liquidation. `surcote` est obligatoire ; la durée tous
    /// régimes et les enfants ne servent pas.
    MinimumRgIn faits;
    std::span<const Cents> pension;     ///< régime général, servie : tout compris
    std::span<const Cents> complement;  ///< du minimum contributif, sans majoration pour enfants
};

struct MinimumRgOut {
    std::span<Cents> complement;        ///< mensuel, sans majoration pour enfants
    std::span<Cents> complement_servi;  ///< avec elle : ce qui s'ajoute à la pension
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
    /// Trimestres cotisés de l'année dans les autres régimes de base, avant la limite de
    /// quatre par an tous régimes, que la liquidation applique (R. 351-5 CSS).
    std::span<const Trimestres> trimestres_autres_regimes;
    /// Trimestres que l'AVPF ajoute aux cotisés. Facultative : vide, aucune ligne n'en a.
    std::span<const Trimestres> trimestres_avpf{};

    [[nodiscard]] Trimestres avpf(std::size_t k) const noexcept {
        return trimestres_avpf.empty() ? Trimestres{0} : trimestres_avpf[k];
    }
    /// Lignes [premiere, premiere + lignes), avec les offsets donnés.
    [[nodiscard]] CarriereRg lignes(std::span<const std::uint32_t> debuts, std::size_t premiere,
                                    std::size_t lignes) const {
        const auto t = [&](const auto& c) { return c.empty() ? c : c.subspan(premiere, lignes); };
        return {debuts,
                t(annee),
                t(salaire_porte_au_compte),
                t(trimestres_cotises),
                t(trimestres_assimiles),
                t(trimestres_autres_regimes),
                t(trimestres_avpf)};
    }
};

/// Trimestres d'une année civile dans tous les régimes de base réunis, avant la limite de
/// quatre par an.
struct TrimestresAnnee {
    Trimestres cotises;
    Trimestres assimiles;
    Trimestres avpf{0};

    friend bool operator==(const TrimestresAnnee&, const TrimestresAnnee&) = default;
};

/// Ce que les deux liquidations lisent pour un départ pour carrière longue (L. 351-1-1 CSS,
/// L. 25 bis CPCMR ; rg_carriere_longue.catala_fr). Une ligne par personne.
struct CarriereLongueIn {
    /// persons::DebutActivite. Absent : aucun départ avant l'âge légal. Présent : les barèmes
    /// doivent porter les âges de carrière longue, sinon MissingBareme.
    std::span<const std::optional<DebutAvant>> debut_activite;
    /// Trimestres de 2023, compte arrêté au 30 juin : clause de sauvegarde des assurés nés du
    /// 1er septembre 1961 au 31 décembre 1963 (décret n° 2023-436, art. 8). Absents : aucun
    /// trimestre de 2023 n'est compté pour elle.
    std::span<const std::optional<TrimestresAnnee>> annee_2023_avant_reforme;
};

/// Retraite progressive (L. 161-22-1-5 CSS, L. 89 bis CPCMR ; rg_retraite_progressive.catala_fr).
/// Quotité travaillée, en pourcentage du temps complet. Présente : la liquidation est provisoire,
/// à ses propres conditions d'âge, de durée et de quotité ; ses montants restent **entiers**, et
/// `fraction_progressive` en donne la part versée. Les barèmes doivent alors porter les paramètres
/// (BaremesRg::progressive), sinon MissingBareme. Vide : aucune ligne du lot n'est provisoire.
using QuotitesProgressives = std::span<const std::optional<Quotite>>;

/// Début d'activité d'un lot de personnes. La carrière porte toutes leurs années jusqu'à la fin
/// de celle du 21e anniversaire au moins ; les suivantes et les salaires sont sans effet.
struct DebutActiviteIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    CarriereRg carriere;
};

struct DebutActiviteOut {
    std::span<std::optional<DebutAvant>> debut_activite;
};

struct LiquidationRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;  ///< 1er jour d'un mois
    std::span<const Trimestres> trimestres_enfants;  ///< total des majorations pour enfants
    /// Enfants au titre desquels la personne a au moins un trimestre de majoration.
    std::span<const NombreEnfants> nombre_enfants_majoration;
    std::span<const NombreEnfants> nombre_enfants_eus;  ///< élevés ou non (majoration de 10 %)
    /// Bonifications et majorations de durée que les autres régimes de base accordent au
    /// titre des enfants, à la place du régime général ; hors de la limite annuelle.
    std::span<const Trimestres> majorations_enfants_autres_regimes;
    /// Assuré mort sans pension, liquidé pour la réversion de son conjoint : droit
    /// ouvert et taux plein d'office (R. 353-6), surcote arrêtée au décès. La
    /// carrière s'arrête à arret_du_compte(décès). Absente pour un départ.
    std::span<const std::optional<Date>> date_deces;
    CarriereLongueIn carriere_longue;
    CarriereRg carriere;
    QuotitesProgressives provisoire{};
    /// Pension complète après une retraite progressive : montant au-dessous duquel
    /// elle ne peut pas descendre (D. 161-2-24-7 CSS), soit la `pension_sans_majoration` de la liquidation
    /// provisoire, revalorisée jusqu'à la date d'effet. Une ligne provisoire n'en a pas. Vide :
    /// aucune ligne du lot n'en a.
    std::span<const std::optional<Cents>> plancher{};
    /// Facultative (vide : personne). Vrai : inapte au travail ou titulaire d'une pension d'invalidité à la date
    /// d'effet (Rg_inaptitude : L. 351-8, 2° et L. 351-1-5 CSS). Absent vaut faux.
    std::span<const std::optional<bool>> inapte_ou_invalide{};
};

/// « Droit non ouvert » (date d'effet avant l'âge d'ouverture des droits) est un
/// résultat de droit, pas une erreur.
enum class StatutLiquidation : std::uint8_t { Liquidee, DroitNonOuvert };

struct LiquidationRgOut {
    std::span<StatutLiquidation> statut;
    std::span<Date> date_ouverture_droits;
    std::span<Trimestres> duree_requise;
    std::span<Trimestres> duree_assurance;     ///< au régime général : celle de la proratisation
    std::span<Trimestres> duree_tous_regimes;  ///< celle du taux et de la surcote
    std::span<Trimestres> trimestres_cotises_tous_regimes;  ///< seuil du minimum contributif majoré
    std::span<Cents> sam;
    std::span<Trimestres> trimestres_decote;
    std::span<Trimestres> trimestres_surcote;
    std::span<Taux> taux;
    std::span<Cents> pension_mensuelle;  ///< 0 si le droit n'est pas ouvert, comme les suivants
    // Montants mensuels conservés pour la réversion (circulaire CNAV n° 2018-04, § 5).
    std::span<Cents> pension_base;             ///< avant maximum, sans surcote ni majoration de 10 %
    std::span<Cents> montant_surcote;          ///< calculé sur la pension ramenée au maximum
    std::span<Cents> pension_base_taux_plein;  ///< pension_base sans décote (R. 353-6)
    /// Après le maximum et le plancher, surcote comprise, sans majoration de 10 %. Vide : non
    /// demandée.
    std::span<Cents> pension_sans_majoration{};
    /// Facultative. Dénominateur de la proratisation (R. 351-6) : duree_requise, sauf pour les nés
    /// avant 1948 et les effets antérieurs à 2004.
    std::span<Trimestres> duree_proratisation{};
};

// --- Retraite progressive : fraction servie (Rg_retraite_progressive ; J4 bis, tâche 8) ---

/// Une ligne par pension provisoire de n'importe quel régime, sauf la RAFP, qui n'en a pas.
struct FractionProgressiveIn {
    std::span<const PersonId> person;
    std::span<const Cents> montant_entier;  ///< mensuel, tout compris
    std::span<const Quotite> quotite;       ///< travaillée
};

struct FractionProgressiveOut {
    std::span<Cents> montant;  ///< servi chaque mois
};

// --- Fonction publique : liquidation -------------------------------------------------

/// Années civiles de services publics d'un lot de personnes, par année croissante : la
/// personne i occupe les lignes [offsets[i], offsets[i + 1]). Toute personne en a une au moins.
struct TraitementsFp {
    std::span<const std::uint32_t> offsets;
    std::span<const Year> annee;
    std::span<const Cents> traitement;  ///< de l'année, au temps complet, sans les primes, nominal
    std::span<const Jours> jours;       ///< de services dans l'année
};

/// Une ligne par personne qui a droit à une pension publique (droit_pension_fp), à une date
/// d'effet (J4, tâche 6). Même règle au SRE et à la CNRACL. Une date d'effet antérieure à
/// l'ouverture du droit donne DroitNonOuvert, comme au régime général.
struct LiquidationFpIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;      ///< 1er jour d'un mois
    /// Présente : fonctionnaire mort sans pension, liquidé pour la réversion. Le droit est ouvert
    /// d'office, sans décote (L. 38 et L. 14, I CPCMR).
    std::span<const std::optional<Date>> date_deces;
    std::span<const Date> date_cessation;  ///< premier jour sans service, au plus tard la date d'effet
    std::span<const Jours> jours_services;         ///< toute la carrière, ramenés au temps complet (R. 26)
    std::span<const Jours> jours_services_actifs;  ///< de catégorie active, jours entiers
    // Au titre des enfants : sorties de enfants_fp, et enfants élevés nés avant l'effet.
    std::span<const Trimestres> trimestres_bonification;
    std::span<const Trimestres> trimestres_majoration;
    std::span<const Trimestres> trimestres_enfants_rg;
    std::span<const NombreEnfants> nombre_enfants_eleves;
    /// Dernière année civile de services, celle de la veille de la cessation : traitement
    /// ramené au temps complet, sans les primes, et jours de services entiers.
    std::span<const Cents> traitement_derniere_annee;
    std::span<const Jours> jours_derniere_annee;
    CarriereLongueIn carriere_longue;
    /// Durée d'assurance par année : le régime général, et les services publics dans
    /// `trimestres_autres_regimes`. Les salaires ne sont pas lus.
    CarriereRg carriere;
    /// Lus par la seule réforme du traitement de référence (ReformeFp).
    TraitementsFp traitements;
    QuotitesProgressives provisoire{};
    /// Facultative. Jour où les services actifs ont atteint quinze ans (CumulActifs) : il fixe la
    /// durée exigée, de quinze à dix-sept ans. Absent : jamais, ou inconnu.
    std::span<const std::optional<Date>> quinze_ans_actifs{};
};

struct LiquidationFpOut {
    std::span<StatutLiquidation> statut;
    std::span<Date> date_ouverture_droits;
    std::span<Trimestres> duree_requise;
    std::span<Trimestres> trimestres_liquidables;  ///< services et bonifications
    std::span<Trimestres> duree_assurance;         ///< tous régimes : décote et surcote
    std::span<Trimestres> trimestres_decote;
    std::span<Trimestres> trimestres_surcote;
    std::span<Cents> pension_mensuelle;  ///< 0 si le droit n'est pas ouvert, comme les suivants
    // Montants mensuels conservés pour la réversion.
    std::span<Cents> pension_base;              ///< sans surcote ni majoration pour enfants
    std::span<Cents> montant_surcote;
    std::span<Cents> pension_base_sans_decote;
    /// Complément au minimum garanti (L. 17), sans majoration pour enfants. `pension_mensuelle`
    /// le comprend, les trois montants précédents non.
    std::span<Cents> complement_minimum_garanti;
    std::span<Cents> traitement_mensuel;  ///< retenu pour la pension, revalorisé
};

// --- Retraite additionnelle de la fonction publique (RAFP) ------------------------------

/// Points d'une année civile à compter de 2005, une ligne par personne (J4, tâche 7). La
/// cotisation porte sur les primes, dans la limite d'une fraction du traitement.
struct AcquisitionRafpIn {
    std::span<const PersonId> person;
    std::span<const Cents> traitement;  ///< de l'année, sans les primes, nominal
    std::span<const Cents> primes;      ///< de l'année
};

struct AcquisitionRafpOut {
    std::span<CentiPoints> points;
};

/// Une ligne par personne qui a des points, à une date d'effet. Une date antérieure à
/// l'ouverture du droit donne DroitNonOuvert, comme au régime général.
struct LiquidationRafpIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_admission;  ///< admission à la retraite : effet de la première pension de base
    std::span<const Date> date_effet;      ///< 1er jour d'un mois
    std::span<const CentiPoints> points;   ///< toute la carrière
};

struct LiquidationRafpOut {
    std::span<StatutLiquidation> statut;
    std::span<Date> date_ouverture_droits;  ///< âge légal de droit commun, ou admission si elle est plus tardive
    std::span<Taux> majoration;             ///< selon l'âge à la date d'effet ; 1 au plus bas
    std::span<Cents> rente_mensuelle;       ///< 0 si la prestation est un capital, ou sans droit ouvert
    std::span<Cents> capital;               ///< versé une fois ; 0 si la prestation est une rente
};

/// Rentes servies une année donnée.
struct ServiceRafpIn {
    std::span<const PersonId> person;
    std::span<const CentiPoints> points;
    std::span<const Taux> majoration;
};

struct ServiceRafpOut {
    std::span<Cents> rente_mensuelle;
};

// --- Régime général : réversion ------------------------------------------------

/// À qui se rapporte un mariage du défunt.
enum class AyantDroit : std::uint8_t { Beneficiaire, Autre };

/// Mariages de chaque défunt du lot, au format CSR comme CarriereRg : ceux dont le
/// conjoint ou l'ex-conjoint est vivant à la date de calcul, avec ou sans demande de
/// sa part. Au moins un est celui du bénéficiaire (sinon AssertionFailed) ; ligne vide :
/// InvalidInput.
struct MariagesRg {
    std::span<const std::uint32_t> offsets;
    std::span<const Date> debut;
    std::span<const Date> fin;  ///< divorce, ou décès de l'assuré
    std::span<const AyantDroit> ayant_droit;
};

// --- Fonction publique : réversion (J4, tâche 9) ---------------------------------------
//
// Une ligne par (bénéficiaire, défunt). Ni âge, ni ressources. L'appelant écarte qui vit en
// couple, et fixe les ayants droit.

/// Situation du fonctionnaire à son décès (L. 39, b CPCMR).
enum class PositionAuDeces : std::uint8_t { Radie, EnActivite };

/// Condition de mariage de la réversion publique (L. 39), une ligne par mariage.
struct ConditionMariageFpIn {
    std::span<const PersonId> person;  ///< le conjoint ou l'ex-conjoint
    std::span<const Date> debut;
    std::span<const Date> fin;  ///< divorce, ou décès du fonctionnaire
    std::span<const Jours> jours_services;  ///< du mariage à la cessation de l'activité
    std::span<const NombreEnfants> enfants_communs;
    std::span<const PositionAuDeces> position;
};
struct ConditionMariageFpOut {
    std::span<DroitPensionFp> droit;
};

/// Pension de réversion du SRE ou de la CNRACL (L. 38, L. 43) : montants mensuels.
struct ReversionFpIn {
    std::span<const PersonId> person;
    std::span<const Cents> pension_defunt;     ///< sans majoration, minimum garanti compris
    std::span<const Cents> majoration_defunt;  ///< pour enfants
    std::span<const std::optional<Cents>> traitement;  ///< absent : sans limite (SRE)
    std::span<const Upbringing> enfants;  ///< de la majoration : élevés ou non par le bénéficiaire
    MariagesRg mariages;
};
struct ReversionFpOut {
    std::span<Cents> pension;
    std::span<Cents> majoration;
};

/// Réversion de la RAFP (décret n° 2004-569, art. 10 ; arrêté du 26/11/2004, art. 4 et 6).
/// `majoration` : celle de la rente du défunt ; absente s'il est mort sans prestation, qui est
/// alors liquidée à son âge au décès, ou à l'âge légal s'il ne l'avait pas atteint.
struct ReversionRafpIn {
    std::span<const PersonId> person;
    std::span<const Date> naissance;  ///< du bénéficiaire : barème de conversion en capital
    std::span<const Date> date_effet;
    std::span<const Date> naissance_defunt;
    std::span<const Date> deces;
    std::span<const CentiPoints> points;  ///< du défunt, > 0
    std::span<const std::optional<Taux>> majoration;
    MariagesRg mariages;
};
/// `rente_mensuelle` ou `capital` est nul.
struct ReversionRafpOut {
    std::span<CentiPoints> points;  ///< reversés
    std::span<Taux> majoration;
    std::span<Cents> rente_mensuelle;
    std::span<Cents> capital;
};

/// Ressources retenues sur une période (R. 353-1 CSS), hors réversions de base et hors
/// majorations de 10 % : celles du bénéficiaire, ou de son ménage.
struct RessourcesRg {
    /// Revenus d'activité du bénéficiaire perçus à compter du 1er du mois qui suit ses
    /// 55 ans (debut_abattement_activite, adaptation_rg.hpp).
    std::span<const Cents> activite_abattable;
    std::span<const Cents> autres;
};

enum class SituationFamiliale : std::uint8_t { Seul, EnMenage };

enum class DroitsPersonnels : std::uint8_t {
    EnAttente,  ///< des pensions de droit propre restent à demander
    Demandes,   ///< toutes demandées, ou aucun droit propre
};

/// Révision de la réversion à la date de calcul (R. 353-1-1 CSS).
enum class EtatReversion : std::uint8_t {
    Revisable,
    DefinitiveEntiere,
    DefinitiveReduite,  ///< `montant_reduit` est le montant réduit, revalorisé
};

/// Une ligne par (bénéficiaire, défunt) et par date de calcul : la date d'effet, ou une
/// date de révision. Montants mensuels du défunt : sorties de liquidation_rg,
/// revalorisées jusqu'à la date de calcul.
struct ReversionRgIn {
    std::span<const PersonId> person;  ///< le bénéficiaire
    // Défunt.
    std::span<const Date> naissance_defunt;
    std::span<const Date> deces;
    std::span<const Trimestres> duree_assurance_defunt;
    std::span<const Cents> pension_base;
    std::span<const Cents> pension_base_taux_plein;
    std::span<const Cents> montant_surcote;
    /// Reversion ou, pour les droits acquis en cumul intégral, ReversionNouvelle : ni minimum, ni
    /// majoration (L. 161-22-1-1 CSS).
    std::span<const PensionKind> nature;
    MariagesRg mariages;
    // Bénéficiaire.
    std::span<const Date> naissance;
    std::span<const Date> date_effet;   ///< de la réversion ; 1er jour d'un mois
    std::span<const Date> date_calcul;  ///< 1er jour d'un mois, au plus tôt la date d'effet
    std::span<const SituationFamiliale> situation;
    RessourcesRg ressources_trimestre;  ///< trois mois précédant la date de calcul
    RessourcesRg ressources_annee;      ///< douze mois ; lues seulement à la date d'effet
    /// Autres réversions dues au titre du même défunt : leur montant_avant_ressources.
    std::span<const Cents> autres_reversions;
    std::span<const DroitsPersonnels> droits_personnels;
    std::span<const std::optional<Date>> derniere_pension_personnelle;  ///< date d'effet
    std::span<const NombreEnfants> nombre_enfants_eus;
    std::span<const EtatReversion> etat;
    std::span<const Cents> montant_reduit;  ///< lu si DefinitiveReduite
    // Majoration de 11,1 % : trois mois précédant la date de calcul.
    std::span<const Cents> pensions_trimestre;  ///< majorations de 10 % comprises, sans cette réversion
    std::span<const Cents> reversions_majorables_trimestre;  ///< parmi elles, autres réversions
};

/// Résultats de droit, pas des erreurs. Au-delà du plafond, la demande est rejetée à la
/// date d'effet ; à une date de révision, le service est suspendu.
enum class StatutReversion : std::uint8_t { Entiere, Reduite, EffetTropTot, RessourcesTropElevees };

struct ReversionRgOut {
    std::span<StatutReversion> statut;
    std::span<Date> date_effet_au_plus_tot;  ///< décès et âge seulement
    std::span<Cents> plafond_ressources;     ///< annuel, selon la situation familiale
    std::span<Cents> maximum_annuel;         ///< hors surcote, avant partage
    // Montants mensuels, 0 si l'effet est trop tôt.
    std::span<Cents> montant_avant_ressources;  ///< part, minimum compris, avant maximum
    std::span<Cents> montant_apres_ressources;  ///< avant maximum ; 0 si ressources trop élevées
    std::span<Cents> montant;                   ///< après maximum, sans majoration
    std::span<Cents> majoration_enfants;        ///< 10 %
    std::span<Cents> majoration_reversion;      ///< 11,1 %
    std::span<Cents> pension_mensuelle;         ///< somme des trois précédents
    /// Date à partir de laquelle la réversion n'est plus révisable ; absente tant que
    /// des droits propres restent à demander.
    std::span<std::optional<Date>> date_definitive;
};

// --- Régime général : service (revalorisation au 1er janvier) ------------------

struct ServiceRgIn {
    std::span<const PersonId> person;
    std::span<const Cents> pension_mensuelle;  ///< montant avant la revalorisation
    std::span<const Date> date_effet;          ///< date d'effet de la pension
    /// Facultative (vide : nulle) : pension totale mensuelle du titulaire en décembre, tous régimes,
    /// réversions comprises. Elle ne sert qu'à la revalorisation de janvier 2020.
    std::span<const Cents> pension_totale{};
    /// Facultative (vide : régime général).
    std::span<const SerieRevalorisation> serie{};
};

struct ServiceRgOut {
    std::span<Cents> pension_mensuelle;  ///< montant revalorisé (inchangé si non concerné)
};

// --- Réformes ----------------------------------------------------------------

/// Condition de ressources de la réversion (L. 353-1 CSS).
enum class PlafondRessources : std::uint8_t { Applique, Supprime };

/// Leviers de réforme paramétrique du régime général (SPEC.md § 7.5). Absent, un
/// levier laisse la valeur du droit en vigueur ; présent, il la remplace. Les décalages de
/// l'âge d'ouverture et de la durée requise modifient L. 161-17-2 et L. 161-17-3 CSS,
/// auxquels renvoie le code des pensions : ils valent aussi pour les fonctionnaires.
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
    /// Pensions que vise ce décalage : effet à compter de cette date. Absente : toutes.
    std::optional<Date> decalage_duree_effet_a_partir_du;
    std::optional<std::chrono::months> age_annulation_decote;          ///< remplace 67 ans
    std::optional<Taux> taux_plein;                                    ///< 50 %
    std::optional<Taux> coefficient_minoration_par_trimestre;          ///< 1,25 %, plus avant la génération 1953 (R. 351-27)
    std::optional<Taux> taux_surcote_par_trimestre;                    ///< 1,25 % (L. 351-1-2), trimestres depuis 2009
    std::optional<std::chrono::months> age_ouverture_surcote_parentale;  ///< 63 ans (L. 351-1-2-1)
    std::optional<std::chrono::months> anticipation_surcote_parentale;   ///< 12 mois
    std::optional<Taux> taux_maximum_pension;                          ///< 50 % du PASS (arrêté du 9/10/1986)
    std::optional<NombreEnfants> nombre_enfants_majoration_pension;    ///< 3 (L. 351-12)
    std::optional<Taux> taux_majoration_enfants;                       ///< 10 % (R. 351-30)
    std::optional<std::chrono::years> nombre_annees_sam;               ///< 25 ans, moins avant la génération 1948 (R. 173-3-2)
    /// Années retranchées aux précédentes, effet à compter du 1er septembre 2026.
    std::optional<std::chrono::years> reduction_annees_sam_un_enfant;          ///< 1 (24 ans)
    std::optional<std::chrono::years> reduction_annees_sam_plusieurs_enfants;  ///< 2 (23 ans)

    // Réversion. Ces leviers ne visent que les réversions prenant effet à compter de
    // `reversion_effet_a_partir_du` (absente : toutes).
    std::optional<Date> reversion_effet_a_partir_du;
    std::optional<PlafondRessources> plafond_ressources_reversion;  ///< appliqué
    std::optional<Taux> taux_reversion;                             ///< 54 % (D. 353-1)
    std::optional<std::chrono::months> age_reversion;               ///< 55 ans (D. 353-3)
    std::optional<std::chrono::hours> heures_smic_plafond_reversion;  ///< 2 080 h (D. 353-1-1)
    std::optional<Taux> coefficient_menage_reversion;                 ///< 160 % (D. 353-1-1)
    std::optional<Taux> abattement_activite_reversion;                ///< 30 % (R. 353-1)
    std::optional<Taux> taux_majoration_reversion;                    ///< 11,1 % (D. 353-4)

    // Minimum contributif. Ces leviers ne visent que les pensions prenant effet à
    // compter de `minimum_effet_a_partir_du` (absente : toutes).
    std::optional<Date> minimum_effet_a_partir_du;
    std::optional<Taux> coefficient_minimum_simple;   ///< multiplie le montant simple (1)
    std::optional<Taux> coefficient_minimum_majore;   ///< multiplie le montant majoré (1)
    std::optional<Trimestres> seuil_minimum_majore;   ///< 120 trimestres cotisés (D. 351-2-2)
    std::optional<Taux> coefficient_plafond_minimum;  ///< multiplie le plafond des pensions (1)

    // Service.
    std::optional<Taux> sous_indexation;  ///< points retranchés au coefficient de revalorisation (0)

    friend bool operator==(const ReformeRg&, const ReformeRg&) = default;
};

/// Leviers de réforme de l'Agirc-Arrco (J3, tâche 6). Ils agissent ensemble à partir
/// d'une date d'effet, un 1er janvier ; sans date, aucun n'agit.
struct ReformeAgircArrco {
    std::optional<Date> effet_a_partir_du;
    // Points acquis à partir de cette date.
    std::optional<Taux> taux_tranche_1;            ///< 6,20 % (ANI, art. 35)
    std::optional<Taux> taux_tranche_2;            ///< 17 %
    std::optional<Taux> coefficient_valeur_achat;  ///< multiplie la valeur d'achat (1)
    // Montants servis à partir de cette date, pensions en cours comprises.
    std::optional<Taux> coefficient_valeur_service;  ///< multiplie la valeur de service (1)
    std::optional<Taux> sous_indexation;  ///< points retranchés chaque année à l'évolution de la valeur (0)

    /// Les leviers agissent l'année `annee`.
    [[nodiscard]] bool active(Year annee) const noexcept {
        return effet_a_partir_du &&
               Date{std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}}} >= *effet_a_partir_du;
    }

    friend bool operator==(const ReformeAgircArrco&, const ReformeAgircArrco&) = default;
};

/// Leviers propres à la pension publique (J4, tâche 11). Ceux de l'âge légal et de la durée
/// requise, communs aux régimes de base, sont dans ReformeRg.
struct ReformeFp {
    /// Pensions prenant effet à compter de cette date ; sans date, toutes.
    std::optional<Date> effet_a_partir_du;
    /// Le traitement de référence devient la moyenne de ces meilleures années, au lieu du
    /// dernier traitement (L. 15 CPCMR).
    std::optional<std::chrono::years> annees_traitement_reference;

    /// La réforme du traitement de référence vise une pension prenant effet à la date `effet`.
    [[nodiscard]] bool traitement_moyen(Date effet) const noexcept {
        return annees_traitement_reference.value_or(std::chrono::years{0}) >= std::chrono::years{1} &&
               (!effet_a_partir_du || effet >= *effet_a_partir_du);
    }

    friend bool operator==(const ReformeFp&, const ReformeFp&) = default;
};

/// Âge à partir duquel le modèle examine le droit à l'ASPA d'un foyer. Une borne du modèle,
/// pas une règle de droit : l'âge légal (65 ans) est dans la législation, et le levier `age`
/// d'une réforme ne peut pas descendre sous cette borne (scenario/load.cpp).
inline constexpr std::chrono::years kAgeExamenAspa{60};

/// Leviers de réforme de l'ASPA (J3, tâche 9). Ils agissent ensemble à partir d'une date
/// d'effet, sur toutes les allocations, même déjà servies ; sans date, sur toutes les dates.
struct ReformeAspa {
    std::optional<Date> effet_a_partir_du;
    std::optional<Taux> coefficient_montant_seul;    ///< multiplie le montant et le plafond (1)
    std::optional<Taux> coefficient_montant_couple;  ///< idem, pour un couple (1)
    std::optional<std::chrono::months> age;          ///< 65 ans (R. 815-1)
    /// Titulaire d'une retraite anticipée pour carrière longue : 62 ans (R. 815-1).
    std::optional<std::chrono::months> age_carriere_longue;

    friend bool operator==(const ReformeAspa&, const ReformeAspa&) = default;
};

/// Leviers de réforme du cumul d'un emploi et d'une retraite (J4 bis, tâche 6). Les trois
/// derniers visent les nouvelles règles, donc les assurés dont la première pension de base prend
/// effet à compter de `date_application`. Les âges suivent les leviers de ReformeRg.
struct ReformeCumul {
    /// Remplace le 1er janvier 2027. Une date lointaine laisse à tous les anciennes règles.
    std::optional<Date> date_application;
    std::optional<Taux> coefficient_seuil;     ///< multiplie le seuil annuel (1)
    std::optional<Taux> part_avant_age_legal;  ///< du revenu (100 %)
    std::optional<Taux> part_apres_age_legal;  ///< du revenu au-delà du seuil (50 %)

    friend bool operator==(const ReformeCumul&, const ReformeCumul&) = default;
};

/// Réversion Agirc-Arrco (J3, tâche 8) : une ligne par (bénéficiaire, défunt). Une date
/// d'effet trop précoce, ou un remariage antérieur, est une erreur DroitNonOuvert.
struct ReversionAgircArrcoIn {
    std::span<const PersonId> person;  ///< bénéficiaire
    std::span<const Date> date_naissance;
    std::span<const Date> date_deces;
    std::span<const Date> date_effet;
    // Droits du défunt. Coefficient d'anticipation : 1 s'il est mort sans pension.
    std::span<const CentiPoints> points;
    std::span<const Taux> coefficient_anticipation;
    std::span<const CentiPoints> points_majoration;
    std::span<const Trimestres> duree_assurance;
    /// Ayants droit : vivants et non remariés à la première réversion liquidée.
    MariagesRg mariages;
    std::span<const std::optional<Date>> date_remariage;  ///< du bénéficiaire
};
struct ReversionAgircArrcoOut {
    std::span<CentiPoints> points;             ///< reversés, sans majoration
    std::span<CentiPoints> points_majoration;
    std::span<std::optional<Date>> date_extinction;  ///< premier jour non dû, après un remariage
};

// --- ASPA (Aspa ; J3, tâche 9) ---------------------------------------------------
//
// Allocation de solidarité aux personnes âgées (L. 815-1 et suivants CSS). Une ligne par
// foyer : une personne seule ou un couple, marié ou non. Les ressources sont celles du
// foyer entier. L'ordre des deux membres est indifférent.

struct AspaIn {
    std::span<const PersonId> person;  ///< un membre du foyer
    std::span<const Date> date_calcul;  ///< un 1er du mois
    std::span<const Date> date_naissance;
    std::span<const std::optional<Date>> date_naissance_partenaire;  ///< absente : personne seule
    /// Effet de la retraite anticipée pour carrière longue de chacun, s'il en a une.
    std::span<const std::optional<Date>> effet_carriere_longue;
    std::span<const std::optional<Date>> effet_carriere_longue_partenaire;
    std::span<const Cents> pensions;           ///< mensuelles, réversions et majorations comprises
    std::span<const Cents> revenus_activite;   ///< de douze mois, avant abattement
    std::span<const Cents> autres_ressources;  ///< de douze mois, sans abattement
    /// Chacun demande l'allocation (1) ou non (0). Hors de la loi : voir non_recours_aspa.hpp.
    std::span<const std::uint8_t> demande;
    std::span<const std::uint8_t> demande_partenaire;
    /// Facultatives (vides : personne) : effet de la pension de vieillesse d'un inapte ou d'un ex-invalide, qui ouvre
    /// l'allocation avant l'âge commun (effet_inaptitude, aspa.hpp).
    std::span<const std::optional<Date>> effet_inaptitude{};
    std::span<const std::optional<Date>> effet_inaptitude_partenaire{};
};

struct AspaOut {
    std::span<Cents> allocation;             ///< mensuelle, de `person` ; nulle sans droit
    std::span<Cents> allocation_partenaire;  ///< mensuelle ; nulle sans partenaire ou sans droit
};

// --- Cumul d'un emploi et d'une retraite (Cumul ; J4 bis, tâche 6) ----------------------
//
// L. 161-22 CSS, L. 85 CPCMR et article 89 de l'accord Agirc-Arrco. Une ligne par personne et
// par année civile. Tous les montants sont ceux de l'année, en euros courants.

/// Pensions de droit propre d'une personne, au plus une de chaque.
enum class PensionPropre : std::uint8_t { Publique, RegimeGeneral, AgircArrco, Rafp };
inline constexpr std::size_t kPensionsPropres = 4;

/// Une valeur par pension propre.
template <class T>
struct ParPension {
    std::array<T, kPensionsPropres> valeurs{};

    [[nodiscard]] constexpr T& operator[](PensionPropre p) noexcept { return valeurs[static_cast<std::size_t>(p)]; }
    [[nodiscard]] constexpr const T& operator[](PensionPropre p) const noexcept {
        return valeurs[static_cast<std::size_t>(p)];
    }
    friend bool operator==(const ParPension&, const ParPension&) = default;
};

enum class EtatPension : std::uint8_t {
    SansDroit,
    NonDemandee,  ///< droit ouvert ou à venir, pension pas encore prise
    Prise,
};

struct PensionsCumul {
    std::span<const EtatPension> etat;
    std::span<const Date> effet;          ///< lue si Prise
    std::span<const Cents> montant;       ///< mensuel, majorations comprises, avant réduction
};

/// Emplois commencés après la retraite, en CSR : ceux de la ligne i sont dans
/// [offsets[i], offsets[i + 1]).
struct EmploisCumul {
    std::span<const std::uint32_t> offsets;
    std::span<const Date> debut;
    std::span<const std::optional<Date>> fin;  ///< premier jour non travaillé ; absente : en cours
};

/// Salaires bruts de ces emplois, de janvier à décembre.
using RevenusMensuels = std::array<Cents, 12>;

struct CumulIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const std::optional<Date>> date_deces;
    ParPension<PensionsCumul> pensions;  ///< au moins une pension de base prise
    EmploisCumul emplois;
    std::span<const RevenusMensuels> revenus;
    // Anciennes règles.
    /// Durée requise moins durée d'assurance, à l'effet de la première pension de base ; 0 si
    /// elle est atteinte.
    std::span<const Trimestres> trimestres_manquants;
    std::span<const Cents> dernier_salaire;  ///< mensuel brut avant la retraite, à temps complet
    std::span<const Coefficient> coefficient_dernier_salaire;  ///< sa revalorisation jusqu'à l'année
    /// Effet de la retraite progressive de l'assuré, s'il en a eu une : elle peut lui garder les
    /// anciennes règles, et ne sert à rien d'autre.
    std::span<const std::optional<Date>> effet_retraite_progressive;
};

struct CumulOut {
    std::span<RegleCumul> regle;
    /// À compter de cette date, plus rien n'est réduit ; absente tant qu'une pension reste à
    /// demander, sous les anciennes règles.
    std::span<std::optional<Date>> date_cumul_integral;
    // Sommes de l'année qui ne sont pas versées.
    ParPension<std::span<Cents>> reductions;
    ParPension<std::span<Cents>> suspensions;     ///< nulles pour les complémentaires
    std::span<MoisCivils> mois_suspendus;         ///< où une pension de base due n'est pas servie
};

// --- Nouvelle pension d'un retraité en cumul intégral (NouvellePensionRg ; J4 bis, tâche 7) ---
//
// L. 161-22-1-1 CSS : au régime général, à partir des seules années travaillées en cumul
// intégral. Une ligne par pension. Les points Agirc-Arrco de la même période n'ont besoin
// d'aucune règle de plus (acquisition_agirc_arrco, service_agirc_arrco).

/// Années travaillées en cumul intégral, en CSR : celles de la ligne i sont dans
/// [offsets[i], offsets[i + 1]).
struct CarriereCumul {
    std::span<const std::uint32_t> offsets;
    std::span<const Year> annee;                    ///< au plus tard celle de l'effet
    std::span<const Cents> salaire_porte_au_compte;
    std::span<const Trimestres> trimestres;         ///< cotisés, quatre au plus
    std::span<const Jours> jours;                   ///< trentièmes de mois : 360 pour une année
};

struct NouvellePensionRgIn {
    std::span<const PersonId> person;
    std::span<const Date> date_naissance;
    std::span<const Date> date_effet;                  ///< 1er jour d'un mois
    std::span<const std::optional<Date>> date_deces;   ///< assuré mort sans l'avoir demandée
    CarriereCumul carriere;
    /// Première pension du régime général, et les trimestres de son compte l'année où elle prend effet.
    std::span<const std::optional<Date>> effet_premiere_pension;
    std::span<const Trimestres> trimestres_premiere_pension;
};

struct NouvellePensionRgOut {
    std::span<Trimestres> trimestres;     ///< retenus
    std::span<Cents> salaire_annuel_moyen;
    std::span<Cents> pension_mensuelle;
};

/// Backend de la législation. Chaque appel traite un lot ; une erreur sur une
/// ligne n'interrompt ni le lot ni le processus.
///
/// Les appels peuvent être simultanés (lots_rg.hpp les envoie par tranches
/// depuis les threads OpenMP), sur des tranches disjointes : un backend doit le
/// supporter, quitte à les sérialiser (CatalaBackend, verrou du runtime).
///
/// service_agirc_arrco(annee, …) donne les montants servis pendant l'année `annee`, pour
/// les pensions en cours comme pour celles qui prennent effet cette année-là.
///
/// coefficient_temporaire(…) donne le coefficient de solidarité ou majorant d'une pension Agirc-Arrco et
/// le jour où il cesse.
///
/// service_rafp(annee, …) donne les rentes servies pendant l'année `annee`, à la valeur du
/// point de son 1er janvier.
///
/// cumul(annee, …) donne ce qui n'est pas versé pendant l'année `annee`.
///
/// service_rg(annee, …) revalorise au 1er janvier de `annee` les pensions qui ont
/// pris effet avant cette date ; les autres sont recopiées.
template <class B>
concept LegislationBackend =
    requires(const B& b, Year annee, const AcquisitionRgIn& acq_in, const AcquisitionRgOut& acq_out,
             const AcquisitionAgircArrcoIn& aa_in, const AcquisitionAgircArrcoOut& aa_out,
             const AcquisitionFpIn& fp_in, const AcquisitionFpOut& fp_out,
             const DroitPensionFpIn& dfp_in, const DroitPensionFpOut& dfp_out,
             const RetablissementRgIn& ret_in, const RetablissementRgOut& ret_out,
             const EnfantsFpIn& efp_in, const EnfantsFpOut& efp_out,
             const LiquidationAgircArrcoIn& laa_in, const LiquidationAgircArrcoOut& laa_out,
             const ServiceAgircArrcoIn& saa_in, const ServiceAgircArrcoOut& saa_out,
             const CoefficientTemporaireIn& ct_in, const CoefficientTemporaireOut& ct_out,
             const MinimumRgIn& min_in, const MinimumRgOut& min_out, const MajorationExceptionnelleIn& maj_in,
             std::span<Cents> maj_out, const EnfantsRgIn& enf_in,
             const EnfantsRgOut& enf_out, const DebutActiviteIn& deb_in, const DebutActiviteOut& deb_out, const ReversionAgircArrcoIn& raa_in,
             const ReversionAgircArrcoOut& raa_out, const AspaIn& aspa_in, const AspaOut& aspa_out,
             const CumulIn& cum_in, const CumulOut& cum_out,
             const NouvellePensionRgIn& nouv_in, const NouvellePensionRgOut& nouv_out,
             const FractionProgressiveIn& frac_in, const FractionProgressiveOut& frac_out,
             const LiquidationFpIn& lfp_in, const LiquidationFpOut& lfp_out, const LiquidationRgIn& liq_in,
             const LiquidationRgOut& liq_out, const AcquisitionRafpIn& arafp_in, const AcquisitionRafpOut& arafp_out,
             const LiquidationRafpIn& lrafp_in, const LiquidationRafpOut& lrafp_out,
             const ServiceRafpIn& srafp_in, const ServiceRafpOut& srafp_out,
             const ConditionMariageFpIn& cm_in, const ConditionMariageFpOut& cm_out,
             const ReversionFpIn& rfp_in, const ReversionFpOut& rfp_out,
             const ReversionRafpIn& rrafp_in, const ReversionRafpOut& rrafp_out, const ReversionRgIn& rev_in, const ReversionRgOut& rev_out,
             const ServiceRgIn& srv_in, const ServiceRgOut& srv_out) {
        { b.acquisition_rg(annee, acq_in, acq_out) } -> std::same_as<BatchResult>;
        { b.acquisition_agirc_arrco(annee, aa_in, aa_out) } -> std::same_as<BatchResult>;
        { b.acquisition_fp(annee, fp_in, fp_out) } -> std::same_as<BatchResult>;
        { b.droit_pension_fp(dfp_in, dfp_out) } -> std::same_as<BatchResult>;
        { b.retablissement_rg(ret_in, ret_out) } -> std::same_as<BatchResult>;
        { b.enfants_fp(efp_in, efp_out) } -> std::same_as<BatchResult>;
        { b.liquidation_fp(lfp_in, lfp_out) } -> std::same_as<BatchResult>;
        { b.acquisition_rafp(annee, arafp_in, arafp_out) } -> std::same_as<BatchResult>;
        { b.liquidation_rafp(lrafp_in, lrafp_out) } -> std::same_as<BatchResult>;
        { b.service_rafp(annee, srafp_in, srafp_out) } -> std::same_as<BatchResult>;
        { b.condition_mariage_fp(cm_in, cm_out) } -> std::same_as<BatchResult>;
        { b.reversion_fp(rfp_in, rfp_out) } -> std::same_as<BatchResult>;
        { b.reversion_rafp(rrafp_in, rrafp_out) } -> std::same_as<BatchResult>;
        { b.liquidation_agirc_arrco(laa_in, laa_out) } -> std::same_as<BatchResult>;
        { b.service_agirc_arrco(annee, saa_in, saa_out) } -> std::same_as<BatchResult>;
        { b.coefficient_temporaire(ct_in, ct_out) } -> std::same_as<BatchResult>;
        { b.minimum_rg(min_in, min_out) } -> std::same_as<BatchResult>;
        { b.majoration_exceptionnelle_rg(maj_in, maj_out) } -> std::same_as<BatchResult>;
        { b.reversion_agirc_arrco(raa_in, raa_out) } -> std::same_as<BatchResult>;
        { b.aspa(aspa_in, aspa_out) } -> std::same_as<BatchResult>;
        { b.cumul(annee, cum_in, cum_out) } -> std::same_as<BatchResult>;
        { b.nouvelle_pension_rg(nouv_in, nouv_out) } -> std::same_as<BatchResult>;
        { b.fraction_progressive(frac_in, frac_out) } -> std::same_as<BatchResult>;
        { b.enfants_rg(enf_in, enf_out) } -> std::same_as<BatchResult>;
        { b.debut_activite(deb_in, deb_out) } -> std::same_as<BatchResult>;
        { b.liquidation_rg(liq_in, liq_out) } -> std::same_as<BatchResult>;
        { b.reversion_rg(rev_in, rev_out) } -> std::same_as<BatchResult>;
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
          acquisition_aa_{[](const void* b, Year a, const AcquisitionAgircArrcoIn& in,
                             const AcquisitionAgircArrcoOut& out) {
              return static_cast<const B*>(b)->acquisition_agirc_arrco(a, in, out);
          }},
          acquisition_fp_{[](const void* b, Year a, const AcquisitionFpIn& in, const AcquisitionFpOut& out) {
              return static_cast<const B*>(b)->acquisition_fp(a, in, out);
          }},
          droit_fp_{[](const void* b, const DroitPensionFpIn& in, const DroitPensionFpOut& out) {
              return static_cast<const B*>(b)->droit_pension_fp(in, out);
          }},
          retablissement_{[](const void* b, const RetablissementRgIn& in, const RetablissementRgOut& out) {
              return static_cast<const B*>(b)->retablissement_rg(in, out);
          }},
          enfants_fp_{[](const void* b, const EnfantsFpIn& in, const EnfantsFpOut& out) {
              return static_cast<const B*>(b)->enfants_fp(in, out);
          }},
          liquidation_fp_{[](const void* b, const LiquidationFpIn& in, const LiquidationFpOut& out) {
              return static_cast<const B*>(b)->liquidation_fp(in, out);
          }},
          acquisition_rafp_{[](const void* b, Year a, const AcquisitionRafpIn& in, const AcquisitionRafpOut& out) {
              return static_cast<const B*>(b)->acquisition_rafp(a, in, out);
          }},
          liquidation_rafp_{[](const void* b, const LiquidationRafpIn& in, const LiquidationRafpOut& out) {
              return static_cast<const B*>(b)->liquidation_rafp(in, out);
          }},
          service_rafp_{[](const void* b, Year a, const ServiceRafpIn& in, const ServiceRafpOut& out) {
              return static_cast<const B*>(b)->service_rafp(a, in, out);
          }},
          condition_mariage_fp_{[](const void* b, const ConditionMariageFpIn& in, const ConditionMariageFpOut& out) {
              return static_cast<const B*>(b)->condition_mariage_fp(in, out);
          }},
          reversion_fp_{[](const void* b, const ReversionFpIn& in, const ReversionFpOut& out) {
              return static_cast<const B*>(b)->reversion_fp(in, out);
          }},
          reversion_rafp_{[](const void* b, const ReversionRafpIn& in, const ReversionRafpOut& out) {
              return static_cast<const B*>(b)->reversion_rafp(in, out);
          }},
          liquidation_aa_{[](const void* b, const LiquidationAgircArrcoIn& in, const LiquidationAgircArrcoOut& out) {
              return static_cast<const B*>(b)->liquidation_agirc_arrco(in, out);
          }},
          service_aa_{[](const void* b, Year a, const ServiceAgircArrcoIn& in, const ServiceAgircArrcoOut& out) {
              return static_cast<const B*>(b)->service_agirc_arrco(a, in, out);
          }},
          coefficient_temporaire_{
              [](const void* b, const CoefficientTemporaireIn& in, const CoefficientTemporaireOut& out) {
                  return static_cast<const B*>(b)->coefficient_temporaire(in, out);
              }},
          minimum_{[](const void* b, const MinimumRgIn& in, const MinimumRgOut& out) {
              return static_cast<const B*>(b)->minimum_rg(in, out);
          }},
          majoration_exceptionnelle_{[](const void* b, const MajorationExceptionnelleIn& in, std::span<Cents> out) {
              return static_cast<const B*>(b)->majoration_exceptionnelle_rg(in, out);
          }},
          reversion_aa_{[](const void* b, const ReversionAgircArrcoIn& in, const ReversionAgircArrcoOut& out) {
              return static_cast<const B*>(b)->reversion_agirc_arrco(in, out);
          }},
          aspa_{[](const void* b, const AspaIn& in, const AspaOut& out) {
              return static_cast<const B*>(b)->aspa(in, out);
          }},
          cumul_{[](const void* b, Year a, const CumulIn& in, const CumulOut& out) {
              return static_cast<const B*>(b)->cumul(a, in, out);
          }},
          nouvelle_{[](const void* b, const NouvellePensionRgIn& in, const NouvellePensionRgOut& out) {
              return static_cast<const B*>(b)->nouvelle_pension_rg(in, out);
          }},
          fraction_{[](const void* b, const FractionProgressiveIn& in, const FractionProgressiveOut& out) {
              return static_cast<const B*>(b)->fraction_progressive(in, out);
          }},
          enfants_{[](const void* b, const EnfantsRgIn& in, const EnfantsRgOut& out) {
              return static_cast<const B*>(b)->enfants_rg(in, out);
          }},
          debut_activite_{[](const void* b, const DebutActiviteIn& in, const DebutActiviteOut& out) {
              return static_cast<const B*>(b)->debut_activite(in, out);
          }},
          liquidation_{[](const void* b, const LiquidationRgIn& in, const LiquidationRgOut& out) {
              return static_cast<const B*>(b)->liquidation_rg(in, out);
          }},
          reversion_{[](const void* b, const ReversionRgIn& in, const ReversionRgOut& out) {
              return static_cast<const B*>(b)->reversion_rg(in, out);
          }},
          service_{[](const void* b, Year a, const ServiceRgIn& in, const ServiceRgOut& out) {
              return static_cast<const B*>(b)->service_rg(a, in, out);
          }} {}

    [[nodiscard]] BatchResult acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                             const AcquisitionRgOut& out) const {
        return acquisition_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult acquisition_agirc_arrco(Year annee, const AcquisitionAgircArrcoIn& in,
                                                      const AcquisitionAgircArrcoOut& out) const {
        return acquisition_aa_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult acquisition_fp(Year annee, const AcquisitionFpIn& in, const AcquisitionFpOut& out) const {
        return acquisition_fp_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult droit_pension_fp(const DroitPensionFpIn& in, const DroitPensionFpOut& out) const {
        return droit_fp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult retablissement_rg(const RetablissementRgIn& in, const RetablissementRgOut& out) const {
        return retablissement_(backend_, in, out);
    }
    [[nodiscard]] BatchResult enfants_fp(const EnfantsFpIn& in, const EnfantsFpOut& out) const {
        return enfants_fp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult liquidation_fp(const LiquidationFpIn& in, const LiquidationFpOut& out) const {
        return liquidation_fp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult acquisition_rafp(Year annee, const AcquisitionRafpIn& in,
                                               const AcquisitionRafpOut& out) const {
        return acquisition_rafp_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult liquidation_rafp(const LiquidationRafpIn& in, const LiquidationRafpOut& out) const {
        return liquidation_rafp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult service_rafp(Year annee, const ServiceRafpIn& in, const ServiceRafpOut& out) const {
        return service_rafp_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult condition_mariage_fp(const ConditionMariageFpIn& in,
                                                   const ConditionMariageFpOut& out) const {
        return condition_mariage_fp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult reversion_fp(const ReversionFpIn& in, const ReversionFpOut& out) const {
        return reversion_fp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult reversion_rafp(const ReversionRafpIn& in, const ReversionRafpOut& out) const {
        return reversion_rafp_(backend_, in, out);
    }
    [[nodiscard]] BatchResult liquidation_agirc_arrco(const LiquidationAgircArrcoIn& in,
                                                      const LiquidationAgircArrcoOut& out) const {
        return liquidation_aa_(backend_, in, out);
    }
    [[nodiscard]] BatchResult service_agirc_arrco(Year annee, const ServiceAgircArrcoIn& in,
                                                  const ServiceAgircArrcoOut& out) const {
        return service_aa_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult coefficient_temporaire(const CoefficientTemporaireIn& in,
                                                     const CoefficientTemporaireOut& out) const {
        return coefficient_temporaire_(backend_, in, out);
    }
    [[nodiscard]] BatchResult minimum_rg(const MinimumRgIn& in, const MinimumRgOut& out) const {
        return minimum_(backend_, in, out);
    }
    [[nodiscard]] BatchResult majoration_exceptionnelle_rg(const MajorationExceptionnelleIn& in,
                                                           std::span<Cents> majoration) const {
        return majoration_exceptionnelle_(backend_, in, majoration);
    }
    [[nodiscard]] BatchResult reversion_agirc_arrco(const ReversionAgircArrcoIn& in,
                                                    const ReversionAgircArrcoOut& out) const {
        return reversion_aa_(backend_, in, out);
    }
    [[nodiscard]] BatchResult aspa(const AspaIn& in, const AspaOut& out) const { return aspa_(backend_, in, out); }
    [[nodiscard]] BatchResult cumul(Year annee, const CumulIn& in, const CumulOut& out) const {
        return cumul_(backend_, annee, in, out);
    }
    [[nodiscard]] BatchResult nouvelle_pension_rg(const NouvellePensionRgIn& in,
                                                  const NouvellePensionRgOut& out) const {
        return nouvelle_(backend_, in, out);
    }
    [[nodiscard]] BatchResult fraction_progressive(const FractionProgressiveIn& in,
                                                   const FractionProgressiveOut& out) const {
        return fraction_(backend_, in, out);
    }
    [[nodiscard]] BatchResult enfants_rg(const EnfantsRgIn& in, const EnfantsRgOut& out) const {
        return enfants_(backend_, in, out);
    }
    [[nodiscard]] BatchResult debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const {
        return debut_activite_(backend_, in, out);
    }
    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
        return liquidation_(backend_, in, out);
    }
    [[nodiscard]] BatchResult reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const {
        return reversion_(backend_, in, out);
    }
    [[nodiscard]] BatchResult service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
        return service_(backend_, annee, in, out);
    }

private:
    const void* backend_;
    BatchResult (*acquisition_)(const void*, Year, const AcquisitionRgIn&, const AcquisitionRgOut&);
    BatchResult (*acquisition_aa_)(const void*, Year, const AcquisitionAgircArrcoIn&, const AcquisitionAgircArrcoOut&);
    BatchResult (*acquisition_fp_)(const void*, Year, const AcquisitionFpIn&, const AcquisitionFpOut&);
    BatchResult (*droit_fp_)(const void*, const DroitPensionFpIn&, const DroitPensionFpOut&);
    BatchResult (*retablissement_)(const void*, const RetablissementRgIn&, const RetablissementRgOut&);
    BatchResult (*enfants_fp_)(const void*, const EnfantsFpIn&, const EnfantsFpOut&);
    BatchResult (*liquidation_fp_)(const void*, const LiquidationFpIn&, const LiquidationFpOut&);
    BatchResult (*acquisition_rafp_)(const void*, Year, const AcquisitionRafpIn&, const AcquisitionRafpOut&);
    BatchResult (*liquidation_rafp_)(const void*, const LiquidationRafpIn&, const LiquidationRafpOut&);
    BatchResult (*service_rafp_)(const void*, Year, const ServiceRafpIn&, const ServiceRafpOut&);
    BatchResult (*condition_mariage_fp_)(const void*, const ConditionMariageFpIn&, const ConditionMariageFpOut&);
    BatchResult (*reversion_fp_)(const void*, const ReversionFpIn&, const ReversionFpOut&);
    BatchResult (*reversion_rafp_)(const void*, const ReversionRafpIn&, const ReversionRafpOut&);
    BatchResult (*liquidation_aa_)(const void*, const LiquidationAgircArrcoIn&, const LiquidationAgircArrcoOut&);
    BatchResult (*service_aa_)(const void*, Year, const ServiceAgircArrcoIn&, const ServiceAgircArrcoOut&);
    BatchResult (*coefficient_temporaire_)(const void*, const CoefficientTemporaireIn&,
                                           const CoefficientTemporaireOut&);
    BatchResult (*minimum_)(const void*, const MinimumRgIn&, const MinimumRgOut&);
    BatchResult (*majoration_exceptionnelle_)(const void*, const MajorationExceptionnelleIn&, std::span<Cents>);
    BatchResult (*reversion_aa_)(const void*, const ReversionAgircArrcoIn&, const ReversionAgircArrcoOut&);
    BatchResult (*aspa_)(const void*, const AspaIn&, const AspaOut&);
    BatchResult (*cumul_)(const void*, Year, const CumulIn&, const CumulOut&);
    BatchResult (*nouvelle_)(const void*, const NouvellePensionRgIn&, const NouvellePensionRgOut&);
    BatchResult (*fraction_)(const void*, const FractionProgressiveIn&, const FractionProgressiveOut&);
    BatchResult (*enfants_)(const void*, const EnfantsRgIn&, const EnfantsRgOut&);
    BatchResult (*debut_activite_)(const void*, const DebutActiviteIn&, const DebutActiviteOut&);
    BatchResult (*liquidation_)(const void*, const LiquidationRgIn&, const LiquidationRgOut&);
    BatchResult (*reversion_)(const void*, const ReversionRgIn&, const ReversionRgOut&);
    BatchResult (*service_)(const void*, Year, const ServiceRgIn&, const ServiceRgOut&);
};

static_assert(LegislationBackend<LegislationBackendRef>);

}  // namespace microsim::legislation
