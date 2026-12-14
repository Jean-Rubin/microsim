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

    // Personnes.
    AgeOutOfRange = 20,        // naissance > as_of, ou âge à min(décès, as_of) > max_age
    DeathDateOutOfRange = 21,  // décès < naissance, ou décès > as_of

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
    RetirementBeforeMinAge = 58,     // début d'un épisode Retirement < naissance + min_liquidation_age
    RetirementNotFirstOfMonth = 59,  // début d'un épisode Retirement hors du 1er du mois (SPEC.md § 3.3)

    // Droits au régime général.
    DroitsRgYearOutOfRange = 60,  // année < naissance, >= année d'as_of, ou > année du décès
    DroitsRgYearOrder = 61,       // années d'une personne non strictement croissantes
    TrimestresOutOfRange = 62,    // cotisés ou assimilés < 0, ou leur somme > 4 sur une année
    SalairePorteAuCompteNegative = 63,
    DroitsRgBeforeReplay = 64,  // ligne de droits avant le rejeu (PopulationBeforeReplay seulement)

    // Pensions.
    PensionBeforeMinAge = 70,
    PensionAfterAsOf = 71,
    PensionAfterDeath = 72,
    PensionAmountNegative = 73,
    PensionDuplicate = 74,      // même (personne, régime, type) deux fois (la seconde ligne)
    PensionBeforeReplay = 75,   // pension avant le rejeu (PopulationBeforeReplay seulement)

    // Épisodes (suite ; le groupe 50 est plein). Carrières continues (tâche 6).
    EpisodeGap = 80,               // trou entre la fin des épisodes précédents et le début de celui-ci
    AliveWithoutOpenEpisode = 81,  // personne vivante, avec au moins un épisode, sans épisode en cours

    // Journal d'alignement (tâche 7).
    AlignmentLogOverlap = 90,       // bande qui chevauche une précédente de même (année, événement, sexe)
    AlignmentLogInconsistent = 91,  // année >= année d'as_of, âges hors [0, 120] ou inversés,
                                    // effectifs négatifs, θ non fini ou <= 0, statut contraire aux comptes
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
    InvariantId::AgeOutOfRange,
    InvariantId::DeathDateOutOfRange,
    InvariantId::UnionSamePerson,
    InvariantId::UnionEmpty,
    InvariantId::UnionAfterAsOf,
    InvariantId::UnionEndReasonMismatch,
    InvariantId::UnionWidowhoodWithoutDeath,
    InvariantId::UnionPartnerNotAdult,
    InvariantId::UnionPartnerDeadDuringUnion,
    InvariantId::UnionOverlap,
    InvariantId::UnionMarriageOutOfRange,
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
    InvariantId::EpisodeGap,
    InvariantId::AliveWithoutOpenEpisode,
    InvariantId::AlignmentLogOverlap,
    InvariantId::AlignmentLogInconsistent,
};

/// Invariants propres à une population avant le rejeu des droits : contrôlés
/// seulement par validate(const PopulationBeforeReplay&).
inline constexpr std::array kBeforeReplayInvariants{
    InvariantId::DroitsRgBeforeReplay,
    InvariantId::PensionBeforeReplay,
};

/// Nom stable de l'invariant (messages, journaux).
[[nodiscard]] std::string_view invariant_name(InvariantId id) noexcept;

/// Entité fautive. L'ordre des alternatives suit ViolationEntity.
using EntityRef = std::variant<PersonId, UnionId, FiliationId, EpisodeId, DroitsRgId, PensionId, AlignmentLogId>;

enum class ViolationEntity : std::uint8_t {
    Person = 0,
    Union = 1,
    Filiation = 2,
    Episode = 3,
    DroitsRg = 4,
    Pension = 5,
    AlignmentLog = 6,
};

/// Type d'entité signalée pour un invariant donné.
[[nodiscard]] ViolationEntity entity_of(InvariantId id) noexcept;

struct Violation {
    InvariantId invariant;
    EntityRef entity;

    friend auto operator<=>(const Violation&, const Violation&) = default;
};

/// Bornes de plausibilité. Ce ne sont pas des règles de droit : l'âge minimal de
/// liquidation légal, qui dépend de la génération, sera contrôlé à la tâche 9.
struct ValidationBounds {
    std::chrono::years max_age{120};
    std::chrono::years min_union_age{18};
    std::chrono::years min_parent_gap{14};
    std::chrono::years max_parent_gap{60};
    std::chrono::years min_liquidation_age{55};
};

/// Toutes les violations d'invariants, triées (invariant, entité) et sans doublon.
/// Socle commun à toutes les phases (kBeforeReplayInvariants exclus).
[[nodiscard]] std::vector<Violation> validate(const Population& pop, const ValidationBounds& bounds = {});

/// Population avant le rejeu des droits (tâche 9) : le socle commun, plus
/// kBeforeReplayInvariants (tables DroitsRg et Pensions vides). Plus strict que
/// validate(const Population&), jamais moins.
[[nodiscard]] std::vector<Violation> validate(const PopulationBeforeReplay& pop,
                                              const ValidationBounds& bounds = {});

}  // namespace microsim
