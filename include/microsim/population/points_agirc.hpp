#pragma once

// Points de retraite complémentaire d'une personne, par régime et par période (J5, tâche 5).
//
// Avant 2019, les lignes de DroitsAgircArrco portent des points de deux régimes : Arrco dans
// PointsTranche1, Agirc dans PointsTranche2. Ils n'ont pas la même valeur : on ne les additionne
// qu'ici. La conversion est une règle de droit, écrite en Catala (`points_unifies`,
// legislation/agirc_arrco/aa_liquidation.catala_fr). Ce double sert aux contrôles de cohérence de la
// population ; test_agirc_arrco.cpp exige l'égalité.

#include "microsim/types.hpp"

#include <chrono>
#include <cstdint>

namespace microsim {

/// Première année de l'Agirc-Arrco, régime unifié.
inline constexpr Year kPremiereAnneeUnifiee{2019};

/// Un point de l'Agirc vaut 0,347791548 point du régime unifié (circulaire 2020-02-DRJ, fiche 1).
inline constexpr std::int64_t kPointAgircMilliardiemes = 347'791'548;

/// Points Agirc convertis, au centième le plus proche, égalité vers le haut. `agirc` est positif, sous
/// 10^10 centièmes.
[[nodiscard]] constexpr CentiPoints points_agirc_convertis(CentiPoints agirc) noexcept {
    constexpr std::int64_t kMilliard = 1'000'000'000;
    return CentiPoints{(agirc.value() * kPointAgircMilliardiemes + kMilliard / 2) / kMilliard};
}

/// Périodes que distinguent les majorations pour enfants (ANI du 17/11/2017, art. 94).
struct PointsAcquis {
    CentiPoints arrco_avant_1999{0};
    CentiPoints arrco_1999_2011{0};
    CentiPoints arrco_2012_2018{0};
    CentiPoints agirc_avant_2012{0};  ///< en points Agirc
    CentiPoints agirc_2012_2018{0};   ///< en points Agirc
    CentiPoints depuis_2019{0};

    /// Une ligne de DroitsAgircArrco.
    constexpr void ajouter(Year annee, CentiPoints tranche_1, CentiPoints tranche_2) noexcept {
        if (annee >= kPremiereAnneeUnifiee) {
            depuis_2019 += tranche_1 + tranche_2;
            return;
        }
        (annee >= Year{2012} ? arrco_2012_2018 : annee >= Year{1999} ? arrco_1999_2011 : arrco_avant_1999) += tranche_1;
        (annee >= Year{2012} ? agirc_2012_2018 : agirc_avant_2012) += tranche_2;
    }

    /// Points du régime unifié. L'arrondi porte sur le total des points Agirc de la personne.
    [[nodiscard]] constexpr CentiPoints total() const noexcept {
        return arrco_avant_1999 + arrco_1999_2011 + arrco_2012_2018 + depuis_2019 +
               points_agirc_convertis(agirc_avant_2012 + agirc_2012_2018);
    }

    friend bool operator==(const PointsAcquis&, const PointsAcquis&) = default;
};

}  // namespace microsim
