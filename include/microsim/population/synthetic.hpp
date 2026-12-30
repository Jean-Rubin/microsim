#pragma once

// Générateur de population synthétique, phase 1 (SPEC.md § 4.3), sans droits ni
// pensions.
//
// Valide par construction : chaque foyer d'origine est tiré dans un ordre causal
// (référent, unions successives, enfants, ménages à T0, épisodes jusqu'à T0).
// Chaque date est tirée dans un intervalle calculé avant le tirage ; un intervalle
// vide supprime l'événement avant tout tirage. Rien n'est tiré puis rejeté :
// validate() est un filet, pas un tamis.
//
// Déterminisme : le résultat ne dépend que de la graine et des paramètres, pas du
// nombre de threads. Chaque foyer d'origine u tire ses nombres dans le flux
// (graine, PopulationSynthetique, T0) de l'entité HouseholdId{u}, avec un rang qui
// encode (personne locale, motif, séquence) ; l'assemblage se fait en série, dans
// l'ordre des foyers.
//
// Identifiants :
//   - ménages principaux 0 .. households − 1 (le ménage u est celui du foyer u),
//     puis ménages secondaires (ex-conjoints, enfants partis), dans l'ordre des foyers ;
//   - personnes, unions, filiations, épisodes : dans l'ordre des foyers, puis de
//     création à l'intérieur d'un foyer ; épisodes d'une personne contigus et
//     chronologiques.
//
// Personnes décédées avant T0 : conjoints veufs et quelques enfants ; elles gardent
// leur dernier ménage, leurs épisodes jusqu'au décès, et leurs liens.

#include "microsim/engine/transition_params.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/synthetic_params.hpp"
#include "microsim/population/validate.hpp"
#include "microsim/rng/philox.hpp"

#include <expected>

namespace microsim {

/// Population synthétique à T0 = params.t0, sans droits, ni pensions, ni départs : le rejeu les tire
/// (population/replay.hpp). Diplômes et carrières suivent les lois de `engine`, celles de la simulation
/// (population/carriere.hpp).
/// Chaque réplication tire sa propre population (rng/philox.hpp, ctr[3]) ; la
/// réplication 0 est celle d'avant la tâche 10.
/// Erreur si check_params(params, bounds) échoue.
[[nodiscard]] std::expected<PopulationSansDeparts, SyntheticParamsError> generate_synthetic_population(
    rng::Seed seed, const SyntheticParams& params = {}, const EngineParams& engine = {},
    const ValidationBounds& bounds = {}, rng::Replication replication = rng::Replication{0});

}  // namespace microsim
