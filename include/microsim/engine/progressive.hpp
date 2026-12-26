#pragma once

// Retraite progressive, côté comportement (J4 bis, tâche 9 ; L. 161-22-1-5 CSS). Exogène : chacun
// est disposé ou non à la demander, et à une quotité, une fois pour toutes. Qui l'est la prend au
// premier mois où la loi la lui accorde, s'il occupe un emploi et n'a pas de départ prévu
// (engine/departure.hpp). L'accord de l'employeur est supposé acquis et la quotité ne change plus
// (EAD-065).
//
// Les deux tirages sont des attributs de la personne : le module de départ et Transitions les
// refont à l'identique, sans colonne. Leur flux est à eux seuls : aucun autre tirage ne change.

#include "microsim/engine/transition_params.hpp"
#include "microsim/population/enums.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/types.hpp"

namespace microsim {

/// La personne demandera une retraite progressive dès qu'elle y aura droit.
[[nodiscard]] bool dispose_a_la_retraite_progressive(const RetraiteProgressiveParams& params, rng::Seed seed,
                                                     rng::Replication replication, PersonId p, Sex sexe) noexcept;

/// Quotité travaillée, si elle la demande.
[[nodiscard]] Quotite quotite_progressive(const RetraiteProgressiveParams& params, rng::Seed seed,
                                          rng::Replication replication, PersonId p) noexcept;

}  // namespace microsim
