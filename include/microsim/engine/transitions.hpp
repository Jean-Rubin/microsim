#pragma once

// Module Transitions (étape a, SPEC.md § 2 et § 3.2) : le moteur en temps continu
// des risques individuels de l'année [1er janvier t, 1er janvier t+1).
//
// Pour chaque personne vivante au 1er janvier :
//   1. décès : une horloge unique par (personne, année), flux Mortalite, rang 0 ;
//      risque de Gompertz par âge, coupé aux anniversaires, certain à l'âge ω.
//      Aligné par bande (sexe × âge atteint) quand EngineParams::alignment vise
//      la bande : θ calculé avant les dates (engine/alignment.hpp), une ligne de
//      journal AlignmentLog par bande visée.
//      Le décès ne dépend pas du marché du travail : une réforme de celui-ci ne
//      change aucune date de décès (nombres aléatoires communs) ;
//   2. entrée dans l'historique : épisode d'études à l'âge d'entrée
//      (EngineParams::history_start_age), s'il tombe dans l'année et avant le décès ;
//   3. marché du travail, par tours, sur [curseur, min(décès, 1er janvier t+1)) :
//      une horloge exponentielle par destination et par année (flux MarcheTravail,
//      risque = état de destination, rang = k-ième réalisation de ce risque dans
//      l'année), on retient la première qui sonne. Les autres gardent le risque
//      cumulé déjà consommé et continuent dans le nouvel état ; un nouveau tirage
//      n'a lieu qu'à la réalisation du risque. Un tour traite un événement par personne active ; la liste des
//      actifs se réduit à chaque tour. Chaque événement avance d'au moins un jour :
//      au plus 366 tours. Salaire tiré à l'entrée en emploi (flux Salaires,
//      rang = k-ième entrée en emploi de l'année).
//      Pour une mère, les risques dépendent aussi de ses enfants nés avant le 1er janvier (EffetEnfants,
//      population/carriere.hpp).
//      Qui est parti (persons::DateDepart) n'est plus sur ce marché ;
//   4. départ en retraite planifié (persons::PlannedRetirement, écrit l'année
//      précédente par le module de départ, engine/departure.hpp) : événement daté
//      déterministe, en concurrence avec les autres. L'horizon du marché du
//      travail devient min(décès, d, 1er janvier t+1) et tout événement daté de d
//      ou après est censuré ; si la personne est vivante le jour d (décès après
//      d), l'épisode en cours est clos à d, un épisode Retirement [d, …)
//      s'ouvre, et d devient sa date de départ. Décès le jour d ou avant : pas de départ. Aucun tirage : les
//      événements antérieurs à d ne changent pas (nombres aléatoires communs entre deux législations qui ne diffèrent que par d).
//      Un départ anticipé (persons::DepartAnticipe) n'a lieu que si la situation projetée tient
//      jusqu'à d : une transition antérieure l'annule, et la personne reste sur le marché du
//      travail. Le module de départ la réexamine à la fin de l'année ;
//   4 bis. retraite progressive planifiée (persons::PlannedProgressive ; J4 bis, tâche 9) : à sa
//      date d, l'épisode d'emploi est clos et rouvert à la quotité de la personne
//      (engine/progressive.hpp), au salaire réduit d'autant. Le même emploi continue : son
//      ancienneté est celle de l'emploi à temps plein, et les tours ci-dessus l'ignorent. Aucun
//      tirage n'y change donc, aucune transition, aucun décès. Une transition datée de d ou
//      d'avant l'annule, un décès le jour d ou avant aussi : le module de départ réexamine alors la
//      personne à la fin de l'année. Une transition d'après d y met fin : un nouvel emploi est à
//      temps plein. Le départ aussi ;
//   5. emploi après le départ (J4 bis, tâche 5 ; EngineParams::cumul_emploi), par tours, à partir
//      du départ : un retraité reprend un emploi privé, avec un risque qui dépend de l'âge, de
//      l'ancienneté du départ et du diplôme ; il le quitte, avec un risque qui dépend de l'âge, et
//      revient en retraite. Reprises et arrêts en nombre quelconque. Même méthode, avec une seule
//      horloge par état (flux CumulEmploi, rang = k-ième reprise ou k-ième arrêt de l'année).
//      Salaire = celui du dernier emploi à temps plein d'avant le départ × la quotité tirée à la reprise ; qui n'a
//      jamais eu d'emploi n'est pas exposé. Ces emplois suivent le départ et ont leur propre flux :
//      ils ne changent ni un décès, ni la carrière qui précède, ni un départ. Ils n'ouvrent aucun
//      droit, mais leur salaire compte dans les ressources de la réversion et de l'ASPA.
//
// Les tours du marché du travail n'écrivent rien dans la population : les événements vont dans un
// journal, appliqué en série à la fin (fermeture de l'épisode ouvert, ajout du
// suivant, dans l'ordre tour puis personne ; décès). La fin d'une union par veuvage
// revient à MarcheMatrimonial (engine/matrimonial.hpp). Un épisode en cours au
// 31 décembre reste ouvert : l'année suivante reprend le calcul avec de nouveaux
// tirages, ce qui est exact en loi (risques markoviens en état, âge et ancienneté ;
// l'ancienneté part de episodes::Start).
//
// Dates : un événement à l'instant τ prend effet le jour origine + ⌈τ⌉
// (engine/hazard.hpp). Une transition qui prendrait effet le jour du décès est
// sans objet (la personne n'est plus là ce jour-là) : elle est ignorée.
//
// Résultats indépendants du nombre de threads et de l'ordre de parcours : chaque
// tirage ne dépend que de (graine, flux, année, personne, rang, risque).

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"

namespace microsim {

struct Transitions {
    using access = Access<Reads<persons::Sex, persons::Diploma, persons::BirthDate, persons::EffetSalaire,
                                persons::Inaptitude, persons::DebutInaptitude, episodes::Person,
                                episodes::Start, episodes::State, episodes::Wage, episodes::Quotite, filiations::Parent,
                                filiations::Child>,
                          ReadsLagged<persons::PlannedRetirement, persons::DepartAnticipe, persons::PlannedProgressive>,
                          Writes<persons::DeathDate, persons::DateDepart, episodes::End>,
                          Appends<Episodes, AlignmentLog>>;

    /// `params` doit survivre au module ; check_params(params) doit réussir.
    explicit Transitions(const EngineParams& params) noexcept : params_{&params} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
};

}  // namespace microsim
