#pragma once

// Alignement démographique (SPEC.md § 5.1, tâche 7) : quantile des temps latents.
//
// Principe. Une personne exposée à un risque dans l'année a un tirage
// Eᵢ = −log uᵢ (exponentielle unité, son tirage Philox habituel) et un risque
// cumulé de base Λᵢ sur son exposition de l'année. Avec le risque multiplié par
// θ, l'événement a lieu dans l'année si et seulement si θ·Λᵢ >= Eᵢ, c'est-à-dire
// θ >= tᵢ = Eᵢ/Λᵢ (seuil d'activation), et il a lieu à H⁻¹(Eᵢ/θ). Le nombre
// d'événements d'une cellule est donc une fonction en escalier croissante de θ.
// Prendre θ dans le palier où ce nombre vaut la cible rend le total exact, avec
// les mêmes tirages et sans aucun aléa supplémentaire : c'est un alignement par
// tri dont le score est le seuil latent.
//
// Cellule = (sexe, âge atteint dans l'année), soit année − année de naissance :
// chaque personne appartient à une seule cellule toute l'année, et θ s'applique
// à tout son risque de l'année. Avec l'âge exact, une personne traverserait deux
// cellules et les θ seraient couplés. Le risque de base garde l'âge exact.
//
// Ordre des calculs : θ doit être connu avant le tirage des dates. Chaque module
// aligné (Transitions pour les décès, Births pour les naissances) fait trois
// passes : seuils (Eᵢ, Λᵢ), θ par cellule (solve_cell), puis dates.
//
// Cibles : des bandes d'âges atteints (une bande de plusieurs âges est un
// regroupement déclaré), en compte ou en taux par tête. Une cellule sans bande
// n'est pas alignée (θ = 1) : sans cible, le moteur est celui de la tâche 6.
//
// Cellules impossibles : θ est borné à [θmin, θmax]. Une cible hors de portée
// est plafonnée et signalée (AlignmentStatus) dans le journal AlignmentLog ; le
// mode strict de simulate() en fait une erreur.
//
// Marges multiples (raking, pas en J1). solve_cell reçoit des seuils déjà divisés
// par un multiplicateur a priori ωᵢ de la personne (1 en J1). Avec plusieurs
// marges, θᵢ = Πₘ θₘ,gₘ₍ᵢ₎ : on résout chaque marge à tour de rôle avec
// ωᵢ = produit des autres marges, jusqu'à stabilité. La dernière marge résolue
// est exacte ; les autres sont rapportées avec leur résidu.

#include "microsim/calendar.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace microsim {

/// Âge atteint maximal d'une bande de cible.
inline constexpr int kMaxAlignmentAge = 120;

/// Âge atteint dans l'année y : y − année de naissance (« différence de millésimes »).
[[nodiscard]] constexpr int age_reached(Year y, Date birth) noexcept {
    return static_cast<int>(y) - static_cast<int>(year_of(birth));
}

/// Cible en taux : événements par personne de la bande vivante au 1er janvier.
/// La cible en compte est per_head × effectif, arrondi par round_targets().
struct TargetRate {
    double per_head;
};

/// Cible d'une bande : un compte (déjà à l'échelle de la population simulée) ou un taux.
using TargetValue = std::variant<Count, TargetRate>;

/// Bande de cible : âges atteints [age_min, age_max], inclus.
struct TargetBand {
    Year year;
    DemographicEvent event;
    Sex sex;
    int age_min;
    int age_max;
    TargetValue value;
};

/// Bornes du multiplicateur d'alignement.
struct ThetaBounds {
    double min = 0.1;
    double max = 10.0;
};

struct AlignmentParams {
    ThetaBounds theta{};
    /// Bandes disjointes par (année, événement, sexe). Vide : aucun alignement.
    std::vector<TargetBand> targets;
};

/// Motif de rejet des paramètres d'alignement, ou nullopt s'ils sont cohérents.
[[nodiscard]] std::optional<std::string_view> check_alignment(const AlignmentParams& params);

/// Bandes d'une (année, événement), triées par (sexe, âge), et bande de chaque
/// (sexe, âge atteint). Construit une fois par année et par module.
class YearTargets {
public:
    static constexpr std::uint32_t kNoBand = UINT32_MAX;

    YearTargets(const AlignmentParams& params, Year year, DemographicEvent event);

    [[nodiscard]] const ThetaBounds& bounds() const noexcept { return bounds_; }
    [[nodiscard]] bool empty() const noexcept { return bands_.empty(); }
    [[nodiscard]] std::span<const TargetBand> bands() const noexcept { return bands_; }

    /// Indice de la bande de (sexe, âge atteint), ou kNoBand.
    [[nodiscard]] std::uint32_t band_of(Sex s, int age) const noexcept {
        if (age < 0 || age > kMaxAlignmentAge) {
            return kNoBand;
        }
        return index_[slot(s, age)];
    }

private:
    [[nodiscard]] static std::size_t slot(Sex s, int age) noexcept {
        return (s == Sex::Male ? 0U : 1U) * std::size_t{kMaxAlignmentAge + 1} + static_cast<std::size_t>(age);
    }

    ThetaBounds bounds_;
    std::vector<TargetBand> bands_;
    std::array<std::uint32_t, 2 * (kMaxAlignmentAge + 1)> index_{};
};

/// Cibles en compte des bandes de `targets`, dont `exposed` personnes sont vivantes au 1er janvier.
///
/// Un taux donne rarement un compte entier. Arrondir au plus proche fausserait le total : à 10⁴ personnes, une
/// bande qui attend 0,3 décès n'en aurait jamais. L'attente est donc arrondie à l'entier inférieur après ajout
/// d'un décalage dans [0, 1), qui ne dépend que de l'année, du sexe et de l'âge et qui se répartit également
/// d'une bande et d'une année à l'autre : chaque cible est à moins d'une unité de son attente, et les écarts
/// se compensent. Aucun tirage, et changer la cible d'une bande ne change pas celle des autres.
[[nodiscard]] std::vector<Count> round_targets(const YearTargets& targets, std::span<const Count> exposed);

/// Seuil d'activation d'un événement : Eᵢ/Λᵢ ; 0 si Λᵢ est infini (événement
/// certain), +∞ si Λᵢ est nul (jamais).
[[nodiscard]] double activation_threshold(double e, double lambda) noexcept;

/// Seuil d'activation d'un événement de la cellule. `weight` : nombre d'événements
/// comptés (2 pour des jumeaux). `key` départage les égalités : threshold_key.
struct Threshold {
    double t;
    std::uint32_t weight;
    std::uint64_t key;
};

/// Clé d'égalité : indice de la personne dans une liste triée par identifiant
/// (donc croissante avec PersonId), puis rang de l'événement dans l'année. Le
/// module retrouve la personne par l'indice.
[[nodiscard]] constexpr std::uint64_t threshold_key(std::size_t index, std::uint32_t rank) noexcept {
    return (static_cast<std::uint64_t>(index) << 8U) | rank;
}
[[nodiscard]] constexpr std::size_t threshold_index(std::uint64_t key) noexcept {
    return static_cast<std::size_t>(key >> 8U);
}
[[nodiscard]] constexpr std::uint32_t threshold_rank(std::uint64_t key) noexcept {
    return static_cast<std::uint32_t>(key & 0xFFU);
}

struct CellSolution {
    double theta = 1.0;
    Count target{0};
    Count realized{0};
    AlignmentStatus status = AlignmentStatus::Aligned;
    /// Les `selected` premiers seuils, après l'appel, sont les événements retenus.
    std::size_t selected = 0;
};

/// θ d'une cellule. Réordonne `thresholds` : les `selected` premiers sont les
/// retenus, c'est-à-dire les plus petits dans l'ordre (t, key). Le nombre réalisé
/// est la somme de leurs poids. Poids tous unitaires (décès) : sélection en O(n)
/// (nth_element), sans tri. Sinon (naissances, jumeaux) : tri complet.
///   - cible dans [N(θmin), N(θmax)] : le plus petit préfixe de poids >= cible ;
///     s'il la dépasse (seuil marginal de poids 2), le préfixe précédent
///     (AlignedOffByJump, écart 1). θ est la moyenne géométrique du palier
///     [t₍ₖ₎, t₍ₖ₊₁₎) ∩ [θmin, θmax] : jamais sa borne, qui placerait l'événement
///     marginal exactement à la fin de l'exposition ;
///   - cible > 0 sans aucun seuil fini : NoExposure, θ = 1 ;
///   - cible > N(θmax) : CappedHigh, θ = θmax ; cible < N(θmin) : CappedLow, θ = θmin.
/// Sans allocation ni état : utilisable dans une région parallèle.
[[nodiscard]] CellSolution solve_cell(std::span<Threshold> thresholds, Count target,
                                      const ThetaBounds& bounds) noexcept;

/// Solutions de toutes les bandes d'une année.
struct BandSolutions {
    std::vector<CellSolution> cells;  // une par bande (YearTargets::bands())
    std::vector<Threshold> sorted;    // seuils regroupés par bande, retenus en tête (solve_cell)
    std::vector<std::size_t> offsets;  // bande b : sorted[offsets[b], offsets[b + 1])

    /// Seuils retenus de la bande b.
    [[nodiscard]] std::span<const Threshold> selected(std::size_t b) const noexcept {
        return std::span{sorted}.subspan(offsets[b], cells[b].selected);
    }
};

/// Regroupe les seuils par bande (`band[j]` : bande du seuil j, jamais kNoBand),
/// puis résout chaque bande, en série. `exposed[b]` : vivants
/// de la bande b au 1er janvier, pour les cibles en taux.
[[nodiscard]] BandSolutions solve_bands(const YearTargets& targets, std::span<const Threshold> thresholds,
                                        std::span<const std::uint32_t> band, std::span<const Count> exposed);

/// Ligne du journal d'alignement (à appeler en série, hors région parallèle).
template <class V>
void append_alignment_log(V& v, Year year, const TargetBand& band, Count exposed, const CellSolution& s) {
    v.template append<AlignmentLog>(
        Field<alignment_log::Year>{year}, Field<alignment_log::Event>{band.event}, Field<alignment_log::Sex>{band.sex},
        Field<alignment_log::AgeMin>{band.age_min}, Field<alignment_log::AgeMax>{band.age_max},
        Field<alignment_log::Exposed>{exposed}, Field<alignment_log::Target>{s.target},
        Field<alignment_log::Realized>{s.realized}, Field<alignment_log::Theta>{s.theta},
        Field<alignment_log::Status>{s.status});
}

}  // namespace microsim
