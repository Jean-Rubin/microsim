#pragma once

// Emploi après le départ (J4 bis, tâche 5 ; EngineParams::cumul_emploi ; EAD-058), par tours : un
// retraité alterne entre la retraite et un emploi privé. Une seule loi, pour deux usages : l'étape 5
// de Transitions (engine/transitions.hpp), et le rejeu des années d'avant T0
// (population/replay.hpp).

#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/transitions.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

#include <optional>
#include <vector>

namespace microsim {

/// Retraité qui peut reprendre ou quitter un emploi de `debut` à `fin`, ou à son décès. Qui n'a jamais eu
/// d'emploi n'a pas de salaire à reprendre : il n'est pas exposé.
struct RetraiteExpose {
    PersonId person;
    Date depart;
    Date debut;               ///< le départ, ou le 1er janvier de l'année
    Date fin;                 ///< 1er janvier suivant. Un changement tiré le 31 décembre prend effet ce jour-là
    std::optional<Date> deces;  ///< s'il est connu : aucun changement ce jour-là ni après
    bool en_emploi;           ///< situation à `debut`
    EpisodeId ouvert;         ///< son dernier épisode ; tenu à jour
    EpisodeId dernier_emploi;  ///< dernier emploi à temps plein d'avant le départ : le salaire repris
};

/// Reprises et arrêts de l'année. Chaque changement clôt l'épisode ouvert, et le suivant prend la fin
/// qu'il avait : aucune dans la simulation, le décès au rejeu, qui le connaît déjà. Tirages dans `key`
/// (flux CumulEmploi) : rang = k-ième reprise, ou k-ième arrêt, de l'année.
void simuler_emploi_des_retraites(View<Transitions::access> v, const CumulEmploiParams& params,
                                  const rng::StreamKey& key, std::vector<RetraiteExpose>& exposes);

}  // namespace microsim
