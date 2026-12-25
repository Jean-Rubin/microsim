#pragma once

// Rapport de couverture : combien de fois chaque situation apparaît dans une
// population (cas limites et variété des épisodes, SPEC.md § 4.3).
//
// C'est un observateur indépendant du générateur : il compte ce qui est
// réellement dans les tables, occurrences naturelles comprises, et non ce que le
// générateur a voulu produire. Linéaire en la taille de la population (index CSR).
//
// Ajouter un cas :
//   1. un énumérateur, à la suite, avec la valeur suivante ;
//   2. un `case` dans coverage_case_name() (switch sans default : -Wswitch) ;
//   3. l'ajouter à kAllCoverageCases (test_coverage.cpp vérifie l'exhaustivité) ;
//   4. son comptage dans src/population/coverage.cpp.

#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace microsim {

/// Situations comptées. Valeurs contiguës à partir de 0 : elles indexent le rapport.
enum class CoverageCase : std::uint8_t {
    // Cas limites produits volontairement.
    BirthFeb29 = 0,           // personnes nées un 29 février
    BirthJan1 = 1,            // personnes nées un 1er janvier
    Twins = 2,                // enfants dont un frère ou une sœur (parent commun) est né le même jour
    UnionAtMinAge = 3,        // unions dont un partenaire a exactement l'âge minimal au début
    ParentGapAtMin = 4,       // filiations à l'écart d'âge minimal exact
    ParentGapAtMax = 5,       // filiations à l'écart d'âge maximal exact
    RepartneringSameDay = 6,  // unions commençant le jour de la fin d'une union du même partenaire
    BirthOnUnionStart = 7,    // enfants nés le jour du début de l'union de leurs deux parents
    BirthOnPartnerDeath = 8,  // enfants nés le jour du décès d'un parent, fin de l'union par veuvage
    RetirementAtMinAge = 9,   // retraites au premier 1er du mois après l'âge minimal de départ
    // Épisodes.
    SeveralEpisodesInYear = 10,  // personnes avec au moins 2 épisodes commencés une même année civile
    ThreeEpisodesInYear = 11,    // … au moins 3
    EmploymentPrivate = 12,      // épisodes, par état
    EmploymentFpSedentaire = 13,
    EmploymentFpActive = 14,
    UnemploymentCompensated = 15,
    UnemploymentUncompensated = 16,
    SicknessDisability = 17,
    Studies = 18,
    Inactivity = 19,
    Retirement = 20,
    CareerStartBefore20 = 21,  // personnes dont le premier emploi commence avant 20 ans
    Interruption = 22,         // personnes passées d'un emploi à un non-emploi puis à un emploi
    RetiredAtT0 = 23,          // personnes vivantes en retraite à la date d'observation
    // Unions et familles.
    DeceasedSpouse = 24,     // unions terminées par veuvage (conjoint décédé gardé)
    Separation = 25,         // unions terminées par séparation
    Repartnering = 26,       // personnes ayant au moins deux unions
    MarriedUnion = 27,       // unions avec mariage
    UnmarriedUnion = 28,     // unions sans mariage
    DeceasedChild = 29,      // enfants décédés avant la date d'observation
    ChildLeftHome = 30,      // enfants vivants majeurs, hors du ménage de chacun de leurs parents
    SingleParent = 31,       // personnes vivantes sans union en cours, avec un enfant vivant dans leur ménage
    // Familles et ménages (J2, tâche 5).
    BlendedFamily = 32,         // couples en cours, un enfant mineur d'un seul des deux dans leur ménage
    WidowedWithMinor = 33,      // personnes seules après un veuvage, un de leurs enfants mineur dans leur ménage
    AdultChildAtHome = 34,      // enfants vivants majeurs, dans le ménage d'un parent vivant
    ChildrenOfSeveralCouples = 35, // personnes vivantes avec des enfants de deux autres parents ou plus
    FullOrphanMinor = 36,       // mineurs vivants dont aucun parent connu n'est vivant (absents à T0)
};

inline constexpr std::size_t kCoverageCaseCount = 37;

inline constexpr std::array<CoverageCase, kCoverageCaseCount> kAllCoverageCases{
    CoverageCase::BirthFeb29,
    CoverageCase::BirthJan1,
    CoverageCase::Twins,
    CoverageCase::UnionAtMinAge,
    CoverageCase::ParentGapAtMin,
    CoverageCase::ParentGapAtMax,
    CoverageCase::RepartneringSameDay,
    CoverageCase::BirthOnUnionStart,
    CoverageCase::BirthOnPartnerDeath,
    CoverageCase::RetirementAtMinAge,
    CoverageCase::SeveralEpisodesInYear,
    CoverageCase::ThreeEpisodesInYear,
    CoverageCase::EmploymentPrivate,
    CoverageCase::EmploymentFpSedentaire,
    CoverageCase::EmploymentFpActive,
    CoverageCase::UnemploymentCompensated,
    CoverageCase::UnemploymentUncompensated,
    CoverageCase::SicknessDisability,
    CoverageCase::Studies,
    CoverageCase::Inactivity,
    CoverageCase::Retirement,
    CoverageCase::CareerStartBefore20,
    CoverageCase::Interruption,
    CoverageCase::RetiredAtT0,
    CoverageCase::DeceasedSpouse,
    CoverageCase::Separation,
    CoverageCase::Repartnering,
    CoverageCase::MarriedUnion,
    CoverageCase::UnmarriedUnion,
    CoverageCase::DeceasedChild,
    CoverageCase::ChildLeftHome,
    CoverageCase::SingleParent,
    CoverageCase::BlendedFamily,
    CoverageCase::WidowedWithMinor,
    CoverageCase::AdultChildAtHome,
    CoverageCase::ChildrenOfSeveralCouples,
    CoverageCase::FullOrphanMinor,
};

/// Nom stable du cas (rapports, messages).
[[nodiscard]] std::string_view coverage_case_name(CoverageCase c) noexcept;

/// Seuils qui définissent certains cas. Ce ne sont pas des règles de droit.
struct CoverageThresholds {
    ValidationBounds bounds{};                    // âge minimal d'union, écarts parent-enfant
    std::chrono::years min_retirement_age{62};    // RetirementAtMinAge
    std::chrono::years early_career_age{20};      // CareerStartBefore20
};

struct CoverageReport {
    std::array<std::uint64_t, kCoverageCaseCount> counts{};

    [[nodiscard]] std::uint64_t operator[](CoverageCase c) const noexcept {
        return counts[static_cast<std::size_t>(c)];
    }
};

[[nodiscard]] CoverageReport coverage(const Population& pop, const CoverageThresholds& thresholds = {});

/// Tableau lisible, une ligne par cas : nom et compte.
[[nodiscard]] std::string format(const CoverageReport& report);

// --- Réversion du régime général (J2, tâche 9) ----------------------------------------
//
// Rapport à part : ces situations n'existent qu'après le rejeu et, pour plusieurs,
// après quelques années simulées. Le générateur ne donne à T0 ni assuré décédé marié
// plusieurs fois, ni décès de deux conjoints.

enum class ReversionCase : std::uint8_t {
    OpenedInYearOfDeath = 0,     // droits ouverts l'année du décès de l'assuré
    BothSpousesDeadSameYear = 1,  // couples mariés dont les deux conjoints meurent la même année civile
    WidowedBefore55 = 2,         // droits d'un bénéficiaire de moins de 55 ans au décès
    OpenedAfterWaiting55 = 3,    // … ouverts depuis
    SeveralAyantsDroit = 4,      // assurés décédés avec au moins deux ayants droit
    ReportDePart = 5,            // droits ouverts dont un autre ayant droit est mort depuis l'ouverture
    SeveralReversions = 6,       // bénéficiaires d'au moins deux réversions ouvertes
    DefuntSansPension = 7,       // droits ouverts d'un assuré mort sans pension
    RessourcesTropElevees = 8,   // droits ouverts plus d'un mois après la première date possible : demandes rejetées
    DefinitiveReduite = 9,       // réversions réduites à titre définitif
    Eteinte = 10,                // réversions suspendues à la date définitive
    SurvivantEnMenage = 11,      // droits ouverts d'un bénéficiaire vivant remis en couple
};
inline constexpr std::size_t kReversionCaseCount = 12;

[[nodiscard]] std::string_view reversion_case_name(ReversionCase c) noexcept;

using ReversionCoverage = std::array<std::uint64_t, kReversionCaseCount>;

[[nodiscard]] ReversionCoverage reversion_coverage(const Population& pop);

/// Situations d'ASPA (J3, tâche 10), comptées en fin de simulation.
enum class AspaCase : std::uint8_t {
    Seul = 0,               // allocataires vivants, sans partenaire
    CoupleUnAllocataire = 1,
    CoupleDeuxAllocataires = 2,
    AvecReversion = 3,      // allocataires vivants, veufs ou divorcés, qui ont une réversion
    SansPension = 4,        // allocataires, vivants ou non, sans aucune pension
    SansCarriere = 5,       // … ni aucun jour d'emploi : aucun dans la population synthétique,
                            // où chacun a au moins un emploi (EAD-035)
    Close = 6,              // périodes closes du vivant de l'allocataire
    Reprise = 7,            // personnes dont l'allocation a repris après une interruption
    ServieAuDeces = 8,      // périodes en cours au décès
};
inline constexpr std::size_t kAspaCaseCount = 9;

[[nodiscard]] std::string_view aspa_case_name(AspaCase c) noexcept;

using AspaCoverage = std::array<std::uint64_t, kAspaCaseCount>;

[[nodiscard]] AspaCoverage aspa_coverage(const Population& pop);

}  // namespace microsim
