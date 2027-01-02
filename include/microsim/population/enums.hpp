#pragma once

// États et modalités des tables de population (SPEC.md § 4).
// Valeurs explicites et figées : elles apparaîtront dans les sorties Parquet.

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace microsim {

enum class Sex : std::uint8_t {
    Male = 1,
    Female = 2,
};
/// Rang d'un tableau par sexe : Male, Female.
[[nodiscard]] constexpr std::size_t sex_index(Sex s) noexcept { return s == Sex::Male ? 0U : 1U; }

/// Niveau de diplôme, en trois postes pour J1.
enum class Diploma : std::uint8_t {
    None = 0,
    Secondary = 1,
    Higher = 2,
};

/// États des épisodes (SPEC.md § 4.2).
enum class EpisodeState : std::uint8_t {
    EmploymentPrivate = 1,
    EmploymentFpSedentaire = 2,  // fonction publique, catégorie sédentaire
    EmploymentFpActive = 3,      // fonction publique, catégorie active
    UnemploymentCompensated = 4,
    UnemploymentUncompensated = 5,
    SicknessDisability = 6,
    Studies = 7,
    Inactivity = 8,
    Retirement = 9,
};

/// Nombre d'états d'épisode ; l'indice d'un état est sa valeur moins 1.
inline constexpr std::size_t kEpisodeStateCount = 9;

[[nodiscard]] constexpr std::size_t state_index(EpisodeState s) noexcept {
    return static_cast<std::size_t>(s) - 1;
}

/// L'état est-il un emploi (seuls les emplois portent un salaire) ?
[[nodiscard]] constexpr bool is_employment(EpisodeState s) noexcept {
    switch (s) {
        case EpisodeState::EmploymentPrivate:
        case EpisodeState::EmploymentFpSedentaire:
        case EpisodeState::EmploymentFpActive:
            return true;
        case EpisodeState::UnemploymentCompensated:
        case EpisodeState::UnemploymentUncompensated:
        case EpisodeState::SicknessDisability:
        case EpisodeState::Studies:
        case EpisodeState::Inactivity:
        case EpisodeState::Retirement:
            return false;
    }
    return false;
}

/// Motif de fin d'une union. `Ongoing` : union en cours (pas de date de fin).
enum class UnionEndReason : std::uint8_t {
    Ongoing = 0,
    Separation = 1,
    Widowhood = 2,
};

/// L'enfant a-t-il été élevé par ce parent (majorations, durées) ?
enum class Upbringing : std::uint8_t {
    NotRaised = 0,
    Raised = 1,
};

/// Versant de la fonction publique d'un fonctionnaire civil, donc régime qui l'affilie
/// (EAD-036). La territoriale et l'hospitalière ont le même régime et les mêmes règles.
enum class VersantFp : std::uint8_t {
    Etat = 1,                  // SRE
    TerritorialHospitalier = 2,  // CNRACL
};

/// Santé au travail d'une personne, au sens du départ (L. 351-7, L. 341-15 CSS ; population/inaptitude.hpp).
enum class Inaptitude : std::uint8_t {
    Aucune = 0,
    Inapte = 1,      // reconnu inapte au travail au départ, sans pension d'invalidité
    ExInvalide = 2,  // titulaire d'une pension d'invalidité, que la retraite remplacera
};

/// Début d'activité d'un assuré (D. 351-1-3 CSS, D. 16-3 CPCMR), le plus précoce de ceux qu'il
/// remplit : cinq trimestres d'assurance à la fin de l'année du 16e, 17e, 18e, 20e ou 21e
/// anniversaire, quatre pour une naissance d'octobre à décembre. Qui remplit une condition
/// remplit aussi les suivantes. Valeur : l'âge, en années.
enum class DebutAvant : std::uint8_t {
    Ans16 = 16,
    Ans17 = 17,
    Ans18 = 18,
    Ans20 = 20,
    Ans21 = 21,
};

/// Voie d'un départ avant l'âge légal qui dépend de la carrière. L'âge anticipé de la catégorie
/// active, acquis une fois pour toutes, n'en est pas une.
enum class DepartAnticipe : std::uint8_t {
    CarriereLongue = 1,  // L. 351-1-1 CSS, L. 25 bis CPCMR
};

/// Régimes de retraite. Un filtre est un `switch` exhaustif, ou un test positif sur le
/// régime voulu ; jamais « pas le régime général, donc l'Agirc-Arrco ».
enum class Regime : std::uint8_t {
    Rg = 1,
    AgircArrco = 2,  // complémentaire des salariés du privé (J3)
    Sre = 3,         // service des retraites de l'État (J4)
    Cnracl = 4,      // fonctionnaires territoriaux et hospitaliers (J4)
    Rafp = 5,        // retraite additionnelle de la fonction publique, en points (J4)
};
inline constexpr std::array kRegimes{Regime::Rg, Regime::AgircArrco, Regime::Sre, Regime::Cnracl, Regime::Rafp};

/// Régimes de base de la fonction publique : leur pension prend effet au départ.
[[nodiscard]] constexpr bool is_public_base(Regime r) noexcept {
    switch (r) {
        case Regime::Sre:
        case Regime::Cnracl: return true;
        case Regime::Rg:
        case Regime::AgircArrco:
        case Regime::Rafp: return false;
    }
    std::unreachable();
}

/// Régimes de base : une pension de l'un d'eux prend effet le jour du départ.
[[nodiscard]] constexpr bool is_base(Regime r) noexcept { return r == Regime::Rg || is_public_base(r); }

/// Série de revalorisations d'une pension de base.
enum class SerieRevalorisation : std::uint8_t {
    RegimeGeneral,     ///< L. 161-23-1 CSS
    FonctionPublique,  ///< L. 16 CPCMR : avant 2004, la valeur du point d'indice
};

[[nodiscard]] constexpr SerieRevalorisation serie_de(Regime regime) noexcept {
    return is_public_base(regime) ? SerieRevalorisation::FonctionPublique : SerieRevalorisation::RegimeGeneral;
}

/// Type de pension.
enum class PensionKind : std::uint8_t {
    DroitPropre = 1,
    Reversion = 2,  // pension du conjoint ou de l'ex-conjoint d'un assuré décédé (L. 353-1 CSS)
    // Fraction d'une pension liquidée à titre provisoire (retraite progressive, L. 161-22-1-5 CSS).
    // Ce n'est pas la première pension : la pension complète, DroitPropre, la remplace.
    Progressive = 3,
    NouvellePension = 4,    // droit propre acquis en cumul intégral (L. 161-22-1-1 CSS)
    ReversionNouvelle = 5,  // réversion d'une NouvellePension, à côté de celle de la première pension
};

/// Pension de droit dérivé, servie à l'ayant droit d'un défunt.
[[nodiscard]] constexpr bool is_reversion(PensionKind k) noexcept {
    switch (k) {
        case PensionKind::Reversion:
        case PensionKind::ReversionNouvelle: return true;
        case PensionKind::DroitPropre:
        case PensionKind::Progressive:
        case PensionKind::NouvellePension: return false;
    }
    std::unreachable();
}

/// Droits acquis en cumul intégral, après une première pension, et leur réversion.
[[nodiscard]] constexpr bool is_nouvelle(PensionKind k) noexcept {
    switch (k) {
        case PensionKind::NouvellePension:
        case PensionKind::ReversionNouvelle: return true;
        case PensionKind::DroitPropre:
        case PensionKind::Reversion:
        case PensionKind::Progressive: return false;
    }
    std::unreachable();
}

/// Pension servie en droit propre à titre définitif, ou sa réversion : tout sauf une retraite
/// progressive.
[[nodiscard]] constexpr bool is_definitive(PensionKind k) noexcept {
    switch (k) {
        case PensionKind::DroitPropre:
        case PensionKind::Reversion:
        case PensionKind::NouvellePension:
        case PensionKind::ReversionNouvelle: return true;
        case PensionKind::Progressive: return false;
    }
    std::unreachable();
}

/// État d'un droit à réversion (table DroitsReversion). « Définitif » : la réversion
/// n'est plus révisable selon les ressources (R. 353-1-1 CSS).
enum class EtatDroitReversion : std::uint8_t {
    EnAttente = 1,           // pas encore ouvert : moins de 55 ans, ou ressources trop élevées
    Revisable = 2,           // ouvert ; montant nul tant que les ressources dépassent le plafond
    DefinitiveEntiere = 3,
    DefinitiveReduite = 4,   // MontantReduit est revalorisé
    Eteinte = 5,             // suspendue à la date définitive : plus rien n'est dû (EAD-029)
    // Fonction publique et RAFP (J4, tâche 9) : ni âge ni ressources, donc jamais révisable. Un
    // droit ouvert est DefinitiveEntiere ; il est Suspendue pendant une nouvelle vie en couple.
    Suspendue = 6,
};

/// Règles du cumul d'un emploi et d'une retraite, selon l'effet de la première pension de base
/// (L. 161-22 CSS, avant et à compter du 1er janvier 2027 ; J4 bis, tâche 6).
enum class RegleCumul : std::uint8_t {
    Anciennes = 1,
    Nouvelles = 2,
};

/// Vivier d'une personne en recherche d'un partenaire (engine/matching.hpp).
enum class PartnerPool : std::uint8_t {
    OtherSex = 0,
    SameSex = 1,
};

/// Événement démographique aligné (tâche 7).
enum class DemographicEvent : std::uint8_t {
    Death = 1,
    Birth = 2,
};

/// Appel législatif en échec (journal LegislationLog, tâche 9).
enum class LegislationCall : std::uint8_t {
    Acquisition = 1,
    Liquidation = 2,
    Service = 3,
    Planification = 4,  // liquidations d'essai du module de départ
    Reversion = 5,      // droits du défunt, ouverture, réexamen et revalorisation de la réversion
    AcquisitionAgircArrco = 6,
    LiquidationAgircArrco = 7,
    ServiceAgircArrco = 8,
    MinimumRg = 9,
    ReversionAgircArrco = 10,
    Aspa = 11,
    AcquisitionFp = 12,  // services et points RAFP de la fonction publique (J4)
    LiquidationFp = 13,  // pension de la fonction publique, droit et montant (J4, tâche 6)
    LiquidationRafp = 14,  // date d'effet et prestation de la RAFP (J4, tâche 7)
    ServiceRafp = 15,
    ReversionFp = 16,    // réversion publique : condition de mariage, droits du défunt, part (J4, tâche 9)
    ReversionRafp = 17,
    DebutActivite = 18,  // début d'activité, pour les carrières longues (J4 bis, tâche 2)
    Cumul = 19,          // réduction des pensions d'un retraité qui travaille (J4 bis, tâche 6)
    NouvellePension = 20,  // droits acquis en cumul intégral, et leur liquidation (J4 bis, tâche 7)
    Progressive = 21,      // part versée d'une retraite progressive (J4 bis, tâche 8)
};

/// Issue de l'alignement d'une cellule (engine/alignment.hpp).
enum class AlignmentStatus : std::uint8_t {
    Aligned = 0,           // réalisé = cible
    AlignedOffByJump = 1,  // |réalisé − cible| = 1 : l'événement marginal compte double (jumeaux)
    NoExposure = 2,        // cible > 0, personne n'est exposé
    CappedHigh = 3,        // cible inatteignable avec θ <= θmax : θ = θmax
    CappedLow = 4,         // cible inatteignable avec θ >= θmin : θ = θmin
};

}  // namespace microsim
