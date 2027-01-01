#pragma once

// Modules de départ (étape f, SPEC.md § 2 et § 5.3) : ils planifient les départs en
// retraite et les dates d'effet au régime général de l'année t+1, à la fin de l'année t.
// Le scénario en choisit un (departure.module) : TauxPlein, HasardCale ou ValeurOption. Candidats, essais
// de liquidation, journal des échecs et colonnes écrites sont communs
// (src/engine/departure.cpp).
//
// Ils planifient aussi, de la même façon, les retraites progressives de t+1 (J4 bis, tâche 9 ;
// plus bas).
//
// Deux dates (J4, tâche 4). Le départ (persons::PlannedRetirement) ferme la carrière : un
// emploi de retraité n'ouvre aucun droit, et une personne déjà partie (persons::DateDepart)
// n'est plus candidate (J4 bis, tâche 4). L'effet au régime général (persons::PlannedEffetRg), qui
// vaut aussi pour l'Agirc-Arrco, peut le suivre de plusieurs années, quand une pension
// publique s'ouvre au départ. Le module fixe d'abord les départs de t+1, puis les effets de
// t+1. Sans pension publique, les deux dates sont confondues.
//
// Quel régime décide du départ (J4, tâche 6) : à chaque date essayée, la pension publique pour
// qui a assez de services à cette date (deux ans, ou quinze pour qui a quitté la fonction publique
// avant 2011), même anciens et suivis d'un emploi privé ;
// celle du régime général pour tous les autres, services rétablis compris
// (carriere_effective.hpp). La pension du régime général d'un polypensionné n'entre donc pas
// dans la décision (EAD-039). Une exception (J4 bis, tâche 3) : l'ancien agent actif qui occupe
// un emploi privé ne demande pas sa pension publique avant l'âge légal (EAD-044).
//
// Qui ne choisit pas (J5, tâche 13 ter ; EAD-092). Avant tout module, Planification fixe le départ :
//   - d'un invalide sans emploi au 1er janvier : au premier mois où l'âge lui ouvre le droit. Sa pension
//     d'invalidité prend fin à cet âge, remplacée par une pension de vieillesse (L. 341-15 CSS) ;
//   - d'un inapte hors de la fonction publique : ce même mois, ou après un délai tiré une fois pour toutes
//     (DepartureParams::delai_inaptes, répartition publiée des départs par âge).
// Ils partent au taux plein : leur date ne dépend ni du module, ni de ses paramètres, ni des montants. Un invalide qui
// travaille garde sa pension d'invalidité jusqu'à ce qu'il demande l'autre (L. 341-16) : son module décide, comme
// pour un inapte devenu agent public. Avec une pension publique, le départ attend l'âge de celle-ci. Aucun des deux
// ne part plus tôt pour carrière longue.
//
// === TauxPlein : le départ ===
//
// Règle de comportement (pas de droit) : chacun part au taux plein, dès que
// possible. Pour chaque personne vivante, non retraitée, ayant un historique
// d'épisodes, et qui atteint DepartureParams::age_examen au plus tard le 31
// décembre t+1, on cherche la plus petite date d parmi les 1er des mois de t+1
// telle que la liquidation à d est possible (StatutLiquidation::Liquidee) et
// sans décote (trimestres_decote == 0, c'est-à-dire taux plein par la durée ou
// par l'âge d'annulation). Tout le droit reste dans la législation : âge
// d'ouverture par génération et par catégorie, carrières longues, 1er du mois suivant, né un 1er, 29 février,
// âge d'annulation, durée requise ; le module ne fait que proposer des dates.
//
// Durée à la date candidate d : lignes DroitsRg jusqu'au 31 décembre t, plus
// l'acquisition du bilan de t+1 jusqu'à l'arrêt du compte, premier jour du trimestre
// civil de d (R. 351-1 CSS, legislation::arret_du_compte), en prolongeant la
// situation en cours (épisode ouvert, engine/bilan.hpp). t+1 valide au plus un trimestre
// par trimestre civil d'avant d (legislation::trimestres_avant_arret). Dans un même trimestre
// civil, seuls l'âge et les enfants distinguent donc deux dates. C'est une
// anticipation : si une transition de l'année t+1 fait perdre des trimestres
// avant d, la liquidation effective (étape e de t+1, sur le bilan réel)
// applique la décote exacte. Ces cas ne sont pas une erreur. S'y ajoutent les
// trimestres pour enfants (DroitsEnfants) à la date d, sur les familles connues au
// 31 décembre t.
//
// Services publics à la date d : lignes DroitsFp jusqu'au 31 décembre t, plus ceux de t+1
// jusqu'à la veille de d, même pour l'essai du régime général. Une exception : les jours
// projetés comptent comme sédentaires pour les 17 ans de catégorie active (15 avant juillet 2011). Ce droit s'ouvre à
// 57 ans, sans rien pour le remplacer si une transition d'ici au départ le referme ; il attend
// donc le 1er janvier qui suit la dix-septième année. Le droit à pension lui-même (deux ans)
// n'a pas ce besoin : s'il se referme, la pension du régime général, ouverte au même âge qu'un
// droit sédentaire, carrière longue comprise, prend effet au départ (module_rg.hpp).
//
// Carrières longues (J4 bis, tâche 3 ; D. 351-1-1 CSS, D. 16-1 CPCMR). Qui a commencé avant 16,
// 18, 20 ou 21 ans (persons::DebutActivite) et a la durée requise en trimestres cotisés part dès
// 58 à 63 ans, au taux plein. La condition est la même dans les deux régimes. Un départ que seule
// cette voie ouvre est marqué (persons::DepartAnticipe) :
//   - il dépend de trimestres projetés, et rien ne le remplace s'il se referme. Tout changement de
//     situation avant sa date l'annule donc (engine/transitions.hpp) ; la personne est réexaminée à
//     la fin de l'année, sur ses droits réels (EAD-056). Sans changement, le bilan réel est celui
//     que l'essai a projeté : la liquidation ne peut pas être refusée ;
//   - l'ancien agent actif en emploi privé peut partir ainsi, sans attendre l'âge légal. La
//     liquidation publique, à son âge, s'ouvrirait déjà par la catégorie active et ne dirait rien
//     de la carrière longue : celle du régime général répond pour elle.
//
// Recherche. À chaque date essayée, l'âge d'ouverture est demandé d'abord, sans lire la carrière
// (ouverture.hpp ; pour une carrière longue, d'après le seul début d'activité) : qui ne l'a pas, dans aucun régime, a le droit fermé, et la suite de l'essai
// l'ignore. Les autres passent par trois lots (acquisition projetée, enfants, liquidation) :
//   1. essai au 1er décembre t+1 pour tous les candidats ; ceux qui n'y ont pas
//      le taux plein ne partent pas en t+1, sauf ceux qui atteignent dans l'année les deux ans
//      de services publics, et en 2023 les générations de la clause de sauvegarde (voir P) ;
//   2. pour les autres, mois par mois de janvier à novembre ; le premier mois qui
//      convient est retenu, décembre sinon (s'il convient). Il doit suivre le début de la situation
//      en cours : un épisode ouvert le 1er janvier t+1 (transition tirée le 31
//      décembre t) serait sinon fermé le jour même, donc vide. Départ en février.
// Sans (1), les candidats encore loin de l'âge d'ouverture (55 à 61 ans) coûteraient 12
// essais par an.
//
// Seule propriété utilisée, régime par régime :
//   (P) qui n'a pas le taux plein du régime au 1er décembre ne l'a à aucune date
//       antérieure de la même année, avant comme après son départ.
// Au régime général, elle tient parce que, à mesure que la date d avance dans l'année :
//   - la durée projetée ne diminue pas. Avant le départ, l'arrêt du compte avance par
//     trimestre civil et la fenêtre du bilan s'allonge ; après, la fenêtre s'arrête au
//     départ et la durée est constante. Un enfant né, ou un parent mort, avant une date
//     l'est aussi avant les suivantes : les trimestres pour enfants ne diminuent pas ;
//   - l'âge avance, et la durée requise ne change que dans le sens favorable (bascule du
//     1er septembre 2026, LFSS 2026). La réforme du 1er septembre 2023 la relève pour les nés à
//     compter du 1er septembre 1961, mais aucun n'a l'âge légal avant cette date ;
//   - la condition de carrière longue, une fois remplie, le reste jusqu'au 1er décembre (ci-dessous) ;
//   - les leviers de réforme (ReformeRg) sont constants dans chaque année civile : le
//     décalage de l'âge d'ouverture ne dépend que de la génération et d'une date d'effet,
//     qui est un 1er janvier (contrôlé par check_scenario, J1, tâche 11).
// Le passage du salaire annuel moyen à 24 ou 23 ans, au 1er septembre 2026 (R. 173-3-2),
// change le montant, jamais la durée ni la décote : il est sans effet sur P.
//
// Carrière longue ouverte à la date d, donc encore à toute date d' suivante de l'année :
//   - début d'activité : il ne dépend que des années civiles jusqu'à celle des 21 ans, closes
//     depuis longtemps ;
//   - durée cotisée : elle ne diminue pas avec la date. Dans l'année en cours, les cotisés et les
//     assimilés projetés ne diminuent pas. Un assimilé réputé cotisé (chômage, quatre au plus) que
//     remplace un cotisé laisse la somme égale, ou la relève si le maximum de quatre était atteint.
//     Les deux trimestres pour enfants ne comptent qu'à partir du 1er septembre 2026, et leur
//     nombre ne diminue pas. Après le départ, tout est figé, sauf eux ;
//   - bascule du 1er septembre 2026 : aucun âge abaissé ne monte, aucune durée requise non plus
//     (toutes les générations sont essayées par test_baremes_transitions.cpp) ;
//   - bascule du 1er septembre 2023, d < 1er septembre <= d'. Nés avant le 1er septembre 1961 : ni
//     l'âge ni la durée ne changent. Nés de là au 31 décembre 1963 : la clause de sauvegarde
//     (décret n° 2023-436, art. 8) garde à d' la règle d'avant, sur une carrière comptée comme
//     pour un effet au 1er août, la dernière date avant la bascule. Elle vaut au moins celle de d :
//     le droit reste ouvert, au taux plein. Nés dès 1964 : ils n'ont pas 60 ans, donc seul un début
//     avant 16 ans leur ouvrait un droit, à 58 ans avec huit trimestres de plus que les 169 de leur
//     génération, soit 177 ; la règle nouvelle en demande 171 ou 172, au même âge ;
//   - levier de la durée requise. Relevé, il ne touche pas la clause : l'argument tient. Abaissé, il
//     avance le droit avant septembre 2023, pas la clause, qui l'ignore : le droit peut se
//     refermer pour les nés du 1er septembre 1961 au 31 décembre 1963. P est alors fausse. En 2023,
//     ces générations sont donc essayées tous les mois, quelle que soit l'issue de décembre
//     (Essais::reforme_de_2023). Pour les autres générations, le levier s'ajoute des deux côtés ;
//   - la durée cotisée est au plus la durée d'assurance tous régimes : à d', pas de décote. Une date
//     d' où l'âge légal est atteint garde donc le taux plein, dans le régime général comme public.
//     L'ancien agent en emploi privé passe alors de l'essai du régime général à celui du régime
//     public, sans rien perdre ;
//   - la situation en cours, emploi privé ou non, est la même toute l'année.
//
// Au régime public, pour les mêmes raisons, et parce que :
//   - les services, projetés jusqu'à la veille de d, et la bonification pour enfants ne
//     diminuent pas avec d ;
//   - la catégorie, active ou sédentaire, est la même toute l'année : elle ne lit que les
//     services acquis au 31 décembre t ;
//   - la bascule du 1er septembre 2026 allonge d'un trimestre la durée requise des actifs nés à
//     partir de 1971, mais aucun n'a alors l'âge d'ouverture (58 ans et 3 mois en 2029).
//     De même celle du 1er septembre 2023 pour les actifs nés à compter du 1er septembre 1966 :
//     aucun n'a 57 ans avant elle.
// P est vraie dans chaque régime, pas d'un régime à l'autre. Qui atteint deux ans de services
// dans l'année passe d'un essai au régime général, où ses services sont rétablis, à un essai
// public, où ses enfants donnent moins de trimestres : le taux plein peut se perdre. Ces
// personnes sont donc essayées tous les mois, quelle que soit l'issue de décembre. Après le
// départ, le régime est fixé. Qui revient au public le 1er janvier, après un passage fini avant 2011,
// change aussi d'essai, mais ce seul jour, où il ne peut pas partir : sa situation commence.
//
// Aucune monotonie n'est supposée entre janvier et novembre. tests/engine/test_departure.cpp
// compare le module à un balayage complet des 12 mois, en 2020, 2023, 2026 et 2027, puis sous la
// réforme de l'âge en 2027 et 2028, et avec une durée requise abaissée en 2023. Il exige d'y
// trouver des personnes qui ont des services publics, qui atteignent deux ans dans l'année, qui
// partent pour carrière longue, dont par la clause de sauvegarde, et qu'une durée abaissée
// referme en septembre 2023 ; tests/engine/test_effet_rg.cpp fait de même pour les
// personnes déjà parties.
//
// Retraite progressive (J4 bis, tâche 9). P et O restent vraies pour qui travaille à temps partiel :
//   - elles ne lisent que l'ouverture du droit et les trimestres de décote. La quotité n'y entre que
//     par le salaire, donc par les trimestres cotisés de l'année en cours. Un salaire plus faible peut
//     en faire perdre, mais leur nombre ne dépend que du salaire cumulé depuis le 1er janvier, qui
//     croît avec la date, à toute quotité ;
//   - les services publics d'un temps partiel comptent pour leur durée entière dans la durée
//     d'assurance, le droit à pension (deux ans) et la catégorie active (17 ans). Leur part liquidée,
//     jours × quotité, et le traitement ramené au temps complet ne changent que le montant ;
//   - la quotité est la même toute l'année essayée : une retraite progressive ne commence jamais
//     l'année d'un départ (ci-dessous), et l'essai prolonge la situation en cours. Si une transition
//     y met fin, la liquidation suit les faits, comme pour toute autre transition ;
//   - la pension complète est une liquidation ordinaire : ses conditions ignorent la retraite
//     progressive, et le plancher ne change que son montant.
// tests/engine/test_progressive.cpp refait les deux balayages avec des candidats à mi-temps, dont le
// salaire réduit fait perdre des trimestres.
//
// Le départ va dans persons::PlannedRetirement (nullopt pour tous les autres), que
// Transitions lit l'année suivante (ReadsLagged) : c'est un événement daté, en concurrence
// avec le décès et les transitions (censure à d) ; un départ marqué DepartAnticipe est annulé par
// toute transition. La date de l'année t+1 est donc fixée avec
// les droits au 31 décembre t ; la population initiale la reçoit du rejeu
// (population/replay.hpp).
//
// Les échecs du backend vont dans LegislationLog (appel Planification) ; la
// personne n'est pas planifiée.
//
// === HasardCale (J3, tâche 4) : le départ ===
//
// Règle de comportement : chaque 1er du mois où le droit est ouvert, avec ou sans
// décote, la personne part avec la probabilité 1 − exp(−λ). Le risque λ dépend de son
// âge et de son écart au taux plein : trimestres de décote manquants, taux plein, ou
// surcote (HasardCaleParams::risque_mensuel). Il est nul avant l'ouverture des droits
// et infini à HasardCaleParams::age_certain. Dates candidates, durée projetée et
// droit : comme TauxPlein.
//
// Une horloge exponentielle par personne et par année de départ (flux Depart), sur
// les douze mois (hazard::PeriodClock) : départ au premier mois où le risque cumulé
// l'atteint. L'année suivante a sa propre horloge, ce qui est exact (absence de
// mémoire). Une réforme qui abaisse le risque de chaque mois ne fait donc jamais
// partir plus tôt. Cela vaut pour le départ, pas pour l'effet au régime général : partir
// plus tard allonge la carrière, et peut avancer la date du taux plein.
//
// Recherche : essai au 1er décembre pour tous les candidats, puis mois par mois pour
// ceux qui y ont le droit ouvert. Seule propriété utilisée, là encore par régime :
//   (O) qui n'a pas le droit ouvert au 1er décembre ne l'a à aucune date antérieure de
//       l'année.
// Elle tient pour les mêmes raisons que l'âge et la carrière longue dans P, dans les deux régimes,
// avec la même exception en 2023 ; P elle-même ne
// sert pas pour le départ, puisque les mois avec décote comptent. Les deux ans de services
// atteints dans l'année n'y changent rien, un droit sédentaire s'ouvrant au même âge que celui
// du régime général ; ces personnes sont pourtant gardées, comme pour TauxPlein. Le nombre
// d'essais est plus grand que pour TauxPlein : une personne qui a ses droits et ne part pas est
// essayée chaque mois.
//
// === ValeurOption (J5, tâche 11) : le départ ===
//
// Règle de comportement (Stock et Wise 1990 ; calibrage de Bachelet, Beffy et Blanchet 2011, EAD-090) : à la
// fin de l'année t, la personne compare la valeur d'un départ à chaque date possible, et part en t+1 si la
// meilleure est dans l'année. À valeur égale, la plus tardive. Valeur d'un départ le jour r :
//   ∫ jusqu'à r de w^(1−γ) D + ∫ à partir de r de (κ P)^(1−γ) D,   avec D = exp(−ρ t) × survie.
//   - w : revenu net de la situation en cours, prolongée (salaire, ou allocation de chômage) ;
//   - P : pensions nettes de tous les régimes, minimum et coefficients temporaires de l'Agirc-Arrco compris, en
//     euros constants. Ni réversion, ni ASPA, ni emploi, seconde pension ou retraite progressive (EAD-089) ;
//   - κ : préférence pour le loisir. Un seul tirage par personne, permanent (preference_loisir) ; elle croît avec
//     l'âge ;
//   - ρ et γ : les mêmes pour tous ; survie : risque de décès du modèle, sans facteur d'alignement.
// Calcul exact des intégrales, par morceaux : engine/valeur_option.hpp.
//
// Dates possibles : les douze mois de t+1 où le droit est ouvert (Essais, comme HasardCale, carrières longues
// comprises), puis les 1ers janvier jusqu'au premier 1er du mois où ValeurOptionParams::age_limite (70 ans) est
// atteint. Qui n'a pas de droit ouvert avant cet âge part au premier mois ouvert. Décembre fermé écarte l'année (O).
// À chaque date, la législation elle-même liquide les pensions, sur des droits acquis jusque-là (DroitsArretes) :
// aucune formule approchée. La recherche n'examine pas toutes les dates (RechercheDepart, departure.cpp), mais
// trouve la même : tests/engine/test_valeur_option.cpp la compare à l'examen complet, et à un calcul naïf,
// personne par personne.
//
// Droit connu : le droit en vigueur et ses barèmes projetés sont supposés connus d'avance. Une réforme de
// scénario ne l'est qu'à partir de sa date d'annonce (legislation.date_annonce, ContexteRg::connu_le) : la
// décision du 31 décembre t suit le droit connu ce jour-là. Si la réforme, appliquée entre-temps, ferme le droit
// au mois choisi, le départ n'a pas lieu et la personne décide à nouveau un an plus tard.
//
// Après le départ, le régime général s'ouvre le jour même si le droit y est ouvert, décote comprise : la personne
// en a tenu compte (EffetRg::AuDepart). Sinon il attend le taux plein, comme sous les deux autres modules (EAD-039).
//
// === La retraite progressive, commune aux trois modules (J4 bis, tâche 9) ===
//
// Après les départs de t+1. Candidats : ceux du départ qui n'en ont pas de planifié en t+1, sont
// disposés à demander une retraite progressive (engine/progressive.hpp), occupent un emploi à temps
// plein, privé ou public, et n'en ont jamais eu. À partir de 2026. Date retenue : premier mois où la
// liquidation provisoire est ouverte au régime général et, avec assez de services, au régime public
// (L. 161-22-1-5 CSS, L. 89 bis CPCMR : une seule demande pour tous les régimes). La loi dit tout du
// droit : 60 ans, 150 trimestres, quotité de 40 à 80 %. Les douze mois sont essayés dans l'ordre,
// sans supposer de monotonie. La date va dans persons::PlannedProgressive, que Transitions applique
// l'année suivante ; une transition ou un décès d'ici là l'annulent, et la personne est réexaminée.
//
// Conséquences :
//   - une personne au taux plein part sans retraite progressive sous TauxPlein. Sous HasardCale et
//     ValeurOption, elle peut attendre, et la demander l'année où elle ne part pas ;
//   - une personne en retraite progressive reste candidate au départ chaque année, dans les mêmes
//     conditions que les autres, carrière longue comprise ;
//   - sans disposition (propension nulle), rien n'est essayé ni écrit. Avec elle, ni les départs ni
//     les effets planifiés la même année ne changent.
//
// === L'effet au régime général, commun aux trois modules ===
//
// Personnes examinées : parties avant la fin de t+1 (épisode Retirement, ou départ planifié
// en (1)), vivantes, sans pension propre du régime général.
//   - Départ en t+1 sans droit à pension publique ce jour-là, d'après les services projetés :
//     effet le jour du départ, sans essai. La décote que HasardCale a acceptée est donc
//     conservée. Si les faits de t+1 démentent ce droit, dans un sens ou dans l'autre,
//     LegislationRg suit les faits : sans pension publique, effet au départ (module_rg.hpp).
//   - ValeurOption seulement, départ en t+1 avec une pension publique : effet le jour du départ si l'essai
//     du régime général y est ouvert, même avec une décote.
//   - Aucune ligne DroitsRg non nulle : jamais d'effet. Un pur fonctionnaire n'a pas de pension
//     du régime général, même avec des enfants que le régime public ne prend pas (EAD-039).
//   - Sinon : premier 1er du mois de t+1, au départ ou après, où la liquidation au régime
//     général est possible et sans décote. Même recherche que TauxPlein (P) ; la projection
//     de t+1 s'arrête au départ. Rien si l'année n'en a pas : la personne est réexaminée l'année
//     suivante. Aucun tirage, même avec HasardCale.
//   - Carrière longue : elle ouvre aussi cet effet, avant l'âge légal. Mais pas l'année d'un départ
//     que la catégorie active ou l'âge légal a ouvert : ce départ-là, une transition ne l'annule
//     pas, alors qu'elle pourrait refermer la carrière longue projetée. L'effet attend le 1er
//     janvier suivant, où la carrière est réelle et close (EAD-056). La règle est la même toute
//     l'année : P n'en dépend pas.
// Propriétés, vérifiées par tests/engine/test_effet_rg.cpp :
//   - l'effet n'est jamais antérieur au départ, et il est unique : une fois la pension
//     liquidée, la personne n'est plus examinée ;
//   - par P appliquée à chaque année, c'est le premier mois au taux plein depuis le départ.
//     L'âge d'annulation de la décote (67 ans) le borne : une dizaine d'années au plus après
//     un départ à 57 ans ;
//   - il ne change ni un épisode, ni un départ : les nombres aléatoires communs ne sont pas
//     touchés. LegislationRg est seule à le lire ;
//   - une date au-delà de l'horizon n'est jamais planifiée : la personne finit la simulation
//     partie, sans pension du régime général. De même si elle meurt avant : ses droits restent
//     en attente pour la réversion (reversion_rg.hpp).

#include "microsim/engine/schedule.hpp"
#include "microsim/engine/transition_params.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/population/schema.hpp"

namespace microsim {

/// Accès communs aux modules de départ.
using DepartureReads =
    Reads<persons::Sex, persons::Diploma, persons::EffetSalaire, persons::BirthDate, persons::DeathDate, filiations::Parent, filiations::Child,
                 filiations::Upbringing, episodes::Person, episodes::Start, episodes::End, episodes::State,
                 episodes::Wage, episodes::Quotite, persons::Versant, persons::DebutActivite, persons::DateDepart, droits_fp::Person, droits_fp::Year, droits_fp::Traitement,
                 droits_fp::JoursSedentaires, droits_fp::JoursActifs, droits_fp::Trimestres,
                 droits_fp::TraitementTempsPlein, droits_fp::JoursLiquidables,
                 droits_rg::Person, droits_rg::Year, droits_rg::SalairePorteAuCompte,
                 droits_rg::TrimestresCotises, droits_rg::TrimestresAssimiles, droits_rg::TrimestresAvpf,
                 persons::RangAvpf, persons::Inaptitude, persons::DebutInaptitude, pensions::Person, pensions::Regime,
                 pensions::Kind>;
using DepartureWrites = Writes<persons::PlannedRetirement, persons::PlannedEffetRg, persons::DepartAnticipe,
                               persons::PlannedProgressive>;
using DepartureAccess = Access<DepartureReads, DepartureWrites, Appends<LegislationLog>>;
/// ValeurOption lit aussi ce que demandent les pensions de tous les régimes.
using ValeurOptionAccess =
    Access<DepartureReads,
           Reads<droits_fp::PointsRafp, droits_agirc_arrco::Person, droits_agirc_arrco::Year,
                 droits_agirc_arrco::PointsTranche1, droits_agirc_arrco::PointsTranche2, unions::PartnerA,
                 unions::PartnerB, unions::Start, unions::End, unions::MarriageDate>,
           DepartureWrites, Appends<LegislationLog>>;

struct TauxPlein {
    using access = DepartureAccess;

    /// `params` et `ctx` doivent survivre au module.
    TauxPlein(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept
        : params_{&params}, ctx_{&ctx} {}

    /// Planifie les départs et les effets de l'année ctx.year + 1.
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const legislation::ContexteRg* ctx_;
};

struct HasardCale {
    using access = DepartureAccess;

    /// `params` et `ctx` doivent survivre au module.
    HasardCale(const DepartureParams& params, const legislation::ContexteRg& ctx) noexcept
        : params_{&params}, ctx_{&ctx} {}

    /// Planifie les départs et les effets de l'année ctx.year + 1. Tire dans la clé
    /// (ctx.seed, Depart, ctx.year + 1, ctx.replication).
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const legislation::ContexteRg* ctx_;
};

struct ValeurOption {
    using access = ValeurOptionAccess;

    /// Mêmes départs dans les deux cas ; Complete examine toutes les dates et sert de témoin aux tests.
    enum class Recherche : std::uint8_t { Bornee, Complete };

    /// `params`, `mortalite` et `ctx` doivent survivre au module.
    ValeurOption(const DepartureParams& params, const MortalityParams& mortalite, const legislation::ContexteRg& ctx,
                 Recherche recherche = Recherche::Bornee) noexcept
        : params_{&params}, mortalite_{&mortalite}, ctx_{&ctx}, recherche_{recherche} {}

    /// Planifie les départs et les effets de l'année ctx.year + 1. Un tirage permanent par personne, dans
    /// le flux ValeurOption (preference_loisir). Les barèmes devraient couvrir l'année où le plus jeune
    /// candidat atteint l'âge limite : les années qui manquent ne sont pas envisagées.
    void run(View<access> v, const YearContext& ctx) const noexcept;

private:
    const DepartureParams* params_;
    const MortalityParams* mortalite_;
    const legislation::ContexteRg* ctx_;
    Recherche recherche_;
};

/// Dates d'effet au régime général de l'année yctx.year + 1, seules : réécrit toute la colonne
/// PlannedEffetRg d'après les épisodes Retirement et PlannedRetirement, qu'elle ne change pas.
/// Le rejeu s'en sert pour les années passées, dont les départs sont déjà des épisodes.
void planifier_effets_rg(View<DepartureAccess> v, const YearContext& yctx, const legislation::ContexteRg& ctx) noexcept;

/// Départs passés, et effets au régime général, de l'année yctx.year + 1 : ceux que HasardCale
/// planifierait avec les risques DepartureParams::passes. Seul le rejeu l'appelle, sur une population
/// dont il connaît déjà les épisodes de toute l'année et les décès : l'essai porte donc sur la
/// carrière réelle, et la liquidation ne peut pas démentir le droit qu'il a trouvé.
/// Une limite : décembre écarte qui n'y a pas le droit ouvert (O), alors qu'un agent actif passé
/// dans l'année à l'emploi privé pouvait l'avoir plus tôt. Son départ attend.
void planifier_departs_passes(View<DepartureAccess> v, const YearContext& yctx, const DepartureParams& params,
                              const legislation::ContexteRg& ctx) noexcept;

/// Emplacement du départ dans le registre (étape f) : une variante par valeur de
/// DepartureModule.
using DepartureSlot = OneOf<TauxPlein, HasardCale, ValeurOption>;

/// Variante choisie par `params.departure.module` (departure.module du scénario). Seul endroit
/// où ce choix est lu : le registre et le rejeu à T0 passent par ici, et planifient
/// donc avec le même module. `params` et `ctx` doivent survivre à l'emplacement.
[[nodiscard]] DepartureSlot make_departure(const EngineParams& params, const legislation::ContexteRg& ctx) noexcept;

}  // namespace microsim
