#pragma once

// Inaptes au travail et ex-invalides (persons::Inaptitude et persons::DebutInaptitude ; J5, tâche 13 ter ;
// EAD-006). L'état est tiré une fois par personne, avec son début, pour les carrières d'avant T0 comme pour la
// suite. Il change la carrière (population/carriere.hpp), puis le droit (L. 351-8, 2° CSS) et la date du départ
// (engine/departure.hpp).
//
//   - ex-invalide : titulaire d'une pension d'invalidité du régime général à partir du début, que sa
//     retraite remplacera. Hors d'un emploi, il est en SicknessDisability, dont les trimestres sont assimilés ;
//   - inapte : reconnu tel au départ seulement. Avant, une carrière peu remplie, et moins encore après le
//     début.
//
// Le début tombe toujours un 1er janvier : les risques d'une personne sont constants dans l'année civile, comme
// l'effet des enfants.

#include "microsim/population/enums.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/rng/streams.hpp"
#include "microsim/types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>

namespace microsim {

/// Multiplicateurs des risques d'une personne pendant une année (LabourParams::annual_rate).
struct FacteurInaptitude {
    double acces = 1.0;     ///< accès à l'emploi
    double perte = 1.0;     ///< sortie de l'emploi vers un état sans emploi
    bool invalide = false;  ///< pension d'invalidité en cours : risques propres, InaptitudeParams::taux_invalide
};

struct InaptitudeParams {
    /// Faux : personne n'est tiré, et les sorties sont celles d'avant la tâche 13 ter.
    bool active = true;

    /// Ce qui distingue les deux états. Valeurs et sources : docs/sources-J5.md, § 17.
    struct Loi {
        /// Part d'une génération, par sexe (Male, Female).
        std::array<double, 2> part;
        /// Début : âge atteint dans l'année, uniforme dans chacune des deux tranches
        /// [ages[0], ages[1]) et [ages[1], ages[2]), la première de poids `part_avant`.
        std::array<int, 3> ages;
        double part_avant;
        /// Par sexe : multiplicateurs de l'accès à l'emploi et de sa perte, de `age_carriere` au début, puis après.
        std::array<std::array<double, 2>, 2> acces;
        std::array<std::array<double, 2>, 2> perte;
    };
    Loi inaptes{.part = {0.058, 0.069},
                .ages = {45, 50, 58},
                .part_avant = 0.4,
                .acces = {{{0.25, 0.10}, {0.30, 0.10}}},
                .perte = {{{2.5, 4.0}, {2.0, 4.0}}}};
    /// Après le début, les multiplicateurs ne servent plus : taux_invalide.
    Loi ex_invalides{.part = {0.064, 0.073},
                     .ages = {32, 50, 62},
                     .part_avant = 0.40,
                     .acces = {{{0.8, 1.0}, {0.9, 1.0}}},
                     .perte = {{{1.0, 1.0}, {1.0, 1.0}}}};
    /// Première année d'âge où la carrière s'écarte de celle des autres.
    int age_carriere = 25;
    /// Risque relatif d'être dans l'un des deux états, par diplôme (None, Secondary, Higher).
    std::array<double, 3> diplome{1.80, 0.88, 0.34};
    /// Invalides : risque annuel de cesser un emploi privé, et d'en reprendre un.
    double cessation = 0.45;
    double reprise = 0.04;
    /// Risque annuel, très grand, de passer d'un autre état sans emploi à l'invalidité : une semaine en moyenne.
    static constexpr double kBascule = 52.0;

    /// Départ d'un inapte : délai depuis l'âge où l'inaptitude ouvre le droit, par année entière (EAD-092). Le reste
    /// part à l'issue de la dernière.
    std::array<double, 5> depart_par_annee{0.689, 0.169, 0.057, 0.054, 0.031};

    [[nodiscard]] const Loi& loi(Inaptitude i) const noexcept {
        return i == Inaptitude::ExInvalide ? ex_invalides : inaptes;
    }

    /// Part de l'état `i` parmi les personnes de ce sexe et de ce diplôme ; `poids` : diplômes de la génération. La
    /// part de la génération entière est Loi::part, quels que soient ses diplômes.
    [[nodiscard]] double part(Inaptitude i, Sex s, std::size_t d, const std::array<double, 3>& poids) const noexcept {
        const double somme = poids[0] + poids[1] + poids[2];
        const double moyenne = (poids[0] * diplome[0] + poids[1] * diplome[1] + poids[2] * diplome[2]) / somme;
        return active ? loi(i).part[sex_index(s)] * diplome[d] / moyenne : 0.0;
    }

    /// Probabilité que l'état commence à l'âge atteint `age`.
    [[nodiscard]] static constexpr double debut_a(const Loi& l, int age) noexcept {
        if (age < l.ages[0] || age >= l.ages[2]) {
            return 0.0;
        }
        return age < l.ages[1] ? l.part_avant / (l.ages[1] - l.ages[0]) : (1.0 - l.part_avant) / (l.ages[2] - l.ages[1]);
    }

    /// Facteurs de l'année où la personne atteint `age` ; `commence` : le début est passé au 1er janvier.
    [[nodiscard]] FacteurInaptitude facteur(Inaptitude i, Sex s, int age, bool commence) const noexcept {
        if (i == Inaptitude::Aucune || age < age_carriere) {
            return {};
        }
        if (i == Inaptitude::ExInvalide && commence) {
            return {.acces = 1.0, .perte = 1.0, .invalide = true};
        }
        const Loi& l = loi(i);
        return {.acces = l.acces[sex_index(s)][commence ? 1U : 0U], .perte = l.perte[sex_index(s)][commence ? 1U : 0U]};
    }

    /// Risque annuel d'un invalide, hors changement d'emploi. Un emploi public suit les risques ordinaires : la
    /// retraite pour invalidité des fonctionnaires est hors du modèle (EAD-006).
    [[nodiscard]] double taux_invalide(EpisodeState from, EpisodeState to) const noexcept {
        if (from == EpisodeState::SicknessDisability) {
            return to == EpisodeState::EmploymentPrivate ? reprise : 0.0;
        }
        if (to != EpisodeState::SicknessDisability) {
            return 0.0;
        }
        return from == EpisodeState::EmploymentPrivate ? cessation : kBascule;
    }
};

/// État d'une personne, et son début.
struct EtatInaptitude {
    Inaptitude etat = Inaptitude::Aucune;
    std::optional<Date> debut{};
};

/// État tiré de trois uniformes de ]0, 1[ : état, tranche d'âge du début, âge dans la tranche.
[[nodiscard]] inline EtatInaptitude tirer_inaptitude(const InaptitudeParams& p, Sex s, Diploma d, Date naissance,
                                                     const std::array<double, 3>& poids_diplomes,
                                                     const std::array<double, 3>& u) noexcept {
    const auto k = static_cast<std::size_t>(d);
    const double inapte = p.part(Inaptitude::Inapte, s, k, poids_diplomes);
    const double invalide = p.part(Inaptitude::ExInvalide, s, k, poids_diplomes);
    if (u[0] >= inapte + invalide) {
        return {};
    }
    const Inaptitude etat = u[0] < inapte ? Inaptitude::Inapte : Inaptitude::ExInvalide;
    const InaptitudeParams::Loi& l = p.loi(etat);
    const std::size_t t = u[1] < l.part_avant ? 0 : 1;
    const int n = l.ages[t + 1] - l.ages[t];
    const int age = l.ages[t] + std::min(static_cast<int>(u[2] * n), n - 1);
    const std::chrono::year annee = std::chrono::year_month_day{naissance}.year() + std::chrono::years{age};
    return {etat, Date{std::chrono::sys_days{annee / std::chrono::January / 1}}};
}

/// Flux Inaptitude, année 0 : tirages permanents d'une personne. Rang 0 : état et début, hors du générateur, qui a
/// les siens par foyer d'origine ; rang 1 : délai du départ d'un inapte.
[[nodiscard]] inline rng::StreamKey cle_inaptitude(rng::Seed seed, rng::Replication replication) noexcept {
    return {seed, rng::StreamId::Inaptitude, Year{0}, replication};
}

[[nodiscard]] inline EtatInaptitude tirer_inaptitude(const InaptitudeParams& p, rng::Seed seed,
                                                     rng::Replication replication, PersonId person, Sex s, Diploma d,
                                                     Date naissance,
                                                     const std::array<double, 3>& poids_diplomes) noexcept {
    return tirer_inaptitude(p, s, d, naissance, poids_diplomes,
                            rng::uniforms<3>(cle_inaptitude(seed, replication), person, rng::EventRank{0}));
}

}  // namespace microsim
