#pragma once

// Séries annuelles du régime général et de l'Agirc-Arrco, données et non droit (plan tâche 8, § 3) :
// PASS, SMIC horaire au 1er janvier, coefficients de revalorisation des salaires,
// minimum de la réversion et plafond de sa majoration (J2, tâche 8), valeur d'achat du
// point (J3, tâche 5), valeur de service et plafond de la majoration pour enfants
// (J3, tâche 6), minimum contributif et son plafond (J3, tâche 7), ASPA
// (J3, tâche 9), âges et durée requise des fonctionnaires (J4, tâche 6), RAFP (J4, tâche 7).
// Chargées depuis legislation/baremes/*.csv, chaque ligne citant sa source. Séries historiques
// des salaires et des pensions du régime général : J5, tâche 2 (docs/sources-J5.md, § 1 et 2).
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
    Cents smic_horaire_1er_janvier;  ///< SMIC horaire en vigueur au 1er janvier ; nul s'il n'existe pas (avant 1951)
    /// Salaire validant un trimestre (R. 351-9), publié jusqu'en 2013 ; ensuite absent : il se
    /// calcule sur le SMIC, avec un levier de réforme.
    std::optional<Cents> salaire_validant_un_trimestre{};
    /// Assiette mensuelle de l'AVPF (R. 381-3 CSS) ; nulle : aucune, avant 1972.
    Cents assiette_avpf_mensuelle{0};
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

/// Revalorisation des pensions en cours, ou des salaires portés au compte, à la date `effet`
/// (L. 161-23-1, L. 161-25 et L. 351-11 CSS). Coefficient en cent-millièmes : 101 000 = +1 %.
struct RevalorisationDatee {
    Date effet;
    Taux coefficient;

    friend bool operator==(const RevalorisationDatee&, const RevalorisationDatee&) = default;
};

/// Revalorisation du 1er janvier 2020 d'une pension de base, quand la pension totale de son titulaire
/// dépassait `au_dela_de` par mois en décembre 2019 (loi n° 2019-1446, article 81).
struct RevalorisationReduite {
    Cents au_dela_de;
    Taux coefficient;
};

/// Seule année où la revalorisation dépend de la pension totale.
inline constexpr Year kRevalorisationSelonTotal{2020};

/// Revalorisations d'une année de service : celles qui suivent le 1er janvier précédent, jusqu'au
/// 1er janvier compris. Le moteur ne revalorise qu'à cette date ; il y applique donc aussi celles
/// qui ont eu lieu en cours d'année (avril 2009, juillet 2022...).
class RevalorisationAnnuelle {
public:
    /// `reduites` : seuils croissants. Elles remplacent alors l'unique revalorisation de la période.
    RevalorisationAnnuelle(std::span<const RevalorisationDatee> periode, Date precedent,
                           std::span<const RevalorisationReduite> reduites = {}) noexcept
        : periode_{periode}, reduites_{reduites}, precedent_{precedent}, entiere_{produit(precedent)} {}

    /// Coefficient d'une pension : produit des revalorisations postérieures à sa date d'effet,
    /// arrondi au cent-millième. 1 s'il n'y en a pas.
    [[nodiscard]] Taux pour(Date effet) const noexcept { return effet <= precedent_ ? entiere_ : produit(effet); }
    /// De même, selon la pension totale mensuelle de son titulaire.
    [[nodiscard]] Taux pour(Date effet, Cents pension_totale) const noexcept;

private:
    [[nodiscard]] Taux produit(Date apres) const noexcept;

    std::span<const RevalorisationDatee> periode_;
    std::span<const RevalorisationReduite> reduites_;
    Date precedent_;
    Taux entiere_;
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

/// Seuils annuels de revenu fiscal de référence de la CSG sur les pensions (L. 136-8 CSS), en vigueur à
/// compter de `effet`, jusqu'à la ligne suivante. Première part de quotient familial, puis chaque demi-part.
struct SeuilsCsgRetraite {
    Date effet;
    Cents exoneration;
    Cents exoneration_demi_part;
    Cents taux_reduit;
    Cents taux_reduit_demi_part;

    friend bool operator==(const SeuilsCsgRetraite&, const SeuilsCsgRetraite&) = default;
};

[[nodiscard]] std::optional<SeuilsCsgRetraite> seuils_csg_en_vigueur(std::span<const SeuilsCsgRetraite> serie,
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
    Taux minoration;  ///< par trimestre de décote (loi n° 2003-775, art. 66, III)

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

/// Paramètres d'un agent : ceux de la rédaction en vigueur à la date d'effet. Une génération antérieure
/// à la première ligne de cette rédaction garde ceux de la rédaction précédente. Absents sans aucune
/// ligne pour cette catégorie, cette date et cette génération.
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
    std::chrono::months age;         ///< âge abaissé ; zéro : la voie n'existe plus pour cette génération
    Trimestres trimestres_en_plus;  ///< à ajouter à la durée requise ; la durée cotisée doit atteindre le total
    Trimestres trimestres_valides_en_plus{0};  ///< de même pour la durée validée, avant novembre 2012

    friend bool operator==(const RegleCarriereLongue&, const RegleCarriereLongue&) = default;
};

/// Règle des pensions prenant effet à compter de `effet_debut`, pour les assurés nés à partir de
/// `ne_a_partir_du`, jusqu'à la ligne suivante de la même voie. Voie : une rédaction, un début
/// d'activité et des trimestres en plus.
struct LigneCarriereLongue {
    Date effet_debut;
    DebutAvant debut;
    Date ne_a_partir_du;
    RegleCarriereLongue regle;

    [[nodiscard]] bool meme_voie(const LigneCarriereLongue& l) const noexcept {
        return effet_debut == l.effet_debut && debut == l.debut &&
               regle.trimestres_en_plus == l.regle.trimestres_en_plus &&
               regle.trimestres_valides_en_plus == l.regle.trimestres_valides_en_plus;
    }
};

/// Lignes de la rédaction en vigueur à `effet` ; vide avant la première.
[[nodiscard]] std::span<const LigneCarriereLongue> redaction_carriere_longue(
    std::span<const LigneCarriereLongue> lignes, Date effet) noexcept;

/// Appelle f(début, règle) pour chaque voie de la rédaction en vigueur à `effet` et de la génération.
/// L'âge peut dépasser l'âge légal (voie « 21 ans ») : l'appelant garde le plus petit des deux. Un
/// assuré essaie toutes les voies que son début lui ouvre : la plus précoce demande plus de trimestres.
template <class F>
void pour_chaque_voie(std::span<const LigneCarriereLongue> lignes, Date naissance, Date effet, F&& f) {
    const std::span<const LigneCarriereLongue> r = redaction_carriere_longue(lignes, effet);
    for (std::size_t k = 0; k < r.size(); ++k) {
        const bool derniere =
            k + 1 == r.size() || !r[k].meme_voie(r[k + 1]) || r[k + 1].ne_a_partir_du > naissance;
        if (r[k].ne_a_partir_du <= naissance && derniere && r[k].regle.age > std::chrono::months{0}) {
            f(r[k].debut, r[k].regle);
        }
    }
}

/// Durée requise d'une pension prenant effet avant le 01/09/2023 (L. 161-17-3 CSS, rédaction de
/// 2014), pour les assurés nés à partir de `ne_a_partir_du`, jusqu'à la ligne suivante.
struct DureeRequise {
    Date ne_a_partir_du;
    Trimestres duree;
};

/// Durée de la génération ; absente avant la première ligne : le barème de chaque régime la porte.
[[nodiscard]] std::optional<Trimestres> duree_requise_avant_2023(std::span<const DureeRequise> lignes,
                                                                 Date naissance) noexcept;

struct BaremesRg {
    std::vector<ValeursAnnuellesRg> annuel;      ///< années strictement croissantes
    std::vector<TableCoefficientsRg> coefficients;  ///< périodes d'effet disjointes
    std::vector<RevalorisationDatee> revalorisation_pensions;  ///< dates strictement croissantes
    std::vector<MontantDateRg> reversion_minimum;  ///< annuel, défunt de 60 trimestres ou plus (D. 353-1)
    std::vector<MontantDateRg> reversion_plafond_majoration;  ///< trimestriel, majoration de 11,1 % (D. 353-4)
    /// Prix d'un point (ANI du 17/11/2017, art. 28) ; avant 2019, salaire de référence de l'Arrco.
    std::vector<ValeurPointDatee> agirc_arrco_valeur_achat;
    /// Pension annuelle d'un point (ANI, art. 92) ; avant 2019, celle d'un point Arrco.
    std::vector<ValeurPointDatee> agirc_arrco_valeur_service;
    std::vector<MontantDateRg> agirc_arrco_plafond_majoration;  ///< annuel, majoration pour enfants (ANI, art. 94)
    std::vector<MinimumContributifDate> minimum_contributif;  ///< annuel (L. 351-10)
    std::vector<MontantDateRg> minimum_contributif_plafond;   ///< mensuel (L. 173-2, D. 173-21-4)
    std::vector<AspaDatee> aspa;                              ///< annuel (D. 815-1, D. 815-2)
    /// Fonction publique : âges et durée requise, par catégorie, rédaction, puis génération
    /// croissantes (J4, tâche 6). Droit en vigueur, constant en projection.
    std::vector<LigneParametresFp> fonction_publique;
    BaremesRafp rafp;
    /// Minimum garanti de la fonction publique, annuel, pour quarante ans de services (L. 17
    /// CPCMR). Rien avant septembre 1951 : une liquidation antérieure manque de barème.
    std::vector<MontantDateRg> minimum_garanti;
    /// Carrières longues (J4 bis), chargées à part, depuis params/
    /// (brancher_carrieres_longues, baremes_transitions.hpp). Vides sinon.
    std::vector<LigneCarriereLongue> carriere_longue{};  ///< par rédaction, début, puis naissance croissants
    std::vector<DureeRequise> duree_avant_2023{};        ///< naissances strictement croissantes
    /// Cumul d'un emploi et d'une retraite (J4 bis, tâche 6), chargé à part lui aussi
    /// (charger_cumul). Absent, la réduction d'une pension échoue avec MissingBareme.
    std::optional<ParametresCumul> cumul{};
    std::vector<MontantDateRg> cumul_seuil{};  ///< seuil annuel au 1er janvier ; rien avant 2027
    /// Salaires portés au compte, dates strictement croissantes : la suite des tables de coefficients.
    std::vector<RevalorisationDatee> revalorisation_salaires{};
    /// Seuils croissants (kRevalorisationSelonTotal). Vide sans barèmes publiés de cette année-là.
    std::vector<RevalorisationReduite> revalorisation_2020{};
    /// Pensions de la fonction publique, dates strictement croissantes. Depuis 2005, comme au régime général.
    std::vector<RevalorisationDatee> revalorisation_pensions_publiques{};
    /// Agirc : salaire de référence et valeur de service de son point. Rien après 2018 ; vides, un droit
    /// d'avant 2019 échoue avec MissingBareme.
    std::vector<ValeurPointDatee> agirc_valeur_achat{};
    std::vector<ValeurPointDatee> agirc_valeur_service{};
    /// CSG sur les pensions, pour le coefficient de solidarité. Rien ne s'en sert pour un effet postérieur à
    /// novembre 2023 : la série n'est jamais prolongée. Vide, une solidarité à calculer échoue avec MissingBareme.
    std::vector<SeuilsCsgRetraite> csg_retraite{};
    /// Montant mensuel de la majoration exceptionnelle de septembre 2023. Vide sans barèmes publiés de
    /// cette année-là : aucune majoration.
    std::vector<MontantDateRg> majoration_exceptionnelle{};
    /// Retraite progressive (charger_progressive). Absents, une liquidation provisoire échoue avec
    /// MissingBareme.
    std::optional<ParametresRetraiteProgressive> progressive{};

    [[nodiscard]] const ValeursAnnuellesRg* valeurs(Year annee) const noexcept;
    [[nodiscard]] const TableCoefficientsRg* table(Date date_effet) const noexcept;
    /// Revalorisations appliquées au 1er janvier de `annee` ; absentes hors des années couvertes
    /// par la série, de sa première à sa dernière date.
    [[nodiscard]] std::optional<RevalorisationAnnuelle> revalorisation(
        Year annee, SerieRevalorisation serie = SerieRevalorisation::RegimeGeneral) const noexcept;
};

/// Coefficient de l'année de salaire `annee`, absent hors de la table.
[[nodiscard]] inline std::optional<Coefficient> coefficient(const TableCoefficientsRg& table, Year annee) noexcept {
    const int k = static_cast<int>(annee) - static_cast<int>(table.premiere_annee);
    if (k < 0 || static_cast<std::size_t>(k) >= table.coefficients.size()) {
        return std::nullopt;
    }
    return table.coefficients[static_cast<std::size_t>(k)];
}

/// Tables qui suivent `derniere`, une par période sans revalorisation, jusqu'à `fin` comprise.
/// À chaque revalorisation, tous les coefficients sont multipliés par le sien et tronqués au
/// millième : ceux des salaires des années antérieures, et de l'année même si elle a lieu en cours
/// d'année. Les salaires plus récents ont le coefficient 1. Cette règle redonne toutes les tables publiées par la CNAV depuis 1994, pour les
/// salaires depuis 1947 (docs/sources-J5.md, § 2). `revalorisations` : dates croissantes ; seules
/// comptent celles qui suivent `derniere.effet_debut`. `derniere` est prolongée ou raccourcie
/// jusqu'à la veille de la première.
[[nodiscard]] std::vector<TableCoefficientsRg> tables_suivantes(TableCoefficientsRg& derniere,
                                                                std::span<const RevalorisationDatee> revalorisations,
                                                                Date fin);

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

/// Barèmes de simulation des années [premiere, derniere] (EAD-015). Deux constructions, selon les
/// indices.
///
/// Indices observés (macro::IndicesMacro::derniere_observee) : les séries publiées servent telles
/// quelles, à leurs dates, jusqu'en 2026 (kDerniereReferenceBaremes).
///   Ensuite, au 1er janvier t :
///   - PASS et SMIC horaire : valeur de 2026 × I_w(t) / I_w(2026), au centime ;
///   - revalorisation des pensions et des salaires : I_p(t − 1) / I_p(t − 2), au millième ; tables
///     de coefficients par troncature (tables_suivantes) ;
///   - minimum de la réversion et plafond de sa majoration : même revalorisation, tronquée au
///     centime (docs/sources-J2.md, § 5) ;
///   - minimum contributif et plafond des pensions : valeur du 1er janvier 2026 × I_w(t) / I_w(2026) ;
///     le plafond ne redescend pas sous sa dernière valeur publiée ;
///   - ASPA, minimum garanti, valeurs du point RAFP : valeur du 1er janvier 2026 × I_p(t − 1) / I_p(2025) ;
///   - valeur d'achat du point Agirc-Arrco : valeur de 2026, puis salaire moyen de l'année précédente ;
///     valeur de service et plafond de la majoration pour enfants : valeur du 1er novembre 2026 au
///     1er janvier 2027, puis convention du COR (docs/sources-J3.md, § 6 ; EAD-032) ;
///   - cumul d'un emploi et d'une retraite : seuil annuel de 2027 × I_w(t) / I_w(2027).
///   Avant la première valeur publiée d'une série, sa première valeur est ramenée à l'année t, par
///   I_w (PASS, SMIC, plafond des pensions, valeur d'achat du point) ou par I_p de l'année
///   précédente (les autres). Les revalorisations et les tables ne commencent qu'en 1949 ; avant,
///   coefficient 1, sans effet : aucun salaire antérieur à 1948 n'entre dans une pension. Pour les
///   salaires d'avant la première année d'une table, le coefficient est celui de cette année ;
///   aucun n'entre dans le salaire annuel moyen (années postérieures à 1947).
///
/// Sans observation (hypothèses synthétiques des tests et des bancs) : tout est en euros de l'année
/// de base constants jusqu'à elle, puis suit les indices, sans autre valeur publiée que celle dont
/// part chaque série :
///   - PASS et SMIC : année de base × I_w(t) ;
///   - coefficients des salaires de l'année y pour un effet l'année E : I_p(E − 1) / I_p(y − 1), au
///     millième ; revalorisation des pensions : I_p(t − 1) / I_p(t − 2), au millième ;
///   - réversion et ASPA : année de base, puis prix ; valeur d'achat du point : année de base, puis
///     I_w(t − 1) ; minimum contributif et son plafond : 2024, puis I_w ; valeur de service, RAFP et
///     minimum garanti : 2026, puis mêmes règles que ci-dessus.
///
/// Dans les deux cas : barème des fonctionnaires, coefficients d'âge de la RAFP, paramètres du
/// cumul et de la retraite progressive inchangés. Les indices doivent couvrir
/// [premiere − 1, derniere] et kDerniereReferenceBaremes. Erreur si une valeur de départ manque.
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> baremes_depuis_hypotheses(
    const BaremesRg& publies, const macro::IndicesMacro& indices, Year premiere, Year derniere);

/// Charge pass_smic.csv, coefficients_salaires.csv, revalorisations{,_fp}.csv, reversion_minimum.csv,
/// reversion_plafond_majoration.csv, minimum_contributif{,_plafond}.csv, aspa.csv,
/// agirc_arrco_{valeur_achat,valeur_service,plafond_majoration}.csv, fp_ages_durees.csv,
/// rafp_{valeurs_point,coefficients}.csv et minimum_garanti.csv depuis `dossier`. Les tables de
/// coefficients absentes entre deux tables publiées sont calculées (tables_suivantes).
[[nodiscard]] std::expected<BaremesRg, BaremeLoadError> charger_baremes_rg(const std::filesystem::path& dossier);

}  // namespace microsim::legislation
