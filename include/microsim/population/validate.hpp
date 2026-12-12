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

    // Droits au régime général.
    DroitsRgYearOutOfRange = 60,  // année < naissance, >= année d'as_of, ou > année du décès
    DroitsRgYearOrder = 61,       // années d'une personne non strictement croissantes
    TrimestresOutOfRange = 62,    // hors [0, 4] sur une année
    SalairePorteAuCompteNegative = 63,

    // Pensions.
    PensionBeforeMinAge = 70,
    PensionAfterAsOf = 71,
    PensionAfterDeath = 72,
    PensionAmountNegative = 73,
    PensionDuplicate = 74,  // même (personne, régime, type) deux fois (la seconde ligne)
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
    InvariantId::DroitsRgYearOutOfRange,
    InvariantId::DroitsRgYearOrder,
    InvariantId::TrimestresOutOfRange,
    InvariantId::SalairePorteAuCompteNegative,
    InvariantId::PensionBeforeMinAge,
    InvariantId::PensionAfterAsOf,
    InvariantId::PensionAfterDeath,
    InvariantId::PensionAmountNegative,
    InvariantId::PensionDuplicate,
};

/// Nom stable de l'invariant (messages, journaux).
[[nodiscard]] std::string_view invariant_name(InvariantId id) noexcept;

/// Entité fautive. L'ordre des alternatives suit ViolationEntity.
using EntityRef = std::variant<PersonId, UnionId, FiliationId, EpisodeId, DroitsRgId, PensionId>;

enum class ViolationEntity : std::uint8_t {
    Person = 0,
    Union = 1,
    Filiation = 2,
    Episode = 3,
    DroitsRg = 4,
    Pension = 5,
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
[[nodiscard]] std::vector<Violation> validate(const Population& pop, const ValidationBounds& bounds = {});

}  // namespace microsim
