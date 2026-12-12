#pragma once

// Mutateurs : un par invariant. Chacun prend une population valide et en casse
// EXACTEMENT un invariant, sur une seule entité, qu'il renvoie.
//
// Méthode :
//   1. greffe : on ajoute à la population un petit fragment valide (graft), qui
//      garantit au moins une cible éligible pour chaque mutateur. Aucun mutateur
//      ne rejette donc de cas (pas de RC_PRE), et RapidCheck n'abandonne jamais ;
//   2. choix de la cible : parmi toutes les lignes éligibles (population générée
//      et greffe), quand le prédicat d'éligibilité est simple ; sinon dans la
//      greffe seulement ;
//   3. une seule modification : un champ, ou une ligne ajoutée (doublons).
// Le commentaire de chaque mutateur (mutators.cpp) explique pourquoi aucun autre
// invariant ne peut se déclencher.
//
// À n'appeler qu'à l'intérieur d'une propriété RapidCheck (tirages par `*gen`).

#include "microsim/population/population.hpp"
#include "microsim/population/validate.hpp"

namespace microsim::testing {

struct Mutation {
    Population population;
    EntityRef expected;  // entité que validate() doit signaler
};

/// Casse l'invariant `id` dans une copie de `valid` (bornes de validation par défaut).
[[nodiscard]] Mutation mutate(InvariantId id, Population valid);

}  // namespace microsim::testing
