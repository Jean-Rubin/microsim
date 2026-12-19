#pragma once

// Hypothèses macroéconomiques exogènes (SPEC.md § 5.2) : inflation et croissance
// réelle du salaire moyen, par année, et indices qui en découlent.
//
// Convention de la phase 1 (EAD-015 de docs/ecarts-au-droit.md) :
//   - les salaires du modèle (episodes::Wage) sont exprimés en euros de l'année
//     de base (2020) ; la couche d'adaptation légale les convertit en euros
//     courants avec l'indice du salaire moyen I_w ;
//   - jusqu'à l'année de base incluse, les indices valent 1 : le passé rejoué
//     est en euros de l'année de base constants ;
//   - après l'année de base, I_p(y) = I_p(y−1) × (1 + inflation(y)) et
//     I_w(y) = I_w(y−1) × (1 + inflation(y)) × (1 + croissance réelle(y)).
//
// Les taux sont donnés par paliers « à partir de l'année N » : le taux d'une
// année est celui du dernier palier qui commence au plus tard cette année-là.
// Une trajectoire qui converge vers une cible s'écrit donc avec un palier par
// année de convergence, puis un dernier palier constant.
//
// Les indices sont des double : ce sont des rapports sans unité, jamais des
// montants. Toute conversion d'un montant arrondit explicitement au centime.

#include "microsim/types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace microsim::macro {

/// Taux applicables à partir de l'année `debut` (incluse), jusqu'au palier suivant.
struct Palier {
    Year debut;
    Taux inflation;                ///< prix à la consommation hors tabac, cent-millièmes
    Taux croissance_salaire_reel;  ///< salaire moyen par tête, en termes réels, cent-millièmes
};

struct HypothesesMacro {
    Year annee_base{2020};
    std::vector<Palier> paliers;  ///< débuts strictement croissants, tous > annee_base

    /// Taux de l'année y (> annee_base) ; nul avant le premier palier.
    [[nodiscard]] Palier taux(Year y) const noexcept;
};

/// Hypothèses de croissance nulle : tout reste en euros de l'année de base.
[[nodiscard]] HypothesesMacro croissance_nulle(Year annee_base = Year{2020});

/// Indices des prix et du salaire moyen sur [premiere, derniere], base 1 jusqu'à
/// l'année de base incluse.
class IndicesMacro {
public:
    IndicesMacro(const HypothesesMacro& h, Year premiere, Year derniere);

    [[nodiscard]] Year premiere() const noexcept { return premiere_; }
    [[nodiscard]] Year derniere() const noexcept { return premiere_ + std::chrono::years{static_cast<int>(prix_.size()) - 1}; }
    [[nodiscard]] Year annee_base() const noexcept { return base_; }
    [[nodiscard]] bool couvre(Year y) const noexcept { return y >= premiere_ && y <= derniere(); }

    /// Indices de l'année y. Précondition : couvre(y).
    [[nodiscard]] double prix(Year y) const noexcept;
    [[nodiscard]] double salaire(Year y) const noexcept;

    /// Coefficient de revalorisation au 1er janvier de l'année t : évolution des
    /// prix de l'année t−1, I_p(t−1) / I_p(t−2). Précondition : couvre(t−2) et couvre(t−1).
    [[nodiscard]] double revalorisation(Year t) const noexcept;

private:
    [[nodiscard]] std::size_t at(Year y) const noexcept;

    Year premiere_;
    Year base_;
    std::vector<double> prix_;
    std::vector<double> salaire_;
};

/// Montant en euros de l'année de base converti en euros courants de l'année y,
/// arrondi au centime le plus proche (égalité loin de zéro).
[[nodiscard]] Cents en_euros_courants(Cents montant_base, double indice) noexcept;
/// Inverse : montant en euros courants de l'année y converti en euros de l'année
/// de base (division par l'indice, pas multiplication par son inverse), arrondi
/// au centime le plus proche (égalité loin de zéro). Sorties appariées (tâche 11).
[[nodiscard]] Cents en_euros_constants(Cents montant_courant, double indice) noexcept;

struct HypothesesLoadError {
    std::filesystem::path fichier;
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

/// Charge un fichier de paliers :
///   annee_base;<année>;<source>                   (une fois, en tête)
///   <début>;<inflation>;<croissance réelle>;<source>   (cent-millièmes)
/// Séparateur `;`, lignes vides et commentaires `#` ignorés, source obligatoire.
[[nodiscard]] std::expected<HypothesesMacro, HypothesesLoadError> charger_hypotheses(
    const std::filesystem::path& fichier);

}  // namespace microsim::macro
