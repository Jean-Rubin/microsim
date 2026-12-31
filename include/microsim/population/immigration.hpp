#pragma once

// Volumes d'arrivées de l'immigration nette (J5, tâche 10), tirés du solde migratoire publié par l'Insee.
// Sources et choix : docs/sources-J5.md, § 13 ; écarts : EAD-087.
//
// Le solde publié, par sexe et âge atteint dans l'année, est négatif à certains âges (nouveau-nés, 18 à
// 24 ans), alors que le modèle ne fait pas partir de personnes. Pour chaque génération et chaque sexe, les
// arrivées sont donc la suite positive dont le cumul est le plus proche, au sens des moindres carrés, du
// cumul des soldes : régression monotone, par blocs. Un déficit est ainsi compensé par moins d'arrivées aux
// âges voisins de la même génération, et non réparti sur toute la population. Le total d'une année peut
// s'écarter de celui de l'Insee ; celui d'une génération, presque pas.

#include "microsim/calibration/moments.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/types.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace microsim {

/// Arrivées par année, sexe et âge atteint dans l'année, à la taille de la population de l'Insee.
class FluxMigratoires {
public:
    static constexpr int kAgeMax = 110;
    static constexpr std::size_t kAges = static_cast<std::size_t>(kAgeMax) + 1;
    using ParAge = std::array<double, kAges>;
    using Annee = std::array<ParAge, 2>;  // Male, Female

    FluxMigratoires() = default;
    /// `soldes` : une entrée par année à partir de `t0`, non vide ; la dernière vaut pour toutes les
    /// suivantes. `population_t0` : habitants au 1er janvier de `t0`, strictement positive.
    FluxMigratoires(Year t0, double population_t0, const std::vector<Annee>& soldes);

    /// Vide : aucune immigration.
    [[nodiscard]] bool vide() const noexcept { return arrivees_.empty(); }
    [[nodiscard]] Year t0() const noexcept { return t0_; }
    [[nodiscard]] double population_t0() const noexcept { return population_t0_; }
    /// Personnes arrivées pendant `annee` (>= t0) et présentes au 1er janvier suivant.
    [[nodiscard]] const Annee& de(Year annee) const noexcept {
        assert(!vide() && annee >= t0_);
        const auto i = static_cast<std::size_t>((annee - t0_).count());
        return arrivees_[i < arrivees_.size() ? i : arrivees_.size() - 1];
    }

private:
    Year t0_{};
    double population_t0_ = 0.0;
    std::vector<Annee> arrivees_;
};

/// Suite positive dont le cumul est le plus proche du cumul de `soldes`, au sens des moindres carrés, parmi
/// les cumuls croissants et positifs.
[[nodiscard]] std::vector<double> arrivees_positives(std::span<const double> soldes);

/// Arrivées à partir de `t0`, selon les lignes `population_1er_janvier` et `solde_migratoire` de `cibles`
/// (params/cibles/population_insee.csv). Une année dont seul le total est publié (sexe « ensemble ») prend le
/// profil par sexe et âge de la première année détaillée. En cas d'erreur, un message.
[[nodiscard]] std::expected<FluxMigratoires, std::string> flux_migratoires(std::span<const Moment> cibles, Year t0);

}  // namespace microsim
