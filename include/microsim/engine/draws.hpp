#pragma once

// Indexation des tirages du moteur temporel dans le compteur Philox
// (plan de la tâche 6, D3 ; disposition des bits : rng/philox.hpp, inchangée).
//
//   clé      (graine, flux du module, année)
//   ctr[0]   PersonId                      < 2³² − 1 (Table::kMaxRows)
//   ctr[1]   rang
//            marché du travail : k-ième réalisation du risque dans l'année (depuis 0) ;
//            salaires : k-ième entrée en emploi de l'année (depuis 0) ;
//            <= kMaxRank dans les deux cas
//            emploi d'un retraité : k-ième reprise, ou k-ième arrêt, de l'année (depuis 0),
//            <= kMaxRank ; la quotité prend le rang de sa reprise
//            naissances : <= 1 (au plus deux accouchements par an) ; décès,
//            séparation et mariage : 0 ; départ en retraite : 0, dans la clé de
//            l'année du départ (et non de celle où il est planifié)
//   ctr[2]   DrawIndex = (risque << 8) | indice du tirage   <= 0xFFFF
//   ctr[3]   EntityKind::Person
//
// Exception : le bruit d'une paire (flux Appariement, matching::kPairNoise) met le
// plus petit PersonId dans ctr[0] et le plus grand dans ctr[1]. Son risque ne sert
// à rien d'autre dans ce flux : pas de collision avec les tirages individuels.
//
// Risques : pour le marché du travail, la valeur de l'EpisodeState de
// destination (figée, 1 à 8) ; pour les unions, matrimonial::kSeparation ou
// kMarriage, l'entité étant le plus petit PersonId du couple ; ailleurs, 0. Le tirage d'un risque ne dépend que
// de (personne, année, rang, risque) : ni de l'ordre de parcours, ni des autres
// risques présents, ni, pour le marché du travail, des événements des autres
// risques survenus avant lui. C'est ce qui donne les nombres aléatoires communs.

#include "microsim/population/enums.hpp"
#include "microsim/rng/philox.hpp"

#include <cstdint>

namespace microsim::draws {

/// Rang maximal d'un tirage du marché du travail ou des salaires dans une année :
/// un risque se réalise au plus une fois par événement, chaque événement avance le
/// curseur d'au moins un jour, et une année a au plus 366 jours ; l'entrée dans
/// l'historique ne consomme pas de rang.
inline constexpr std::uint32_t kMaxRank = 366;

/// Indice de tirage (risque, sous-indice).
[[nodiscard]] constexpr rng::DrawIndex draw_index(std::uint8_t risk, std::uint8_t sub) noexcept {
    return rng::DrawIndex{(std::uint32_t{risk} << 8U) | std::uint32_t{sub}};
}

/// Risque d'entrée dans un état (marché du travail).
[[nodiscard]] constexpr std::uint8_t labour_risk(EpisodeState destination) noexcept {
    return static_cast<std::uint8_t>(destination);
}

static_assert(static_cast<std::uint32_t>(draw_index(0xFF, 0xFF)) == 0xFFFFU);

/// Sous-indices des tirages d'une naissance (flux Naissances, risque 0).
namespace birth {
inline constexpr std::uint8_t kTime = 0;
inline constexpr std::uint8_t kTwins = 1;
/// Sexe et diplôme de l'enfant k (0 ou 1).
[[nodiscard]] constexpr std::uint8_t sex(std::uint8_t k) noexcept {
    return static_cast<std::uint8_t>(2U + 2U * k);
}
[[nodiscard]] constexpr std::uint8_t diploma(std::uint8_t k) noexcept {
    return static_cast<std::uint8_t>(3U + 2U * k);
}
/// Écart permanent du salaire de l'enfant k : deux uniformes, i = 0 ou 1.
[[nodiscard]] constexpr std::uint8_t effet_salaire(std::uint8_t k, std::uint8_t i) noexcept {
    return static_cast<std::uint8_t>(6U + 2U * k + i);
}
}  // namespace birth

/// Risques du flux MarcheMatrimonial (rang 0, sous-indice 0). Valeurs figées.
namespace matrimonial {
inline constexpr std::uint8_t kSeparation = 1;
inline constexpr std::uint8_t kMarriage = 2;
}  // namespace matrimonial

/// Risques du flux Appariement (sous-indice 0). Valeurs figées.
namespace matching {
inline constexpr std::uint8_t kEntry = 1;      // entrée en recherche (rang 0)
inline constexpr std::uint8_t kPool = 2;       // vivier, dans la clé de l'année d'entrée (rang 0)
inline constexpr std::uint8_t kPairNoise = 3;  // bruit d'une paire (rang = plus grand PersonId)
}  // namespace matching

/// Risques du flux Menages (rang 0, sous-indice 0). Valeurs figées.
namespace household {
inline constexpr std::uint8_t kLeaveHome = 1;    // départ de l'enfant à son anniversaire
inline constexpr std::uint8_t kCustody = 2;      // qui garde le logement et les enfants (plus petit PersonId)
inline constexpr std::uint8_t kRaisedByEx = 3;   // enfant élevé ou non par l'ex-parent
}  // namespace household

/// Risques du flux CumulEmploi (sous-indice 0). Valeurs figées.
namespace cumul_emploi {
inline constexpr std::uint8_t kReprise = 1;  // retraite → emploi privé
inline constexpr std::uint8_t kArret = 2;    // emploi privé → retraite
inline constexpr std::uint8_t kQuotite = 3;  // quotité de l'emploi repris
}  // namespace cumul_emploi

/// Tirages du flux Progressive (année 0 : attributs de la personne ; rang 0, sous-indice 0).
/// Valeurs figées.
namespace progressive {
inline constexpr std::uint8_t kPropension = 1;
inline constexpr std::uint8_t kQuotite = 2;
}  // namespace progressive

/// Tirages du flux ValeurOption (année 0 : attribut de la personne ; rang 0). Valeurs figées.
namespace valeur_option {
inline constexpr std::uint8_t kLoisir = 1;  // préférence pour le loisir : sous-indices 0 et 1
}  // namespace valeur_option

/// Tirages du flux Immigration (entité : rang de l'arrivant dans l'année ; rang d'événement 0). Valeurs figées.
namespace immigration {
inline constexpr std::uint8_t kVolume = 1;        // arrondi des effectifs (entité 0)
inline constexpr std::uint8_t kNaissance = 2;     // jour de naissance
inline constexpr std::uint8_t kDiplome = 3;
inline constexpr std::uint8_t kEffetSalaire = 4;  // sous-indices 0 et 1
inline constexpr std::uint8_t kCouple = 5;        // vit en couple
inline constexpr std::uint8_t kUnion = 6;         // début de l'union
inline constexpr std::uint8_t kMariage = 7;       // couple marié
inline constexpr std::uint8_t kParent = 8;        // parent, ou hôte, d'un mineur
inline constexpr std::uint8_t kEmploi = 9;        // en emploi à l'arrivée
inline constexpr std::uint8_t kSalaire = 10;      // son salaire : sous-indices 0 et 1
}  // namespace immigration

}  // namespace microsim::draws
