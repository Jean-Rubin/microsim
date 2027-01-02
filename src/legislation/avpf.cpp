#include "microsim/legislation/avpf.hpp"

#include "microsim/calendar.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using std::chrono::years;

constexpr Date jour(int annee, unsigned mois) {
    return std::chrono::sys_days{Year{annee} / std::chrono::month{mois} / 1};
}

// Loi du 3 janvier 1972, prestations créées au 1er juillet.
constexpr Date kDebut = jour(1972, 7);
// Complément familial : trois enfants au lieu de quatre (loi du 12 juillet 1977).
constexpr Date kTroisEnfants = jour(1978, 1);
// Rédaction codifiée de 1985 : « l'un ou l'autre » membre du couple. Rien de plus ancien n'a été lu.
constexpr Date kPeres = jour(1985, 1);
// Limite d'âge des enfants à charge : 20 ans, puis 21 pour le complément familial.
constexpr Date kVingtEtUnAns = jour(2000, 1);
constexpr years kJeuneEnfant{3};
// Un enfant né avant T0 sort du modèle à 18 ans, vivant (EAD-085) : son décès n'a de sens qu'avant.
constexpr years kSortieDuModele{18};
// Entre l'année de référence des ressources (l'avant-dernière) et la date jugée.
constexpr std::chrono::days kReferenceRessources{730};

/// État à une date, pour des dates croissantes.
class Situation {
public:
    Situation(const EpisodeColumns& ep, std::span<const EpisodeId> eps) noexcept : ep_{&ep}, eps_{eps} {}

    [[nodiscard]] std::optional<EpisodeState> le(Date j) noexcept {
        while (k_ < eps_.size() && ep_->end[eps_[k_]].value_or(Date::max()) <= j) {
            ++k_;
        }
        return k_ < eps_.size() && ep_->start[eps_[k_]] <= j ? std::optional{ep_->state[eps_[k_]]} : std::nullopt;
    }

private:
    const EpisodeColumns* ep_;
    std::span<const EpisodeId> eps_;
    std::size_t k_ = 0;
};

[[nodiscard]] bool sans_emploi(const std::optional<EpisodeState>& s) noexcept {
    return s == EpisodeState::Inactivity || s == EpisodeState::UnemploymentCompensated ||
           s == EpisodeState::UnemploymentUncompensated;
}

/// Enfants à charge à une date : un de moins de trois ans, et leur nombre. Tous les enfants de la personne
/// comptent, même élevés par l'autre parent : `filiations::Upbringing` change après une séparation ou un
/// décès, sans garder de date, et l'audit ne pourrait pas recalculer les années d'avant (EAD-088).
struct Charge {
    bool jeune = false;
    int enfants = 0;
};

[[nodiscard]] Charge charge(const FamillesColumns& cols, std::span<const FiliationId> enfants, Date j) noexcept {
    const years limite{j >= kVingtEtUnAns ? 21 : 20};
    Charge c;
    for (const FiliationId f : enfants) {
        const PersonId e = cols.child[f];
        const Date ne = cols.birth[e];
        if (ne > j || add_years(ne, limite) <= j) {
            continue;
        }
        if (const std::optional<Date>& mort = cols.death[e]; mort && *mort <= j && *mort < add_years(ne, kSortieDuModele)) {
            continue;
        }
        ++c.enfants;
        c.jeune = c.jeune || add_years(ne, kJeuneEnfant) > j;
    }
    return c;
}

/// Part des familles dans ce cas qui sont affiliées ; nulle : cas qui n'ouvre pas de droit.
[[nodiscard]] Taux part(const AvpfParams& a, bool mere, const Charge& c, Date j) noexcept {
    const bool nombreuse = c.enfants >= (j < kTroisEnfants ? 4 : 3);
    if (!c.jeune && !nombreuse) {
        return Taux{0};
    }
    if (!mere) {
        return j < kPeres ? Taux{0} : a.part_peres;
    }
    // Le complément familial demande que tous les enfants aient au moins trois ans.
    return j < kTroisEnfants ? a.part_meres_avant_1978 : c.jeune ? a.part_jeune_enfant : a.part_famille_nombreuse;
}

/// La plus grande des parts que `part` peut rendre.
[[nodiscard]] Taux part_maximale(const AvpfParams& a, bool mere) noexcept {
    return mere ? std::max({a.part_meres_avant_1978, a.part_jeune_enfant, a.part_famille_nombreuse}) : a.part_peres;
}

}  // namespace

std::chrono::months mois_avpf(const ContexteRg& ctx, const FamillesRg& familles, PersonId p, const EpisodeColumns& ep,
                              std::span<const EpisodeId> eps, Fenetre f) noexcept {
    std::chrono::months total{0};
    const Date debut = std::max(f.debut, kDebut);
    if (ctx.avpf == nullptr || f.fin <= debut) {
        return total;
    }
    const std::span<const FiliationId> enfants = familles.enfants(p);
    if (enfants.empty()) {
        return total;
    }
    const FamillesColumns& cols = familles.colonnes();
    // Presque toutes les personnes s'arrêtent à l'un des trois filtres suivants, du moins cher au plus
    // cher. Chacun est nécessaire : sans lui, aucun mois ne compte.
    // 1. Un rang au-dessous de la plus grande part affiliée.
    const bool mere = cols.sex[p] == Sex::Female;
    const Taux rang = cols.rang_avpf[p];
    if (rang >= part_maximale(*ctx.avpf, mere)) {
        return total;
    }
    // 2. Une période sans emploi, dans la fenêtre ou jusqu'à deux ans avant elle.
    const auto utiles = episodes_depuis(ep, eps, debut - kReferenceRessources);
    if (std::ranges::none_of(utiles, [&](EpisodeId e) { return ep.start[e] < f.fin && sans_emploi(ep.state[e]); })) {
        return total;
    }
    // 3. Un enfant à charge.
    if (std::ranges::none_of(enfants, [&](FiliationId x) {
            const Date ne = cols.birth[cols.child[x]];
            return ne < f.fin && add_years(ne, years{21}) > debut;
        })) {
        return total;
    }
    Situation maintenant{ep, utiles};
    Situation reference{ep, utiles};
    const Date premier = std::chrono::year_month_day{debut}.day() == std::chrono::day{1}
                             ? debut
                             : first_of_month_plus(debut, std::chrono::months{1});
    for (Date j = premier; j < f.fin; j = first_of_month_plus(j, std::chrono::months{1})) {
        const std::optional<EpisodeState> etat = maintenant.le(j);
        const bool peu_de_ressources =
            sans_emploi(etat) ||
            (etat == EpisodeState::EmploymentPrivate && sans_emploi(reference.le(j - kReferenceRessources)));
        if (peu_de_ressources && rang < part(*ctx.avpf, mere, charge(cols, enfants, j), j)) {
            total += std::chrono::months{1};
        }
    }
    return total;
}

}  // namespace microsim::legislation
