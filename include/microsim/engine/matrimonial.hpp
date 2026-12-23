#pragma once

// Module MarcheMatrimonial (étape b1, SPEC.md § 2 et § 3.2) : vie des unions en
// cours pendant l'année [1er janvier t, 1er janvier t+1). Il tourne après
// Transitions (il lit les décès de l'année) et avant Births (qui lit les unions).
//
// C'est le seul module qui ferme une union, à la première de deux dates :
//   - séparation : risque constant par morceaux selon l'ancienneté de l'union,
//     coupé aux anniversaires d'UnionParams::seniority_cuts, et multiplié par
//     married_multiplier à partir du mariage ;
//   - veuvage : premier décès des deux partenaires. À date égale, le veuvage
//     l'emporte : une séparation qui prendrait effet le jour du décès est sans
//     objet, comme une transition du marché du travail.
//
// Mariage : risque constant des couples non mariés. Une date de mariage n'est
// écrite que si elle précède strictement la fin de l'union ; elle ne s'efface pas.
//
// Tirages : flux MarcheMatrimonial, une horloge par risque et par année, indexée
// par le plus petit PersonId du couple (rang 0, engine/draws.hpp). L'indice ne
// dépend ni de l'ordre des partenaires, ni de la ligne de l'union. Une personne a
// au plus une union en cours au 1er janvier (UnionOverlap) : pas de collision.
// Le mariage ne demande pas de nouveau tirage de séparation : il coupe seulement
// le risque cumulé de l'horloge de séparation, ce qui est exact en loi.
//
// Nombres aléatoires communs : rien de ce que la législation peut changer n'est
// lu (ni état, ni salaire, ni pension). Une réforme de l'âge ne change aucune union.
//
// Hors du module : les ménages et l'éducation des enfants après une séparation
// (engine/households.hpp) et la formation des unions (engine/matching.hpp). Une séparation d'un
// couple marié vaut divorce à la même date (EAD-019).

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/population/schema.hpp"

namespace microsim {

struct MarcheMatrimonial {
    using access = Access<Reads<persons::DeathDate, unions::PartnerA, unions::PartnerB, unions::Start>,
                          Writes<unions::End, unions::EndReason, unions::MarriageDate>>;

    /// `params` doit survivre au module ; check_params(params) doit réussir.
    explicit MarcheMatrimonial(const EngineParams& params) noexcept : params_{&params} {}

    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const EngineParams* params_;
};

}  // namespace microsim
