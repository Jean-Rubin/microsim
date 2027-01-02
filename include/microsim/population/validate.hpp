#pragma once

// validate(Population) : contrôle de tous les invariants (SPEC.md § 4.3 et § 12).
//
// Elle renvoie TOUTES les violations, chacune avec l'invariant violé et l'entité
// fautive, triées et sans doublon. Une population valide donne une liste vide.
//
// Ce qui n'est pas contrôlé ici, parce que le typage le garantit :
//   - longueur commune des colonnes d'une table (Table::append, table.hpp) ;
//   - « personne ne meurt deux fois » : une seule colonne persons::DeathDate ;
//   - « exactement un ménage par personne » : une seule colonne persons::Household,
//     dont l'intégrité référentielle est contrôlée (PersonHouseholdRef) ;
//   - date d'observation au 1er janvier (Population est construite avec une Year).
//
// Ajouter un invariant :
//   1. un énumérateur à la suite de son groupe, avec une valeur jamais utilisée ;
//   2. un `case` dans invariant_name() et entity_of() (switch sans default :
//      -Wswitch signale l'oubli) ;
//   3. l'ajouter à kAllInvariants (tests/population/test_validate.cpp vérifie
//      l'exhaustivité) ;
//   4. son contrôle dans src/core/validate.cpp et son mutateur dans
//      tests/support/mutators.cpp.
//
// Complexité : linéaire en la taille de la population quand elle est valide ;
// O(n log n) au pire (voir validate.cpp).

#include "microsim/population/population.hpp"
#include "microsim/types.hpp"

#include <array>
#include <chrono>
#include <compare>
#include <cstdint>
#include <string_view>
#include <variant>
#include <vector>

namespace microsim {

enum class InvariantId : std::uint16_t {
    // Références (intégrité référentielle, bornes des identifiants).
    PersonHouseholdRef = 1,
    UnionPartnerARef = 2,
    UnionPartnerBRef = 3,
    FiliationParentRef = 4,
    FiliationChildRef = 5,
    EpisodePersonRef = 6,
    DroitsRgPersonRef = 7,
    PensionPersonRef = 8,
    LegislationLogPersonRef = 9,
    PensionOriginRef = 10,
    DroitsReversionPersonRef = 11,
    DroitsReversionOriginRef = 12,
    DroitsAgircArrcoPersonRef = 13,
    AllocationPersonRef = 14,
    DroitsFpPersonRef = 15,
    ReductionCumulPersonRef = 16,
    DroitsCumulPersonRef = 17,

    // Personnes.
    AgeOutOfRange = 20,        // naissance > as_of, ou âge à min(décès, as_of) > max_age
    DeathDateOutOfRange = 21,  // décès < naissance, ou décès > as_of
    // Départ planifié hors du 1er d'un mois, hors de [as_of, as_of + 1 an), d'une
    // personne décédée ou déjà retraitée, ou avant min_liquidation_age (tâche 9).
    PlannedRetirementInvalid = 22,
    // En recherche d'un partenaire : date > as_of, avant la majorité, avant la fin
    // d'une union ou pendant une union en cours, ou personne décédée (J2, tâche 4).
    SearchSinceInvalid = 23,
    // Mineur vivant qui a un parent vivant, mais ne vit avec aucun d'eux (J2, tâche 5).
    MinorAwayFromParents = 24,
    // Effet au régime général planifié hors du 1er d'un mois, hors de [as_of, as_of + 1 an), d'une
    // personne décédée, sans départ (épisode Retirement, ou PlannedRetirement) à cette date ou
    // avant, qui a déjà sa pension, ou avant min_liquidation_age (J4, tâche 4).
    PlannedEffetRgInvalid = 25,
    // Retraite progressive planifiée hors du 1er d'un mois, hors de [as_of, as_of + 1 an), avant
    // 2026, d'une personne décédée, partie, qui part la même année, qui n'est pas en emploi ou qui a
    // déjà eu la sienne (J4 bis, tâche 9).
    PlannedProgressiveInvalid = 26,
    // Écart permanent du salaire de plus de kEffetSalaireMax en valeur absolue (J5, tâche 7).
    EffetSalaireOutOfRange = 27,
    // Arrivée après as_of, avant la naissance, après le décès, ou après le début d'un épisode (J5, tâche 10).
    ArriveeInconsistent = 28,
    // Rang négatif ou supérieur à kRangAvpfMax (J5, tâche 10 bis).
    RangAvpfOutOfRange = 29,

    // Unions.
    UnionSamePerson = 30,
    UnionEmpty = 31,                   // fin <= début
    UnionAfterAsOf = 32,               // début ou fin > as_of
    UnionEndReasonMismatch = 33,       // fin absente <=> motif Ongoing
    UnionWidowhoodWithoutDeath = 34,   // veuvage sans décès d'un partenaire à la date de fin
    UnionPartnerNotAdult = 35,         // partenaire mineur au début
    UnionPartnerDeadDuringUnion = 36,  // décès avant la fin, ou union en cours avec un décédé
    UnionOverlap = 37,                 // une personne dans deux unions à la fois (la plus tardive)
    UnionMarriageOutOfRange = 38,      // mariage < début, >= fin, ou > as_of
    UnionSplitHousehold = 39,          // union en cours, partenaires dans deux ménages (J2, tâche 5)

    // Filiations.
    ParentAgeGap = 40,        // écart d'âge parent-enfant hors bornes
    FiliationDuplicate = 41,  // même couple (parent, enfant) deux fois (la seconde ligne)

    // Épisodes.
    EpisodeEmpty = 50,           // fin <= début
    EpisodeBeforeBirth = 51,     // début < naissance
    EpisodeAfterDeath = 52,      // personne décédée et épisode en cours ou finissant après le décès
    EpisodeAfterAsOf = 53,       // début ou fin > as_of
    EpisodeOverlap = 54,         // chevauchement, dans l'ordre des débuts (le plus tardif)
    EpisodeOrder = 55,           // ordre des lignes d'une personne différent de l'ordre des débuts
    EpisodeWageNegative = 56,
    WageOutsideEmployment = 57,  // salaire > 0 hors emploi
    // Départ, donc premier épisode Retirement : la fin d'un emploi de retraité en ouvre un autre,
    // n'importe quel jour.
    RetirementBeforeMinAge = 58,     // début < naissance + min_liquidation_age
    RetirementNotFirstOfMonth = 59,  // début hors du 1er du mois (SPEC.md § 3.3)

    // Droits au régime général.
    DroitsRgYearOutOfRange = 60,  // année < naissance, >= année d'as_of, ou > année du décès
    DroitsRgYearOrder = 61,       // années d'une personne non strictement croissantes
    // Cotisés, assimilés ou de parent au foyer < 0, ou leur somme > 4 sur une année ; de parent au foyer
    // avant 1972.
    TrimestresOutOfRange = 62,
    SalairePorteAuCompteNegative = 63,
    DroitsRgBeforeReplay = 64,  // ligne de droits avant le rejeu (PopulationBeforeReplay seulement)

    // Pensions.
    PensionBeforeMinAge = 70,  // droit propre : min_liquidation_age ; réversion : min_reversion_age
    PensionAfterAsOf = 71,
    PensionAfterDeath = 72,
    PensionAmountNegative = 73,
    PensionDuplicate = 74,      // même (personne, régime, type, origine) deux fois (la seconde ligne)
    PensionBeforeReplay = 75,   // pension avant le rejeu (PopulationBeforeReplay seulement)
    PensionAmountAtStartNegative = 76,  // montant à la date d'effet < 0 (tâche 11)
    PensionComponentNegative = 77,      // pension de base ou surcote < 0 (J2, tâche 7)
    PensionBaseTauxPleinBelowBase = 78,  // au taux plein, moins que la pension de base (J2, tâche 7)
    // Droit propre dont l'origine est une autre personne ; réversion de soi-même, ou d'un
    // assuré vivant à la date d'effet (J2, tâche 9).
    PensionOriginMismatch = 79,

    // Épisodes (suite ; le groupe 50 est plein). Carrières continues (tâche 6).
    EpisodeGap = 80,               // trou entre la fin des épisodes précédents et le début de celui-ci
    AliveWithoutOpenEpisode = 81,  // personne vivante, avec au moins un épisode, sans épisode en cours

    // Journal d'alignement (tâche 7).
    AlignmentLogOverlap = 90,       // bande qui chevauche une précédente de même (année, événement, sexe)
    AlignmentLogInconsistent = 91,  // année >= année d'as_of, âges hors [0, 120] ou inversés,
                                    // effectifs négatifs, θ non fini ou <= 0, statut contraire aux comptes

    // Journal des échecs législatifs (tâche 9).
    LegislationLogInconsistent = 95,  // année >= année d'as_of

    // Journal de l'appariement (J2, tâche 4).
    MatchingLogInconsistent = 97,  // année >= année d'as_of, effectif négatif, ou entrées ≠ sorties + restants

    // Cohérence des droits avec les épisodes (tâche 9) : validate_droits seulement.
    DroitsRgMissingYear = 100,       // année passée avec un jour d'avant le départ, sans ligne de droits
    DroitsRgOutsideHistory = 101,    // ligne de droits d'une année sans aucun jour d'avant le départ
    // Départ, porté par le premier épisode Retirement, sans aucune pension de base (RG, SRE,
    // CNRACL) de droit propre à la même date (J4, tâche 4 ; avant : sans pension RG).
    RetirementWithoutPension = 102,
    // Pension de droit propre, tous régimes, sans épisode Retirement ouvert à cette date ou avant.
    PensionWithoutRetirement = 103,
    // Cohérence de la réversion (J2, tâche 9) : validate_droits seulement.
    ReversionWithoutDroit = 104,         // réversion sans ligne DroitsReversion ouverte à la même date
    DroitsReversionWithoutPension = 105,   // droit ouvert sans pension de réversion à la même date
    DroitsReversionWithoutMarriage = 106,  // droit sans mariage entre le bénéficiaire et le défunt
    // Ligne DroitsRg non nulle d'une année sans emploi privé ni chômage indemnisé : l'emploi
    // public ne compte que dans DroitsFp (J4, tâche 6). Les trimestres assimilés d'un pensionné
    // d'invalidité sont admis (J5, tâche 13 ter).
    DroitsRgWithoutPrivateActivity = 107,

    // Droits à réversion (J2, tâche 9).
    DroitsReversionDuplicate = 110,     // même (bénéficiaire, défunt, régime) deux fois (la seconde ligne)
    DroitsReversionOriginAlive = 111,   // assuré d'origine vivant, ou bénéficiaire lui-même
    DroitsReversionInconsistent = 112,  // état contraire au régime, aux dates ou aux montants, montant négatif
    DroitsReversionBeforeReplay = 113,  // droit avant le rejeu (PopulationBeforeReplay seulement)
    // Réversion de la fonction publique et de la RAFP (J4, tâche 9) : validate_droits seulement.
    // Droit dans le régime de l'autre versant que celui du défunt, ou ligne Pensions qui ne suit
    // pas son état : suspendue sans date de fin, servie avec une, ou montants différents.
    ReversionPubliqueMismatch = 114,
    // Rente servie à qui vit en couple, ou seconde réversion publique servie (L. 46, L. 88 CPCMR).
    ReversionPubliqueNonSuspendue = 115,

    // Points Agirc-Arrco (J3, tâche 5).
    DroitsAgircArrcoYearOutOfRange = 120,  // année < naissance, >= année d'as_of, ou > année du décès
    DroitsAgircArrcoYearOrder = 121,       // années d'une personne non strictement croissantes
    PointsNegative = 122,
    DroitsAgircArrcoBeforeReplay = 123,  // points avant le rejeu (PopulationBeforeReplay seulement)
    // Cohérence avec les épisodes : validate_droits seulement.
    DroitsAgircArrcoMissingYear = 124,     // année passée qui donne des points, sans ligne
    DroitsAgircArrcoOutsideHistory = 125,  // ligne d'une année qui n'en donne pas

    // Pensions Agirc-Arrco (J3, tâche 6).
    // Points sur une pension d'un régime en annuités ; pension Agirc-Arrco sans points, avec une
    // surcote, une majoration négative ou un coefficient hors de ]0, 1] ; RAFP sans points,
    // avec une surcote ou une majoration, ou dont le coefficient est inférieur à 1.
    PensionPointsInconsistent = 130,
    // Cohérence avec les droits : validate_droits seulement.
    PensionAgircArrcoMissing = 131,  // pension RG d'une personne qui a des points, sans pension AA à la même date
    PensionAgircArrcoWithoutDroits = 132,  // sans pension RG à la même date, ou points différents des droits
    /// Complément du minimum contributif ou garanti négatif, supérieur au montant servi, ou
    /// ailleurs que sur un droit propre du régime général ou de la fonction publique.
    PensionMinimumInconsistent = 133,
    // Réversion Agirc-Arrco (J3, tâche 8).
    // Date de fin ailleurs que sur une retraite progressive ou une réversion Agirc-Arrco, publique ou RAFP (en rente),
    // avant l'effet, après as_of ou après le décès du titulaire ; montant non nul malgré elle.
    PensionEndInconsistent = 134,
    // Sans mariage avec le défunt : validate_droits seulement.
    ReversionAgircArrcoWithoutMarriage = 135,
    // Capital de la RAFP (J4, tâche 7) négatif, dans un autre régime, ou avec un montant
    // mensuel non nul ; ligne de la RAFP sans rente ni capital.
    PensionCapitalInconsistent = 136,
    // Trimestres manquants négatifs, ou ailleurs que sur un droit propre d'un régime de base (J4
    // bis, tâche 6).
    PensionTrimestresManquantsInconsistent = 137,
    // Retraite progressive (J4 bis, tâche 9) : fraction de la RAFP, supérieure au montant entier, ou
    // qui n'est pas égale à ses montants de base ; montant entier après la fin ; plancher négatif ou
    // hors du régime général ; l'un ou l'autre sur une autre pension.
    PensionProgressiveInconsistent = 138,
    // validate_droits seulement. Ligne sans emploi à temps partiel d'avant le départ à la même date,
    // ou dont la date de fin n'est pas celle de cet emploi ; plancher qui survit à la pension
    // complète du régime général.
    PensionProgressiveMismatch = 139,

    // ASPA (J3, tâche 10).
    // Début ou fin hors d'un 1er janvier ou après as_of ; début avant min_allocation_age ou
    // après le décès ; fin avant le début ou après le décès ; montant non positif d'une
    // période en cours, ou non nul d'une période close.
    AllocationInconsistent = 140,
    AllocationOverlap = 141,       // deux périodes d'une personne qui se chevauchent (la plus tardive)
    AllocationBeforeReplay = 142,  // allocation avant le rejeu (PopulationBeforeReplay seulement)

    // Services dans la fonction publique (J4, tâche 3).
    DroitsFpYearOutOfRange = 150,  // année < naissance, >= année d'as_of, ou > année du décès
    DroitsFpYearOrder = 151,       // années d'une personne non strictement croissantes
    // Traitement ou jours négatifs, aucun jour, plus de jours que l'année n'en a, trimestres
    // hors de [0, 4], points de la RAFP négatifs, ou non nuls avant 2005.
    DroitsFpInconsistent = 152,
    // Personne : versant présent sans ligne DroitsFp, ou l'inverse.
    VersantMismatch = 153,
    DroitsFpBeforeReplay = 154,  // services avant le rejeu (PopulationBeforeReplay seulement)
    // Cohérence avec les épisodes : validate_droits seulement.
    DroitsFpMissingYear = 155,     // année passée avec un jour d'emploi public, sans ligne
    DroitsFpOutsideHistory = 156,  // ligne d'une année qui n'en contient pas
    // Pension propre du SRE ou de la CNRACL d'une personne sans ligne DroitsFp ou de l'autre
    // versant, ou après son départ (J4, tâche 6).
    PensionPubliqueMismatch = 157,
    // Droit propre de la RAFP dont les points ne sont pas le total de ceux de DroitsFp (J4,
    // tâche 7). validate_droits seulement ; une prestation absente relève de l'audit, qui
    // connaît l'âge légal.
    PensionRafpMismatch = 158,

    // Carrières longues (J4 bis, tâche 2).
    // Personne : début d'activité présent avant la fin de l'année du 21e anniversaire, ou sans
    // aucun trimestre à la fin de l'année de l'âge qu'il désigne. Le nombre de trimestres et
    // l'absence à tort relèvent de l'audit, qui connaît la règle.
    DebutActiviteInconsistent = 160,
    // Personne : départ pour carrière longue sans début d'activité, ou sans départ fait ni planifié
    // (J4 bis, tâche 3).
    DepartAnticipeInconsistent = 161,

    // Début présent sans inaptitude, ou l'inverse ; début hors d'un 1er janvier ou antérieur à la naissance
    // (J5, tâche 13 ter).
    InaptitudeInconsistent = 187,

    // Retraite non absorbante (J4 bis, tâche 4).
    DateDepartMismatch = 162,     // personne : départ autre que le début du premier épisode Retirement
    EpisodeAfterDepart = 163,     // épisode après le départ, ni Retirement ni EmploymentPrivate
    QuotiteOutOfRange = 164,      // épisode : quotité hors de ]0, 100 %], ou temps partiel hors emploi

    // Épisode : temps partiel d'avant le départ qui n'est pas celui d'une retraite progressive (J4 bis,
    // tâche 9). Elle commence un 1er de mois, dès 2026, à un âge plausible, suit sans interruption
    // le même emploi à temps plein, au salaire de celui-ci × la quotité, et n'a lieu qu'une fois.
    EmploiProgressifInconsistent = 165,
    // validate_droits seulement : cet emploi, passé sa date de début, sans fraction d'un régime de base.
    EmploiProgressifSansPension = 166,

    // Cumul d'un emploi et d'une retraite (J4 bis, tâche 6).
    ReductionCumulYearOutOfRange = 170,  // année avant le départ, >= année d'as_of, ou > année du décès
    ReductionCumulDuplicate = 171,       // même (personne, année) deux fois (la seconde ligne)
    // Montant négatif ; réduction sans revenu ; suspension ou mois suspendus sous les anciennes
    // règles ; suspension sans mois suspendu ; sous les nouvelles, réduction plus forte que le revenu.
    ReductionCumulInconsistent = 172,
    ReductionCumulBeforeReplay = 173,  // ligne avant le rejeu (PopulationBeforeReplay seulement)
    // Cohérence avec les épisodes et les pensions : validate_droits seulement.
    ReductionCumulMissing = 174,         // personne : une année passée où elle travaille et a une pension, sans ligne
    ReductionCumulOutsideHistory = 175,  // ligne d'une année qui ne remplit pas ces deux conditions

    // Droits en cumul intégral et nouvelle pension (J4 bis, tâche 7).
    DroitsCumulYearOutOfRange = 180,  // année avant le départ, >= année d'as_of, ou > année du décès
    DroitsCumulDuplicate = 181,       // même (personne, année) deux fois (la seconde ligne)
    // Début hors de l'année, avant le départ ou après le décès ; salaire ou points < 0 ; trimestres
    // hors de [0, 4] ; trentièmes hors de [0, 360].
    DroitsCumulInconsistent = 182,
    DroitsCumulBeforeReplay = 183,  // ligne avant le rejeu (PopulationBeforeReplay seulement)
    // Nouvelle pension, ou sa réversion : hors régime général et Agirc-Arrco, ou avec une surcote,
    // une majoration, un coefficient autre que 1, un montant autre que sa base.
    NouvellePensionInconsistent = 184,
    // validate_droits seulement.
    DroitsCumulOutsideHistory = 185,  // premier jour hors d'un emploi privé d'après le départ, ou autre emploi
    // Nouvelle pension sans droits, qui précède les derniers, ou dont les points n'en sont pas le total.
    NouvellePensionWithoutDroits = 186,
};

/// Liste exhaustive des invariants, dans l'ordre des valeurs.
inline constexpr std::array kAllInvariants{
    InvariantId::PersonHouseholdRef,
    InvariantId::UnionPartnerARef,
    InvariantId::UnionPartnerBRef,
    InvariantId::FiliationParentRef,
    InvariantId::FiliationChildRef,
    InvariantId::EpisodePersonRef,
    InvariantId::DroitsRgPersonRef,
    InvariantId::PensionPersonRef,
    InvariantId::LegislationLogPersonRef,
    InvariantId::PensionOriginRef,
    InvariantId::DroitsReversionPersonRef,
    InvariantId::DroitsReversionOriginRef,
    InvariantId::DroitsAgircArrcoPersonRef,
    InvariantId::AllocationPersonRef,
    InvariantId::DroitsFpPersonRef,
    InvariantId::ReductionCumulPersonRef,
    InvariantId::DroitsCumulPersonRef,
    InvariantId::AgeOutOfRange,
    InvariantId::DeathDateOutOfRange,
    InvariantId::PlannedRetirementInvalid,
    InvariantId::SearchSinceInvalid,
    InvariantId::MinorAwayFromParents,
    InvariantId::PlannedEffetRgInvalid,
    InvariantId::PlannedProgressiveInvalid,
    InvariantId::EffetSalaireOutOfRange,
    InvariantId::ArriveeInconsistent,
    InvariantId::RangAvpfOutOfRange,
    InvariantId::UnionSamePerson,
    InvariantId::UnionEmpty,
    InvariantId::UnionAfterAsOf,
    InvariantId::UnionEndReasonMismatch,
    InvariantId::UnionWidowhoodWithoutDeath,
    InvariantId::UnionPartnerNotAdult,
    InvariantId::UnionPartnerDeadDuringUnion,
    InvariantId::UnionOverlap,
    InvariantId::UnionMarriageOutOfRange,
    InvariantId::UnionSplitHousehold,
    InvariantId::ParentAgeGap,
    InvariantId::FiliationDuplicate,
    InvariantId::EpisodeEmpty,
    InvariantId::EpisodeBeforeBirth,
    InvariantId::EpisodeAfterDeath,
    InvariantId::EpisodeAfterAsOf,
    InvariantId::EpisodeOverlap,
    InvariantId::EpisodeOrder,
    InvariantId::EpisodeWageNegative,
    InvariantId::WageOutsideEmployment,
    InvariantId::RetirementBeforeMinAge,
    InvariantId::RetirementNotFirstOfMonth,
    InvariantId::DroitsRgYearOutOfRange,
    InvariantId::DroitsRgYearOrder,
    InvariantId::TrimestresOutOfRange,
    InvariantId::SalairePorteAuCompteNegative,
    InvariantId::DroitsRgBeforeReplay,
    InvariantId::PensionBeforeMinAge,
    InvariantId::PensionAfterAsOf,
    InvariantId::PensionAfterDeath,
    InvariantId::PensionAmountNegative,
    InvariantId::PensionDuplicate,
    InvariantId::PensionBeforeReplay,
    InvariantId::PensionAmountAtStartNegative,
    InvariantId::PensionComponentNegative,
    InvariantId::PensionBaseTauxPleinBelowBase,
    InvariantId::PensionOriginMismatch,
    InvariantId::EpisodeGap,
    InvariantId::AliveWithoutOpenEpisode,
    InvariantId::AlignmentLogOverlap,
    InvariantId::AlignmentLogInconsistent,
    InvariantId::LegislationLogInconsistent,
    InvariantId::MatchingLogInconsistent,
    InvariantId::DroitsRgMissingYear,
    InvariantId::DroitsRgOutsideHistory,
    InvariantId::RetirementWithoutPension,
    InvariantId::PensionWithoutRetirement,
    InvariantId::ReversionWithoutDroit,
    InvariantId::DroitsReversionWithoutPension,
    InvariantId::DroitsReversionWithoutMarriage,
    InvariantId::DroitsRgWithoutPrivateActivity,
    InvariantId::DroitsReversionDuplicate,
    InvariantId::DroitsReversionOriginAlive,
    InvariantId::DroitsReversionInconsistent,
    InvariantId::DroitsReversionBeforeReplay,
    InvariantId::ReversionPubliqueMismatch,
    InvariantId::ReversionPubliqueNonSuspendue,
    InvariantId::DroitsAgircArrcoYearOutOfRange,
    InvariantId::DroitsAgircArrcoYearOrder,
    InvariantId::PointsNegative,
    InvariantId::DroitsAgircArrcoBeforeReplay,
    InvariantId::DroitsAgircArrcoMissingYear,
    InvariantId::DroitsAgircArrcoOutsideHistory,
    InvariantId::PensionPointsInconsistent,
    InvariantId::PensionMinimumInconsistent,
    InvariantId::PensionEndInconsistent,
    InvariantId::ReversionAgircArrcoWithoutMarriage,
    InvariantId::PensionCapitalInconsistent,
    InvariantId::PensionTrimestresManquantsInconsistent,
    InvariantId::PensionProgressiveInconsistent,
    InvariantId::PensionProgressiveMismatch,
    InvariantId::PensionAgircArrcoMissing,
    InvariantId::PensionAgircArrcoWithoutDroits,
    InvariantId::AllocationInconsistent,
    InvariantId::AllocationOverlap,
    InvariantId::AllocationBeforeReplay,
    InvariantId::DroitsFpYearOutOfRange,
    InvariantId::DroitsFpYearOrder,
    InvariantId::DroitsFpInconsistent,
    InvariantId::VersantMismatch,
    InvariantId::DebutActiviteInconsistent,
    InvariantId::DepartAnticipeInconsistent,
    InvariantId::InaptitudeInconsistent,
    InvariantId::DateDepartMismatch,
    InvariantId::EpisodeAfterDepart,
    InvariantId::QuotiteOutOfRange,
    InvariantId::EmploiProgressifInconsistent,
    InvariantId::EmploiProgressifSansPension,
    InvariantId::DroitsFpBeforeReplay,
    InvariantId::DroitsFpMissingYear,
    InvariantId::DroitsFpOutsideHistory,
    InvariantId::PensionPubliqueMismatch,
    InvariantId::PensionRafpMismatch,
    InvariantId::ReductionCumulYearOutOfRange,
    InvariantId::ReductionCumulDuplicate,
    InvariantId::ReductionCumulInconsistent,
    InvariantId::ReductionCumulBeforeReplay,
    InvariantId::ReductionCumulMissing,
    InvariantId::ReductionCumulOutsideHistory,
    InvariantId::DroitsCumulYearOutOfRange,
    InvariantId::DroitsCumulDuplicate,
    InvariantId::DroitsCumulInconsistent,
    InvariantId::DroitsCumulBeforeReplay,
    InvariantId::NouvellePensionInconsistent,
    InvariantId::DroitsCumulOutsideHistory,
    InvariantId::NouvellePensionWithoutDroits,
};

/// Invariants propres à une population avant le rejeu des droits : contrôlés
/// seulement par validate(const PopulationBeforeReplay&).
inline constexpr std::array kBeforeReplayInvariants{
    InvariantId::DroitsRgBeforeReplay,
    InvariantId::PensionBeforeReplay,
    InvariantId::DroitsReversionBeforeReplay,
    InvariantId::DroitsAgircArrcoBeforeReplay,
    InvariantId::AllocationBeforeReplay,
    InvariantId::DroitsFpBeforeReplay,
    InvariantId::ReductionCumulBeforeReplay,
    InvariantId::DroitsCumulBeforeReplay,
};

/// Cohérence des droits et des pensions avec les épisodes (tâche 9) : contrôlés
/// seulement par validate_droits, testés directement (tests/population/
/// test_replay.cpp), hors du harnais des mutateurs : la greffe et le générateur
/// de propriétés de la tâche 3 produisent des droits et des pensions sans lien
/// avec les épisodes.
inline constexpr std::array kDroitsCoherenceInvariants{
    InvariantId::DroitsRgMissingYear,
    InvariantId::DroitsRgOutsideHistory,
    InvariantId::RetirementWithoutPension,
    InvariantId::PensionWithoutRetirement,
    InvariantId::ReversionWithoutDroit,
    InvariantId::DroitsReversionWithoutPension,
    InvariantId::DroitsReversionWithoutMarriage,
    InvariantId::DroitsRgWithoutPrivateActivity,
    InvariantId::DroitsAgircArrcoMissingYear,
    InvariantId::DroitsAgircArrcoOutsideHistory,
    InvariantId::PensionAgircArrcoMissing,
    InvariantId::PensionAgircArrcoWithoutDroits,
    InvariantId::ReversionAgircArrcoWithoutMarriage,
    InvariantId::DroitsFpMissingYear,
    InvariantId::DroitsFpOutsideHistory,
    InvariantId::PensionPubliqueMismatch,
    InvariantId::PensionRafpMismatch,
    InvariantId::ReversionPubliqueMismatch,
    InvariantId::ReversionPubliqueNonSuspendue,
    InvariantId::ReductionCumulMissing,
    InvariantId::ReductionCumulOutsideHistory,
    InvariantId::DroitsCumulOutsideHistory,
    InvariantId::NouvellePensionWithoutDroits,
    InvariantId::PensionProgressiveMismatch,
    InvariantId::EmploiProgressifSansPension,
};

/// Nom stable de l'invariant (messages, journaux).
[[nodiscard]] std::string_view invariant_name(InvariantId id) noexcept;

/// Entité fautive. L'ordre des alternatives suit ViolationEntity.
using EntityRef =
    std::variant<PersonId, UnionId, FiliationId, EpisodeId, DroitsRgId, PensionId, AlignmentLogId, LegislationLogId,
                 MatchingLogId, DroitsReversionId, DroitsAgircArrcoId, AllocationId, DroitsFpId, ReductionCumulId,
                 DroitsCumulId>;

enum class ViolationEntity : std::uint8_t {
    Person = 0,
    Union = 1,
    Filiation = 2,
    Episode = 3,
    DroitsRg = 4,
    Pension = 5,
    AlignmentLog = 6,
    LegislationLog = 7,
    MatchingLog = 8,
    DroitsReversion = 9,
    DroitsAgircArrco = 10,
    Allocation = 11,
    DroitsFp = 12,
    ReductionCumul = 13,
    DroitsCumul = 14,
};

/// Type d'entité signalée pour un invariant donné.
[[nodiscard]] ViolationEntity entity_of(InvariantId id) noexcept;

struct Violation {
    InvariantId invariant;
    EntityRef entity;

    friend auto operator<=>(const Violation&, const Violation&) = default;
};

/// Bornes de plausibilité. Ce ne sont pas des règles de droit : l'âge minimal de
/// liquidation légal, qui dépend de la génération, est contrôlé par l'audit
/// législatif (legislation/audit.hpp), qui rejoue chaque liquidation.
struct ValidationBounds {
    std::chrono::years max_age{120};
    std::chrono::years min_union_age{18};  // majorité : aussi la fin de la garde (MinorAwayFromParents)
    std::chrono::years min_parent_gap{14};
    std::chrono::years max_parent_gap{60};
    std::chrono::years min_liquidation_age{55};
    /// Une réversion suppose un mariage, donc la majorité. L'âge légal (55 ans) est un
    /// levier de réforme : l'audit le contrôle.
    std::chrono::years min_reversion_age{18};
    std::chrono::years min_allocation_age{legislation::kAgeExamenAspa};
};

/// Toutes les violations d'invariants, triées (invariant, entité) et sans doublon.
/// Socle commun à toutes les phases (kBeforeReplayInvariants exclus).
[[nodiscard]] std::vector<Violation> validate(const Population& pop, const ValidationBounds& bounds = {});

/// Cohérence des droits et des pensions avec les épisodes (kDroitsCoherenceInvariants),
/// sans backend législatif : quelles lignes doivent exister, pas leurs valeurs
/// (celles-ci relèvent de l'audit, legislation/audit.hpp).
///   - une ligne DroitsRg par année civile passée (< année d'as_of) qui contient au
///     moins un jour d'épisode hors retraite, et aucune autre ;
///   - une ligne DroitsAgircArrco par année civile passée qui contient au moins un jour
///     d'emploi privé, ou de chômage indemnisé dont le dernier emploi est privé ;
///   - une ligne DroitsFp par année civile passée qui contient au moins un jour d'emploi
///     public ;
///   - au moins une pension de base de droit propre le jour de chaque départ (épisode
///     Retirement), et aucune pension propre avant. Une pension du régime général peut suivre
///     le départ, ou ne pas exister encore : elle attend le taux plein ;
///   - une pension Agirc-Arrco de droit propre à la date de celle du régime général, pour qui a
///     des points, et réciproquement ;
///   - une réversion par droit à réversion ouvert (DroitsReversion), de mêmes régime, type et
///     date, et réciproquement ; un mariage entre le bénéficiaire et le défunt par droit ;
///   - fonction publique et RAFP : une ligne suspendue quand le droit l'est, et aucune rente
///     servie à qui vit en couple ;
///   - une ligne ReductionsCumul par année civile passée que touche un emploi commencé après le
///     départ, si une pension de base de droit propre a pris effet avant la fin de l'année ;
///   - des lignes DroitsCumul, année après année, pour un seul emploi privé d'après le départ ; une
///     nouvelle pension les suit, avec tous leurs points à l'Agirc-Arrco.
/// Ne s'applique qu'à une population rejouée. Triées, sans doublon.
[[nodiscard]] std::vector<Violation> validate_droits(const Population& pop);

/// Population avant le rejeu des droits (tâche 9) : le socle commun, plus
/// kBeforeReplayInvariants (tables de droits, de pensions et d'allocations vides). Plus strict que
/// validate(const Population&), jamais moins.
[[nodiscard]] std::vector<Violation> validate(const PopulationBeforeReplay& pop,
                                              const ValidationBounds& bounds = {});

}  // namespace microsim
