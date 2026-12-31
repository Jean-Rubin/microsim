#pragma once

// Types forts du modèle (SPEC.md § 11).
// Règle : aucune grandeur monétaire, durée légale ou identifiant n'est manipulé
// sous forme d'entier ou de flottant nu. Mélanger deux grandeurs différentes
// doit être une erreur de compilation.

#include <chrono>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>

// Sémantique IEEE stricte exigée (cmake/floating_point.cmake) : le déterminisme
// des sorties en dépend.
#if defined(__FAST_MATH__) || defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__
#error "-ffast-math et options apparentées interdites (cmake/floating_point.cmake)"
#endif

namespace microsim {

/// Grandeur entière typée : s'additionne et se compare uniquement avec elle-même,
/// se multiplie par un scalaire entier. Pas de division : les règles d'arrondi
/// relèvent de la législation, pas du type.
template <class Tag, std::signed_integral Rep>
class Quantity {
public:
    using rep = Rep;

    constexpr Quantity() noexcept = default;
    constexpr explicit Quantity(Rep v) noexcept : value_{v} {}

    [[nodiscard]] constexpr Rep value() const noexcept { return value_; }

    constexpr Quantity& operator+=(Quantity o) noexcept {
        value_ += o.value_;
        return *this;
    }
    constexpr Quantity& operator-=(Quantity o) noexcept {
        value_ -= o.value_;
        return *this;
    }

    [[nodiscard]] friend constexpr Quantity operator+(Quantity a, Quantity b) noexcept {
        return a += b;
    }
    [[nodiscard]] friend constexpr Quantity operator-(Quantity a, Quantity b) noexcept {
        return a -= b;
    }
    [[nodiscard]] friend constexpr Quantity operator-(Quantity a) noexcept {
        return Quantity{static_cast<Rep>(-a.value_)};
    }
    [[nodiscard]] friend constexpr Quantity operator*(Quantity a, Rep k) noexcept {
        return Quantity{static_cast<Rep>(a.value_ * k)};
    }
    [[nodiscard]] friend constexpr Quantity operator*(Rep k, Quantity a) noexcept {
        return a * k;
    }

    friend constexpr bool operator==(Quantity, Quantity) noexcept = default;
    friend constexpr auto operator<=>(Quantity, Quantity) noexcept = default;

private:
    Rep value_{0};
};

/// Montant monétaire exact, en centimes d'euro.
using Cents = Quantity<struct CentsTag, std::int64_t>;

/// Durée légale exprimée en trimestres.
using Trimestres = Quantity<struct TrimestresTag, std::int32_t>;

/// Durée légale exprimée en jours (jours de chômage indemnisé, R. 351-12 CSS).
using Jours = Quantity<struct JoursTag, std::int32_t>;

/// Jours pondérés par la quotité de travail, en centièmes de jour : exact, sans arrondi. Dix jours
/// à 60 % font 600.
using CentiJours = Quantity<struct CentiJoursTag, std::int64_t>;

/// Nombre d'enfants, au sens d'une règle de droit (R. 173-3-2 CSS : enfants au titre
/// desquels l'assuré bénéficie d'une majoration de durée d'assurance).
using NombreEnfants = Quantity<struct NombreEnfantsTag, std::int32_t>;

/// Taux légal en cent-millièmes (1/100 000) : exact pour 50 %, 0,625 % et 1,25 %.
/// Un taux Catala qui n'est pas un multiple de 1/100 000 n'est pas représentable :
/// l'adaptateur le signale au lieu de l'arrondir.
using Taux = Quantity<struct TauxTag, std::int32_t>;

/// Quotité de travail d'un emploi, en centièmes d'un temps complet : arrondie à l'unité, comme
/// l'article R. 161-19-6 CSS le fait pour la retraite progressive.
using Quotite = Quantity<struct QuotiteTag, std::int32_t>;
inline constexpr Quotite kTempsPlein{100};

/// Écart de salaire propre à une personne, en millièmes de logarithme népérien.
using MilliLog = Quantity<struct MilliLogTag, std::int32_t>;

/// Coefficient multiplicatif en millièmes (trois décimales exactes), comme les
/// coefficients de revalorisation des salaires publiés par la CNAV.
using Coefficient = Quantity<struct CoefficientTag, std::int32_t>;

/// Points de retraite complémentaire, en centièmes de point (deux décimales exactes).
using CentiPoints = Quantity<struct CentiPointsTag, std::int64_t>;

/// Valeur d'un point de retraite (d'achat ou de service), en dix-millièmes d'euro :
/// 17,3982 € = 173 982. Le régime la fixe à quatre décimales, plus fines que Cents.
using ValeurPoint = Quantity<struct ValeurPointTag, std::int32_t>;

/// Valeur d'un point de la RAFP (d'acquisition ou de service), en cent-millièmes d'euro :
/// 0,05671 € = 5 671. L'ERAFP la fixe à cinq décimales au plus.
using ValeurPointRafp = Quantity<struct ValeurPointRafpTag, std::int32_t>;

/// Mois d'une année civile. Vide par défaut.
class MoisCivils {
public:
    constexpr MoisCivils() noexcept = default;

    constexpr void ajouter(std::chrono::month m) noexcept {
        bits_ = static_cast<std::uint16_t>(bits_ | (1U << (static_cast<unsigned>(m) - 1U)));
    }
    [[nodiscard]] constexpr bool contient(std::chrono::month m) const noexcept {
        return (bits_ >> (static_cast<unsigned>(m) - 1U) & 1U) != 0;
    }
    [[nodiscard]] constexpr bool vide() const noexcept { return bits_ == 0; }
    /// Bit m − 1 : le mois m.
    [[nodiscard]] constexpr std::uint16_t bits() const noexcept { return bits_; }

    friend constexpr auto operator<=>(MoisCivils, MoisCivils) noexcept = default;

private:
    std::uint16_t bits_ = 0;
};

/// Demi-parts de quotient familial (impôt sur le revenu).
using DemiParts = Quantity<struct DemiPartsTag, std::int32_t>;

/// Effectif : nombre de personnes ou d'événements (cibles et diagnostics d'alignement).
using Count = Quantity<struct CountTag, std::int64_t>;

/// Âge moyen ou espérance de vie, en centièmes d'année : 62,95 ans = 6 295 (cibles de J5).
using CentiAnnees = Quantity<struct CentiAnneesTag, std::int32_t>;

/// Durée d'assurance moyenne d'un groupe, en centièmes de trimestre. Une durée individuelle
/// reste un nombre entier de Trimestres.
using CentiTrimestres = Quantity<struct CentiTrimestresTag, std::int32_t>;

/// Identifiant typé, sans arithmétique. Construit par défaut à la valeur invalide.
template <class Tag, std::unsigned_integral Rep = std::uint32_t>
class Id {
public:
    using rep = Rep;

    constexpr Id() noexcept = default;
    constexpr explicit Id(Rep v) noexcept : value_{v} {}

    [[nodiscard]] static constexpr Id invalid() noexcept { return Id{}; }
    [[nodiscard]] constexpr bool is_valid() const noexcept { return value_ != kInvalid; }
    [[nodiscard]] constexpr Rep value() const noexcept { return value_; }

    friend constexpr bool operator==(Id, Id) noexcept = default;
    friend constexpr auto operator<=>(Id, Id) noexcept = default;

private:
    static constexpr Rep kInvalid = std::numeric_limits<Rep>::max();
    Rep value_{kInvalid};
};

/// Identifiants des entités. Égaux à l'indice de ligne dans la table (SPEC.md § 4.1).
using PersonId = Id<struct PersonTag>;
using HouseholdId = Id<struct HouseholdTag>;
using UnionId = Id<struct UnionTag>;
using FiliationId = Id<struct FiliationTag>;
using EpisodeId = Id<struct EpisodeTag>;
using DroitsRgId = Id<struct DroitsRgTag>;
using DroitsAgircArrcoId = Id<struct DroitsAgircArrcoTag>;
using DroitsFpId = Id<struct DroitsFpTag>;
using PensionId = Id<struct PensionTag>;
using DroitsReversionId = Id<struct DroitsReversionTag>;
using AllocationId = Id<struct AllocationTag>;
using ReductionCumulId = Id<struct ReductionCumulTag>;
using DroitsCumulId = Id<struct DroitsCumulTag>;
using AlignmentLogId = Id<struct AlignmentLogTag>;
using LegislationLogId = Id<struct LegislationLogTag>;
using MatchingLogId = Id<struct MatchingLogTag>;

/// Foyer d'origine : personnes reliées par une union, une filiation ou un ménage (population/duplication.hpp).
/// Ce n'est pas une ligne de table.
using FoyerId = Id<struct FoyerTag>;

/// Dates au jour près (SPEC.md § 3.3), cohérentes avec les dates Catala.
using Date = std::chrono::sys_days;
using Year = std::chrono::year;

}  // namespace microsim
