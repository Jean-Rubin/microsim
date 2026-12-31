#pragma once

// Rejeu des droits à T0 (tâche 9) : de la population générée sans droits
// (PopulationBeforeReplay) à une population simulable.
//
//   1. pour chaque année passée, de la première année d'épisode à T0 − 1 :
//      - les départs de l'année. La population synthétique n'en a pas (PopulationSansDeparts) : ils
//        sont tirés ici, parmi les personnes à qui la législation ouvre le droit
//        (planifier_departs_passes, engine/departure.hpp ; EAD-057), puis écrits comme le ferait
//        Transitions : épisode Retirement et DateDepart. La carrière qui suivait le départ
//        disparaît ; à partir de DepartsPassesParams::emploi_de_retraite_depuis, un retraité peut
//        reprendre un emploi (engine/emploi_retraite.hpp ; EAD-058). Une population dont les départs
//        sont déjà des épisodes passe par l'autre fonction, qui n'en tire aucun ;
//      - la date des effets au régime général (engine/departure.hpp) : le jour du départ, ou plus
//        tard pour qui a une pension publique ;
//      - le module LegislationRg (legislation/module_rg.hpp) : acquisition de l'année, liquidation
//        des effets de l'année, revalorisation au 1er janvier suivant. C'est le même code que les
//        étapes f et e de la simulation : « droits = acquisition(épisodes) » n'a qu'une définition.
//      Une personne partie avant T0 dont l'effet est postérieur arrive à T0 sans pension du régime
//      général ;
//   2. le module AllocationsAspa (legislation/module_aspa.hpp ; J3, tâche 10), exécuté une
//      fois, pour l'année T0 - 1 : allocataires de T0. Leur période commence au 1er
//      janvier de T0, quelle que soit l'ancienneté réelle de l'allocation ;
//   3. le module de départ choisi par DepartureParams::module (make_departure,
//      engine/departure.hpp), exécuté comme à la fin de T0 − 1, planifie les
//      départs et les effets de l'année T0. C'est le même choix que dans la simulation.
//      `seed` et `replication` sont ceux de la simulation : les modules qui tirent au
//      sort (HasardCale, et LegislationRg pour le versant) les utilisent. Sans valeur par défaut, pour qu'un oubli ne
//      donne pas les mêmes départs de T0 à toutes les réplications.
//
// Le passé est rejoué avec la législation de RÉFÉRENCE, jamais avec une réforme :
// la population à T0 est commune aux scénarios comparés (tâche 11), et une réforme
// appliquée au passé refuserait des départs qui ont eu lieu. Le contexte passé
// ici doit donc être celui du droit en vigueur (ReformeRg vide).
//
// Refus, sans liquidation forcée :
//   - un retraité d'avant T0 dont la liquidation renvoie « droit non ouvert »
//     (son épisode Retirement le fait partir trop tôt) : RetraiteAvantOuverture. Impossible pour un
//     départ tiré ici, dont une liquidation d'essai a trouvé le droit ouvert ;
//   - tout échec du backend : Legislation.
// Le rejeu s'arrête à la première année en échec.
//
// Les barèmes et les indices du contexte doivent couvrir la première année
// d'épisode (environ T0 − 104 ans pour une population de 120 ans au plus) et T0.

#include "microsim/engine/transition_params.hpp"
#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/population/population.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <cstdint>
#include <expected>
#include <vector>

namespace microsim {

enum class ReplayErrorKind : std::uint8_t {
    RetraiteAvantOuverture,  ///< un départ passé n'ouvre pas de droit
    Legislation,             ///< échec du backend
};

struct ReplayFailure {
    Year year;
    PersonId person;
    LegislationCall call;
    legislation::LegislationError error;

    friend bool operator==(const ReplayFailure&, const ReplayFailure&) = default;
};

struct ReplayError {
    ReplayErrorKind kind;
    std::vector<ReplayFailure> failures;  ///< ceux de l'année en échec
};

/// Premier temps : les années d'avant T0 (point 1), départs passés tirés. Ne dépend ni du module de
/// départ ni d'aucune réforme.
[[nodiscard]] std::expected<PopulationPasseRejoue, ReplayError> rejouer_passe(PopulationSansDeparts&& before,
                                                                             const legislation::ContexteRg& reference,
                                                                             const EngineParams& params, rng::Seed seed,
                                                                             rng::Replication replication);

/// Second temps : allocataires de T0, puis départs et effets de T0 (points 2 et 3). Entre les deux, la
/// population peut être calée et dupliquée (calibration/calage.hpp).
[[nodiscard]] std::expected<Population, ReplayError> ouvrir_t0(PopulationPasseRejoue&& passe,
                                                               const legislation::ContexteRg& reference,
                                                               const DepartureParams& departure, rng::Seed seed,
                                                               rng::Replication replication);

/// Les deux temps, pour une population dont les départs passés sont des épisodes Retirement.
[[nodiscard]] std::expected<Population, ReplayError> rejouer_droits(PopulationBeforeReplay&& before,
                                                                    const legislation::ContexteRg& reference,
                                                                    const DepartureParams& departure, rng::Seed seed,
                                                                    rng::Replication replication);

/// Les deux temps, pour une population sans départs, qui les tire : EngineParams::departure (âge d'examen, risques
/// `passes`, module des départs de T0) et EngineParams::cumul_emploi.
[[nodiscard]] std::expected<Population, ReplayError> rejouer_droits(PopulationSansDeparts&& before,
                                                                    const legislation::ContexteRg& reference,
                                                                    const EngineParams& params, rng::Seed seed,
                                                                    rng::Replication replication);

/// Une population sans départs ne se rejoue pas sans les tirer : tout le monde travaillerait encore.
std::expected<Population, ReplayError> rejouer_droits(PopulationSansDeparts&&, const legislation::ContexteRg&,
                                                      const DepartureParams&, rng::Seed, rng::Replication) = delete;

}  // namespace microsim
