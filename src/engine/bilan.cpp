#include "microsim/engine/bilan.hpp"

#include "microsim/calendar.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>

namespace microsim {

namespace {

[[nodiscard]] std::int64_t days_between(Date a, Date b) noexcept {
    return (b - a).count();
}

[[nodiscard]] std::size_t emploi_index(EpisodeState s) noexcept {
    switch (s) {
        case EpisodeState::EmploymentPrivate: return static_cast<std::size_t>(Emploi::Prive);
        case EpisodeState::EmploymentFpSedentaire: return static_cast<std::size_t>(Emploi::FpSedentaire);
        case EpisodeState::EmploymentFpActive: return static_cast<std::size_t>(Emploi::FpActive);
        case EpisodeState::UnemploymentCompensated:
        case EpisodeState::UnemploymentUncompensated:
        case EpisodeState::SicknessDisability:
        case EpisodeState::Studies:
        case EpisodeState::Inactivity:
        case EpisodeState::Retirement:
            break;
    }
    return kEmploiCount;
}

/// Salaire de l'emploi `ep` sur [debut, fin), découpé par année civile : le prorata se fait sur les
/// jours de l'année. `temps_complet` : ce que l'emploi rapporterait à temps complet.
[[nodiscard]] Cents salaire_periode(const EpisodeColumns& cols, EpisodeId ep, Date debut, Date fin,
                                    bool temps_complet = false) noexcept {
    Cents total{0};
    for (Date d = debut; d < fin;) {
        const Date fin_annee = std::min(fin, first_day_of(year_of(d) + std::chrono::years{1}));
        const Cents annuel = salaire_annuel(cols, ep, year_of(d));
        total += salaire_morceau(temps_complet ? salaire_au_temps_complet(annuel, cols.quotite[ep]) : annuel, d, fin_annee);
        d = fin_annee;
    }
    return total;
}

}  // namespace

Cents salaire_annuel(const EpisodeColumns& cols, EpisodeId ep, Year annee) noexcept {
    const Cents wage = cols.wage[ep];
    if (cols.salarie.params == nullptr) {
        return wage;
    }
    const int age = static_cast<int>(annee) - static_cast<int>(year_of(cols.salarie.birth[cols.salarie.person[ep]]));
    const std::int64_t millioniemes = std::int64_t{cols.salarie.params->profil_a(age).value()} *
                                      cols.salarie.params->structure_en(static_cast<int>(annee)).value();
    return Cents{(wage.value() * millioniemes + 500'000) / 1'000'000};
}

Fenetre annee_civile(Year t) noexcept {
    return Fenetre{first_day_of(t), first_day_of(t + std::chrono::years{1})};
}

bool BilanAnnuel::actif() const noexcept {
    for (std::size_t i = 0; i < kEpisodeStateCount; ++i) {
        if (i != state_index(EpisodeState::Retirement) && jours[i] > Jours{0}) {
            return true;
        }
    }
    return false;
}

Cents salaire_morceau(Cents wage, Date debut, Date fin) noexcept {
    assert(debut <= fin && year_of(debut) == year_of(fin - std::chrono::days{1}));
    const Year y = year_of(debut);
    const std::int64_t n = days_between(debut, fin);
    const std::int64_t jours_annee = y.is_leap() ? 366 : 365;
    // Au plus proche, égalité loin de zéro ; salaire >= 0 (EpisodeWageNegative).
    // Produit borné : salaire < 2^53 centimes et n <= 366, donc sans débordement
    // pour tout salaire plausible (< 10^13 centimes).
    const std::int64_t num = 2 * wage.value() * n + jours_annee;
    return Cents{num / (2 * jours_annee)};
}

BilanAnnuel bilan(const EpisodeColumns& cols, std::span<const EpisodeId> eps, Fenetre f) noexcept {
    BilanAnnuel b{};
    for (const EpisodeId ep : eps) {
        const Date debut = std::max(cols.start[ep], f.debut);
        const std::optional<Date> end = cols.end[ep];
        const Date fin = end ? std::min(*end, f.fin) : f.fin;
        if (debut >= fin) {
            continue;
        }
        const EpisodeState s = cols.state[ep];
        b.jours[state_index(s)] += Jours{static_cast<Jours::rep>(days_between(debut, fin))};
        const std::size_t e = emploi_index(s);
        if (e == kEmploiCount) {
            continue;
        }
        const Cents salaire = salaire_periode(cols, ep, debut, fin);
        b.salaire[e] += salaire;
        if (e != static_cast<std::size_t>(Emploi::Prive)) {
            const Quotite q = cols.quotite[ep];
            b.salaire_public_temps_plein +=
                q == kTempsPlein ? salaire : salaire_periode(cols, ep, debut, fin, true);
            b.jours_publics_ponderes += CentiJours{days_between(debut, fin) * q.value()};
        }
    }
    return b;
}

ChomageIndemnise chomage_apres_emploi(const EpisodeColumns& cols, std::span<const EpisodeId> eps, Emploi e,
                                      Fenetre f) noexcept {
    ChomageIndemnise c{};
    const std::size_t premier = eps.size() - episodes_depuis(cols, eps, f.debut).size();
    for (std::size_t k = premier; k < eps.size() && cols.start[eps[k]] < f.fin; ++k) {
        if (cols.state[eps[k]] != EpisodeState::UnemploymentCompensated) {
            continue;
        }
        const Date debut = std::max(cols.start[eps[k]], f.debut);
        const std::optional<Date> end = cols.end[eps[k]];
        const Date fin = end ? std::min(*end, f.fin) : f.fin;
        if (debut >= fin) {
            continue;
        }
        // Dernier emploi avant ce chômage, en remontant la carrière.
        std::size_t j = k;
        while (j > 0 && emploi_index(cols.state[eps[j - 1]]) == kEmploiCount) {
            --j;
        }
        if (j == 0 || emploi_index(cols.state[eps[j - 1]]) != static_cast<std::size_t>(e)) {
            continue;
        }
        c.jours += Jours{static_cast<Jours::rep>(days_between(debut, fin))};
        c.salaire_reference += salaire_periode(cols, eps[j - 1], debut, fin);
    }
    return c;
}

std::span<const EpisodeId> episodes_depuis(const EpisodeColumns& cols, std::span<const EpisodeId> eps,
                                           Date debut) noexcept {
    std::size_t k = eps.size();
    while (k > 0) {
        const std::optional<Date>& end = cols.end[eps[k - 1]];
        if (end && *end <= debut) {
            break;
        }
        --k;
    }
    return eps.subspan(k);
}

std::optional<EpisodeId> emploi_progressif(const EpisodeColumns& cols, std::span<const EpisodeId> eps,
                                           std::optional<Date> depart) noexcept {
    for (const EpisodeId e : eps) {
        if (depart && cols.start[e] >= *depart) {
            break;
        }
        if (cols.quotite[e] != kTempsPlein) {
            return e;
        }
    }
    return std::nullopt;
}

}  // namespace microsim
