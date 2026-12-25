# Coût de la législation à la fin du J4

Suite de [mesures-catala-J3.md](mesures-catala-J3.md). Question : les familles ajoutées en J4 (fonction publique, coordination, RAFP, minima, réversions publique et de la RAFP) demandent-elles un backend natif de plus ? Les critères sont ceux de J1 ([mesures-catala-J1.md](mesures-catala-J1.md), § 8), inchangés.

## 1. Conditions

- Machine, système et options de J1 (§ 9) ; relevé dans `mesures-catala-J4/environnement.txt`. Sur secteur, schéma Windows « Utilisation normale », mode non déclaré : comme en J3.
- Code : `4c9e2b3`. Seuls des scripts et de la documentation étaient modifiés.
- Scénario `reference`, 28 200 foyers (100 289 personnes à T0, 140 629 en 2071), 2020-2070, audit désactivé.
- Commande : `scripts/bench-catala.sh j4`, le 25 décembre 2026. Rien d'autre ne tournait.
- **Réforme du traitement de référence** (`fp_traitement_reference.toml`) : mesurée juste après, à part. Le programme de mesure ignorait jusque-là les réformes du scénario ; il les applique désormais à la simulation, et garde le droit en vigueur pour le rejeu.
- **Non rejoué** : les autres étapes de la campagne de J1, comme en J2 et J3.

## 2. Simulation complète

| | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) | Catala, 1 thread (3 rép.) |
| :- | -: | -: | -: |
| simulation, médiane | **12,79 s** (12,61 à 12,83) | 11,75 s (11,67 à 11,85) | 44,08 s (43,99 à 44,15) |
| dont législation | 3,93 s (30,8 %) | 3,65 s (31,0 %) | 35,06 s (79,5 %) |
| rejeu des droits à T0 | 4,03 s | 4,04 s | 15,09 s |

**Garde-fou de 15 s respecté**, avec 2,2 s de marge sur la répétition la plus lente. Fin de J3 : 13,91 s, avec 0,9 s de marge.

Mesurés à part, natif, 1 thread, 3 répétitions ; le garde-fou ne porte que sur `TauxPlein` et le droit en vigueur :

- **`HasardCale`** : **15,96 s** (15,89 à 15,99), dont 4,97 s de législation (31,2 %). Il essaie 2,8 fois plus de liquidations publiques (1,38 million contre 0,54) et 1,8 fois plus au régime général.
- **Réforme du traitement de référence** : 12,76 s (12,62 à 12,82), dont 4,05 s de législation (31,8 %).

Par famille, natif à 1 thread, étapes e et f. « Catala » : la même famille avec Catala seul.

| Famille | servie par | temps (s) | lignes | µs par ligne | Catala (s) |
| :- | :- | -: | -: | -: | -: |
| **réversion du régime général** | Catala | **1,69** | 255 182 | 6,64 | — |
| acquisition | Catala | 0,75 | 2 715 751 | 0,28 | — |
| liquidation | natif | 0,56 | 1 616 624 | 0,34 | 19,21 |
| coordination (J4) | Catala | 0,16 | 1 393 552 | 0,12 | — |
| enfants | Catala | 0,15 | 963 025 | 0,15 | — |
| minimum contributif | Catala | 0,14 | 46 790 | 3,06 | — |
| ASPA | tri natif, puis Catala | 0,12 | 978 036 | 0,12 | 1,74 |
| **pension publique, minimum garanti compris (J4)** | natif | 0,11 | 539 744 | 0,21 | **5,98** |
| RAFP : points, liquidation, service (J4) | natif, sauf la liquidation | 0,05 | 1 092 775 | 0,05 | 0,78 |
| réversion Agirc-Arrco | Catala | 0,05 | 18 598 | 2,64 | — |
| liquidation Agirc-Arrco | Catala | 0,04 | 49 971 | 0,84 | — |
| service des pensions de base | natif | 0,03 | 3 651 260 | 0,01 | 1,21 |
| réversions publique et RAFP (J4) | Catala | 0,03 | 28 902 | 1,08 | — |
| acquisition Agirc-Arrco | natif | 0,01 | 1 310 993 | 0,01 | 1,80 |
| service Agirc-Arrco | natif | 0,01 | 1 139 370 | 0,01 | 1,34 |
| trimestres de services publics (J4) | Catala | 0,01 | 20 166 | 0,32 | — |

Sous la réforme du traitement de référence, la liquidation publique lit toutes les années de services : 0,26 s au lieu de 0,11 en natif, 7,54 s au lieu de 5,98 avec Catala. Les autres familles ne changent pas.

## 3. Confrontation aux critères

| Critère | Mesure | Lecture |
| :- | :- | :- |
| A. Part dans la simulation | p₁ = 30,8 % (min 30,6 %) ; si tout devenait natif, G = 1,43 | zone grise, loin des seuils (50 % et 2) |
| B. `ValeurOption` (J5) | le module liquide des droits propres : régime général et fonction publique sont en natif | inchangé, à remesurer à J5 |
| C. Parallélisme | p₆ = 31,0 % (min 30,8 %) | proche de p₁ : rien à faire |
| D. Adaptateur | 6,2 % du temps législatif passé dans Catala ; 0 à 21,3 % par famille, 23,8 % au plus en borne haute (`perf.txt`, rejeu compris ; familles de moins de 15 échantillons écartées) | Catala dans la boucle (< 1/3) |

Famille par famille, le gain total que donnerait un double natif, au mieux :

| Famille encore en Catala | part de la simulation | G (s = 37) |
| :- | -: | -: |
| réversion du régime général | 13,2 à 13,5 % | 1,15 |
| acquisition | 5,8 à 5,9 % | 1,06 |
| coordination (J4) | 1,2 à 1,3 % | 1,01 |
| enfants | 1,2 % | 1,01 |
| minimum contributif | 1,1 % | 1,01 |
| réversion et liquidation Agirc-Arrco | 0,3 à 0,4 % chacune | 1,00 |
| réversions publique et RAFP (J4) | 0,2 à 0,3 % | 1,00 |
| trimestres de services publics (J4) | moins de 0,1 % | 1,00 |

**Décision : pas de nouveau backend natif.** p₁ et G sont loin des deux seuils. Les cinq doubles écrits pendant le J4 (acquisition Agirc-Arrco, pension publique, revalorisation, points et rentes de la RAFP) ont ramené p₁ de 49,6 à 30,8 %, avec un régime de plus. Sans celui de la pension publique, la simulation dépasserait le garde-fou de 3,7 s.

## 4. Où va le reste du temps

Le moteur prend maintenant 69 % de la simulation. Le profil l'attribue pour 21 % à la préparation des lots et du bilan, pour 54 % au reste, rejeu compris. **La prochaine économie est là**, plus dans un double natif. En législation, le premier poste reste la réversion du régime général : 6,6 µs par ligne, recalculée chaque année tant qu'elle est révisable.

## 5. Réexamen

Les conditions du § 19 de J1 restent valables. À surveiller :

- **J4 bis** : le cumul et la retraite progressive ajouteront des liquidations par personne ;
- **J5** : `ValeurOption` essaie toutes les dates de départ dans deux régimes. `HasardCale` donne un ordre de grandeur : 3,2 s de plus que `TauxPlein` pour 2,1 millions de liquidations supplémentaires.
