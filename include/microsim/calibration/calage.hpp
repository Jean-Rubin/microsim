#pragma once

// Calage de la population de départ sur des marges publiées, puis duplication (SPEC.md § 4.3, phase 2 ;
// J5, tâche 9). Marges retenues et écartées, et pourquoi : docs/sources-J5.md, § 12.
//
// Place : entre rejouer_passe et ouvrir_t0 (population/replay.hpp). Les marges peuvent donc porter sur les
// durées et les pensions, et les copies divergent dès T0.
//
//   1. chaque foyer d'origine (population/duplication.hpp) reçoit un poids, à rapports bornés
//      (calibration/poids.hpp) : les marges sont vérifiées exactement ;
//   2. les poids sont arrondis à des nombres entiers de copies, par un seul tirage (StreamId::Calage) ;
//   3. les foyers sont dupliqués.
//
// Le calage ne lit que la population rejouée avec le droit en vigueur et les cibles : rien qu'une réforme ou
// un module de départ change. Les deux scénarios de `microsim compare` partent de la même population.
//
// Seules comptent les cibles d'usage `entree` et `calage_population` : celles de l'ABC et de la validation
// ne sont jamais lues (protocole, docs/sources-J5.md, § 7).

#include "microsim/calibration/moments.hpp"
#include "microsim/population/population.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace microsim {

enum class FamilleMarges : std::uint8_t {
    Population,         ///< effectifs par sexe et cinq ans d'âge, au 1er janvier de T0
    SituationConjugale, ///< parts de mariés ou pacsés et de veufs, aux mêmes dates
    Durees,             ///< trimestres validés, par sexe et par génération
    Pensions,           ///< pensions des retraités, par sexe : moyenne, part de la réversion ; médiane des hommes
};

struct CalageParams {
    /// Marges à tenir ; vide : ni calage, ni duplication.
    std::vector<FamilleMarges> marges;
    /// Personnes vivantes visées à T0 ; 0 : autant que la population générée.
    std::uint32_t personnes = 0;
    /// Bornes du rapport entre le poids calé d'un foyer et le poids commun de départ.
    double rapport_min = 0.2;
    double rapport_max = 5.0;
};

enum class MesureMarge : std::uint8_t {
    Effectif,  ///< vivants de cinq ans d'âge, pour 100 000 personnes
    Maries,    ///< part, en %
    Veufs,     ///< part, en %
    TrimestresValides,  ///< moyenne, en trimestres
    PensionMoyenne,     ///< en euros par mois
    PensionMediane,     ///< en euros par mois
    PartReversion,      ///< part des réversions dans les pensions des retraités, en %
};

struct Marge {
    MesureMarge mesure;
    Sex sexe;
    int de = 0;  ///< âge révolu à T0, ou génération (TrimestresValides), inclus
    int a = 0;
    int jusqu_a = 0;  ///< TrimestresValides : âge atteint l'année où s'arrête le cumul
    double cible = 0.0;      ///< dans l'unité de la mesure
    double tolerance = 0.0;  ///< idem

    [[nodiscard]] std::string nom() const;
};

/// Marges des familles demandées, tirées de cibles publiées (population_insee.csv et moments.csv réunis).
/// Erreur : une famille à qui il manque une cible.
[[nodiscard]] std::expected<std::vector<Marge>, std::string> marges_de_calage(std::span<const Moment> cibles,
                                                                              std::span<const FamilleMarges> familles,
                                                                              Year t0);

struct MargeObtenue {
    Marge marge;
    double avant = 0.0;   ///< population générée
    double poids = 0.0;   ///< avec les poids calés
    double copies = 0.0;  ///< après l'arrondi : la population simulée
};

struct RapportCalage {
    std::size_t foyers = 0;           ///< générés
    std::size_t personnes_avant = 0;  ///< vivantes
    std::size_t personnes_apres = 0;
    int iterations = 0;
    double rapport_min = 0.0;  ///< bornes atteintes
    double rapport_max = 0.0;
    double coefficient_variation = 0.0;  ///< des poids calés
    double foyers_efficaces = 0.0;       ///< (Σ w)² / Σ w², poids calés
    double foyers_efficaces_copies = 0.0;  ///< idem, nombres de copies
    std::vector<std::size_t> foyers_par_copies;  ///< [k] : foyers copiés k fois
    std::vector<MargeObtenue> marges;

    [[nodiscard]] std::size_t copies() const noexcept;  ///< foyers simulés
};

struct PopulationCalee {
    PopulationPasseRejoue population;
    RapportCalage rapport;
};

/// Précondition : bornes_valides({rapport_min, rapport_max}). Erreur : une marge impossible ou des marges
/// incompatibles, nommées. Jamais de population à moitié calée.
[[nodiscard]] std::expected<PopulationCalee, std::string> caler(PopulationPasseRejoue&& passe,
                                                                std::span<const Marge> marges,
                                                                const CalageParams& params, rng::Seed seed,
                                                                rng::Replication replication);

}  // namespace microsim
