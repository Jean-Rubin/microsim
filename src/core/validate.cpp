#include "microsim/population/validate.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/population/points_agirc.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// Organisation et complexité
// --------------------------
// Phase A (structurelle) : intégrité des références. Une ligne dont une
// référence est invalide est retirée de la phase B (masque `ok`), de même qu'une
// union dont les deux partenaires sont identiques : on ne lit jamais hors bornes
// et une erreur de référence ne provoque pas de violations en cascade.
//
// Phase B (sémantique) : contrôles ligne à ligne, puis contrôles par personne à
// l'aide d'index CSR (GroupIndex, tri par dénombrement en O(P + n)).
//
// Coût, pour P personnes et n lignes au total :
//   - population valide : O(P + n) ;
//   - au pire : O(n log n), à cause du tri par date de début des groupes
//     d'épisodes mal ordonnés et des unions de chaque personne, des tris de
//     petits groupes (doublons de filiations et de pensions) et du tri final
//     des violations.

namespace microsim {

std::string_view invariant_name(InvariantId id) noexcept {
    switch (id) {
        case InvariantId::PersonHouseholdRef: return "PersonHouseholdRef";
        case InvariantId::UnionPartnerARef: return "UnionPartnerARef";
        case InvariantId::UnionPartnerBRef: return "UnionPartnerBRef";
        case InvariantId::FiliationParentRef: return "FiliationParentRef";
        case InvariantId::FiliationChildRef: return "FiliationChildRef";
        case InvariantId::EpisodePersonRef: return "EpisodePersonRef";
        case InvariantId::DroitsRgPersonRef: return "DroitsRgPersonRef";
        case InvariantId::PensionPersonRef: return "PensionPersonRef";
        case InvariantId::LegislationLogPersonRef: return "LegislationLogPersonRef";
        case InvariantId::PlannedRetirementInvalid: return "PlannedRetirementInvalid";
        case InvariantId::SearchSinceInvalid: return "SearchSinceInvalid";
        case InvariantId::MinorAwayFromParents: return "MinorAwayFromParents";
        case InvariantId::PlannedEffetRgInvalid: return "PlannedEffetRgInvalid";
        case InvariantId::PlannedProgressiveInvalid: return "PlannedProgressiveInvalid";
        case InvariantId::EffetSalaireOutOfRange: return "EffetSalaireOutOfRange";
        case InvariantId::ArriveeInconsistent: return "ArriveeInconsistent";
        case InvariantId::RangAvpfOutOfRange: return "RangAvpfOutOfRange";
        case InvariantId::InaptitudeInconsistent: return "InaptitudeInconsistent";
        case InvariantId::UnionSplitHousehold: return "UnionSplitHousehold";
        case InvariantId::AgeOutOfRange: return "AgeOutOfRange";
        case InvariantId::DeathDateOutOfRange: return "DeathDateOutOfRange";
        case InvariantId::UnionSamePerson: return "UnionSamePerson";
        case InvariantId::UnionEmpty: return "UnionEmpty";
        case InvariantId::UnionAfterAsOf: return "UnionAfterAsOf";
        case InvariantId::UnionEndReasonMismatch: return "UnionEndReasonMismatch";
        case InvariantId::UnionWidowhoodWithoutDeath: return "UnionWidowhoodWithoutDeath";
        case InvariantId::UnionPartnerNotAdult: return "UnionPartnerNotAdult";
        case InvariantId::UnionPartnerDeadDuringUnion: return "UnionPartnerDeadDuringUnion";
        case InvariantId::UnionOverlap: return "UnionOverlap";
        case InvariantId::UnionMarriageOutOfRange: return "UnionMarriageOutOfRange";
        case InvariantId::ParentAgeGap: return "ParentAgeGap";
        case InvariantId::FiliationDuplicate: return "FiliationDuplicate";
        case InvariantId::EpisodeEmpty: return "EpisodeEmpty";
        case InvariantId::EpisodeBeforeBirth: return "EpisodeBeforeBirth";
        case InvariantId::EpisodeAfterDeath: return "EpisodeAfterDeath";
        case InvariantId::EpisodeAfterAsOf: return "EpisodeAfterAsOf";
        case InvariantId::EpisodeOverlap: return "EpisodeOverlap";
        case InvariantId::EpisodeOrder: return "EpisodeOrder";
        case InvariantId::EpisodeWageNegative: return "EpisodeWageNegative";
        case InvariantId::WageOutsideEmployment: return "WageOutsideEmployment";
        case InvariantId::RetirementBeforeMinAge: return "RetirementBeforeMinAge";
        case InvariantId::RetirementNotFirstOfMonth: return "RetirementNotFirstOfMonth";
        case InvariantId::DroitsRgYearOutOfRange: return "DroitsRgYearOutOfRange";
        case InvariantId::DroitsRgYearOrder: return "DroitsRgYearOrder";
        case InvariantId::TrimestresOutOfRange: return "TrimestresOutOfRange";
        case InvariantId::SalairePorteAuCompteNegative: return "SalairePorteAuCompteNegative";
        case InvariantId::DroitsRgBeforeReplay: return "DroitsRgBeforeReplay";
        case InvariantId::PensionBeforeMinAge: return "PensionBeforeMinAge";
        case InvariantId::PensionAfterAsOf: return "PensionAfterAsOf";
        case InvariantId::PensionAfterDeath: return "PensionAfterDeath";
        case InvariantId::PensionAmountNegative: return "PensionAmountNegative";
        case InvariantId::PensionAmountAtStartNegative: return "PensionAmountAtStartNegative";
        case InvariantId::PensionComponentNegative: return "PensionComponentNegative";
        case InvariantId::PensionBaseTauxPleinBelowBase: return "PensionBaseTauxPleinBelowBase";
        case InvariantId::PensionDuplicate: return "PensionDuplicate";
        case InvariantId::PensionBeforeReplay: return "PensionBeforeReplay";
        case InvariantId::EpisodeGap: return "EpisodeGap";
        case InvariantId::AliveWithoutOpenEpisode: return "AliveWithoutOpenEpisode";
        case InvariantId::AlignmentLogOverlap: return "AlignmentLogOverlap";
        case InvariantId::AlignmentLogInconsistent: return "AlignmentLogInconsistent";
        case InvariantId::LegislationLogInconsistent: return "LegislationLogInconsistent";
        case InvariantId::MatchingLogInconsistent: return "MatchingLogInconsistent";
        case InvariantId::DroitsRgMissingYear: return "DroitsRgMissingYear";
        case InvariantId::DroitsRgOutsideHistory: return "DroitsRgOutsideHistory";
        case InvariantId::RetirementWithoutPension: return "RetirementWithoutPension";
        case InvariantId::PensionWithoutRetirement: return "PensionWithoutRetirement";
        case InvariantId::PensionOriginRef: return "PensionOriginRef";
        case InvariantId::DroitsReversionPersonRef: return "DroitsReversionPersonRef";
        case InvariantId::DroitsReversionOriginRef: return "DroitsReversionOriginRef";
        case InvariantId::PensionOriginMismatch: return "PensionOriginMismatch";
        case InvariantId::ReversionWithoutDroit: return "ReversionWithoutDroit";
        case InvariantId::DroitsReversionWithoutPension: return "DroitsReversionWithoutPension";
        case InvariantId::DroitsReversionWithoutMarriage: return "DroitsReversionWithoutMarriage";
        case InvariantId::DroitsRgWithoutPrivateActivity: return "DroitsRgWithoutPrivateActivity";
        case InvariantId::DroitsReversionDuplicate: return "DroitsReversionDuplicate";
        case InvariantId::DroitsReversionOriginAlive: return "DroitsReversionOriginAlive";
        case InvariantId::DroitsReversionInconsistent: return "DroitsReversionInconsistent";
        case InvariantId::DroitsReversionBeforeReplay: return "DroitsReversionBeforeReplay";
        case InvariantId::ReversionPubliqueMismatch: return "ReversionPubliqueMismatch";
        case InvariantId::ReversionPubliqueNonSuspendue: return "ReversionPubliqueNonSuspendue";
        case InvariantId::DroitsAgircArrcoPersonRef: return "DroitsAgircArrcoPersonRef";
        case InvariantId::DroitsAgircArrcoYearOutOfRange: return "DroitsAgircArrcoYearOutOfRange";
        case InvariantId::DroitsAgircArrcoYearOrder: return "DroitsAgircArrcoYearOrder";
        case InvariantId::PointsNegative: return "PointsNegative";
        case InvariantId::DroitsAgircArrcoBeforeReplay: return "DroitsAgircArrcoBeforeReplay";
        case InvariantId::DroitsAgircArrcoMissingYear: return "DroitsAgircArrcoMissingYear";
        case InvariantId::DroitsAgircArrcoOutsideHistory: return "DroitsAgircArrcoOutsideHistory";
        case InvariantId::PensionMinimumInconsistent: return "PensionMinimumInconsistent";
        case InvariantId::PensionEndInconsistent: return "PensionEndInconsistent";
        case InvariantId::ReversionAgircArrcoWithoutMarriage: return "ReversionAgircArrcoWithoutMarriage";
        case InvariantId::PensionPointsInconsistent: return "PensionPointsInconsistent";
        case InvariantId::PensionAgircArrcoMissing: return "PensionAgircArrcoMissing";
        case InvariantId::PensionAgircArrcoWithoutDroits: return "PensionAgircArrcoWithoutDroits";
        case InvariantId::AllocationPersonRef: return "AllocationPersonRef";
        case InvariantId::AllocationInconsistent: return "AllocationInconsistent";
        case InvariantId::AllocationOverlap: return "AllocationOverlap";
        case InvariantId::AllocationBeforeReplay: return "AllocationBeforeReplay";
        case InvariantId::DroitsFpPersonRef: return "DroitsFpPersonRef";
        case InvariantId::DroitsFpYearOutOfRange: return "DroitsFpYearOutOfRange";
        case InvariantId::DroitsFpYearOrder: return "DroitsFpYearOrder";
        case InvariantId::DroitsFpInconsistent: return "DroitsFpInconsistent";
        case InvariantId::VersantMismatch: return "VersantMismatch";
        case InvariantId::DroitsFpBeforeReplay: return "DroitsFpBeforeReplay";
        case InvariantId::DroitsFpMissingYear: return "DroitsFpMissingYear";
        case InvariantId::DroitsFpOutsideHistory: return "DroitsFpOutsideHistory";
        case InvariantId::PensionPubliqueMismatch: return "PensionPubliqueMismatch";
        case InvariantId::PensionCapitalInconsistent: return "PensionCapitalInconsistent";
        case InvariantId::PensionTrimestresManquantsInconsistent: return "PensionTrimestresManquantsInconsistent";
        case InvariantId::PensionProgressiveInconsistent: return "PensionProgressiveInconsistent";
        case InvariantId::PensionProgressiveMismatch: return "PensionProgressiveMismatch";
        case InvariantId::ReductionCumulPersonRef: return "ReductionCumulPersonRef";
        case InvariantId::ReductionCumulYearOutOfRange: return "ReductionCumulYearOutOfRange";
        case InvariantId::ReductionCumulDuplicate: return "ReductionCumulDuplicate";
        case InvariantId::ReductionCumulInconsistent: return "ReductionCumulInconsistent";
        case InvariantId::ReductionCumulBeforeReplay: return "ReductionCumulBeforeReplay";
        case InvariantId::ReductionCumulMissing: return "ReductionCumulMissing";
        case InvariantId::ReductionCumulOutsideHistory: return "ReductionCumulOutsideHistory";
        case InvariantId::DroitsCumulPersonRef: return "DroitsCumulPersonRef";
        case InvariantId::DroitsCumulYearOutOfRange: return "DroitsCumulYearOutOfRange";
        case InvariantId::DroitsCumulDuplicate: return "DroitsCumulDuplicate";
        case InvariantId::DroitsCumulInconsistent: return "DroitsCumulInconsistent";
        case InvariantId::DroitsCumulBeforeReplay: return "DroitsCumulBeforeReplay";
        case InvariantId::DroitsCumulOutsideHistory: return "DroitsCumulOutsideHistory";
        case InvariantId::NouvellePensionInconsistent: return "NouvellePensionInconsistent";
        case InvariantId::NouvellePensionWithoutDroits: return "NouvellePensionWithoutDroits";
        case InvariantId::PensionRafpMismatch: return "PensionRafpMismatch";
        case InvariantId::DebutActiviteInconsistent: return "DebutActiviteInconsistent";
        case InvariantId::DepartAnticipeInconsistent: return "DepartAnticipeInconsistent";
        case InvariantId::DateDepartMismatch: return "DateDepartMismatch";
        case InvariantId::EpisodeAfterDepart: return "EpisodeAfterDepart";
        case InvariantId::QuotiteOutOfRange: return "QuotiteOutOfRange";
        case InvariantId::EmploiProgressifInconsistent: return "EmploiProgressifInconsistent";
        case InvariantId::EmploiProgressifSansPension: return "EmploiProgressifSansPension";
    }
    return {};
}

ViolationEntity entity_of(InvariantId id) noexcept {
    switch (id) {
        case InvariantId::PersonHouseholdRef:
        case InvariantId::AgeOutOfRange:
        case InvariantId::DeathDateOutOfRange:
        case InvariantId::AliveWithoutOpenEpisode:
        case InvariantId::PlannedRetirementInvalid:
        case InvariantId::SearchSinceInvalid:
        case InvariantId::MinorAwayFromParents:
        case InvariantId::PlannedEffetRgInvalid:
        case InvariantId::PlannedProgressiveInvalid:
        case InvariantId::EffetSalaireOutOfRange:
        case InvariantId::ArriveeInconsistent:
        case InvariantId::RangAvpfOutOfRange:
        case InvariantId::InaptitudeInconsistent:
        case InvariantId::DroitsRgMissingYear:
        case InvariantId::DroitsAgircArrcoMissingYear:
        case InvariantId::DroitsFpMissingYear:
        case InvariantId::VersantMismatch:
        case InvariantId::DebutActiviteInconsistent:
        case InvariantId::DepartAnticipeInconsistent:
        case InvariantId::DateDepartMismatch:
            return ViolationEntity::Person;
        case InvariantId::UnionPartnerARef:
        case InvariantId::UnionPartnerBRef:
        case InvariantId::UnionSamePerson:
        case InvariantId::UnionSplitHousehold:
        case InvariantId::UnionEmpty:
        case InvariantId::UnionAfterAsOf:
        case InvariantId::UnionEndReasonMismatch:
        case InvariantId::UnionWidowhoodWithoutDeath:
        case InvariantId::UnionPartnerNotAdult:
        case InvariantId::UnionPartnerDeadDuringUnion:
        case InvariantId::UnionOverlap:
        case InvariantId::UnionMarriageOutOfRange:
            return ViolationEntity::Union;
        case InvariantId::FiliationParentRef:
        case InvariantId::FiliationChildRef:
        case InvariantId::ParentAgeGap:
        case InvariantId::FiliationDuplicate:
            return ViolationEntity::Filiation;
        case InvariantId::EpisodePersonRef:
        case InvariantId::EpisodeEmpty:
        case InvariantId::EpisodeBeforeBirth:
        case InvariantId::EpisodeAfterDeath:
        case InvariantId::EpisodeAfterAsOf:
        case InvariantId::EpisodeOverlap:
        case InvariantId::EpisodeOrder:
        case InvariantId::EpisodeWageNegative:
        case InvariantId::WageOutsideEmployment:
        case InvariantId::RetirementBeforeMinAge:
        case InvariantId::RetirementNotFirstOfMonth:
        case InvariantId::EpisodeGap:
        case InvariantId::RetirementWithoutPension:
        case InvariantId::EpisodeAfterDepart:
        case InvariantId::QuotiteOutOfRange:
        case InvariantId::EmploiProgressifInconsistent:
        case InvariantId::EmploiProgressifSansPension:
            return ViolationEntity::Episode;
        case InvariantId::DroitsRgPersonRef:
        case InvariantId::DroitsRgYearOutOfRange:
        case InvariantId::DroitsRgYearOrder:
        case InvariantId::TrimestresOutOfRange:
        case InvariantId::SalairePorteAuCompteNegative:
        case InvariantId::DroitsRgBeforeReplay:
        case InvariantId::DroitsRgOutsideHistory:
        case InvariantId::DroitsRgWithoutPrivateActivity:
            return ViolationEntity::DroitsRg;
        case InvariantId::PensionPersonRef:
        case InvariantId::PensionBeforeMinAge:
        case InvariantId::PensionAfterAsOf:
        case InvariantId::PensionAfterDeath:
        case InvariantId::PensionAmountNegative:
        case InvariantId::PensionAmountAtStartNegative:
        case InvariantId::PensionComponentNegative:
        case InvariantId::PensionBaseTauxPleinBelowBase:
        case InvariantId::PensionDuplicate:
        case InvariantId::PensionBeforeReplay:
        case InvariantId::PensionWithoutRetirement:
        case InvariantId::PensionOriginRef:
        case InvariantId::PensionOriginMismatch:
        case InvariantId::ReversionWithoutDroit:
        case InvariantId::PensionMinimumInconsistent:
        case InvariantId::PensionEndInconsistent:
        case InvariantId::ReversionAgircArrcoWithoutMarriage:
        case InvariantId::PensionPointsInconsistent:
        case InvariantId::PensionAgircArrcoMissing:
        case InvariantId::PensionAgircArrcoWithoutDroits:
        case InvariantId::PensionPubliqueMismatch:
        case InvariantId::PensionCapitalInconsistent:
        case InvariantId::PensionTrimestresManquantsInconsistent:
        case InvariantId::PensionProgressiveInconsistent:
        case InvariantId::PensionProgressiveMismatch:
        case InvariantId::PensionRafpMismatch:
            return ViolationEntity::Pension;
        case InvariantId::DroitsReversionPersonRef:
        case InvariantId::DroitsReversionOriginRef:
        case InvariantId::DroitsReversionWithoutPension:
        case InvariantId::DroitsReversionWithoutMarriage:
        case InvariantId::DroitsReversionDuplicate:
        case InvariantId::DroitsReversionOriginAlive:
        case InvariantId::DroitsReversionInconsistent:
        case InvariantId::DroitsReversionBeforeReplay:
        case InvariantId::ReversionPubliqueMismatch:
        case InvariantId::ReversionPubliqueNonSuspendue:
            return ViolationEntity::DroitsReversion;
        case InvariantId::DroitsAgircArrcoPersonRef:
        case InvariantId::DroitsAgircArrcoYearOutOfRange:
        case InvariantId::DroitsAgircArrcoYearOrder:
        case InvariantId::PointsNegative:
        case InvariantId::DroitsAgircArrcoBeforeReplay:
        case InvariantId::DroitsAgircArrcoOutsideHistory:
            return ViolationEntity::DroitsAgircArrco;
        case InvariantId::AllocationPersonRef:
        case InvariantId::AllocationInconsistent:
        case InvariantId::AllocationOverlap:
        case InvariantId::AllocationBeforeReplay:
            return ViolationEntity::Allocation;
        case InvariantId::ReductionCumulPersonRef:
        case InvariantId::ReductionCumulYearOutOfRange:
        case InvariantId::ReductionCumulDuplicate:
        case InvariantId::ReductionCumulInconsistent:
        case InvariantId::ReductionCumulBeforeReplay:
        case InvariantId::ReductionCumulOutsideHistory:
            return ViolationEntity::ReductionCumul;
        case InvariantId::DroitsCumulPersonRef:
        case InvariantId::DroitsCumulYearOutOfRange:
        case InvariantId::DroitsCumulDuplicate:
        case InvariantId::DroitsCumulInconsistent:
        case InvariantId::DroitsCumulBeforeReplay:
        case InvariantId::DroitsCumulOutsideHistory:
            return ViolationEntity::DroitsCumul;
        case InvariantId::NouvellePensionInconsistent:
        case InvariantId::NouvellePensionWithoutDroits:
            return ViolationEntity::Pension;
        case InvariantId::ReductionCumulMissing:
            return ViolationEntity::Person;
        case InvariantId::DroitsFpPersonRef:
        case InvariantId::DroitsFpYearOutOfRange:
        case InvariantId::DroitsFpYearOrder:
        case InvariantId::DroitsFpInconsistent:
        case InvariantId::DroitsFpBeforeReplay:
        case InvariantId::DroitsFpOutsideHistory:
            return ViolationEntity::DroitsFp;
        case InvariantId::AlignmentLogOverlap:
        case InvariantId::AlignmentLogInconsistent:
            return ViolationEntity::AlignmentLog;
        case InvariantId::LegislationLogPersonRef:
        case InvariantId::LegislationLogInconsistent:
            return ViolationEntity::LegislationLog;
        case InvariantId::MatchingLogInconsistent:
            return ViolationEntity::MatchingLog;
    }
    return ViolationEntity::Person;
}

namespace {

// L'ordre des alternatives d'EntityRef suit ViolationEntity.
static_assert(std::is_same_v<std::variant_alternative_t<0, EntityRef>, PersonId>);
static_assert(std::is_same_v<std::variant_alternative_t<1, EntityRef>, UnionId>);
static_assert(std::is_same_v<std::variant_alternative_t<2, EntityRef>, FiliationId>);
static_assert(std::is_same_v<std::variant_alternative_t<3, EntityRef>, EpisodeId>);
static_assert(std::is_same_v<std::variant_alternative_t<4, EntityRef>, DroitsRgId>);
static_assert(std::is_same_v<std::variant_alternative_t<5, EntityRef>, PensionId>);
static_assert(std::is_same_v<std::variant_alternative_t<6, EntityRef>, AlignmentLogId>);
static_assert(std::is_same_v<std::variant_alternative_t<7, EntityRef>, LegislationLogId>);
static_assert(std::is_same_v<std::variant_alternative_t<8, EntityRef>, MatchingLogId>);
static_assert(std::is_same_v<std::variant_alternative_t<9, EntityRef>, DroitsReversionId>);
static_assert(std::is_same_v<std::variant_alternative_t<10, EntityRef>, DroitsAgircArrcoId>);
static_assert(std::is_same_v<std::variant_alternative_t<11, EntityRef>, AllocationId>);
static_assert(std::is_same_v<std::variant_alternative_t<12, EntityRef>, DroitsFpId>);
static_assert(std::is_same_v<std::variant_alternative_t<13, EntityRef>, ReductionCumulId>);
static_assert(std::is_same_v<std::variant_alternative_t<14, EntityRef>, DroitsCumulId>);

// --- Références : liste des contrôles et garde-fou de complétude ------------

template <class T>
inline constexpr bool is_id_v = false;
template <class Tag, class Rep>
inline constexpr bool is_id_v<Id<Tag, Rep>> = true;

template <ColumnTag C, InvariantId I>
struct RefCheck {
    using column = C;
    static constexpr InvariantId invariant = I;
};

using RefChecks = TypeList<RefCheck<persons::Household, InvariantId::PersonHouseholdRef>,
                           RefCheck<unions::PartnerA, InvariantId::UnionPartnerARef>,
                           RefCheck<unions::PartnerB, InvariantId::UnionPartnerBRef>,
                           RefCheck<filiations::Parent, InvariantId::FiliationParentRef>,
                           RefCheck<filiations::Child, InvariantId::FiliationChildRef>,
                           RefCheck<episodes::Person, InvariantId::EpisodePersonRef>,
                           RefCheck<droits_rg::Person, InvariantId::DroitsRgPersonRef>,
                           RefCheck<pensions::Person, InvariantId::PensionPersonRef>,
                           RefCheck<pensions::Origin, InvariantId::PensionOriginRef>,
                           RefCheck<droits_reversion::Person, InvariantId::DroitsReversionPersonRef>,
                           RefCheck<droits_reversion::Origin, InvariantId::DroitsReversionOriginRef>,
                           RefCheck<droits_agirc_arrco::Person, InvariantId::DroitsAgircArrcoPersonRef>,
                           RefCheck<droits_fp::Person, InvariantId::DroitsFpPersonRef>,
                           RefCheck<allocations::Person, InvariantId::AllocationPersonRef>,
                           RefCheck<reductions_cumul::Person, InvariantId::ReductionCumulPersonRef>,
                           RefCheck<droits_cumul::Person, InvariantId::DroitsCumulPersonRef>,
                           RefCheck<legislation_log::Person, InvariantId::LegislationLogPersonRef>>;

template <class C, class Checks>
inline constexpr bool is_checked_v = false;
template <class C, class... Rs>
inline constexpr bool is_checked_v<C, TypeList<Rs...>> = (std::same_as<C, typename Rs::column> || ...);

template <class Cols>
struct RefColumnsChecked;
template <class... Cs>
struct RefColumnsChecked<TypeList<Cs...>> {
    static constexpr bool value = ((!is_id_v<typename Cs::value_type> || is_checked_v<Cs, RefChecks>) && ...);
    static constexpr std::size_t count = (std::size_t{is_id_v<typename Cs::value_type>} + ... + 0);
};

template <class Tables>
struct AllRefColumns;
template <class... Ts>
struct AllRefColumns<TypeList<Ts...>> {
    static constexpr bool all_checked = (RefColumnsChecked<typename Ts::columns>::value && ...);
    static constexpr std::size_t count = (RefColumnsChecked<typename Ts::columns>::count + ... + 0);
};

template <class Checks>
inline constexpr std::size_t list_size_v = 0;
template <class... Rs>
inline constexpr std::size_t list_size_v<TypeList<Rs...>> = sizeof...(Rs);

static_assert(AllRefColumns<AllTables>::all_checked,
              "une colonne de type Id n'a pas de contrôle de référence : l'ajouter à RefChecks");
static_assert(AllRefColumns<AllTables>::count == list_size_v<RefChecks>,
              "RefChecks contient une colonne qui n'est pas une référence, ou un doublon");

// --- Contexte de validation ---------------------------------------------------

using Mask = std::vector<unsigned char>;  // 1 : la ligne passe à la phase B

struct Masks {
    Mask persons, unions, filiations, episodes, droits_rg, droits_agirc_arrco, droits_fp, pensions, droits_reversion,
        allocations, reductions_cumul, droits_cumul, legislation_log;

    Mask& of(Persons) noexcept { return persons; }
    Mask& of(Unions) noexcept { return unions; }
    Mask& of(Filiations) noexcept { return filiations; }
    Mask& of(Episodes) noexcept { return episodes; }
    Mask& of(DroitsRg) noexcept { return droits_rg; }
    Mask& of(DroitsAgircArrco) noexcept { return droits_agirc_arrco; }
    Mask& of(DroitsFp) noexcept { return droits_fp; }
    Mask& of(Pensions) noexcept { return pensions; }
    Mask& of(DroitsReversion) noexcept { return droits_reversion; }
    Mask& of(Allocations) noexcept { return allocations; }
    Mask& of(ReductionsCumul) noexcept { return reductions_cumul; }
    Mask& of(DroitsCumul) noexcept { return droits_cumul; }
    Mask& of(LegislationLog) noexcept { return legislation_log; }
};

template <class RowId>
bool ok(const Mask& m, RowId r) noexcept {
    return m[r.value()] != 0;
}

class Validator {
public:
    Validator(const Population& pop, const ValidationBounds& bounds)
        : pop_{pop},
          bounds_{bounds},
          as_of_{pop.as_of()},
          birth_{pop.get<persons::BirthDate>()},
          death_{pop.get<persons::DeathDate>()} {
        masks_.persons.assign(pop.size<Persons>(), 1);
        masks_.unions.assign(pop.size<Unions>(), 1);
        masks_.filiations.assign(pop.size<Filiations>(), 1);
        masks_.episodes.assign(pop.size<Episodes>(), 1);
        masks_.droits_rg.assign(pop.size<DroitsRg>(), 1);
        masks_.droits_agirc_arrco.assign(pop.size<DroitsAgircArrco>(), 1);
        masks_.droits_fp.assign(pop.size<DroitsFp>(), 1);
        masks_.pensions.assign(pop.size<Pensions>(), 1);
        masks_.droits_reversion.assign(pop.size<DroitsReversion>(), 1);
        masks_.allocations.assign(pop.size<Allocations>(), 1);
        masks_.reductions_cumul.assign(pop.size<ReductionsCumul>(), 1);
        masks_.droits_cumul.assign(pop.size<DroitsCumul>(), 1);
        masks_.legislation_log.assign(pop.size<LegislationLog>(), 1);
    }

    std::vector<Violation> run() && {
        check_references(RefChecks{});
        find_departures();
        check_persons();
        check_unions();
        check_filiations();
        check_episodes();
        check_droits_rg();
        check_droits_agirc_arrco();
        check_droits_fp();
        check_debut_activite();
        check_pensions();
        check_droits_reversion();
        check_allocations();
        check_reductions_cumul();
        check_droits_cumul();
        check_alignment_log();
        check_legislation_log();
        check_matching_log();
        std::ranges::sort(out_);
        const auto dup = std::ranges::unique(out_);
        out_.erase(dup.begin(), dup.end());
        return std::move(out_);
    }

private:
    void report(InvariantId id, EntityRef entity) { out_.push_back(Violation{id, entity}); }

    // --- Phase A ----------------------------------------------------------

    template <class... Rs>
    void check_references(TypeList<Rs...>) {
        (check_reference<typename Rs::column>(Rs::invariant), ...);
    }

    template <ColumnTag C>
    void check_reference(InvariantId id) {
        using Target = table_for<typename C::value_type>;
        const std::size_t n = pop_.size<Target>();
        const auto& tbl = pop_.table<typename C::table>();
        const auto col = tbl.template get<C>();
        Mask& mask = masks_.of(typename C::table{});
        for (const auto r : tbl.row_ids()) {
            const auto ref = col[r];
            if (!ref.is_valid() || ref.value() >= n) {
                report(id, r);
                mask[r.value()] = 0;
            }
        }
    }

    // --- Phase B ----------------------------------------------------------

    /// Départ de chaque personne, d'après ses épisodes : le début du premier épisode Retirement.
    void find_departures() {
        departure_.assign(pop_.size<Persons>(), std::nullopt);
        const auto person = pop_.get<episodes::Person>();
        const auto start = pop_.get<episodes::Start>();
        const auto state = pop_.get<episodes::State>();
        for (const auto ep : pop_.table<Episodes>().row_ids()) {
            if (ok(masks_.episodes, ep) && state[ep] == EpisodeState::Retirement) {
                std::optional<Date>& d = departure_[person[ep].value()];
                d = std::min(d.value_or(start[ep]), start[ep]);
            }
        }
    }

    void check_persons() {
        // Pension propre du régime général, pour les effets planifiés.
        std::vector<unsigned char> pension_rg(pop_.size<Persons>(), 0);
        {
            for (const auto r : pop_.table<Pensions>().row_ids()) {
                if (ok(masks_.pensions, r) && pop_.get<pensions::Regime>()[r] == Regime::Rg &&
                    pop_.get<pensions::Kind>()[r] == PensionKind::DroitPropre) {
                    pension_rg[pop_.get<pensions::Person>()[r].value()] = 1;
                }
            }
        }
        // En emploi à temps plein, sans aucun temps partiel : peut commencer une retraite progressive.
        std::vector<unsigned char> temps_plein(pop_.size<Persons>(), 0);
        std::vector<unsigned char> temps_partiel(pop_.size<Persons>(), 0);
        for (const auto ep : pop_.table<Episodes>().row_ids()) {
            if (ok(masks_.episodes, ep) && is_employment(pop_.get<episodes::State>()[ep])) {
                const std::size_t p = pop_.get<episodes::Person>()[ep].value();
                if (pop_.get<episodes::Quotite>()[ep] != kTempsPlein) {
                    temps_partiel[p] = 1;
                } else if (!pop_.get<episodes::End>()[ep]) {
                    temps_plein[p] = 1;
                }
            }
        }
        // Début du premier épisode, pour les arrivées.
        std::vector<Date> premier(pop_.size<Persons>(), Date::max());
        for (const auto ep : pop_.table<Episodes>().row_ids()) {
            if (ok(masks_.episodes, ep)) {
                Date& d = premier[pop_.get<episodes::Person>()[ep].value()];
                d = std::min(d, pop_.get<episodes::Start>()[ep]);
            }
        }
        const auto progressive = pop_.get<persons::PlannedProgressive>();
        const auto effet_salaire = pop_.get<persons::EffetSalaire>();
        const auto arrivee = pop_.get<persons::Arrivee>();
        const auto rang_avpf = pop_.get<persons::RangAvpf>();
        const auto inaptitude = pop_.get<persons::Inaptitude>();
        const auto debut_inaptitude = pop_.get<persons::DebutInaptitude>();
        const auto planned = pop_.get<persons::PlannedRetirement>();
        const auto effet = pop_.get<persons::PlannedEffetRg>();
        const auto anticipe = pop_.get<persons::DepartAnticipe>();
        const auto debut = pop_.get<persons::DebutActivite>();
        const auto depart = pop_.get<persons::DateDepart>();
        const Date next = add_years(as_of_, std::chrono::years{1});
        for (const auto p : pop_.table<Persons>().row_ids()) {
            // Commun aux deux dates : 1er d'un mois de l'année qui vient, à un âge plausible.
            const auto plausible = [&](Date d) {
                return d >= as_of_ && d < next && std::chrono::year_month_day{d}.day() == std::chrono::day{1} &&
                       !death_[p] && d >= add_years(birth_[p], bounds_.min_liquidation_age);
            };
            const std::optional<Date>& parti = departure_[p.value()];
            if (depart[p] != parti) {
                report(InvariantId::DateDepartMismatch, p);
            }
            if (planned[p] && (!plausible(*planned[p]) || parti)) {
                report(InvariantId::PlannedRetirementInvalid, p);
            }
            if (const std::optional<Date> d = progressive[p];
                d && (!plausible(*d) || year_of(*d) < kPremiereAnneeProgressive || parti || planned[p] ||
                      temps_plein[p.value()] == 0 || temps_partiel[p.value()] != 0)) {
                report(InvariantId::PlannedProgressiveInvalid, p);
            }
            if (effet_salaire[p] > kEffetSalaireMax || effet_salaire[p] < -kEffetSalaireMax) {
                report(InvariantId::EffetSalaireOutOfRange, p);
            }
            if (rang_avpf[p] < Taux{0} || rang_avpf[p] > kRangAvpfMax) {
                report(InvariantId::RangAvpfOutOfRange, p);
            }
            if (const std::optional<Date> d = debut_inaptitude[p];
                d.has_value() != (inaptitude[p] != Inaptitude::Aucune) ||
                (d && (*d != first_day_of(year_of(*d)) || *d < birth_[p]))) {
                report(InvariantId::InaptitudeInconsistent, p);
            }
            if (const std::optional<Date> d = arrivee[p];
                d && (*d > as_of_ || *d < birth_[p] || (death_[p] && *d > *death_[p]) || premier[p.value()] < *d)) {
                report(InvariantId::ArriveeInconsistent, p);
            }
            if (anticipe[p] && (!debut[p] || (!parti && !planned[p]))) {
                report(InvariantId::DepartAnticipeInconsistent, p);
            }
            if (const std::optional<Date> d = effet[p]) {
                const std::optional<Date> partira = parti ? parti : planned[p];
                if (!plausible(*d) || !partira || *partira > *d || pension_rg[p.value()] != 0) {
                    report(InvariantId::PlannedEffetRgInvalid, p);
                }
            }
        }
        for (const auto p : pop_.table<Persons>().row_ids()) {
            const Date birth = birth_[p];
            const std::optional<Date> death = death_[p];
            // Âge à la date de référence : décès, ou date d'observation.
            const Date reference = death ? std::min(*death, as_of_) : as_of_;
            if (birth > as_of_ || add_years(birth, bounds_.max_age) < reference) {
                report(InvariantId::AgeOutOfRange, p);
            }
            if (death && (*death < birth || *death > as_of_)) {
                report(InvariantId::DeathDateOutOfRange, p);
            }
        }
    }

    [[nodiscard]] bool died_before(PersonId p, std::optional<Date> end) const {
        const std::optional<Date> death = death_[p];
        return death && (!end || *death < *end);
    }

    void check_unions() {
        const auto& tbl = pop_.table<Unions>();
        const auto a = tbl.get<unions::PartnerA>();
        const auto b = tbl.get<unions::PartnerB>();
        const auto start = tbl.get<unions::Start>();
        const auto end = tbl.get<unions::End>();
        const auto reason = tbl.get<unions::EndReason>();
        const auto marriage = tbl.get<unions::MarriageDate>();
        const auto household = pop_.get<persons::Household>();
        Mask& mask = masks_.unions;

        for (const auto u : tbl.row_ids()) {
            if (!ok(mask, u)) {
                continue;
            }
            if (a[u] == b[u]) {
                report(InvariantId::UnionSamePerson, u);
                mask[u.value()] = 0;
                continue;
            }
            const Date s = start[u];
            const std::optional<Date> e = end[u];
            if (e && *e <= s) {
                report(InvariantId::UnionEmpty, u);
            }
            if (s > as_of_ || (e && *e > as_of_)) {
                report(InvariantId::UnionAfterAsOf, u);
            }
            if (e.has_value() != (reason[u] != UnionEndReason::Ongoing)) {
                report(InvariantId::UnionEndReasonMismatch, u);
            }
            if (reason[u] == UnionEndReason::Widowhood && e && death_[a[u]] != e && death_[b[u]] != e) {
                report(InvariantId::UnionWidowhoodWithoutDeath, u);
            }
            if (add_years(birth_[a[u]], bounds_.min_union_age) > s ||
                add_years(birth_[b[u]], bounds_.min_union_age) > s) {
                report(InvariantId::UnionPartnerNotAdult, u);
            }
            if (died_before(a[u], e) || died_before(b[u], e)) {
                report(InvariantId::UnionPartnerDeadDuringUnion, u);
            }
            if (const std::optional<Date> m = marriage[u]; m && (*m < s || (e && *m >= *e) || *m > as_of_)) {
                report(InvariantId::UnionMarriageOutOfRange, u);
            }
            if (!e && ok(masks_.persons, a[u]) && ok(masks_.persons, b[u]) && household[a[u]] != household[b[u]]) {
                report(InvariantId::UnionSplitHousehold, u);
            }
        }

        // Monogamie : par personne, unions triées par début ; une union qui commence
        // avant la fin la plus tardive des précédentes est signalée.
        const auto by_person = group_by<unions::PartnerA, unions::PartnerB>(tbl, pop_.size<Persons>());
        std::vector<UnionId> group;
        const auto search = pop_.get<persons::SearchSince>();
        for (const auto p : pop_.table<Persons>().row_ids()) {
            group.clear();
            for (const UnionId u : by_person[p]) {
                if (ok(mask, u)) {
                    group.push_back(u);
                }
            }
            std::ranges::stable_sort(group, {}, [&](UnionId u) { return start[u]; });
            report_overlaps(group, start, end, InvariantId::UnionOverlap);
            // Une recherche suit la fin de toutes les unions de la personne.
            if (const std::optional<Date> s = search[p];
                s && (*s > as_of_ || *s < add_years(birth_[p], bounds_.min_union_age) || death_[p] ||
                      std::ranges::any_of(group, [&](UnionId u) { return !end[u] || *s < *end[u]; }))) {
                report(InvariantId::SearchSinceInvalid, p);
            }
        }
    }

    /// Signale chaque intervalle qui commence avant la fin la plus tardive des
    /// intervalles précédents (groupe trié par début ; fin absente = en cours).
    template <class RowId, class StartCol, class EndCol>
    void report_overlaps(const std::vector<RowId>& sorted, const StartCol& start, const EndCol& end,
                         InvariantId id) {
        bool any = false;
        bool open = false;  // un intervalle précédent est en cours
        Date max_end{};
        for (const RowId r : sorted) {
            if (any && (open || start[r] < max_end)) {
                report(id, r);
            }
            const std::optional<Date> e = end[r];
            if (!e) {
                open = true;
            } else if (!any || *e > max_end) {
                max_end = *e;
            }
            any = true;
        }
    }

    void check_filiations() {
        const auto& tbl = pop_.table<Filiations>();
        const auto parent = tbl.get<filiations::Parent>();
        const auto child = tbl.get<filiations::Child>();
        const auto household = pop_.get<persons::Household>();
        const Mask& mask = masks_.filiations;

        for (const auto f : tbl.row_ids()) {
            if (!ok(mask, f)) {
                continue;
            }
            const Date bp = birth_[parent[f]];
            const Date bc = birth_[child[f]];
            if (bc < add_years(bp, bounds_.min_parent_gap) || bc > add_years(bp, bounds_.max_parent_gap)) {
                report(InvariantId::ParentAgeGap, f);
            }
        }

        // Une référence cassée cache un parent ou un enfant : la garde n'est alors pas
        // jugeable. La population est déjà signalée invalide.
        const bool all_links = std::ranges::all_of(mask, [](auto m) { return m != 0; });

        // Doublons : par enfant, tri des (parent, ligne) ; la seconde ligne est signalée.
        const auto by_child = group_by<filiations::Child>(tbl, pop_.size<Persons>());
        std::vector<std::pair<PersonId, FiliationId>> group;
        for (const auto c : pop_.table<Persons>().row_ids()) {
            group.clear();
            for (const FiliationId f : by_child[c]) {
                if (ok(mask, f)) {
                    group.emplace_back(parent[f], f);
                }
            }
            std::ranges::sort(group);
            for (std::size_t i = 1; i < group.size(); ++i) {
                if (group[i].first == group[i - 1].first) {
                    report(InvariantId::FiliationDuplicate, group[i].second);
                }
            }
            // Garde : un mineur vivant qui a un parent vivant vit avec un parent
            // vivant. Non jugé si un des ménages en cause n'existe pas (PersonHouseholdRef).
            if (!all_links || death_[c] || add_years(birth_[c], bounds_.min_union_age) <= as_of_ || !ok(masks_.persons, c)) {
                continue;
            }
            bool living_parent = false;
            bool at_home = false;
            for (const auto& [p, f] : group) {
                if (!death_[p]) {
                    living_parent = true;
                    at_home = at_home || !ok(masks_.persons, p) || household[p] == household[c];
                }
            }
            if (living_parent && !at_home) {
                report(InvariantId::MinorAwayFromParents, c);
            }
        }
    }

    void check_episodes() {
        const auto& tbl = pop_.table<Episodes>();
        const auto person = tbl.get<episodes::Person>();
        const auto start = tbl.get<episodes::Start>();
        const auto end = tbl.get<episodes::End>();
        const auto state = tbl.get<episodes::State>();
        const auto wage = tbl.get<episodes::Wage>();
        const auto quotite = tbl.get<episodes::Quotite>();
        const Mask& mask = masks_.episodes;

        for (const auto ep : tbl.row_ids()) {
            if (!ok(mask, ep)) {
                continue;
            }
            const PersonId p = person[ep];
            const Date s = start[ep];
            const std::optional<Date> e = end[ep];
            if (e && *e <= s) {
                report(InvariantId::EpisodeEmpty, ep);
            }
            if (s < birth_[p]) {
                report(InvariantId::EpisodeBeforeBirth, ep);
            }
            if (const std::optional<Date> death = death_[p]; death && (!e || *e > *death)) {
                report(InvariantId::EpisodeAfterDeath, ep);
            }
            if (s > as_of_ || (e && *e > as_of_)) {
                report(InvariantId::EpisodeAfterAsOf, ep);
            }
            if (wage[ep] < Cents{0}) {
                report(InvariantId::EpisodeWageNegative, ep);
            }
            if (!is_employment(state[ep]) && wage[ep] > Cents{0}) {
                report(InvariantId::WageOutsideEmployment, ep);
            }
            if (quotite[ep] <= Quotite{0} || quotite[ep] > kTempsPlein ||
                (!is_employment(state[ep]) && quotite[ep] != kTempsPlein)) {
                report(InvariantId::QuotiteOutOfRange, ep);
            }
            const std::optional<Date>& depart = departure_[p.value()];
            if (depart && s >= *depart && state[ep] != EpisodeState::Retirement &&
                state[ep] != EpisodeState::EmploymentPrivate) {
                report(InvariantId::EpisodeAfterDepart, ep);
            }
            if (state[ep] == EpisodeState::Retirement && s == *depart) {
                if (s < add_years(birth_[p], bounds_.min_liquidation_age)) {
                    report(InvariantId::RetirementBeforeMinAge, ep);
                }
                if (std::chrono::year_month_day{s}.day() != std::chrono::day{1}) {
                    report(InvariantId::RetirementNotFirstOfMonth, ep);
                }
            }
        }

        // Ordre puis chevauchement, par personne. Le groupe est dans l'ordre des
        // lignes ; s'il est déjà dans l'ordre des débuts (cas normal), pas de tri.
        const auto by_person = group_by<episodes::Person>(tbl, pop_.size<Persons>());
        std::vector<EpisodeId> group;
        for (const auto p : pop_.table<Persons>().row_ids()) {
            group.assign(by_person[p].begin(), by_person[p].end());
            bool sorted = true;
            for (std::size_t i = 1; i < group.size(); ++i) {
                if (start[group[i]] < start[group[i - 1]]) {
                    report(InvariantId::EpisodeOrder, group[i]);
                    sorted = false;
                }
            }
            if (!sorted) {
                std::ranges::stable_sort(group, {}, [&](EpisodeId ep) { return start[ep]; });
            }
            report_overlaps(group, start, end, InvariantId::EpisodeOverlap);
            report_gaps(group, start, end);
            // Temps partiel d'avant le départ : une seule retraite progressive.
            bool deja = false;
            for (std::size_t i = 0; i < group.size(); ++i) {
                const EpisodeId ep = group[i];
                if (departure_[p.value()] && start[ep] >= *departure_[p.value()]) {
                    break;
                }
                if (!is_employment(state[ep]) || quotite[ep] <= Quotite{0} || quotite[ep] >= kTempsPlein) {
                    continue;
                }
                const bool suite = i > 0 && end[group[i - 1]] == start[ep] && state[group[i - 1]] == state[ep] &&
                                   quotite[group[i - 1]] == kTempsPlein &&
                                   wage[ep] == salaire_a_la_quotite(wage[group[i - 1]], quotite[ep]);
                if (deja || !suite || year_of(start[ep]) < kPremiereAnneeProgressive ||
                    std::chrono::year_month_day{start[ep]}.day() != std::chrono::day{1} ||
                    start[ep] < add_years(birth_[p], bounds_.min_liquidation_age)) {
                    report(InvariantId::EmploiProgressifInconsistent, ep);
                }
                deja = true;
            }
            // Une carrière commencée reste continue jusqu'au décès : une personne
            // vivante qui a un historique a un épisode en cours.
            if (!group.empty() && !death_[p] &&
                std::ranges::all_of(group, [&](EpisodeId ep) { return end[ep].has_value(); })) {
                report(InvariantId::AliveWithoutOpenEpisode, p);
            }
        }
    }

    /// Signale chaque épisode qui commence après la fin de tous les précédents
    /// (groupe trié par début) : les carrières sont continues. Un chevauchement
    /// relève de EpisodeOverlap, pas d'ici.
    template <class StartCol, class EndCol>
    void report_gaps(const std::vector<EpisodeId>& sorted, const StartCol& start, const EndCol& end) {
        bool any = false;
        bool open = false;
        Date max_end{};
        for (const EpisodeId ep : sorted) {
            if (any && !open && max_end < start[ep]) {
                report(InvariantId::EpisodeGap, ep);
            }
            const std::optional<Date> e = end[ep];
            if (!e) {
                open = true;
            } else if (!any || *e > max_end) {
                max_end = *e;
            }
            any = true;
        }
    }

    void check_droits_rg() {
        const auto& tbl = pop_.table<DroitsRg>();
        const auto salaire = tbl.get<droits_rg::SalairePorteAuCompte>();
        const auto cotises = tbl.get<droits_rg::TrimestresCotises>();
        const auto assimiles = tbl.get<droits_rg::TrimestresAssimiles>();
        const auto avpf = tbl.get<droits_rg::TrimestresAvpf>();
        const auto annee = tbl.get<droits_rg::Year>();
        constexpr Year kDebutAvpf{1972};  // loi n° 72-8 du 3 janvier 1972
        const Mask& mask = masks_.droits_rg;
        check_years_of_rights<droits_rg::Person, droits_rg::Year>(
            tbl, mask, InvariantId::DroitsRgYearOutOfRange, InvariantId::DroitsRgYearOrder);
        for (const auto d : tbl.row_ids()) {
            if (!ok(mask, d)) {
                continue;
            }
            // R. 351-9 et R. 351-12 CSS : au plus 4 trimestres par année civile, tous motifs confondus.
            if (cotises[d] < Trimestres{0} || assimiles[d] < Trimestres{0} || avpf[d] < Trimestres{0} ||
                cotises[d] + avpf[d] + assimiles[d] > Trimestres{4} ||
                (avpf[d] > Trimestres{0} && annee[d] < kDebutAvpf)) {
                report(InvariantId::TrimestresOutOfRange, d);
            }
            if (salaire[d] < Cents{0}) {
                report(InvariantId::SalairePorteAuCompteNegative, d);
            }
        }
    }

    void check_droits_agirc_arrco() {
        const auto& tbl = pop_.table<DroitsAgircArrco>();
        const auto tranche_1 = tbl.get<droits_agirc_arrco::PointsTranche1>();
        const auto tranche_2 = tbl.get<droits_agirc_arrco::PointsTranche2>();
        const Mask& mask = masks_.droits_agirc_arrco;
        check_years_of_rights<droits_agirc_arrco::Person, droits_agirc_arrco::Year>(
            tbl, mask, InvariantId::DroitsAgircArrcoYearOutOfRange, InvariantId::DroitsAgircArrcoYearOrder);
        for (const auto d : tbl.row_ids()) {
            if (ok(mask, d) && (tranche_1[d] < CentiPoints{0} || tranche_2[d] < CentiPoints{0})) {
                report(InvariantId::PointsNegative, d);
            }
        }
    }

    void check_droits_fp() {
        const auto& tbl = pop_.table<DroitsFp>();
        const auto person = tbl.get<droits_fp::Person>();
        const auto year = tbl.get<droits_fp::Year>();
        const auto traitement = tbl.get<droits_fp::Traitement>();
        const auto sedentaires = tbl.get<droits_fp::JoursSedentaires>();
        const auto actifs = tbl.get<droits_fp::JoursActifs>();
        const auto trimestres = tbl.get<droits_fp::Trimestres>();
        const auto points = tbl.get<droits_fp::PointsRafp>();
        const auto temps_plein = tbl.get<droits_fp::TraitementTempsPlein>();
        const auto liquidables = tbl.get<droits_fp::JoursLiquidables>();
        constexpr Year kDebutRafp{2005};  // loi n° 2003-775, art. 76, VII
        const Mask& mask = masks_.droits_fp;
        check_years_of_rights<droits_fp::Person, droits_fp::Year>(
            tbl, mask, InvariantId::DroitsFpYearOutOfRange, InvariantId::DroitsFpYearOrder);
        std::vector<unsigned char> en_a(pop_.size<Persons>(), 0);
        for (const auto d : tbl.row_ids()) {
            if (!ok(mask, d)) {
                continue;
            }
            en_a[person[d].value()] = 1;
            const Jours jours = sedentaires[d] + actifs[d];
            const Jours annee{year[d].is_leap() ? 366 : 365};
            if (traitement[d] < Cents{0} || sedentaires[d] < Jours{0} || actifs[d] < Jours{0} || jours < Jours{1} ||
                jours > annee || trimestres[d] < Trimestres{0} || trimestres[d] > Trimestres{4} ||
                points[d] < CentiPoints{0} || (year[d] < kDebutRafp && points[d] != CentiPoints{0})) {
                report(InvariantId::DroitsFpInconsistent, d);
                continue;
            }
            // Ramenés au temps complet : jamais moins de traitement, jamais plus de jours ; à
            // temps plein toute l'année, le même traitement.
            const CentiJours pleins{std::int64_t{jours.value()} * kTempsPlein.value()};
            const bool plein = liquidables[d] == pleins;
            if (liquidables[d] <= CentiJours{0} || liquidables[d] > pleins || temps_plein[d] < traitement[d] ||
                (plein && temps_plein[d] != traitement[d])) {
                report(InvariantId::DroitsFpInconsistent, d);
            }
        }
        // Une référence cassée cache la ligne d'une personne : le versant n'est alors pas
        // jugeable. La population est déjà signalée invalide.
        if (std::ranges::any_of(mask, [](auto m) { return m == 0; })) {
            return;
        }
        const auto versant = pop_.get<persons::Versant>();
        for (const auto p : pop_.table<Persons>().row_ids()) {
            if (versant[p].has_value() != (en_a[p.value()] != 0)) {
                report(InvariantId::VersantMismatch, p);
            }
        }
    }

    /// Début d'activité : connu une fois passée l'année du 21e anniversaire, et jamais sans
    /// trimestre à cette date. Une référence cassée cache des droits : rien n'est alors jugeable.
    void check_debut_activite() {
        const auto casse = [](const Mask& m) { return std::ranges::any_of(m, [](auto x) { return x == 0; }); };
        if (casse(masks_.droits_rg) || casse(masks_.droits_fp)) {
            return;
        }
        // Première année où la personne a un trimestre, dans l'un ou l'autre régime.
        std::vector<std::optional<Year>> premiere(pop_.size<Persons>());
        const auto noter = [&](PersonId p, Year y, Trimestres t) {
            std::optional<Year>& a = premiere[p.value()];
            if (t > Trimestres{0} && (!a || y < *a)) {
                a = y;
            }
        };
        const auto& rg = pop_.table<DroitsRg>();
        for (const auto d : rg.row_ids()) {
            noter(rg.get<droits_rg::Person>()[d], rg.get<droits_rg::Year>()[d],
                  rg.get<droits_rg::TrimestresCotises>()[d] + rg.get<droits_rg::TrimestresAvpf>()[d] +
                      rg.get<droits_rg::TrimestresAssimiles>()[d]);
        }
        const auto& fp = pop_.table<DroitsFp>();
        for (const auto d : fp.row_ids()) {
            noter(fp.get<droits_fp::Person>()[d], fp.get<droits_fp::Year>()[d], fp.get<droits_fp::Trimestres>()[d]);
        }
        const auto debut = pop_.get<persons::DebutActivite>();
        const auto annee = [&](PersonId p, DebutAvant d) {
            return year_of(birth_[p]) + std::chrono::years{static_cast<int>(d)};
        };
        for (const auto p : pop_.table<Persons>().row_ids()) {
            if (debut[p] && (annee(p, DebutAvant::Ans21) >= pop_.first_unsimulated_year() || !premiere[p.value()] ||
                             *premiere[p.value()] > annee(p, *debut[p]))) {
                report(InvariantId::DebutActiviteInconsistent, p);
            }
        }
    }

    /// Table de droits annuels : année possible pour la personne, et années d'une même
    /// personne strictement croissantes dans l'ordre des lignes.
    template <class PersonCol, class YearCol, class TableT>
    void check_years_of_rights(const TableT& tbl, const Mask& mask, InvariantId out_of_range, InvariantId order) {
        const auto person = tbl.template get<PersonCol>();
        const auto year = tbl.template get<YearCol>();
        const Year as_of_year = pop_.first_unsimulated_year();
        // Année la plus tardive déjà vue pour chaque personne.
        std::vector<std::optional<Year>> last(pop_.size<Persons>());
        for (const auto d : tbl.row_ids()) {
            if (!ok(mask, d)) {
                continue;
            }
            const PersonId p = person[d];
            const Year y = year[d];
            const std::optional<Date> death = death_[p];
            if (y < year_of(birth_[p]) || y >= as_of_year || (death && y > year_of(*death))) {
                report(out_of_range, d);
            }
            std::optional<Year>& prev = last[p.value()];
            if (prev && y <= *prev) {
                report(order, d);
            }
            if (!prev || y > *prev) {
                prev = y;
            }
        }
    }

    /// Âge du bénéficiaire en deçà duquel une réversion est une erreur, selon le régime.
    std::chrono::years min_reversion_age(Regime r) const {
        switch (r) {
            case Regime::Rg:
            case Regime::AgircArrco: return bounds_.min_reversion_age;
            case Regime::Sre:
            case Regime::Cnracl:
            case Regime::Rafp: return std::chrono::years{0};  // aucune condition d'âge (L. 38 du CPCMR)
        }
        return bounds_.min_reversion_age;
    }

    void check_pensions() {
        const auto& tbl = pop_.table<Pensions>();
        const auto person = tbl.get<pensions::Person>();
        const auto regime = tbl.get<pensions::Regime>();
        const auto kind = tbl.get<pensions::Kind>();
        const auto origin = tbl.get<pensions::Origin>();
        const auto start = tbl.get<pensions::Start>();
        const auto amount = tbl.get<pensions::MonthlyAmount>();
        const auto amount_at_start = tbl.get<pensions::AmountAtStart>();
        const auto base = tbl.get<pensions::BaseAmount>();
        const auto surcote = tbl.get<pensions::SurcoteAmount>();
        const auto base_taux_plein = tbl.get<pensions::BaseAmountTauxPlein>();
        const auto minimum = tbl.get<pensions::MinimumAmount>();
        const auto points = tbl.get<pensions::Points>();
        const auto coefficient = tbl.get<pensions::Coefficient>();
        const auto majoration = tbl.get<pensions::PointsMajoration>();
        const auto capital = tbl.get<pensions::Capital>();
        const auto manquants = tbl.get<pensions::TrimestresManquants>();
        const auto fin = tbl.get<pensions::End>();
        const auto entier = tbl.get<pensions::MontantEntier>();
        const auto plancher = tbl.get<pensions::Plancher>();
        const auto temporaire = tbl.get<pensions::CoefficientTemporaire>();
        const auto fin_temporaire = tbl.get<pensions::FinCoefficientTemporaire>();
        const Mask& mask = masks_.pensions;

        for (const auto pn : tbl.row_ids()) {
            if (!ok(mask, pn)) {
                continue;
            }
            const PersonId p = person[pn];
            const Date s = start[pn];
            const bool reversion = is_reversion(kind[pn]);
            if (s < add_years(birth_[p], reversion ? min_reversion_age(regime[pn]) : bounds_.min_liquidation_age)) {
                report(InvariantId::PensionBeforeMinAge, pn);
            }
            const std::optional<Date> origin_death = death_[origin[pn]];
            if (reversion ? origin[pn] == p || !origin_death || *origin_death >= s : origin[pn] != p) {
                report(InvariantId::PensionOriginMismatch, pn);
            }
            if (s > as_of_) {
                report(InvariantId::PensionAfterAsOf, pn);
            }
            if (const std::optional<Date> death = death_[p]; death && s > *death) {
                report(InvariantId::PensionAfterDeath, pn);
            }
            if (amount[pn] < Cents{0}) {
                report(InvariantId::PensionAmountNegative, pn);
            }
            if (amount_at_start[pn] < Cents{0}) {
                report(InvariantId::PensionAmountAtStartNegative, pn);
            }
            if (base[pn] < Cents{0} || surcote[pn] < Cents{0}) {
                report(InvariantId::PensionComponentNegative, pn);
            }
            constexpr Taux kUn{100'000};
            // Un coefficient majorant de l'Agirc-Arrco s'applique au montant servi, pas à ce repère.
            if (base_taux_plein[pn] < base[pn] && temporaire[pn] <= kUn) {
                report(InvariantId::PensionBaseTauxPleinBelowBase, pn);
            }
            const auto coherents = [&] {
                switch (regime[pn]) {
                    case Regime::Rg:
                    case Regime::Sre:
                    case Regime::Cnracl:  // régimes en annuités
                        return points[pn] == CentiPoints{0} && majoration[pn] == CentiPoints{0} &&
                               coefficient[pn] == Taux{0};
                    case Regime::AgircArrco:
                        return points[pn] > CentiPoints{0} && majoration[pn] >= CentiPoints{0} &&
                               coefficient[pn] > Taux{0} && coefficient[pn] <= kUn && surcote[pn] == Cents{0};
                    case Regime::Rafp:  // majoration selon l'âge : 1 au plus bas
                        return points[pn] > CentiPoints{0} && majoration[pn] == CentiPoints{0} &&
                               coefficient[pn] >= kUn && surcote[pn] == Cents{0};
                }
                return false;
            };
            const bool sans_coefficient = temporaire[pn] == kUn;
            const bool temporaire_ok = sans_coefficient
                                           ? fin_temporaire[pn] == s
                                           : regime[pn] == Regime::AgircArrco && kind[pn] == PensionKind::DroitPropre &&
                                                 coefficient[pn] == kUn && temporaire[pn] >= Taux{90'000} &&
                                                 temporaire[pn] <= Taux{130'000} && fin_temporaire[pn] > s;
            if (!coherents() || !temporaire_ok) {
                report(InvariantId::PensionPointsInconsistent, pn);
            }
            const bool rafp = regime[pn] == Regime::Rafp;
            const bool mensuel_nul = amount[pn] == Cents{0} && amount_at_start[pn] == Cents{0} &&
                                     base[pn] == Cents{0} && base_taux_plein[pn] == Cents{0};
            if (capital[pn] < Cents{0} || (capital[pn] != Cents{0} && (!rafp || !mensuel_nul)) ||
                (rafp && capital[pn] == Cents{0} && amount_at_start[pn] == Cents{0})) {
                report(InvariantId::PensionCapitalInconsistent, pn);
            }
            // Minimum et durée requise : première pension d'un régime de base seulement.
            const bool avec_minimum = kind[pn] == PensionKind::DroitPropre && is_base(regime[pn]);
            // Un montant servi négatif est déjà signalé plus haut.
            if (minimum[pn] < Cents{0} || (!avec_minimum && minimum[pn] != Cents{0}) ||
                (minimum[pn] > Cents{0} && minimum[pn] > amount[pn])) {
                report(InvariantId::PensionMinimumInconsistent, pn);
            }
            if (manquants[pn] < Trimestres{0} || (!avec_minimum && manquants[pn] != Trimestres{0})) {
                report(InvariantId::PensionTrimestresManquantsInconsistent, pn);
            }
            const bool progressive = kind[pn] == PensionKind::Progressive;
            if (const std::optional<Date> f = fin[pn];
                f && (!(progressive || (reversion && regime[pn] != Regime::Rg)) || capital[pn] != Cents{0} || *f <= s || *f > as_of_ ||
                      (death_[p] && *f > *death_[p]) || amount[pn] != Cents{0} || base[pn] != Cents{0} ||
                      base_taux_plein[pn] != Cents{0})) {
                report(InvariantId::PensionEndInconsistent, pn);
            }
            const bool fraction_ok = !rafp && surcote[pn] == Cents{0} && amount[pn] == base[pn] &&
                                     base[pn] == base_taux_plein[pn] &&
                                     (fin[pn] ? entier[pn] == Cents{0} : entier[pn] >= amount[pn]) &&
                                     plancher[pn] >= Cents{0} &&
                                     (regime[pn] == Regime::Rg || plancher[pn] == Cents{0});
            if (progressive ? !fraction_ok : entier[pn] != Cents{0} || plancher[pn] != Cents{0}) {
                report(InvariantId::PensionProgressiveInconsistent, pn);
            }
            // Nouvelle pension et sa réversion : le montant de base, sans rien autour.
            const bool complementaire = regime[pn] == Regime::AgircArrco;
            if (is_nouvelle(kind[pn]) &&
                ((regime[pn] != Regime::Rg && !complementaire) || surcote[pn] != Cents{0} ||
                 amount[pn] != base[pn] || majoration[pn] != CentiPoints{0} ||
                 (complementaire && coefficient[pn] != kUn))) {
                report(InvariantId::NouvellePensionInconsistent, pn);
            }
        }

        // Doublons (personne, régime, type, origine) : la seconde ligne est signalée.
        const auto by_person = group_by<pensions::Person>(tbl, pop_.size<Persons>());
        std::vector<std::pair<std::tuple<Regime, PensionKind, PersonId>, PensionId>> group;
        for (const auto p : pop_.table<Persons>().row_ids()) {
            group.clear();
            for (const PensionId pn : by_person[p]) {
                if (ok(mask, pn)) {
                    group.emplace_back(std::tuple{regime[pn], kind[pn], origin[pn]}, pn);
                }
            }
            std::ranges::sort(group);
            for (std::size_t i = 1; i < group.size(); ++i) {
                if (group[i].first == group[i - 1].first) {
                    report(InvariantId::PensionDuplicate, group[i].second);
                }
            }
        }
    }

    void check_droits_reversion() {
        const auto& tbl = pop_.table<DroitsReversion>();
        const auto person = tbl.get<droits_reversion::Person>();
        const auto origin = tbl.get<droits_reversion::Origin>();
        const auto etat = tbl.get<droits_reversion::Etat>();
        const auto effet = tbl.get<droits_reversion::DateEffet>();
        const auto definitive = tbl.get<droits_reversion::DateDefinitive>();
        const auto enfants = tbl.get<droits_reversion::EnfantsEus>();
        const auto duree = tbl.get<droits_reversion::DureeAssurance>();
        const auto base = tbl.get<droits_reversion::BaseAmount>();
        const auto surcote = tbl.get<droits_reversion::SurcoteAmount>();
        const auto base_taux_plein = tbl.get<droits_reversion::BaseAmountTauxPlein>();
        const auto reduit = tbl.get<droits_reversion::MontantReduit>();
        const auto servi = tbl.get<droits_reversion::ServiAnnee>();

        const auto regime = tbl.get<droits_reversion::Regime>();
        const auto nature = tbl.get<droits_reversion::Kind>();
        const auto majoration = tbl.get<droits_reversion::MajorationAmount>();

        std::vector<std::tuple<PersonId, PersonId, Regime, PensionKind, DroitsReversionId>> keys;
        keys.reserve(tbl.size());
        for (const auto r : tbl.row_ids()) {
            if (!ok(masks_.droits_reversion, r)) {
                continue;
            }
            keys.emplace_back(person[r], origin[r], regime[r], nature[r], r);
            if (origin[r] == person[r] || !death_[origin[r]]) {
                report(InvariantId::DroitsReversionOriginAlive, r);
            }
            const EtatDroitReversion e = etat[r];
            const bool ouvert = effet[r].has_value();
            const bool dates_ok = !ouvert || *effet[r] <= as_of_;
            // Régime général : montants du défunt.
            const auto rg_ok = [&] {
                return e != EtatDroitReversion::Suspendue && ouvert == (e != EtatDroitReversion::EnAttente) &&
                       (e == EtatDroitReversion::EnAttente || e == EtatDroitReversion::Revisable ||
                        definitive[r].has_value()) &&
                       (e == EtatDroitReversion::DefinitiveReduite || reduit[r] == Cents{0}) &&
                       base_taux_plein[r] >= base[r] && majoration[r] == Cents{0} &&
                       (nature[r] == PensionKind::Reversion ||
                        // Nouvelle pension du défunt : ni décote, ni surcote, ni durée utile.
                        (nature[r] == PensionKind::ReversionNouvelle && surcote[r] == Cents{0} &&
                         base_taux_plein[r] == base[r] && duree[r] == Trimestres{0}));
            };
            // Autres régimes : réversion du bénéficiaire, sans rien à réviser.
            const auto public_ok = [&] {
                const bool servie_ou_suspendue =
                    e == EtatDroitReversion::DefinitiveEntiere || e == EtatDroitReversion::Suspendue;
                return nature[r] == PensionKind::Reversion &&
                       (servie_ou_suspendue || e == EtatDroitReversion::EnAttente || e == EtatDroitReversion::Eteinte) &&
                       ouvert == servie_ou_suspendue && definitive[r] == effet[r] &&
                       (ouvert || (base[r] == Cents{0} && majoration[r] == Cents{0})) &&
                       (is_public_base(regime[r]) || majoration[r] == Cents{0}) && surcote[r] == Cents{0} &&
                       base_taux_plein[r] == Cents{0} && reduit[r] == Cents{0} && duree[r] == Trimestres{0} &&
                       enfants[r] == NombreEnfants{0};
            };
            const auto regime_ok = [&] {
                switch (regime[r]) {
                    case Regime::Rg: return rg_ok();
                    case Regime::Sre:
                    case Regime::Cnracl:
                    case Regime::Rafp: return public_ok();
                    case Regime::AgircArrco: return false;  // aucun droit conservé
                }
                return false;
            };
            const bool montants_ok = base[r] >= Cents{0} && surcote[r] >= Cents{0} && reduit[r] >= Cents{0} &&
                                     servi[r] >= Cents{0} && majoration[r] >= Cents{0} && duree[r] >= Trimestres{0} &&
                                     enfants[r] >= NombreEnfants{0};
            if (!dates_ok || !regime_ok() || !montants_ok) {
                report(InvariantId::DroitsReversionInconsistent, r);
            }
        }
        std::ranges::sort(keys);
        const auto droit = [](const auto& k) {
            return std::tuple{std::get<0>(k), std::get<1>(k), std::get<2>(k), std::get<3>(k)};
        };
        for (std::size_t i = 1; i < keys.size(); ++i) {
            if (droit(keys[i]) == droit(keys[i - 1])) {
                report(InvariantId::DroitsReversionDuplicate, std::get<4>(keys[i]));
            }
        }
    }

    // --- Allocations (ASPA) ---------------------------------------------------

    void check_allocations() {
        const auto& tbl = pop_.table<Allocations>();
        const auto person = tbl.get<allocations::Person>();
        const auto start = tbl.get<allocations::Start>();
        const auto end = tbl.get<allocations::End>();
        const auto amount = tbl.get<allocations::MonthlyAmount>();
        const Mask& mask = masks_.allocations;
        // Un 1er janvier déjà atteint, où la personne vit (legislation::vivant_le : une
        // personne qui meurt ce jour-là compte encore).
        const auto date_ok = [&](PersonId p, Date d) {
            return d == first_day_of(year_of(d)) && d <= as_of_ && (!death_[p] || d <= *death_[p]);
        };
        for (const auto r : tbl.row_ids()) {
            if (!ok(mask, r)) {
                continue;
            }
            const PersonId p = person[r];
            const std::optional<Date> e = end[r];
            const bool debut_ok = date_ok(p, start[r]) && add_years(birth_[p], bounds_.min_allocation_age) <= start[r];
            const bool fin_ok = !e || (*e > start[r] && date_ok(p, *e));
            const bool montant_ok = e ? amount[r] == Cents{0} : amount[r] > Cents{0};
            if (!debut_ok || !fin_ok || !montant_ok) {
                report(InvariantId::AllocationInconsistent, r);
            }
        }
        const auto by_person = group_by<allocations::Person>(tbl, pop_.size<Persons>());
        std::vector<AllocationId> group;
        for (const auto p : pop_.table<Persons>().row_ids()) {
            group.assign(by_person[p].begin(), by_person[p].end());
            if (group.size() > 1) {
                std::ranges::stable_sort(group, {}, [&](AllocationId r) { return start[r]; });
                report_overlaps(group, start, end, InvariantId::AllocationOverlap);
            }
        }
    }

    // --- Cumul d'un emploi et d'une retraite ------------------------------------

    void check_reductions_cumul() {
        const auto& tbl = pop_.table<ReductionsCumul>();
        const auto person = tbl.get<reductions_cumul::Person>();
        const auto annee = tbl.get<reductions_cumul::Year>();
        const auto regle = tbl.get<reductions_cumul::Regle>();
        const auto revenu = tbl.get<reductions_cumul::Revenu>();
        const auto base = tbl.get<reductions_cumul::ReductionBase>();
        const auto complementaire = tbl.get<reductions_cumul::ReductionComplementaire>();
        const auto suspension = tbl.get<reductions_cumul::SuspensionBase>();
        const auto mois = tbl.get<reductions_cumul::MoisSuspendus>();
        const Mask& mask = masks_.reductions_cumul;
        for (const auto r : tbl.row_ids()) {
            if (!ok(mask, r)) {
                continue;
            }
            const PersonId p = person[r];
            const std::optional<Date>& depart = departure_[p.value()];
            if (!depart || annee[r] < year_of(*depart) || annee[r] >= pop_.first_unsimulated_year() ||
                (death_[p] && annee[r] > year_of(*death_[p]))) {
                report(InvariantId::ReductionCumulYearOutOfRange, r);
            }
            const Cents reduction = base[r] + complementaire[r];
            const bool positif = revenu[r] >= Cents{0} && base[r] >= Cents{0} && complementaire[r] >= Cents{0} &&
                                 suspension[r] >= Cents{0};
            const bool selon_la_regle =
                regle[r] == RegleCumul::Anciennes
                    ? suspension[r] == Cents{0} && mois[r].vide() && (reduction == Cents{0} || revenu[r] > Cents{0})
                    : (suspension[r] == Cents{0} || !mois[r].vide()) && reduction <= revenu[r];
            if (!positif || !selon_la_regle) {
                report(InvariantId::ReductionCumulInconsistent, r);
            }
        }
        const auto by_person = group_by<reductions_cumul::Person>(tbl, pop_.size<Persons>());
        std::vector<std::pair<Year, ReductionCumulId>> group;
        for (const auto p : pop_.table<Persons>().row_ids()) {
            group.clear();
            for (const ReductionCumulId r : by_person[p]) {
                group.emplace_back(annee[r], r);
            }
            std::ranges::sort(group);
            for (std::size_t k = 1; k < group.size(); ++k) {
                if (group[k].first == group[k - 1].first) {
                    report(InvariantId::ReductionCumulDuplicate, group[k].second);
                }
            }
        }
    }

    // --- Droits acquis en cumul intégral ----------------------------------------

    void check_droits_cumul() {
        const auto& tbl = pop_.table<DroitsCumul>();
        const auto person = tbl.get<droits_cumul::Person>();
        const auto annee = tbl.get<droits_cumul::Year>();
        const auto debut = tbl.get<droits_cumul::Debut>();
        const auto salaire = tbl.get<droits_cumul::SalairePorteAuCompte>();
        const auto trimestres = tbl.get<droits_cumul::TrimestresCotises>();
        const auto jours = tbl.get<droits_cumul::Jours>();
        const auto points = tbl.get<droits_cumul::Points>();
        std::vector<std::tuple<PersonId, Year, DroitsCumulId>> keys;
        for (const auto r : tbl.row_ids()) {
            if (!ok(masks_.droits_cumul, r)) {
                continue;
            }
            const PersonId p = person[r];
            const std::optional<Date>& depart = departure_[p.value()];
            if (!depart || annee[r] < year_of(*depart) || annee[r] >= pop_.first_unsimulated_year() ||
                (death_[p] && annee[r] > year_of(*death_[p]))) {
                report(InvariantId::DroitsCumulYearOutOfRange, r);
            }
            if (year_of(debut[r]) != annee[r] || (depart && debut[r] < *depart) ||
                (death_[p] && debut[r] >= *death_[p]) || salaire[r] < Cents{0} || trimestres[r] < Trimestres{0} ||
                trimestres[r] > Trimestres{4} || jours[r] < Jours{0} || jours[r] > Jours{360} ||
                points[r] < CentiPoints{0}) {
                report(InvariantId::DroitsCumulInconsistent, r);
            }
            keys.emplace_back(p, annee[r], r);
        }
        std::ranges::sort(keys);
        for (std::size_t k = 1; k < keys.size(); ++k) {
            if (std::get<0>(keys[k]) == std::get<0>(keys[k - 1]) && std::get<1>(keys[k]) == std::get<1>(keys[k - 1])) {
                report(InvariantId::DroitsCumulDuplicate, std::get<2>(keys[k]));
            }
        }
    }

    // --- Journal d'alignement -----------------------------------------------

    [[nodiscard]] static bool status_matches(AlignmentStatus s, Count target, Count realized) noexcept {
        switch (s) {
            case AlignmentStatus::Aligned: return realized == target;
            case AlignmentStatus::AlignedOffByJump:
                return realized - target == Count{1} || target - realized == Count{1};
            case AlignmentStatus::NoExposure: return realized == Count{0} && target > Count{0};
            case AlignmentStatus::CappedHigh: return realized < target;
            case AlignmentStatus::CappedLow: return realized > target;
        }
        return false;
    }

    void check_alignment_log() {
        const auto& tbl = pop_.table<AlignmentLog>();
        const auto year = tbl.get<alignment_log::Year>();
        const auto event = tbl.get<alignment_log::Event>();
        const auto sex = tbl.get<alignment_log::Sex>();
        const auto age_min = tbl.get<alignment_log::AgeMin>();
        const auto age_max = tbl.get<alignment_log::AgeMax>();
        const auto exposed = tbl.get<alignment_log::Exposed>();
        const auto target = tbl.get<alignment_log::Target>();
        const auto realized = tbl.get<alignment_log::Realized>();
        const auto theta = tbl.get<alignment_log::Theta>();
        const auto status = tbl.get<alignment_log::Status>();
        const int max_age = static_cast<int>(bounds_.max_age.count());

        // Lignes bien formées : contrôle de chevauchement ensuite.
        // Clé : (année, événement, sexe, âge min, ligne).
        std::vector<std::tuple<int, DemographicEvent, Sex, int, AlignmentLogId>> keys;
        keys.reserve(tbl.size());
        for (const auto r : tbl.row_ids()) {
            const bool ages_ok = age_min[r] >= 0 && age_max[r] <= max_age && age_min[r] <= age_max[r];
            const bool counts_ok = exposed[r] >= Count{0} && target[r] >= Count{0} && realized[r] >= Count{0};
            const bool theta_ok = std::isfinite(theta[r]) && theta[r] > 0.0;
            if (year[r] >= pop_.first_unsimulated_year() || !ages_ok || !counts_ok || !theta_ok ||
                !status_matches(status[r], target[r], realized[r])) {
                report(InvariantId::AlignmentLogInconsistent, r);
            }
            if (ages_ok) {
                keys.emplace_back(static_cast<int>(year[r]), event[r], sex[r], age_min[r], r);
            }
        }
        // Balayage par (année, événement, sexe), dans l'ordre des âges : une bande qui
        // commence avant la fin la plus tardive des précédentes chevauche ; on signale
        // la plus récente des deux lignes.
        std::ranges::sort(keys);
        for (std::size_t i = 0; i < keys.size();) {
            std::size_t j = i;
            int max_end = -1;
            AlignmentLogId max_row{};
            for (; j < keys.size() && std::get<0>(keys[j]) == std::get<0>(keys[i]) &&
                   std::get<1>(keys[j]) == std::get<1>(keys[i]) && std::get<2>(keys[j]) == std::get<2>(keys[i]);
                 ++j) {
                const AlignmentLogId r = std::get<4>(keys[j]);
                if (age_min[r] <= max_end) {
                    report(InvariantId::AlignmentLogOverlap, std::max(r, max_row));
                }
                if (age_max[r] > max_end) {
                    max_end = age_max[r];
                    max_row = r;
                }
            }
            i = j;
        }
    }

    // --- Journal des échecs législatifs ----------------------------------------

    void check_legislation_log() {
        const auto& tbl = pop_.table<LegislationLog>();
        const auto year = tbl.get<legislation_log::Year>();
        for (const auto r : tbl.row_ids()) {
            if (ok(masks_.legislation_log, r) && year[r] >= pop_.first_unsimulated_year()) {
                report(InvariantId::LegislationLogInconsistent, r);
            }
        }
    }

    // --- Journal de l'appariement -----------------------------------------------

    void check_matching_log() {
        const auto& tbl = pop_.table<MatchingLog>();
        const auto year = tbl.get<matching_log::Year>();
        const auto searching = tbl.get<matching_log::Searching>();
        const auto entered = tbl.get<matching_log::Entered>();
        const auto matched = tbl.get<matching_log::Matched>();
        const auto deceased = tbl.get<matching_log::Deceased>();
        const auto remaining = tbl.get<matching_log::Remaining>();
        for (const auto r : tbl.row_ids()) {
            const bool counts_ok = searching[r] >= Count{0} && entered[r] >= Count{0} && matched[r] >= Count{0} &&
                                   deceased[r] >= Count{0} && remaining[r] >= Count{0};
            if (year[r] >= pop_.first_unsimulated_year() || !counts_ok ||
                searching[r] + entered[r] != matched[r] + deceased[r] + remaining[r]) {
                report(InvariantId::MatchingLogInconsistent, r);
            }
        }
    }

    const Population& pop_;
    const ValidationBounds& bounds_;
    Date as_of_;
    ColumnView<const Date, PersonId> birth_;
    ColumnView<const std::optional<Date>, PersonId> death_;
    Masks masks_;
    std::vector<std::optional<Date>> departure_;  ///< par personne
    std::vector<Violation> out_;
};

}  // namespace

std::vector<Violation> validate(const Population& pop, const ValidationBounds& bounds) {
    return Validator{pop, bounds}.run();
}

std::vector<Violation> validate_droits(const Population& pop) {
    std::vector<Violation> out;
    const std::size_t n = pop.size<Persons>();
    const Year as_of_year = pop.first_unsimulated_year();
    const Date as_of = pop.as_of();

    // Références valides seulement : une référence cassée relève de validate.
    const auto valid = [n](PersonId p) { return p.is_valid() && p.value() < n; };

    const auto& eps = pop.table<Episodes>();
    const auto ep_person = eps.get<episodes::Person>();
    const auto ep_start = eps.get<episodes::Start>();
    const auto ep_end = eps.get<episodes::End>();
    const auto ep_state = eps.get<episodes::State>();
    const auto by_person_ep = group_by<episodes::Person>(eps, n);
    const auto depart = pop.get<persons::DateDepart>();

    const auto& dr = pop.table<DroitsRg>();
    const auto dr_year = dr.get<droits_rg::Year>();
    const auto dr_salaire = dr.get<droits_rg::SalairePorteAuCompte>();
    const auto dr_cotises = dr.get<droits_rg::TrimestresCotises>();
    const auto dr_assimiles = dr.get<droits_rg::TrimestresAssimiles>();
    const auto inaptitude = pop.get<persons::Inaptitude>();
    const auto debut_inaptitude = pop.get<persons::DebutInaptitude>();
    const auto dr_avpf = dr.get<droits_rg::TrimestresAvpf>();
    std::vector<unsigned char> est_parent(n, 0);
    for (const PersonId p : pop.table<Filiations>().get<filiations::Parent>()) {
        if (p.is_valid() && p.value() < n) {
            est_parent[p.value()] = 1;
        }
    }
    const auto by_person_dr = group_by<droits_rg::Person>(dr, n);

    // 1. Lignes de droits = années passées avec au moins un jour qui en donne.
    // `expected` : années attendues d'une personne ; `got` : ses lignes, avec leur année.
    const auto compare_years = [&out](PersonId p, std::vector<Year>& expected, auto& got, InvariantId missing_year,
                                      InvariantId outside) {
        std::ranges::sort(expected);
        expected.erase(std::ranges::unique(expected).begin(), expected.end());
        std::ranges::sort(got);
        bool missing = false;
        std::size_t i = 0;
        for (const auto& [y, d] : got) {
            while (i < expected.size() && expected[i] < y) {
                missing = true;
                ++i;
            }
            if (i < expected.size() && expected[i] == y) {
                ++i;
            } else {
                out.push_back(Violation{outside, d});
            }
        }
        if (missing || i < expected.size()) {
            out.push_back(Violation{missing_year, p});
        }
    };
    // Années passées que l'épisode touche avant le départ : ce qui le suit ne donne aucun droit.
    // Rien s'il est vide ou postérieur à la date d'observation : cela relève de validate.
    const auto add_years_of = [&](EpisodeId ep, std::vector<Year>& expected) {
        const Date s = ep_start[ep];
        const Date e = std::min({ep_end[ep].value_or(as_of), as_of, depart[ep_person[ep]].value_or(as_of)});
        if (e <= s) {
            return;
        }
        for (Year y = year_of(s); y <= year_of(e - std::chrono::days{1}); y += std::chrono::years{1}) {
            if (y < as_of_year) {
                expected.push_back(y);
            }
        }
    };
    const auto& aa = pop.table<DroitsAgircArrco>();
    const auto aa_year = aa.get<droits_agirc_arrco::Year>();
    const auto by_person_aa = group_by<droits_agirc_arrco::Person>(aa, n);
    const auto& fp = pop.table<DroitsFp>();
    const auto fp_year = fp.get<droits_fp::Year>();
    const auto by_person_fp = group_by<droits_fp::Person>(fp, n);
    std::vector<Year> expected;
    std::vector<Year> expected_aa;
    std::vector<Year> expected_fp;
    std::vector<Year> private_years;  // emploi privé ou chômage indemnisé
    std::vector<std::pair<Year, DroitsRgId>> got;
    std::vector<std::pair<Year, DroitsAgircArrcoId>> got_aa;
    std::vector<std::pair<Year, DroitsFpId>> got_fp;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        expected.clear();
        expected_aa.clear();
        expected_fp.clear();
        private_years.clear();
        bool last_job_private = false;
        for (const EpisodeId ep : by_person_ep[p]) {
            const EpisodeState state = ep_state[ep];
            if (state != EpisodeState::Retirement) {
                add_years_of(ep, expected);
            }
            if (is_employment(state)) {
                last_job_private = state == EpisodeState::EmploymentPrivate;
            }
            if (state == EpisodeState::EmploymentFpSedentaire || state == EpisodeState::EmploymentFpActive) {
                add_years_of(ep, expected_fp);
            }
            if (state == EpisodeState::EmploymentPrivate || state == EpisodeState::UnemploymentCompensated) {
                add_years_of(ep, private_years);
            }
            if (last_job_private &&
                (state == EpisodeState::EmploymentPrivate || state == EpisodeState::UnemploymentCompensated)) {
                add_years_of(ep, expected_aa);
            }
        }
        got.clear();
        for (const DroitsRgId d : by_person_dr[p]) {
            got.emplace_back(dr_year[d], d);
        }
        got_aa.clear();
        for (const DroitsAgircArrcoId d : by_person_aa[p]) {
            got_aa.emplace_back(aa_year[d], d);
        }
        got_fp.clear();
        for (const DroitsFpId d : by_person_fp[p]) {
            got_fp.emplace_back(fp_year[d], d);
        }
        compare_years(p, expected, got, InvariantId::DroitsRgMissingYear, InvariantId::DroitsRgOutsideHistory);
        // `got` vient d'être trié.
        std::ranges::sort(private_years);
        std::size_t k = 0;
        for (const auto& [y, d] : got) {
            while (k < private_years.size() && private_years[k] < y) {
                ++k;
            }
            // Une pension d'invalidité donne des trimestres assimilés sans activité (R. 351-12, 3° CSS).
            const bool invalide = inaptitude[p] == Inaptitude::ExInvalide && debut_inaptitude[p] &&
                                  year_of(*debut_inaptitude[p]) <= y;
            const bool sans_activite = dr_cotises[d] + (invalide ? Trimestres{0} : dr_assimiles[d]) == Trimestres{0};
            // Un parent au foyer a un salaire forfaitaire, et peut-être des trimestres, sans activité.
            const bool nulle = sans_activite && ((dr_salaire[d] == Cents{0} && dr_avpf[d] == Trimestres{0}) ||
                                                 (est_parent[p.value()] != 0 && y >= Year{1972}));
            if (!nulle && (k == private_years.size() || private_years[k] != y)) {
                out.push_back(Violation{InvariantId::DroitsRgWithoutPrivateActivity, d});
            }
        }
        compare_years(p, expected_aa, got_aa, InvariantId::DroitsAgircArrcoMissingYear,
                      InvariantId::DroitsAgircArrcoOutsideHistory);
        compare_years(p, expected_fp, got_fp, InvariantId::DroitsFpMissingYear, InvariantId::DroitsFpOutsideHistory);
    }

    // 2. Au moins une pension de base de droit propre le jour du départ, et aucune pension
    // propre avant lui. Celle du régime général peut le suivre (J4, tâche 4).
    const auto& pn = pop.table<Pensions>();
    const auto pn_person = pn.get<pensions::Person>();
    const auto pn_regime = pn.get<pensions::Regime>();
    const auto pn_kind = pn.get<pensions::Kind>();
    const auto pn_start = pn.get<pensions::Start>();
    const auto by_person_pn = group_by<pensions::Person>(pn, n);
    const auto droit_propre_rg = [&](PensionId r) {
        return pn_regime[r] == Regime::Rg && pn_kind[r] == PensionKind::DroitPropre;
    };
    /// Réversion d'un régime qui tient ses droits dans DroitsReversion : tous, sauf l'Agirc-Arrco.
    const auto reversion_avec_droit = [&](PensionId r) {
        return pn_regime[r] != Regime::AgircArrco && is_reversion(pn_kind[r]);
    };
    for (const EpisodeId ep : eps.row_ids()) {
        if (ep_state[ep] != EpisodeState::Retirement || !valid(ep_person[ep]) ||
            depart[ep_person[ep]] != ep_start[ep]) {
            continue;
        }
        const bool found = std::ranges::any_of(by_person_pn[ep_person[ep]], [&](PensionId r) {
            return pn_kind[r] == PensionKind::DroitPropre && is_base(pn_regime[r]) && pn_start[r] == ep_start[ep];
        });
        if (!found) {
            out.push_back(Violation{InvariantId::RetirementWithoutPension, ep});
        }
    }
    for (const PensionId r : pn.row_ids()) {
        if (pn_kind[r] != PensionKind::DroitPropre || !valid(pn_person[r])) {
            continue;
        }
        const bool found = std::ranges::any_of(by_person_ep[pn_person[r]], [&](EpisodeId ep) {
            return ep_state[ep] == EpisodeState::Retirement && ep_start[ep] <= pn_start[r];
        });
        if (!found) {
            out.push_back(Violation{InvariantId::PensionWithoutRetirement, r});
        }
        if (is_public_base(pn_regime[r])) {
            const PersonId p = pn_person[r];
            const std::optional<VersantFp> versant = pop.get<persons::Versant>()[p];
            const bool apres_depart = std::ranges::any_of(by_person_ep[p], [&](EpisodeId ep) {
                return ep_state[ep] == EpisodeState::Retirement && ep_start[ep] < pn_start[r];
            });
            if (by_person_fp[p].empty() || apres_depart || !versant ||
                (pn_regime[r] == Regime::Sre) != (*versant == VersantFp::Etat)) {
                out.push_back(Violation{InvariantId::PensionPubliqueMismatch, r});
            }
        }
    }

    // 2 bis. Pension RG de droit propre et points acquis <=> pension Agirc-Arrco de droit
    // propre, à la même date et avec le total de ces points.
    const auto droit_propre_aa = [&](PensionId r) {
        return pn_regime[r] == Regime::AgircArrco && pn_kind[r] == PensionKind::DroitPropre;
    };
    const auto points_de = [&](PersonId p) {
        PointsAcquis points;
        for (const DroitsAgircArrcoId d : by_person_aa[p]) {
            points.ajouter(aa.get<droits_agirc_arrco::Year>()[d], aa.get<droits_agirc_arrco::PointsTranche1>()[d],
                           aa.get<droits_agirc_arrco::PointsTranche2>()[d]);
        }
        return points.total();
    };
    const auto pn_points = pn.get<pensions::Points>();
    for (const PensionId r : pn.row_ids()) {
        const PersonId p = pn_person[r];
        if (!valid(p) || !(droit_propre_rg(r) || droit_propre_aa(r))) {
            continue;
        }
        const bool aa_row = droit_propre_aa(r);
        const bool paire = std::ranges::any_of(by_person_pn[p], [&](PensionId x) {
            return (aa_row ? droit_propre_rg(x) : droit_propre_aa(x)) && pn_start[x] == pn_start[r];
        });
        if (aa_row && (!paire || pn_points[r] != points_de(p))) {
            out.push_back(Violation{InvariantId::PensionAgircArrcoWithoutDroits, r});
        }
        if (!aa_row && !paire && points_de(p) > CentiPoints{0}) {
            out.push_back(Violation{InvariantId::PensionAgircArrcoMissing, r});
        }
    }

    // 2 ter. Prestation RAFP de droit propre : tous les points des services, et eux seuls.
    const auto fp_points = fp.get<droits_fp::PointsRafp>();
    for (const PensionId r : pn.row_ids()) {
        if (pn_regime[r] != Regime::Rafp || pn_kind[r] != PensionKind::DroitPropre || !valid(pn_person[r])) {
            continue;
        }
        CentiPoints total{0};
        for (const DroitsFpId d : by_person_fp[pn_person[r]]) {
            total += fp_points[d];
        }
        if (pn_points[r] != total) {
            out.push_back(Violation{InvariantId::PensionRafpMismatch, r});
        }
    }

    // 2 quater. Retraite progressive : l'emploi à temps partiel d'avant le départ donne ses dates à
    // toutes les fractions. Une fraction s'éteint le premier jour du mois qui suit le dernier jour de
    // cet emploi, sauf si la personne est morte avant.
    const auto ep_quotite = eps.get<episodes::Quotite>();
    const auto emploi_partiel = [&](PersonId p) -> std::optional<EpisodeId> {
        for (const EpisodeId ep : by_person_ep[p]) {
            if (is_employment(ep_state[ep]) && ep_quotite[ep] != kTempsPlein && (!depart[p] || ep_start[ep] < *depart[p])) {
                return ep;
            }
        }
        return std::nullopt;
    };
    const auto fin_attendue = [&](PersonId p, EpisodeId ep) -> std::optional<Date> {
        if (!ep_end[ep]) {
            return std::nullopt;
        }
        const Date fin = first_of_month_plus(*ep_end[ep] - std::chrono::days{1}, std::chrono::months{1});
        const std::optional<Date> mort = pop.get<persons::DeathDate>()[p];
        return mort && *mort < fin ? std::nullopt : std::optional{fin};
    };
    const auto pn_fin = pn.get<pensions::End>();
    const auto pn_plancher = pn.get<pensions::Plancher>();
    for (const PensionId r : pn.row_ids()) {
        const PersonId p = pn_person[r];
        if (pn_kind[r] != PensionKind::Progressive || !valid(p)) {
            continue;
        }
        const std::optional<EpisodeId> ep = emploi_partiel(p);
        const bool complete = std::ranges::any_of(by_person_pn[p], droit_propre_rg);
        if (!ep || ep_start[*ep] != pn_start[r] || pn_fin[r] != fin_attendue(p, *ep) ||
            (complete && pn_plancher[r] != Cents{0})) {
            out.push_back(Violation{InvariantId::PensionProgressiveMismatch, r});
        }
    }
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<EpisodeId> ep = emploi_partiel(p);
        if (ep && ep_start[*ep] < as_of && std::ranges::none_of(by_person_pn[p], [&](PensionId r) {
                return pn_kind[r] == PensionKind::Progressive && is_base(pn_regime[r]) && pn_start[r] == ep_start[*ep];
            })) {
            out.push_back(Violation{InvariantId::EmploiProgressifSansPension, *ep});
        }
    }

    // 3. Droit à réversion ouvert <=> pension de réversion, de mêmes régime et type, à la même date ;
    // un mariage entre le bénéficiaire et le défunt.
    const auto& rv = pop.table<DroitsReversion>();
    const auto rv_person = rv.get<droits_reversion::Person>();
    const auto rv_origin = rv.get<droits_reversion::Origin>();
    const auto rv_regime = rv.get<droits_reversion::Regime>();
    const auto rv_kind = rv.get<droits_reversion::Kind>();
    const auto rv_effet = rv.get<droits_reversion::DateEffet>();
    const auto by_person_rv = group_by<droits_reversion::Person>(rv, n);
    const auto pn_origin = pn.get<pensions::Origin>();
    const auto& un = pop.table<Unions>();
    const auto by_person_un = group_by<unions::PartnerA, unions::PartnerB>(un, n);
    for (const PensionId r : pn.row_ids()) {
        if (!reversion_avec_droit(r) || !valid(pn_person[r])) {
            continue;
        }
        if (std::ranges::none_of(by_person_rv[pn_person[r]], [&](DroitsReversionId d) {
                return rv_origin[d] == pn_origin[r] && rv_regime[d] == pn_regime[r] && rv_kind[d] == pn_kind[r] &&
                       rv_effet[d] == pn_start[r];
            })) {
            out.push_back(Violation{InvariantId::ReversionWithoutDroit, r});
        }
    }
    const auto maries = [&](PersonId p, PersonId defunt) {
        return std::ranges::any_of(by_person_un[p], [&](UnionId u) {
            return un.get<unions::MarriageDate>()[u] &&
                   (un.get<unions::PartnerA>()[u] == defunt || un.get<unions::PartnerB>()[u] == defunt);
        });
    };
    for (const PensionId r : pn.row_ids()) {
        if (pn_regime[r] == Regime::AgircArrco && is_reversion(pn_kind[r]) && valid(pn_person[r]) &&
            !maries(pn_person[r], pn_origin[r])) {
            out.push_back(Violation{InvariantId::ReversionAgircArrcoWithoutMarriage, r});
        }
    }
    for (const DroitsReversionId d : rv.row_ids()) {
        const PersonId p = rv_person[d];
        if (!valid(p)) {
            continue;
        }
        if (rv_effet[d] && std::ranges::none_of(by_person_pn[p], [&](PensionId r) {
                return reversion_avec_droit(r) && pn_origin[r] == rv_origin[d] && pn_regime[r] == rv_regime[d] &&
                       pn_kind[r] == rv_kind[d] && pn_start[r] == *rv_effet[d];
            })) {
            out.push_back(Violation{InvariantId::DroitsReversionWithoutPension, d});
        }
        if (!maries(p, rv_origin[d])) {
            out.push_back(Violation{InvariantId::DroitsReversionWithoutMarriage, d});
        }
    }

    // 3 bis. Fonction publique et RAFP : la ligne Pensions suit l'état du droit ; rien n'est servi
    // à qui vit en couple, et une seule réversion publique l'est à la fois.
    const auto rv_etat = rv.get<droits_reversion::Etat>();
    const auto rv_base = rv.get<droits_reversion::BaseAmount>();
    const auto rv_majoration = rv.get<droits_reversion::MajorationAmount>();
    const auto pn_amount = pn.get<pensions::MonthlyAmount>();
    const auto pn_base = pn.get<pensions::BaseAmount>();
    const auto pn_end = pn.get<pensions::End>();
    const auto pn_capital = pn.get<pensions::Capital>();
    const auto en_couple = [&](PersonId p) {
        return std::ranges::any_of(by_person_un[p], [&](UnionId u) {
            const std::optional<Date> fin = un.get<unions::End>()[u];
            return un.get<unions::Start>()[u] < as_of && (!fin || *fin > as_of);
        });
    };
    std::vector<unsigned char> publique_servie(n, 0);
    for (const DroitsReversionId d : rv.row_ids()) {
        const PersonId p = rv_person[d];
        const Regime regime = rv_regime[d];
        if (regime == Regime::Rg || !valid(p) || !valid(rv_origin[d])) {
            continue;
        }
        const std::optional<VersantFp> versant = pop.get<persons::Versant>()[rv_origin[d]];
        if (!versant || (is_public_base(regime) && (regime == Regime::Sre) != (*versant == VersantFp::Etat))) {
            out.push_back(Violation{InvariantId::ReversionPubliqueMismatch, d});
        }
        const bool servie = rv_etat[d] == EtatDroitReversion::DefinitiveEntiere;
        for (const PensionId r : by_person_pn[p]) {
            if (!rv_effet[d] || !reversion_avec_droit(r) || pn_regime[r] != regime || pn_origin[r] != rv_origin[d]) {
                continue;
            }
            const Cents base = servie ? rv_base[d] : Cents{0};
            const Cents pension = servie ? rv_base[d] + rv_majoration[d] : Cents{0};
            if (pn_end[r].has_value() == servie || pn_base[r] != base || pn_amount[r] != pension) {
                out.push_back(Violation{InvariantId::ReversionPubliqueMismatch, d});
            }
            // Après le décès du bénéficiaire, plus rien n'est servi : l'état reste tel quel.
            const std::optional<Date> mort = pop.get<persons::DeathDate>()[p];
            if (!servie || pn_capital[r] != Cents{0} || (mort && *mort < as_of)) {
                continue;
            }
            const bool seconde = is_public_base(regime) && publique_servie[p.value()] != 0;
            if (is_public_base(regime)) {
                publique_servie[p.value()] = 1;
            }
            if (seconde || en_couple(p)) {
                out.push_back(Violation{InvariantId::ReversionPubliqueNonSuspendue, d});
            }
        }
    }

    // 4. Cumul : une ligne par année passée que touche un emploi commencé après le départ, si une
    // pension de base de droit propre a pris effet avant la fin de l'année.
    const auto rc_year = pop.get<reductions_cumul::Year>();
    const auto by_person_rc = group_by<reductions_cumul::Person>(pop.table<ReductionsCumul>(), n);
    std::vector<Year> cumulees;
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        std::optional<Year> pension;
        for (const PensionId r : by_person_pn[p]) {
            if (pn_kind[r] == PensionKind::DroitPropre && is_base(pn_regime[r])) {
                pension = std::min(pension.value_or(year_of(pn_start[r])), year_of(pn_start[r]));
            }
        }
        cumulees.clear();
        for (const EpisodeId ep : by_person_ep[p]) {
            if (!is_employment(ep_state[ep]) || !pension || !depart[p] || ep_start[ep] < *depart[p]) {
                continue;
            }
            // Un épisode ouvert touche chaque année simulée ; un épisode clos, jusqu'à la veille de sa fin.
            const Date fin = std::min(ep_end[ep].value_or(as_of), as_of);
            for (Year y = std::max(year_of(ep_start[ep]), *pension); first_day_of(y) < fin; y += std::chrono::years{1}) {
                cumulees.push_back(y);
            }
        }
        std::ranges::sort(cumulees);
        cumulees.erase(std::ranges::unique(cumulees).begin(), cumulees.end());
        for (const ReductionCumulId r : by_person_rc[p]) {
            if (!std::ranges::binary_search(cumulees, rc_year[r])) {
                out.push_back(Violation{InvariantId::ReductionCumulOutsideHistory, r});
            }
        }
        for (const Year y : cumulees) {
            if (std::ranges::none_of(by_person_rc[p], [&](ReductionCumulId r) { return rc_year[r] == y; })) {
                out.push_back(Violation{InvariantId::ReductionCumulMissing, p});
            }
        }
    }

    // 5. Droits en cumul intégral : ceux d'un seul emploi privé d'après le départ, donc des années
    // qui se suivent, à partir du 1er janvier après la première. Nouvelle pension : elle suit ces
    // droits, et compte tous leurs points à l'Agirc-Arrco.
    const auto dc_year = pop.get<droits_cumul::Year>();
    const auto dc_debut = pop.get<droits_cumul::Debut>();
    const auto dc_points = pop.get<droits_cumul::Points>();
    const auto by_person_dc = group_by<droits_cumul::Person>(pop.table<DroitsCumul>(), n);
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::span<const DroitsCumulId> droits = by_person_dc[p];
        for (std::size_t k = 0; k < droits.size(); ++k) {
            const Date debut = dc_debut[droits[k]];
            const bool en_emploi = std::ranges::any_of(by_person_ep[p], [&](EpisodeId ep) {
                return ep_state[ep] == EpisodeState::EmploymentPrivate && depart[p] && ep_start[ep] >= *depart[p] &&
                       ep_start[ep] <= debut && (!ep_end[ep] || *ep_end[ep] > debut);
            });
            const bool suite = k == 0 || (dc_year[droits[k]] == dc_year[droits[k - 1]] + std::chrono::years{1} &&
                                          debut == first_day_of(dc_year[droits[k]]));
            if (!en_emploi || !suite) {
                out.push_back(Violation{InvariantId::DroitsCumulOutsideHistory, droits[k]});
            }
        }
        for (const PensionId r : by_person_pn[p]) {
            if (pn_kind[r] != PensionKind::NouvellePension) {
                continue;
            }
            CentiPoints points{0};
            for (const DroitsCumulId d : droits) {
                points += dc_points[d];
            }
            if (droits.empty() || pn_start[r] <= dc_debut[droits.back()] ||
                (pn_regime[r] == Regime::AgircArrco && pn_points[r] != points)) {
                out.push_back(Violation{InvariantId::NouvellePensionWithoutDroits, r});
            }
        }
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

std::vector<Violation> validate(const PopulationBeforeReplay& before, const ValidationBounds& bounds) {
    const Population& pop = before.population();
    std::vector<Violation> out = validate(pop, bounds);
    // Avant le rejeu, droits et pensions n'existent pas encore : toute ligne est
    // une violation, quelle que soit sa validité par ailleurs.
    for (const auto d : pop.table<DroitsRg>().row_ids()) {
        out.push_back(Violation{InvariantId::DroitsRgBeforeReplay, d});
    }
    for (const auto d : pop.table<DroitsAgircArrco>().row_ids()) {
        out.push_back(Violation{InvariantId::DroitsAgircArrcoBeforeReplay, d});
    }
    for (const auto d : pop.table<DroitsFp>().row_ids()) {
        out.push_back(Violation{InvariantId::DroitsFpBeforeReplay, d});
    }
    for (const auto pn : pop.table<Pensions>().row_ids()) {
        out.push_back(Violation{InvariantId::PensionBeforeReplay, pn});
    }
    for (const auto r : pop.table<DroitsReversion>().row_ids()) {
        out.push_back(Violation{InvariantId::DroitsReversionBeforeReplay, r});
    }
    for (const auto r : pop.table<Allocations>().row_ids()) {
        out.push_back(Violation{InvariantId::AllocationBeforeReplay, r});
    }
    for (const auto r : pop.table<ReductionsCumul>().row_ids()) {
        out.push_back(Violation{InvariantId::ReductionCumulBeforeReplay, r});
    }
    for (const auto r : pop.table<DroitsCumul>().row_ids()) {
        out.push_back(Violation{InvariantId::DroitsCumulBeforeReplay, r});
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace microsim
