#pragma once

// Séries annuelles du régime général et de l'Agirc-Arrco, données et non droit (plan tâche 8, § 3) :
// PASS, SMIC horaire au 1er janvier, coefficients de revalorisation des salaires,
// minimum de la réversion et plafond de sa majoration (J2, tâche 8), valeur d'achat du
// point (J3, tâche 5), valeur de service et plafond de la majoration pour enfants
// (J3, tâche 6), minimum contributif et son plafond (J3, tâche 7), ASPA
// (J3, tâche 9), âges et durée requise des fonctionnaires (J4, tâche 6), RAFP (J4, tâche 7).
// Chargées depuis legislation/baremes/*.csv, chaque ligne citant sa source.
// Une valeur absente n'est jamais extrapolée : l'adaptateur renvoie MissingBareme.

#include "microsim/legislation/baremes_cumul.hpp"
#include "microsim/legislation/baremes_progressive.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace microsim::legislation {

struct ValeursAnnuellesRg {
    Year annee;
    Cents plafond_annuel;            ///< PASS de l'année
    Cents smic_horaire_1er_janvier;  ///< SMIC horaire en vigueur au 1er janvier
};

/// Coefficients applicables aux pensions dont la date d'effet est dans
/// [effet_debut, effet_fin], pour les salaires des années
/// [premiere_annee, premiere_annee + coefficients.size()).
struct TableCoefficientsRg {
    Date effet_debut;
    Date effet_fin;
    Year premiere_annee;
    std::vector<Coefficient> coefficients;
};

/// Coefficient de revalorisation des pensions en cours de service au 1er janvier
/// de `annee` (L. 161-23-1 et L. 161-25 CSS), en millièmes.
struct RevalorisationPensionsRg {
    Year annee;
    Coefficient coefficient;
};

/// Montant en vigueur à compter de `effet`, jusqu'à la ligne suivante de la série.
struct MontantDateRg {
    Date effet;
    Cents montant;

    friend bool operator==(const MontantDateRg&, const MontantDateRg&) = default;
};

/// Montant en vigueur à la date `d` ; absent avant la première ligne. `serie` : dates
/// strictement croissantes.
[[nodiscard]] std::optional<Cents> montant_en_vigueur(std::span<const MontantDateRg> serie, Date d) noexcept;

/// Montants annuels du minimum contributif, pour la durée maximale (D. 351-2-1 CSS),
/// en vigueur à compter de `effet`, jusqu'à la ligne suivante.
struct MinimumContributifDate {
    Date effet;
    Cents simple;
    Cents majore;  ///< à partir de 120 trimestres cotisés

    friend bool operator==(const MinimumContributifDate&, const MinimumContributifDate&) = default;
};

/// Montants en vigueur à la date `d` ; absents avant la première ligne.
[[nodiscard]] std::optional<MinimumContributifDate> minimum_en_vigueur(std::span<const MinimumContributifDate> serie,
                                                                       Date d) noexcept;

/// Montants annuels maximaux de l'ASPA, égaux à ses plafonds de ressources (L. 815-4 et
/// L. 815-9 CSS), en vigueur à compter de `effet`, jusqu'à la ligne suivante.
struct AspaDatee {
    Date effet;
    Cents seul;
    Cents couple;  ///< pour les deux allocataires ensemble

    friend bool operator==(const AspaDatee&, const AspaDatee&) = default;
};

/// Montants en vigueur à la date `d` ; absents avant la première ligne.
[[nodiscard]] std::optional<AspaDatee> aspa_en_vigueur(std::span<const AspaDatee> serie, Date d) noexcept;

/// Valeur d'un point en vigueur à compter de `effet`, jusqu'à la ligne suivante.
struct ValeurPointDatee {
    Date effet;
    ValeurPoint valeur;

    friend bool operator==(const ValeurPointDatee&, const ValeurPointDatee&) = default;
};

/// Valeur en vigueur à la date `d` ; absente avant la première ligne. `serie` : dates
/// strictement croissantes.
[[nodiscard]] std::optional<ValeurPoint> valeur_point_en_vigueur(std::span<const ValeurPointDatee> serie,
                                                                 Date d) noexcept;

/// Catégorie de l'emploi public. Les super-actifs et les militaires sont hors champ.
enum class CategorieFp : std::uint8_t { Sedentaire, Active };

/// Paramètres d'une génération. L'âge de surcote est celui à partir duquel un trimestre peut
/// ouvrir droit à la majoration (L. 14, III CPCMR) ; pour un actif, c'est l'âge d'ouverture
/// augmenté de cinq ans (décret n° 2023-435, art. 13, II, D).
struct ParametresFp {
    std::chrono::months age_ouverture;
    Trimestres duree_requise;
    std::chrono::months age_annulation_decote;
    std::chrono::months age_surcote;

    friend bool operator==(const ParametresFp&, const ParametresFp&) = default;
};

/// Paramètres des pensions prenant effet à compter de `effet_debut`, pour les agents nés à
/// partir de `ne_a_partir_du`, jusqu'à la ligne suivante de la même catégorie.
struct LigneParametresFp {
    CategorieFp categorie;
    Date effet_debut;
    Date ne_a_partir_du;
    ParametresFp parametres;
};

/// Paramètres d'un agent. Avant la première rédaction du barème, la première s'applique : les
/// générations qui pouvaient alors partir y gardent leur barème antérieur. Une génération
/// antérieure à la première ligne de la catégorie reçoit cette ligne (EAD-011). Absents si la
/// catégorie n'a aucune ligne.
[[nodiscard]] std::optional<ParametresFp> parametres_fp(std::span<const LigneParametresFp> lignes,
                                                        CategorieFp categorie, Date naissance, Date effet) noexcept;

/// Valeurs du point de la RAFP en vigueur à compter de `effet`, jusqu'à la ligne suivante.
struct ValeursRafpDatees {
    Date effet;
    ValeurPointRafp acquisition;  ///< prix d'un point (décret n° 2004-569, art. 5)
    ValeurPointRafp service;      ///< rente annuelle d'un point (art. 8)

    friend bool operator==(const ValeursRafpDatees&, const ValeursRafpDatees&) = default;
};

/// Coefficient publié pour un âge entier.
struct CoefficientAge {
    std::chrono::years age;
    Coefficient coefficient;
};

/// Barèmes de la retraite additionnelle de la fonction publique (J4, tâche 7).
struct BaremesRafp {
    std::vector<ValeursRafpDatees> valeurs;        ///< dates d'effet strictement croissantes
    std::vector<CoefficientAge> majoration;        ///< de la rente, par âge
    std::vector<CoefficientAge> capital;           ///< conversion de la rente du titulaire
    std::vector<CoefficientAge> capital_conjoint;  ///< conversion d'une réversion
};

/// Valeurs en vigueur à la date `d` ; absentes avant la première ligne.
[[nodiscard]] std::optional<ValeursRafpDatees> valeurs_rafp_en_vigueur(std::span<const ValeursRafpDatees> serie,
                                                                       Date d) noexcept;

/// Coefficient d'une des trois tables à l'âge `age`, en mois révolus : interpolé entre les deux
/// âges publiés qui l'encadrent, puis arrondi au centième le plus proche, comme l'ERAFP. Le
/// premier et le dernier âge publiés valent aussi au-dessous et au-dessus. `table` non vide.
[[nodiscard]] Coefficient coefficient_rafp(std::span<const CoefficientAge> table, std::chrono::months age) noexcept;

/// Mois révolus de la naissance à `d`, l'âge que ces tables attendent.
[[nodiscard]] std::chrono::months age_en_mois(Date naissance, Date d) noexcept;

/// Départ anticipé ouvert par un début d'activité.
struct RegleCarriereLongue {
    std::chrono::months age;         ///< âge abaissé
    Trimestres trimestres_en_plus;  ///< à ajouter à la durée requise ; la durée cotisée doit atteindre le total

    friend bool operator==(const RegleCarriereLongue&, const RegleCarriereLongue&) = default;
};

/// Règle des pensions prenant effet à compter de `effet_debut`, pour les assurés nés à partir de
/// `ne_a_partir_du`, jusqu'à la ligne suivante de la même rédaction et du même début.
struct LigneCarriereLongue {
    Date effet_debut;
    DebutAvant debut;
    Date ne_a_partir_du;
    RegleCarriereLongue regle;
};

/// Règle propre à un début d'activité ; absente si la rédaction en vigueur à `effet` ne prévoit
/// rien pour ce début ou cette génération. L'âge peut dépasser l'âge légal de la génération
/// (voie « 21 ans ») : l'appelant garde le plus petit des deux. Un assuré essaie toutes les
/// conditions qu'il remplit, et pas seulement la plus stricte : avant le 01/09/2023, un début
/// avant 16 ans demande huit trimestres de plus qu'un début avant 20 ans.
[[nodiscard]] std::optional<RegleCarriereLongue> regle_carriere_longue(std::span<const LigneCarriereLongue> lignes,
                                                                       DebutAvant debut, Date naissance,
                                                                       Date effet) noexcept;

/// Durée requise d'une pension prenant effet avant le 01/09/2023 (L. 161-17-3 CSS, rédaction de
/// 2014), pour les assurés nés à partir de `ne_a_partir_du`, jusqu'à la ligne suivante.
struct DureeRequise {
    Date ne_a_partir_du;
    Trimestres duree;
};

/// Durée de la génération ; absente avant la première ligne (EAD-011).
[[nodiscard]] std::optional<Trimestres> duree_requise_avant_2023(std::span<const DureeRequise> lignes,
                                                                 Date naissance) noexcept;

struct BaremesRg {
    std::vector<ValeursAnnuellesRg> annuel;      ///< années strictement croissantes
    std::vector<TableCoefficientsRg> coefficients;  ///< périodes d'effet disjointes
    std::vector<RevalorisationPensionsRg> revalorisation_pensions;  ///< années strictement croissantes
    std::vector<MontantDateRg> reversion_minimum;  ///< annuel, défunt de 60 trimestres ou plus (D. 353-1)
    std::vector<MontantDateRg> reversion_plafond_majoration;  ///< trimestriel, majoration de 11,1 % (D. 353-4)
    std::vector<ValeurPointDatee> agirc_arrco_valeur_achat;  ///< prix d'un point (ANI du 17/11/2017, art. 28)
    std::vector<ValeurPointDatee> agirc_arrco_valeur_service;  ///< pension annuelle d'un point (ANI, art. 92)
    std::vector<MontantDateRg> agirc_arrco_plafond_majoration;  ///< annuel, majoration pour enfants (ANI, art. 94)
    std::vector<MinimumContributifDate> minimum_contributif;  ///< annuel (L. 351-10)
    std::vector<MontantDateRg> minimum_contributif_plafond;   ///< mensuel (L. 173-2, D. 173-21-4)
    std::vector<AspaDatee> aspa;                              ///< annuel (D. 815-1, D. 815-2)
    /// Fonction publique : âges et durée requise, par catégorie, rédaction, puis génération
    /// croissantes (J4, tâche 6). Droit en vigueur, constant en projection.
    std::vector<LigneParametresFp> fonction_publique;
    BaremesRafp rafp;
    /// Minimum garanti de la fonction publique, annuel, pour quarante ans de services (L. 17
    /// CPCMR). Rien avant le 1er avril 2013 : une liquidation antérieure manque de barème.
    std::vector<MontantDateRg> minimum_garanti;
    /// Carrières longues (J4 bis), chargées à part, depuis params/
    /// (brancher_carrieres_longues, baremes_transitions.hpp). Vides sinon.
    std::vector<LigneCarriereLongue> carriere_longue{};  ///< par rédaction, début, puis naissance croissants
    std::vector<DureeRequise> duree_avant_2023{};        ///< naissances strictement croissantes
    /// Cumul d'un emploi et d'une retraite (J4 bis, tâche 6), chargé à part lui aussi
    /// (charger_cumul). Absent, la réduction d'une pension échoue avec MissingBareme.
    std::optional<ParametresCumul> cumul{};
    std::vector<MontantDateRg> cumul_seuil{};  ///< seuil annuel au 1er janvier ; rien avant 2027
    /// Retraite progressive (charger_progressive). Absents, une liquidation provisoire échoue avec
    /// MissingBareme.
    std::optional<ParametresRetraiteProgressive> progressive{};

    [[nodiscard]] const ValeursAnnuellesRg* valeurs(Year annee) const noexcept;
    [[nodiscard]] const TableCoefficientsRg* table(Date date_effet) const noexcept;
    [[nodiscard]] std::optional<Coefficient> revalorisation(Year annee) const noexcept;
};

/// Coefficient de l'année de salaire `annee`, absent hors de la table.
[[nodiscard]] std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept;

struct BaremeLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

/// Année des valeurs publiées du minimum contributif dont part sa projection : la
/// première qui suit sa dernière réforme (docs/sources-J3.md, § 6).
inline constexpr Year kReferenceMinimumContributif{2024};

/// Année de la valeur publiée la plus récente dont part une projection.
inline constexpr Year kDerniereReferenceBaremes{2026};

/// Barèmes de simulation construits à partir des hypothèses macro (EAD-015),
/// pour les années [premiere, derniere] :
///   - PASS(y) et SMIC(y) = valeurs publiées de l'année de base × I_w(y), au centime ;
///   - pour chaque année d'effet E de ]premiere, derniere], une table de
///     coefficients des salaires des années [premiere, E − 1] : produit des
///     revalorisations annuelles des années y + 1 à E, c'est-à-dire
///     I_p(E − 1) / I_p(y − 1), en millièmes ;
///   - revalorisation des pensions au 1er janvier de chaque année de
///     ]premiere + 1, derniere] : I_p(t − 1) / I_p(t − 2), en millièmes ;
///   - minimum de la réversion et plafond de sa majoration : valeur publiée au
///     1er janvier de l'année de base, puis revalorisée chaque 1er janvier comme les
///     pensions, tronquée au centime (docs/sources-J2.md, § 5) ;
///   - valeur d'achat du point Agirc-Arrco au 1er janvier t : valeur publiée de l'année
///     de base × I_w(t − 1), au dix-millième ; à partir de 2038, sa croissance est celle
///     du salaire moyen moins 0,86 point (convention du COR, docs/sources-J3.md, § 6) ;
///   - valeur de service du point : la dernière valeur publiée, au 1er novembre 2026,
///     suit les prix avant cette date et la convention du COR ensuite (salaire moyen
///     moins 1,16 point, 0,86 à partir de 2038). La valeur du 1er novembre t − 1
///     s'applique au 1er janvier t (EAD-032). Le plafond de la majoration pour enfants
///     garde son rapport à cette valeur (ANI, art. 94).
///   - minimum contributif, simple et majoré, et plafond des pensions : valeurs
///     publiées au 1er janvier 2024, après le relèvement de 2023, × I_w(t) / I_w(2024),
///     au centime. Le plafond change chaque 1er janvier, comme le SMIC du modèle.
///   - ASPA, seul et couple : valeurs publiées au 1er janvier de l'année de base, dernier
///     relèvement exceptionnel, × I_p(t − 1), au centime (L. 816-2).
///   - fonction publique, âges et durée requise : barème publié, inchangé
///     (docs/sources-J4.md, § 7) ;
///   - RAFP, valeurs d'acquisition et de service au 1er janvier t : dernière valeur publiée,
///     celle de 2026, × I_p(t − 1) / I_p(2025), au cent-millième (docs/sources-J4.md, § 7).
///     Les coefficients de majoration et de conversion, publiés, sont inchangés ;
///   - minimum garanti de la fonction publique au 1er janvier t : valeur publiée au 1er janvier
///     2026, seule lue, × I_p(t − 1) / I_p(2025), au centime (L. 17 et L. 16 CPCMR). Les valeurs
///     de 2013 à 2025, calculées, ne servent pas ; celles d'avant 2013 manquent (EAD-015).
///   - cumul d'un emploi et d'une retraite : paramètres inchangés ; seuil annuel, celui de 2027,
///     × I_w(t) / I_w(2027) (projeter_seuil_cumul, baremes_transitions.hpp) ;
///   - retraite progressive : paramètres inchangés.
/// Jusqu'à l'année de base, tout est en euros de l'année de base constants.
/// Les indices doivent couvrir [premiere − 1, derniere] et aller au moins jusqu'à
/// kDerniereReferenceBaremes, dont partent la valeur de service, celles
/// de la RAFP et le minimum garanti. Erreur si l'année de base
/// est absente des valeurs publiées (PASS et SMIC, séries de la réversion, point).
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> baremes_depuis_hypotheses(
    const BaremesRg& publies, const macro::IndicesMacro& indices, Year premiere, Year derniere);

/// Charge pass_smic.csv, coefficients_salaires.csv, reversion_minimum.csv,
/// reversion_plafond_majoration.csv, minimum_contributif{,_plafond}.csv, aspa.csv,
/// agirc_arrco_{valeur_achat,valeur_service,plafond_majoration}.csv, fp_ages_durees.csv,
/// rafp_{valeurs_point,coefficients}.csv et minimum_garanti.csv depuis `dossier`.
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier);

}  // namespace microsim::legislation
