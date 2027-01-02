#pragma once

// Schéma des tables de population (SPEC.md § 4.1).
//
// Règles :
//   - une étiquette de table par table, qui déclare son type d'identifiant ;
//   - une étiquette de colonne par colonne, rangée dans l'espace de noms de sa table ;
//   - les identifiants sont égaux à l'indice de ligne et ne sont jamais réutilisés :
//     pas de suppression, les ajouts se font en fin de table ;
//   - une colonne dont le type est un Id est une référence vers la table de cet Id.
//     validate() en contrôle l'intégrité (garde-fou de complétude dans validate.cpp).
//   - ajouter une colonne, c'est l'ajouter ici ET ajouter ses invariants à validate().
//   - WriteOnce marque les colonnes fixées à l'ajout de la ligne : clés de
//     regroupement et attributs qui définissent la ligne. Un module ne peut pas
//     les écrire (engine/schedule.hpp) ; un GroupIndex n'est donc invalidé que
//     par un ajout de lignes, jamais par une écriture.
//
// Tables en ajout seul et chronologiques par personne : Episodes, DroitsRg (et, par
// construction, Unions et Filiations, qui n'ont pas d'invariant d'ordre). L'accès
// par personne passe par un GroupIndex (table/group_index.hpp).

#include "microsim/legislation/backend.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/table/table.hpp"
#include "microsim/types.hpp"

#include <optional>

namespace microsim {

// --- Étiquettes de tables ----------------------------------------------------

struct Persons { using row_id = PersonId; };
struct Households { using row_id = HouseholdId; };
struct Unions { using row_id = UnionId; };
struct Filiations { using row_id = FiliationId; };
struct Episodes { using row_id = EpisodeId; };
struct DroitsRg { using row_id = DroitsRgId; };
struct DroitsAgircArrco { using row_id = DroitsAgircArrcoId; };
struct DroitsFp { using row_id = DroitsFpId; };
struct Pensions { using row_id = PensionId; };
struct DroitsReversion { using row_id = DroitsReversionId; };
struct Allocations { using row_id = AllocationId; };
struct ReductionsCumul { using row_id = ReductionCumulId; };
struct DroitsCumul { using row_id = DroitsCumulId; };
struct AlignmentLog { using row_id = AlignmentLogId; };
struct LegislationLog { using row_id = LegislationLogId; };
struct MatchingLog { using row_id = MatchingLogId; };

// --- Colonnes ----------------------------------------------------------------

namespace persons {
struct Sex : Column<Persons, microsim::Sex>, WriteOnce {};
struct Diploma : Column<Persons, microsim::Diploma> {};
struct BirthDate : Column<Persons, Date>, WriteOnce {};
struct DeathDate : Column<Persons, std::optional<Date>> {};  // absente : vivant
// Ménage courant ; pour une personne décédée, dernier ménage (celui du survivant
// pour un conjoint décédé). La composition courante d'un ménage est l'ensemble
// de ses membres VIVANTS.
struct Household : Column<Persons, HouseholdId> {};
// Départ en retraite programmé par le module de départ (étape f) pour l'année
// first_unsimulated_year(), et appliqué par Transitions (étape a) l'année
// suivante (ReadsLagged) : 1er d'un mois de cette année, ou absent. Rempli à T0
// par le rejeu des droits (population/replay.hpp).
struct PlannedRetirement : Column<Persons, std::optional<Date>> {};
// Date d'effet au régime général et à l'Agirc-Arrco, programmée par le même module pour la
// même année, et appliquée par LegislationRg (étape e) l'année suivante (ReadsLagged) : 1er
// d'un mois de cette année, au départ ou après, ou absente. Elle peut suivre le départ de
// plusieurs années : absente tant que l'effet n'est pas dans l'année qui vient (J4, tâche 4).
struct PlannedEffetRg : Column<Persons, std::optional<Date>> {};
// Date d'entrée en recherche d'un partenaire ; absente : ne cherche pas. Écrite
// par PartnerMatching seul (engine/matching.hpp) : posée par un risque, effacée à
// la formation d'une union ou au décès. Personne ne cherche à T0.
struct SearchSince : Column<Persons, std::optional<Date>> {};
// Versant de la fonction publique ; absent tant que la personne n'a jamais eu d'emploi
// public. Écrit par LegislationRg seul, avec la première ligne DroitsFp, et jamais réécrit
// (J4, tâche 3 ; EAD-036).
struct Versant : Column<Persons, std::optional<VersantFp>> {};
// Début d'activité, au sens des départs pour carrière longue : la condition la plus stricte que
// la personne remplit (avant 16, 18, 20 ou 21 ans). Écrit une seule fois par LegislationRg, à la
// fin de l'année du 21e anniversaire, après les droits de l'année ; absent avant, et absent
// ensuite pour qui n'en remplit aucune (J4 bis, tâche 2).
struct DebutActivite : Column<Persons, std::optional<DebutAvant>> {};
// Voie sans laquelle le départ, planifié ou fait, n'aurait pas été ouvert à sa date ; absente
// pour les autres, et sans départ. Écrite avec PlannedRetirement ; Transitions la lit l'année
// suivante (ReadsLagged) : elle annule le départ si la situation change avant sa date, car le
// droit pourrait se refermer (J4 bis, tâche 3 ; engine/departure.hpp).
struct DepartAnticipe : Column<Persons, std::optional<microsim::DepartAnticipe>> {};
// Départ en retraite : début du premier épisode Retirement ; absente, jamais partie. Écrite une
// seule fois, avec cet épisode : par Transitions, ou par le rejeu pour un départ d'avant T0
// (population/replay.hpp). C'est elle qui dit qu'une personne est partie, et non son dernier épisode : elle peut
// reprendre un emploi privé, puis cesser de nouveau (J4 bis, tâche 4). Ce qui suit cette date ne
// donne aucun droit.
struct DateDepart : Column<Persons, std::optional<Date>> {};
// Effet d'une retraite progressive, programmé par le module de départ pour l'année qui vient et
// appliqué par Transitions l'année suivante (ReadsLagged) : 1er d'un mois de cette année, ou
// absent. Jamais avec PlannedRetirement (J4 bis, tâche 9 ; engine/progressive.hpp). Une fois
// commencée, la retraite progressive est l'épisode d'emploi à temps partiel d'avant le départ.
struct PlannedProgressive : Column<Persons, std::optional<Date>> {};
// Écart permanent du salaire à la médiane des emplois du même sexe et du même diplôme, tiré une fois pour toute
// la vie (population/carriere.hpp, SalaireParams ; J5, tâche 7).
struct EffetSalaire : Column<Persons, MilliLog> {};
// Premier jour en France d'une personne ajoutée par NetImmigration (engine/immigration.hpp) ; absente : là à T0, ou
// née dans le modèle. Aucun épisode, aucun droit avant cette date (J5, tâche 10).
struct Arrivee : Column<Persons, std::optional<Date>>, WriteOnce {};
// Rang parmi les parents qui remplissent les conditions connues de l'assurance vieillesse des parents au foyer,
// tiré une fois pour toute la vie (population/rang_avpf.hpp) : ceux des premiers rangs sont affiliés
// (legislation/avpf.hpp ; J5, tâche 10 bis).
struct RangAvpf : Column<Persons, Taux>, WriteOnce {};
// Inapte au travail ou ex-invalide, et 1er janvier où commence cet état : tirés une fois pour toute la vie
// (population/inaptitude.hpp ; J5, tâche 13 ter). Le début est absent sans inaptitude, et présent sinon, même
// avant d'être atteint : une année n'est « commencée » que si le début n'est pas postérieur à son 1er janvier.
struct Inaptitude : Column<Persons, microsim::Inaptitude>, WriteOnce {};
struct DebutInaptitude : Column<Persons, std::optional<Date>>, WriteOnce {};
}  // namespace persons

/// Borne de persons::EffetSalaire, en valeur absolue.
inline constexpr MilliLog kEffetSalaireMax{10'000};

/// Dernier rang de persons::RangAvpf, en cent-millièmes ; le premier est zéro.
inline constexpr Taux kRangAvpfMax{99'999};

/// Première année où la simulation ouvre des retraites progressives : l'âge de 60 ans vaut depuis
/// septembre 2025, et les règles d'avant ne sont pas dans le modèle (EAD-065).
inline constexpr Year kPremiereAnneeProgressive{2026};

// Households : aucune colonne en J1. Un ménage est une identité ; sa composition
// se déduit de persons::Household (group_by<persons::Household>).

namespace unions {
struct PartnerA : Column<Unions, PersonId>, WriteOnce {};  // A et B ne sont pas ordonnés
struct PartnerB : Column<Unions, PersonId>, WriteOnce {};
struct Start : Column<Unions, Date>, WriteOnce {};
struct End : Column<Unions, std::optional<Date>> {};  // absente : en cours
struct EndReason : Column<Unions, UnionEndReason> {};
// Date du mariage, dans [Start, End) ; absente : union non mariée (concubinage,
// pacs). Seul le mariage ouvre droit à la réversion (J2). Pas WriteOnce : un
// couple en cours peut se marier pendant la simulation.
struct MarriageDate : Column<Unions, std::optional<Date>> {};
}  // namespace unions

namespace filiations {
struct Parent : Column<Filiations, PersonId>, WriteOnce {};
struct Child : Column<Filiations, PersonId>, WriteOnce {};
struct Upbringing : Column<Filiations, microsim::Upbringing> {};
}  // namespace filiations

// Épisodes : intervalles [Start, End) ; End absente = en cours à la date d'observation.
// Après le départ (persons::DateDepart), seuls Retirement et EmploymentPrivate sont permis : un
// emploi de retraité est un épisode ordinaire, et le retraité qui n'en a pas, ou plus, est en
// Retirement.
namespace episodes {
struct Person : Column<Episodes, PersonId>, WriteOnce {};
struct Start : Column<Episodes, Date>, WriteOnce {};
struct End : Column<Episodes, std::optional<Date>> {};
struct State : Column<Episodes, EpisodeState>, WriteOnce {};
// Salaire annuel à la quotité de l'emploi, hors profil par âge (engine/bilan.hpp, salaire_annuel) ; nul hors emploi.
struct Wage : Column<Episodes, Cents> {};
struct Quotite : Column<Episodes, microsim::Quotite>, WriteOnce {};  // temps plein hors emploi
}  // namespace episodes

// Droits au régime général : une ligne par (personne, année) portée au compte.
// L'année du départ, la ligne s'arrête au trimestre civil de la date d'effet
// (R. 351-1 CSS) : elle est nulle pour un départ de janvier à mars.
namespace droits_rg {
struct Person : Column<DroitsRg, PersonId>, WriteOnce {};
struct Year : Column<DroitsRg, microsim::Year>, WriteOnce {};
struct SalairePorteAuCompte : Column<DroitsRg, Cents>, WriteOnce {};
// Trimestres cotisés (R. 351-9 CSS) et assimilés (R. 351-12 CSS) distingués : la
// surcote ne compte que les cotisés (L. 351-1-2), comme le minimum contributif (J3).
struct TrimestresCotises : Column<DroitsRg, Trimestres>, WriteOnce {};
struct TrimestresAssimiles : Column<DroitsRg, Trimestres>, WriteOnce {};
// Trimestres que l'assurance vieillesse des parents au foyer ajoute aux cotisés (L. 381-1 CSS). Son
// assiette forfaitaire est dans SalairePorteAuCompte (J5, tâche 10 bis).
struct TrimestresAvpf : Column<DroitsRg, Trimestres>, WriteOnce {};
}  // namespace droits_rg

// Points Agirc-Arrco : une ligne par (personne, année) qui contient au moins un jour
// d'emploi privé, ou de chômage indemnisé après un emploi privé (J3, tâche 5).
// Contrairement à DroitsRg, l'année du départ compte jusqu'à la date d'effet.
namespace droits_agirc_arrco {
struct Person : Column<DroitsAgircArrco, PersonId>, WriteOnce {};
struct Year : Column<DroitsAgircArrco, microsim::Year>, WriteOnce {};
// Points acquis sur la part du salaire sous le plafond de la sécurité sociale, puis
// de un à huit plafonds, chacun arrondi au centième de point. Avant 2019 : points de l'Arrco, puis points de
// l'Agirc, qui n'ont pas la même valeur (points_agirc.hpp).
struct PointsTranche1 : Column<DroitsAgircArrco, CentiPoints>, WriteOnce {};
struct PointsTranche2 : Column<DroitsAgircArrco, CentiPoints>, WriteOnce {};
}  // namespace droits_agirc_arrco

// Services dans la fonction publique : une ligne par (personne, année) qui contient au
// moins un jour d'emploi public (J4, tâche 3). L'année du départ compte jusqu'à la date
// d'effet, comme pour l'Agirc-Arrco. Le versant est celui de la personne.
namespace droits_fp {
struct Person : Column<DroitsFp, PersonId>, WriteOnce {};
struct Year : Column<DroitsFp, microsim::Year>, WriteOnce {};
// Traitement perçu pendant les jours de services de l'année, sans les primes (EAD-037), en
// euros courants : pas un montant annuel si l'année est incomplète.
struct Traitement : Column<DroitsFp, Cents>, WriteOnce {};
// Jours calendaires de services, par catégorie de l'emploi (EAD-038).
struct JoursSedentaires : Column<DroitsFp, Jours>, WriteOnce {};
struct JoursActifs : Column<DroitsFp, Jours>, WriteOnce {};
// Durée d'assurance de l'année, 0 à 4 (R. 26 et R. 26 bis du CPCMR).
struct Trimestres : Column<DroitsFp, microsim::Trimestres>, WriteOnce {};
// Points de la retraite additionnelle (RAFP) acquis dans l'année, à compter de 2005 (tâche 7).
// Ils restent ici après la liquidation, comme après un décès sans liquidation.
struct PointsRafp : Column<DroitsFp, CentiPoints>, WriteOnce {};
// Services à temps partiel (J4 bis, tâche 9) : traitement ramené au temps complet, base de la
// pension (L. 15 CPCMR), et jours pondérés par la quotité, qui en font la durée (R. 26). À temps
// plein : Traitement, et cent fois les jours.
struct TraitementTempsPlein : Column<DroitsFp, Cents>, WriteOnce {};
struct JoursLiquidables : Column<DroitsFp, CentiJours>, WriteOnce {};
}  // namespace droits_fp

// Pensions : une ligne par (personne, régime, type, assuré d'origine).
//
// Nouvelle pension d'un retraité en cumul intégral, et sa réversion (J4 bis, tâche 7) : régime
// général et Agirc-Arrco seulement. Ni surcote, ni majoration, ni minimum, ni trimestre manquant :
// MonthlyAmount = BaseAmount = BaseAmountTauxPlein, et un coefficient de 1 à l'Agirc-Arrco. Elle
// n'est jamais une première pension : qui cherche celle-ci demande PensionKind::DroitPropre.
namespace pensions {
struct Person : Column<Pensions, PersonId>, WriteOnce {};
struct Regime : Column<Pensions, microsim::Regime>, WriteOnce {};
struct Kind : Column<Pensions, PensionKind>, WriteOnce {};
// Assuré d'origine : le défunt pour une réversion, la personne elle-même en droit propre.
struct Origin : Column<Pensions, PersonId>, WriteOnce {};
struct Start : Column<Pensions, Date>, WriteOnce {};  // date d'effet
struct MonthlyAmount : Column<Pensions, Cents> {};  // montant mensuel brut courant
// Montant mensuel brut à la date d'effet, avant toute revalorisation (tâche 11) :
// MonthlyAmount est réécrit à chaque 1er janvier, la pension à la liquidation ne
// se lirait plus après coup.
struct AmountAtStart : Column<Pensions, Cents>, WriteOnce {};
// Montants mensuels conservés pour la réversion (J2, tâche 7), revalorisés avec
// MonthlyAmount : une réversion naît des années après la liquidation.
struct BaseAmount : Column<Pensions, Cents> {};     // avant maximum, sans surcote ni majoration de 10 %
struct SurcoteAmount : Column<Pensions, Cents> {};  // part de surcote
struct BaseAmountTauxPlein : Column<Pensions, Cents> {};  // BaseAmount sans décote (R. 353-6 CSS)
// Complément du minimum contributif (J3, tâche 7) ou, pour une pension publique, du minimum
// garanti (J4, tâche 8), sans la majoration pour enfants : compris dans MonthlyAmount, jamais
// dans BaseAmount. La réversion du régime général ne lit que BaseAmount ; la réversion publique
// compte aussi ce complément. Nul pour une réversion, l'Agirc-Arrco et la RAFP.
struct MinimumAmount : Column<Pensions, Cents> {};
// Pour une réversion : BaseAmount = BaseAmountTauxPlein = montant après ressources et
// maximum, sans aucune majoration ; SurcoteAmount = 0. Au régime général, le montant est
// recalculé par la législation, pas revalorisé : les montants revalorisés sont dans
// DroitsReversion. Réversion publique : MonthlyAmount = BaseAmount + sa part de majoration.
//
// Pension Agirc-Arrco (J3, tâche 6) : conservée en points, elle est nulle dans ces trois
// colonnes pour les régimes en annuités. Les montants sont recalculés chaque année avec la
// valeur du point, sans revalorisation de proche en proche : BaseAmount est sans la
// majoration pour enfants, BaseAmountTauxPlein aussi sans la minoration ni CoefficientTemporaire,
// SurcoteAmount nul.
//
// Prestation de la RAFP (J4, tâche 7) : en points elle aussi. Une rente garde ses points et son
// coefficient de majoration, et son montant est recalculé chaque année : MonthlyAmount =
// BaseAmount = BaseAmountTauxPlein. Une réversion garde de même les points reversés, et la
// majoration de la rente du défunt. Un capital a ses points, son coefficient et Capital ; tous
// ses montants mensuels sont nuls.
struct Points : Column<Pensions, CentiPoints>, WriteOnce {};
struct Coefficient : Column<Pensions, Taux>, WriteOnce {};  // d'anticipation (Agirc-Arrco), ou de majoration (RAFP) ; 1 sans effet de l'âge
struct PointsMajoration : Column<Pensions, CentiPoints>, WriteOnce {};  // pour enfants, après plafond
// Capital de la RAFP, versé une fois, à la date d'effet, au lieu d'une rente trop faible. Nul
// partout ailleurs. Il ne s'ajoute jamais à un montant mensuel ni à une somme de pensions, et
// sa ligne n'est pas une pension en service.
struct Capital : Column<Pensions, Cents>, WriteOnce {};
// Trimestres qui manquaient, à la date d'effet, à la durée d'assurance tous régimes de la
// génération (J4 bis, tâche 6) : durée requise moins durée atteinte, jamais négatif. La date du
// cumul intégral en dépend, bien après la liquidation (legislation/cumul.hpp). Pensions de base
// de droit propre ; nul partout ailleurs.
struct TrimestresManquants : Column<Pensions, Trimestres>, WriteOnce {};
// Premier jour où une réversion ou une retraite progressive n'est plus servie ; ses montants
// mensuels sont alors nuls, et sa ligne reste. Absente partout ailleurs, y compris quand la pension
// finit par le décès du titulaire.
//   - Agirc-Arrco, après un remariage (J3, tâche 8) : définitif.
//   - SRE, CNRACL et RAFP, pendant une nouvelle vie en couple (J4, tâche 9) : la date
//     disparaît quand la réversion reprend (EtatDroitReversion::Suspendue).
//   - Retraite progressive, à la fin de l'emploi ou au départ (J4 bis, tâche 9) : définitif.
struct End : Column<Pensions, std::optional<Date>> {};
// Retraite progressive (J4 bis, tâche 9 ; legislation/progressive.hpp) ; nuls partout ailleurs.
// MonthlyAmount = BaseAmount = BaseAmountTauxPlein est la fraction servie, tout compris ;
// MontantEntier, la pension entière du même mois, sur laquelle elle se calcule après chaque
// revalorisation. Nul une fois la fraction éteinte.
struct MontantEntier : Column<Pensions, Cents> {};
// Régime général : montant en dessous duquel la pension complète ne peut pas descendre, surcote
// comprise, sans minimum ni majoration (D. 161-2-24-7 CSS). Revalorisé jusqu'à l'effet de celle-ci,
// même quand la fraction n'est plus servie ; nul ensuite.
struct Plancher : Column<Pensions, Cents> {};
// Pension du régime général de droit propre servie en décembre 2019 : total mensuel des pensions de
// son titulaire ce mois-là, tous régimes, réversions comprises. Il fixe la revalorisation de
// janvier 2020 (loi n° 2019-1446, article 81). Écrit une fois, par le rejeu ; nul partout ailleurs.
struct TotalEn2019 : Column<Pensions, Cents> {};
// Majoration exceptionnelle de septembre 2023 d'une pension du régime général de droit propre (loi
// n° 2023-270, article 18), au montant de ce mois. MonthlyAmount et MinimumAmount la comprennent depuis
// le 1er janvier 2024, revalorisée. Écrite une fois ; nulle partout ailleurs.
struct MajorationExceptionnelle : Column<Pensions, Cents> {};
// Coefficient de solidarité (0,90 ou 0,95) ou majorant (1,10 à 1,30) d'une pension Agirc-Arrco de droit
// propre (J5, tâche 5 ; ANI, articles 98 à 100) : il multiplie MonthlyAmount et BaseAmount, de la date d'effet
// à FinCoefficientTemporaire, jour exclu. L'année où il cesse, ces montants sont la moyenne de ses mois.
// Partout ailleurs : 1, et la date d'effet.
struct CoefficientTemporaire : Column<Pensions, Taux>, WriteOnce {};
struct FinCoefficientTemporaire : Column<Pensions, Date>, WriteOnce {};
}  // namespace pensions

// Droits à réversion (J2, tâche 9) : une ligne par (bénéficiaire, défunt, régime, type) dès le décès
// d'un assuré qui a été marié au bénéficiaire. Deux types au régime général : la réversion de la
// première pension, et celle de la nouvelle pension d'un assuré qui a eu des droits en cumul
// intégral (J4 bis, tâche 7), aux montants de cette seule pension. Régime général : EnAttente à DefinitiveReduite,
// ou Eteinte. Régimes publics et RAFP (J4, tâche 9 ; legislation/reversion_publique.hpp) :
// EnAttente, DefinitiveEntiere, Suspendue ou Eteinte. L'Agirc-Arrco n'a pas de ligne : tout s'y
// déduit de faits datés. La ligne existe avant l'ouverture du
// droit (EnAttente) et garde ce qu'il faut pour le calculer chaque année. La pension
// servie est la ligne Pensions de même (Person, Origin, Regime, Kind), créée à l'ouverture. La part
// du bénéficiaire ne s'y trouve pas : elle se déduit des mariages (Unions).
namespace droits_reversion {
struct Person : Column<DroitsReversion, PersonId>, WriteOnce {};  // bénéficiaire
struct Origin : Column<DroitsReversion, PersonId>, WriteOnce {};  // défunt
struct Regime : Column<DroitsReversion, microsim::Regime>, WriteOnce {};  // jamais AgircArrco
struct Kind : Column<DroitsReversion, PensionKind>, WriteOnce {};  // Reversion, ou ReversionNouvelle (régime général)
struct Etat : Column<DroitsReversion, EtatDroitReversion> {};
struct DateEffet : Column<DroitsReversion, std::optional<Date>> {};  // absente : pas ouvert
// Date à partir de laquelle la réversion n'est plus révisable, si elle est connue.
struct DateDefinitive : Column<DroitsReversion, std::optional<Date>> {};
struct EnfantsEus : Column<DroitsReversion, NombreEnfants> {};  // du bénéficiaire, à la date d'effet
// Défunt : durée d'assurance et montants mensuels, revalorisés chaque 1er janvier. Pour
// un assuré mort sans pension, nuls jusqu'à l'ouverture, où sa pension est calculée.
struct DureeAssurance : Column<DroitsReversion, Trimestres> {};
struct BaseAmount : Column<DroitsReversion, Cents> {};
struct SurcoteAmount : Column<DroitsReversion, Cents> {};
struct BaseAmountTauxPlein : Column<DroitsReversion, Cents> {};
// Montant après réduction pour ressources, revalorisé ; nul sauf DefinitiveReduite.
struct MontantReduit : Column<DroitsReversion, Cents> {};
// Réversion servie pendant la dernière année simulée : somme des mensualités, qui
// changent en cours d'année (ouverture, dernière révision, report d'une part).
struct ServiAnnee : Column<DroitsReversion, Cents> {};
// Régimes publics (J4, tâche 9) : BaseAmount est la réversion mensuelle du bénéficiaire
// lui-même, et cette colonne la part de majoration pour enfants qui s'y ajoute. Revalorisées
// chaque 1er janvier, elles restent là pendant une suspension, alors que la ligne Pensions est
// à zéro. RAFP : BaseAmount est la rente. Toutes les autres colonnes de montant sont nulles.
struct MajorationAmount : Column<DroitsReversion, Cents> {};  // nulle au régime général et à la RAFP
}  // namespace droits_reversion

// Journal de l'alignement démographique (tâche 7, engine/alignment.hpp) : une
// ligne par (année, événement, sexe, bande d'âge atteint dans l'année) visée par
// une cible. Diagnostic, pas un état du monde : aucun module ne le lit.
namespace alignment_log {
struct Year : Column<AlignmentLog, microsim::Year>, WriteOnce {};
struct Event : Column<AlignmentLog, DemographicEvent>, WriteOnce {};
struct Sex : Column<AlignmentLog, microsim::Sex>, WriteOnce {};
struct AgeMin : Column<AlignmentLog, int>, WriteOnce {};  // âge atteint dans l'année, inclus
struct AgeMax : Column<AlignmentLog, int>, WriteOnce {};  // inclus
struct Exposed : Column<AlignmentLog, Count>, WriteOnce {};  // vivants de la bande au 1er janvier
struct Target : Column<AlignmentLog, Count>, WriteOnce {};
struct Realized : Column<AlignmentLog, Count>, WriteOnce {};
struct Theta : Column<AlignmentLog, double>, WriteOnce {};  // multiplicateur du risque de base
struct Status : Column<AlignmentLog, AlignmentStatus>, WriteOnce {};
}  // namespace alignment_log

// ASPA (J3, tâche 10, legislation/module_aspa.hpp) : une ligne par période de service. Une
// allocation qui reprend après une interruption ouvre une nouvelle ligne. Montants et dates
// changent au 1er janvier seulement ; la première période connue commence au 1er janvier de
// T0. Ce n'est pas une pension : elle ne s'ajoute à aucune somme de pensions. Au décès, la
// ligne reste telle quelle, sans date de fin, comme une pension.
namespace allocations {
struct Person : Column<Allocations, PersonId>, WriteOnce {};
struct Start : Column<Allocations, Date>, WriteOnce {};
struct End : Column<Allocations, std::optional<Date>> {};  // absente : en cours, ou servie jusqu'au décès
struct MonthlyAmount : Column<Allocations, Cents> {};      // courant ; nul une fois la période close
}  // namespace allocations

// Cumul d'un emploi et d'une retraite (J4 bis, tâche 6, legislation/cumul.hpp) : une ligne par
// personne et par année où un emploi commencé après le départ touche l'année et où une pension de
// base a pris effet avant sa fin, même si rien n'est retenu. Montants de l'année entière, en
// euros courants. pensions::MonthlyAmount reste le montant dû : servi = dû − réduction −
// suspension.
namespace reductions_cumul {
struct Person : Column<ReductionsCumul, PersonId>, WriteOnce {};
struct Year : Column<ReductionsCumul, microsim::Year>, WriteOnce {};
struct Regle : Column<ReductionsCumul, RegleCumul>, WriteOnce {};
struct Revenu : Column<ReductionsCumul, Cents>, WriteOnce {};  // salaires de ces emplois
struct ReductionBase : Column<ReductionsCumul, Cents>, WriteOnce {};  // régime général et fonction publique
struct ReductionComplementaire : Column<ReductionsCumul, Cents>, WriteOnce {};  // Agirc-Arrco et RAFP
// Pensions de base non servies pendant la reprise chez le dernier employeur, avant six mois
// (nouvelles règles). La suspension n'est pas une réduction : les ressources de la réversion et
// de l'ASPA la traitent à part (tâche 10), d'où sa colonne et les mois où elle s'applique.
struct SuspensionBase : Column<ReductionsCumul, Cents>, WriteOnce {};
struct MoisSuspendus : Column<ReductionsCumul, MoisCivils>, WriteOnce {};
}  // namespace reductions_cumul

// Droits acquis en cumul intégral (J4 bis, tâche 7, legislation/nouvelle_pension.hpp) : une ligne
// par personne et par année où son premier emploi de cumul intégral a au moins un jour qui compte,
// même si aucun trimestre n'en sort. Table à part : la première pension, son salaire de base, sa
// réversion et leur audit ne la lisent jamais (L. 161-22-1 CSS). Seule la nouvelle pension la lit.
namespace droits_cumul {
struct Person : Column<DroitsCumul, PersonId>, WriteOnce {};
struct Year : Column<DroitsCumul, microsim::Year>, WriteOnce {};
// Premier jour de l'année qui compte : 1er janvier, début de l'emploi, ou ouverture du cumul intégral.
struct Debut : Column<DroitsCumul, Date>, WriteOnce {};
struct SalairePorteAuCompte : Column<DroitsCumul, Cents>, WriteOnce {};
struct TrimestresCotises : Column<DroitsCumul, Trimestres>, WriteOnce {};  // selon le salaire, 0 à 4 (R. 351-9)
// Durée portée au compte, en trentièmes de mois : 360 pour une année entière (R. 351-29, III).
struct Jours : Column<DroitsCumul, microsim::Jours>, WriteOnce {};
struct Points : Column<DroitsCumul, CentiPoints>, WriteOnce {};  // Agirc-Arrco, tranche 1 seule
}  // namespace droits_cumul

// Journal des échecs législatifs (tâche 9) : une ligne par (année, personne,
// appel) en échec. Diagnostic : toute ligne arrête la simulation
// (engine/simulate.hpp). Aucun module ne le lit.
namespace legislation_log {
struct Year : Column<LegislationLog, microsim::Year>, WriteOnce {};
struct Person : Column<LegislationLog, PersonId>, WriteOnce {};
struct Call : Column<LegislationLog, LegislationCall>, WriteOnce {};
struct Error : Column<LegislationLog, legislation::LegislationError>, WriteOnce {};
}  // namespace legislation_log

// Journal de l'appariement annuel (J2, tâche 4, engine/matching.hpp) : une ligne
// par (année, vivier, sexe). Diagnostic : aucun module ne le lit.
// Invariant : Searching + Entered = Matched + Deceased + Remaining.
namespace matching_log {
struct Year : Column<MatchingLog, microsim::Year>, WriteOnce {};
struct Pool : Column<MatchingLog, PartnerPool>, WriteOnce {};
struct Sex : Column<MatchingLog, microsim::Sex>, WriteOnce {};
struct Searching : Column<MatchingLog, Count>, WriteOnce {};  // en recherche avant l'année
struct Entered : Column<MatchingLog, Count>, WriteOnce {};    // entrés en recherche dans l'année
struct Matched : Column<MatchingLog, Count>, WriteOnce {};    // appariés
struct Deceased : Column<MatchingLog, Count>, WriteOnce {};   // morts dans l'année sans être appariés
struct Remaining : Column<MatchingLog, Count>, WriteOnce {};  // toujours en recherche à la fin de l'année
}  // namespace matching_log

// --- Tables ------------------------------------------------------------------

using PersonsTable = Table<Persons, persons::Sex, persons::Diploma, persons::BirthDate,
                           persons::DeathDate, persons::Household, persons::PlannedRetirement,
                           persons::PlannedEffetRg, persons::SearchSince, persons::Versant,
                           persons::DebutActivite, persons::DepartAnticipe, persons::DateDepart,
                           persons::PlannedProgressive, persons::EffetSalaire, persons::Arrivee,
                           persons::RangAvpf, persons::Inaptitude, persons::DebutInaptitude>;
using HouseholdsTable = Table<Households>;
using UnionsTable = Table<Unions, unions::PartnerA, unions::PartnerB, unions::Start, unions::End,
                          unions::EndReason, unions::MarriageDate>;
using FiliationsTable = Table<Filiations, filiations::Parent, filiations::Child, filiations::Upbringing>;
using EpisodesTable = Table<Episodes, episodes::Person, episodes::Start, episodes::End,
                            episodes::State, episodes::Wage, episodes::Quotite>;
using DroitsRgTable = Table<DroitsRg, droits_rg::Person, droits_rg::Year,
                            droits_rg::SalairePorteAuCompte, droits_rg::TrimestresCotises,
                            droits_rg::TrimestresAssimiles, droits_rg::TrimestresAvpf>;
using DroitsAgircArrcoTable =
    Table<DroitsAgircArrco, droits_agirc_arrco::Person, droits_agirc_arrco::Year,
          droits_agirc_arrco::PointsTranche1, droits_agirc_arrco::PointsTranche2>;
using DroitsFpTable = Table<DroitsFp, droits_fp::Person, droits_fp::Year, droits_fp::Traitement,
                            droits_fp::JoursSedentaires, droits_fp::JoursActifs, droits_fp::Trimestres,
                            droits_fp::PointsRafp, droits_fp::TraitementTempsPlein, droits_fp::JoursLiquidables>;
using PensionsTable = Table<Pensions, pensions::Person, pensions::Regime, pensions::Kind, pensions::Origin,
                            pensions::Start, pensions::MonthlyAmount, pensions::AmountAtStart,
                            pensions::BaseAmount, pensions::SurcoteAmount, pensions::BaseAmountTauxPlein, pensions::MinimumAmount,
                            pensions::Points, pensions::Coefficient, pensions::PointsMajoration, pensions::Capital,
                            pensions::TrimestresManquants, pensions::End, pensions::MontantEntier, pensions::Plancher, pensions::TotalEn2019,
                            pensions::MajorationExceptionnelle, pensions::CoefficientTemporaire,
                            pensions::FinCoefficientTemporaire>;
using DroitsReversionTable =
    Table<DroitsReversion, droits_reversion::Person, droits_reversion::Origin, droits_reversion::Regime,
          droits_reversion::Kind, droits_reversion::Etat,
          droits_reversion::DateEffet, droits_reversion::DateDefinitive, droits_reversion::EnfantsEus,
          droits_reversion::DureeAssurance, droits_reversion::BaseAmount, droits_reversion::SurcoteAmount,
          droits_reversion::BaseAmountTauxPlein, droits_reversion::MontantReduit, droits_reversion::ServiAnnee,
          droits_reversion::MajorationAmount>;

using AllocationsTable = Table<Allocations, allocations::Person, allocations::Start, allocations::End,
                               allocations::MonthlyAmount>;

using ReductionsCumulTable =
    Table<ReductionsCumul, reductions_cumul::Person, reductions_cumul::Year, reductions_cumul::Regle,
          reductions_cumul::Revenu, reductions_cumul::ReductionBase, reductions_cumul::ReductionComplementaire,
          reductions_cumul::SuspensionBase, reductions_cumul::MoisSuspendus>;

using DroitsCumulTable =
    Table<DroitsCumul, droits_cumul::Person, droits_cumul::Year, droits_cumul::Debut,
          droits_cumul::SalairePorteAuCompte, droits_cumul::TrimestresCotises, droits_cumul::Jours,
          droits_cumul::Points>;

using AlignmentLogTable =
    Table<AlignmentLog, alignment_log::Year, alignment_log::Event, alignment_log::Sex, alignment_log::AgeMin,
          alignment_log::AgeMax, alignment_log::Exposed, alignment_log::Target, alignment_log::Realized,
          alignment_log::Theta, alignment_log::Status>;

using LegislationLogTable = Table<LegislationLog, legislation_log::Year, legislation_log::Person,
                                  legislation_log::Call, legislation_log::Error>;

using MatchingLogTable =
    Table<MatchingLog, matching_log::Year, matching_log::Pool, matching_log::Sex, matching_log::Searching,
          matching_log::Entered, matching_log::Matched, matching_log::Deceased, matching_log::Remaining>;

/// Tables d'état de la population (SPEC.md § 4.1), dans un ordre figé.
using StateTables = TypeList<PersonsTable, HouseholdsTable, UnionsTable, FiliationsTable,
                             EpisodesTable, DroitsRgTable, DroitsAgircArrcoTable, DroitsFpTable, PensionsTable,
                             DroitsReversionTable, AllocationsTable, ReductionsCumulTable, DroitsCumulTable>;

/// Toutes les tables de la population : l'état, puis les journaux de diagnostic.
using AllTables = TypeList<PersonsTable, HouseholdsTable, UnionsTable, FiliationsTable,
                           EpisodesTable, DroitsRgTable, DroitsAgircArrcoTable, DroitsFpTable, PensionsTable,
                           DroitsReversionTable, AllocationsTable, ReductionsCumulTable, DroitsCumulTable,
                           AlignmentLogTable, LegislationLogTable, MatchingLogTable>;

namespace detail {

template <class Tag, class List>
struct table_of_tag;
template <class Tag, class First, class... Rest>
struct table_of_tag<Tag, TypeList<First, Rest...>> {
    using type = std::conditional_t<std::same_as<typename First::tag, Tag>, First,
                                    typename table_of_tag<Tag, TypeList<Rest...>>::type>;
};
template <class Tag>
struct table_of_tag<Tag, TypeList<>> {
    using type = void;
};

template <class IdT, class List>
struct tag_of_id;
template <class IdT, class First, class... Rest>
struct tag_of_id<IdT, TypeList<First, Rest...>> {
    using type = std::conditional_t<std::same_as<typename First::row_id, IdT>, typename First::tag,
                                    typename tag_of_id<IdT, TypeList<Rest...>>::type>;
};
template <class IdT>
struct tag_of_id<IdT, TypeList<>> {
    using type = void;
};

}  // namespace detail

/// Type de table d'une étiquette : table_t<Persons> = PersonsTable.
template <class Tag>
using table_t = typename detail::table_of_tag<Tag, AllTables>::type;

/// Étiquette de la table désignée par un type d'identifiant : table_for<PersonId> = Persons.
template <class IdT>
using table_for = typename detail::tag_of_id<IdT, AllTables>::type;

}  // namespace microsim
