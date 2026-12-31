#pragma once

// Accès à l'emploi réglé sur les taux d'emploi observés (J5, tâche 7).
//
// Le fichier (params/taux_emploi.csv) donne le taux d'emploi par sexe, groupe de cinq ans et année,
// jusqu'à 54 ans : au-delà, les départs en retraite, tirés à part, le brouillent. La première année du
// fichier vaut pour toutes celles d'avant.
//
// Équation avant : pour chaque sexe et chaque génération, la répartition entre diplômes et états avance
// d'année en année avec les risques de LabourParams. Le multiplicateur de l'accès à l'emploi d'une année
// est celui qui amène, à son terme, le taux d'emploi de la génération à la cible. Les femmes sont en plus
// réparties selon leurs enfants (SituationEnfants), d'après la fécondité de l'Insee : l'effet des enfants
// déplace l'emploi d'une femme à l'autre, sans en changer le total. Au-delà de la dernière
// année du fichier, il est constant : la moyenne de ses cinq dernières années, à chaque âge. Rien n'y
// est plus réglé : la structure par diplôme fait bouger les taux d'emploi.

#include "microsim/population/carriere.hpp"
#include "microsim/population/demographie.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace microsim {

/// Taux d'emploi observés, dans [0, 1].
struct TauxEmploi {
    static constexpr int kPremierAge = 15;
    static constexpr std::size_t kGroupes = 8;  // 15-19, …, 50-54 ans
    using Ligne = std::array<double, kGroupes>;

    int premiere_annee = 0;
    std::array<std::vector<Ligne>, 2> par_sexe;  // Male, Female ; une ligne par année

    [[nodiscard]] int derniere_annee() const noexcept {
        return premiere_annee + static_cast<int>(par_sexe[0].size()) - 1;
    }
    /// Taux à l'âge donné, atteint dans l'année, pour une génération donnée.
    [[nodiscard]] double cible(Sex s, int annee, int age, bool obligation_16_ans) const noexcept;
};

struct TauxEmploiError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;
    std::string message;
};

[[nodiscard]] std::expected<TauxEmploi, TauxEmploiError> charger_taux_emploi(const std::filesystem::path& fichier);

/// Multiplicateur le plus grand : au-delà, la cible n'est pas atteinte.
inline constexpr double kAccesMax = 30.0;

/// Accès à l'emploi qui amène les risques de `labour` (dont `acces` est ignoré) aux taux de `taux`.
[[nodiscard]] AccesEmploi regler_acces(const TauxEmploi& taux, const LabourParams& labour,
                                       const DiplomeParams& diplomes, const Maternites& maternites);

}  // namespace microsim
