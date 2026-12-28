#pragma once

// Prix et salaire moyen (SPEC.md § 5.2) : valeurs observées, puis hypothèses exogènes
// d'inflation et de croissance réelle du salaire moyen, par année, et indices qui en découlent.
//
// Conventions (EAD-015 de docs/ecarts-au-droit.md) :
//   - les salaires du modèle (episodes::Wage) sont au niveau de l'année de base (2020) : un
//     salaire constant dans un épisode garde sa place par rapport au salaire moyen. La couche
//     d'adaptation légale les convertit en euros courants avec l'indice du salaire moyen I_w ;
//   - années observées : I_p(y) = P(y) / P(base), I_w(y) = S(y) / S(base). Avant le premier
//     salaire observé, I_w suit I_p ; avant la première année observée, les indices sont
//     constants ;
//   - années projetées : I_p(y) = I_p(y−1) × (1 + inflation(y)) et
//     I_w(y) = I_w(y−1) × (1 + inflation(y)) × (1 + croissance réelle(y)) ;
//   - sans aucune observation (hypothèses synthétiques des tests et des bancs), les indices
//     valent 1 jusqu'à l'année de base incluse : le passé est en euros constants.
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
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace microsim::macro {

/// Taux applicables à partir de l'année `debut` (incluse), jusqu'au palier suivant.
struct Palier {
    Year debut;
    Taux inflation;                ///< prix à la consommation hors tabac, cent-millièmes
    Taux croissance_salaire_reel;  ///< salaire moyen par tête, en termes réels, cent-millièmes
};

/// Niveaux observés d'une année.
struct Observation {
    Year annee;
    std::int64_t prix;             ///< indice des prix hors tabac, dix-millièmes de point
    std::optional<Cents> salaire;  ///< salaire moyen annuel par tête
};

struct HypothesesMacro {
    Year annee_base{2020};
    /// Débuts strictement croissants, tous postérieurs à l'année de base et aux observations.
    std::vector<Palier> paliers;
    /// Années consécutives, dont l'année de base ; vide, le passé est en euros constants. Le
    /// salaire peut manquer au début, pas après une année où il est donné.
    std::vector<Observation> observations{};

    /// Taux d'une année projetée ; nul avant le premier palier.
    [[nodiscard]] Palier taux(Year y) const noexcept;
};

/// Hypothèses de croissance nulle : tout reste en euros de l'année de base.
[[nodiscard]] HypothesesMacro croissance_nulle(Year annee_base = Year{2020});

/// Indices des prix et du salaire moyen sur [premiere, derniere], base 1 l'année de base.
class IndicesMacro {
public:
    IndicesMacro(const HypothesesMacro& h, Year premiere, Year derniere);

    [[nodiscard]] Year premiere() const noexcept { return premiere_; }
    [[nodiscard]] Year derniere() const noexcept { return premiere_ + std::chrono::years{static_cast<int>(prix_.size()) - 1}; }
    [[nodiscard]] Year annee_base() const noexcept { return base_; }
    /// Dernière année observée ; absente si les indices ne viennent que d'hypothèses.
    [[nodiscard]] std::optional<Year> derniere_observee() const noexcept { return observee_; }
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
    std::optional<Year> observee_;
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

/// Charge un fichier de prix et de salaires :
///   annee_base;<année>;<source>                        (une fois, en tête)
///   observe;<année>;<indice des prix>;<salaire moyen>;<source>   (facultatif)
///   <début>;<inflation>;<croissance réelle>;<source>   (cent-millièmes)
/// Les années observées sont consécutives, contiennent l'année de base et précèdent les paliers ;
/// le premier palier commence alors l'année qui suit la dernière. Séparateur `;`, lignes vides et
/// commentaires `#` ignorés, source obligatoire.
[[nodiscard]] std::expected<HypothesesMacro, HypothesesLoadError> charger_hypotheses(
    const std::filesystem::path& fichier);

}  // namespace microsim::macro
