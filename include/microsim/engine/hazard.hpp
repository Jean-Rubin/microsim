#pragma once

// Risques constants par morceaux : noyau pur du moteur temporel (SPEC.md § 3.2).
//
// Temps en jours (décision D0 du plan de la tâche 6) :
//   - l'origine est le début du jour du curseur ; un morceau est une durée
//     (nombre entier de jours, > 0) et un risque instantané par jour ;
//   - on tire E = −log(u), exponentielle unité, et on cherche le premier instant
//     τ où le risque cumulé H(τ) atteint E (inversion du risque cumulé) ;
//   - l'événement prend effet le jour origine + ⌈τ⌉ (effect_offset) : au plus un
//     événement par jour, jamais d'intervalle vide, et, comme toutes les coupures
//     tombent sur des débuts de jour, P(effet > origine + n) = exp(−H(n)) exactement.
//
// Les risques des paramètres sont annuels ; per_day() les convertit avec une
// année moyenne de 365,25 jours.
//
// Aucune allocation, aucune exception, aucun état : utilisable dans une région
// parallèle.

#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace microsim::hazard {

inline constexpr double kDaysPerYear = 365.25;
/// Risque infini : l'événement est certain au début du morceau (décès à l'âge ω).
inline constexpr double kInfinite = std::numeric_limits<double>::infinity();

/// Risque annuel → risque par jour.
[[nodiscard]] constexpr double per_day(double annual) noexcept {
    return annual / kDaysPerYear;
}

/// Morceau : durée en jours (> 0) et risque par jour (>= 0, éventuellement infini).
struct Piece {
    double length;
    double rate;
};

/// Suite de morceaux contigus depuis l'origine, de capacité fixe (pas d'allocation).
template <std::size_t N>
class Pieces {
public:
    void push(double length, double rate) noexcept {
        assert(n_ < N && "trop de morceaux");
        assert(length > 0.0 && rate >= 0.0);
        pieces_[n_++] = Piece{length, rate};
    }

    [[nodiscard]] std::span<const Piece> view() const noexcept { return {pieces_.data(), n_}; }
    [[nodiscard]] std::size_t size() const noexcept { return n_; }

private:
    std::array<Piece, N> pieces_{};
    std::size_t n_ = 0;
};

/// Exponentielle unité par inversion : E = −log(u), pour u dans ]0, 1[ (rng::uniform).
[[nodiscard]] inline double unit_exponential(double u) noexcept {
    assert(u > 0.0 && u < 1.0);
    return -std::log(u);
}

/// Premier instant τ (jours depuis l'origine) où le risque cumulé atteint e ;
/// nullopt si les morceaux s'épuisent avant (censure à l'horizon).
/// τ reste dans le morceau où le franchissement a lieu, même après arrondi.
[[nodiscard]] inline std::optional<double> first_passage(std::span<const Piece> pieces, double e) noexcept {
    double h = 0.0;  // risque cumulé au début du morceau
    double t = 0.0;  // début du morceau (entier exact : somme de longueurs entières)
    for (const Piece& p : pieces) {
        if (p.rate == kInfinite) {
            return t;
        }
        if (p.rate > 0.0) {
            const double dh = p.rate * p.length;
            if (h + dh >= e) {
                return std::min(t + (e - h) / p.rate, t + p.length);
            }
            h += dh;
        }
        t += p.length;
    }
    return std::nullopt;
}

/// Risque cumulé sur tous les morceaux (exposition totale) ; infini si un
/// morceau l'est. Même accumulation, dans le même ordre, que first_passage :
/// first_passage(pieces, e) existe pour tout e <= cumulative(pieces), au bit près.
[[nodiscard]] inline double cumulative(std::span<const Piece> pieces) noexcept {
    double h = 0.0;
    for (const Piece& p : pieces) {
        if (p.rate == kInfinite) {
            return kInfinite;
        }
        if (p.rate > 0.0) {
            h += p.rate * p.length;
        }
    }
    return h;
}

/// Risque cumulé sur les `until` premiers jours (au-delà des morceaux : exposition
/// totale). Sert à reprendre une horloge interrompue : si E n'est pas atteint au
/// jour n, l'horloge continue avec E − H(n), encore exponentielle unité (absence de
/// mémoire). Repartir de E serait biaisé : on sait déjà que E > H(n).
[[nodiscard]] inline double cumulative_until(std::span<const Piece> pieces, double until) noexcept {
    double h = 0.0;
    double t = 0.0;
    for (const Piece& p : pieces) {
        if (t >= until) {
            break;
        }
        if (p.rate == kInfinite) {
            return kInfinite;
        }
        if (p.rate > 0.0) {
            h += p.rate * std::min(p.length, until - t);
        }
        t += p.length;
    }
    return h;
}

/// Horloge sur des périodes entières (les mois d'une année) : l'événement survient à
/// la première période où le risque cumulé atteint l'exponentielle unité tirée.
/// P(rien jusqu'à la période n) = exp(−somme des risques) exactement. Un risque nul ne
/// la déclenche jamais, un risque infini toujours. Les sommes flottantes sont
/// croissantes en chaque terme : des risques tous plus faibles ne la font jamais
/// sonner plus tôt, au bit près.
class PeriodClock {
public:
    explicit PeriodClock(double e) noexcept : e_{e} { assert(e > 0.0); }

    /// Passe une période de risque cumulé `risk` ; vrai si l'horloge y sonne.
    [[nodiscard]] bool advance(double risk) noexcept {
        assert(risk >= 0.0);
        h_ += risk;
        return h_ >= e_;
    }

    /// L'horloge ne sonne pas dans les n périodes à venir, si aucune ne dépasse `risk`. Même somme
    /// flottante que n appels à advance(risk) : la réponse vaut au bit près.
    [[nodiscard]] bool silent(int n, double risk) const noexcept {
        double h = h_;
        for (int k = 0; k < n; ++k) {
            h += risk;
        }
        return h < e_;
    }

private:
    double e_;
    double h_ = 0.0;
};

/// Décalage en jours de la date d'effet : ⌈τ⌉, au moins 1 (τ = 0 n'arrive qu'avec
/// un risque infini dès l'origine).
[[nodiscard]] inline std::int64_t effect_offset(double tau) noexcept {
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(std::ceil(tau)));
}

/// Nombre de jours de a à b (b >= a), en double exact.
[[nodiscard]] constexpr double days_between(Date a, Date b) noexcept {
    return static_cast<double>((b - a).count());
}

/// Découpe [from, to) aux dates de `cuts` (non triées ; celles hors de ]from, to[
/// sont ignorées, les doublons aussi) et affecte à chaque morceau le risque par
/// jour rate_at(début du morceau). Au plus K + 1 morceaux.
template <std::size_t K, class RateAt>
[[nodiscard]] Pieces<K + 1> date_pieces(Date from, Date to, std::array<Date, K> cuts, RateAt&& rate_at) noexcept {
    std::ranges::sort(cuts);
    Pieces<K + 1> out;
    Date cur = from;
    for (const Date c : cuts) {
        if (c > cur && c < to) {
            out.push(days_between(cur, c), rate_at(cur));
            cur = c;
        }
    }
    if (cur < to) {
        out.push(days_between(cur, to), rate_at(cur));
    }
    return out;
}

}  // namespace microsim::hazard
