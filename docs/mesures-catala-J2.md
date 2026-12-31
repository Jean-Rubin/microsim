# Coût de la législation à la fin du J2

Suite de [mesures-catala-J1.md](mesures-catala-J1.md). Question : la réversion (`reversion_rg`) et les trimestres pour enfants (`enfants_rg`), servis par Catala seul, demandent-ils un backend natif ? Les critères sont ceux de J1 (§ 8), inchangés.

## 1. Conditions

- Machine, système et options de J1 (§ 9) ; relevé dans `mesures-catala-J2/environnement.txt`. Sur secteur, mode d'alimentation non déclaré.
- Commit `6fd3622`. Scénario `reference`, 28 200 foyers (100 289 personnes à T0, 140 629 en 2071), 2020-2070, audit désactivé.
- Commande : `scripts/bench-catala.sh j2`.
- **Non rejoué** : les autres étapes de la campagne de J1 (bancs unitaires, allocations, `callgrind`, borne native, débit multi-thread). Elles mesurent la liquidation et le runtime, que cette décision n'utilise que par la borne s = 37 du § 16 de J1.

## 2. Simulation complète

| | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) | Catala, 1 thread (3 rép.) |
| :- | -: | -: | -: |
| simulation, médiane | **10,72 s** (10,64 à 11,04) | 9,87 s (9,81 à 9,91) | 44,76 s (44,26 à 44,98) |
| dont législation | 4,61 s (43,0 %) | 4,21 s (42,7 %) | 38,32 s (85,6 %) |
| rejeu des droits à T0 | 2,55 s | 2,70 s | 4,35 s |

Fin de J1 : 7,74 s en natif à 1 thread. Garde-fou du J2 : 12 s, respecté.

Par famille, natif à 1 thread :

| Appelant | Famille | temps (s) | lignes | µs par ligne |
| :- | :- | -: | -: | -: |
| étape e | acquisition | 0,68 | 2 369 877 | 0,29 |
| étape e | liquidation (natif) | 0,08 | 86 758 | 0,94 |
| étape e | service | 0,71 | 2 199 260 | 0,32 |
| étape e | enfants | 0,03 | 208 645 | 0,16 |
| étape e | **réversion** | **2,03** | 313 016 | 6,48 |
| étape f | acquisition projetée | 0,21 | 710 950 | 0,29 |
| étape f | liquidation (natif) | 0,73 | 839 228 | 0,87 |
| étape f | enfants | 0,13 | 982 985 | 0,13 |

## 3. Confrontation aux critères

| Critère | Mesure | Colonne |
| :- | :- | :- |
| A. Part dans la simulation | p₁ = 43,0 % (min 42,8 %) ; si tout devenait natif, G = 1,72 | zone grise : leviers moins coûteux d'abord |
| B. `ValeurOption` (J5) | le module liquide des droits propres, déjà en natif | inchangé, à remesurer à J5 |
| C. Parallélisme | p₆ = 42,7 %, sous 50 % | Catala dans la boucle |
| D. Adaptateur | environ 11 % du temps de la réversion (perf) | Catala dans la boucle (< 1/3) |

Famille par famille, le gain total que donnerait un backend natif, au mieux :

| Famille | part de la simulation | G (s = 37) |
| :- | -: | -: |
| réversion | 18,8 à 19,0 % | 1,23 |
| enfants | 1,5 % | 1,01 |

**Décision : pas de nouveau backend natif.** Il faudrait p₁ ≥ 50 % et G ≥ 2 ; aucune des deux conditions n'est remplie. La réversion change encore (ressources complémentaires en J3) et sa réécriture doublerait une règle longue, pour deux secondes au plus.

**Remplacée le 31 décembre 2026** (J5, tâche 8 bis) pour la réversion du régime général. L'allongement des vies a doublé le nombre de survivants : 494 860 lignes, 3,5 s, et une simulation à 19,6 s pour un garde-fou de 20 s. Elle a maintenant un double natif, `src/legislation/native_reversion.cpp`, 0,09 s ([plan-J5.md](plan-J5.md), tâche 8 bis). Les trimestres pour enfants restent en Catala.

## 4. Leviers essayés

- **Regroupement des carrières** (retenu) : la fusion des tâches 4 à 9 portait la simulation à 12,0 s (11,9 à 12,2). Le profil montrait 18 % du temps, rejeu compris, dans `GroupIndex<DroitsRg>`, plus que dans la réversion en Catala. Les étapes e et f ne regroupent plus que les carrières qu'elles lisent : −1,2 s, sorties identiques.
- **Lignes par libération du tas Catala** pour la réversion (écarté) : 1,96 s à 1 ligne, 2,02 s à 16, 2,06 s à 64 (réglage actuel), 2,09 s à 256. Au mieux 0,1 s sur la simulation.

## 5. Réexamen

Les conditions du § 19 de J1 restent valables. À surveiller en premier au J3 : le nombre de réexamens annuels de la réversion (313 016 lignes, pour 98 302 lignes de pension en fin de simulation), avant son coût unitaire.
