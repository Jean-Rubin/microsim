# Coût de la législation à la fin du J3

Suite de [mesures-catala-J2.md](mesures-catala-J2.md). Question : les familles ajoutées en J3 (Agirc-Arrco, minimum contributif, ASPA) demandent-elles un backend natif de plus ? Les critères sont ceux de J1 ([mesures-catala-J1.md](mesures-catala-J1.md), § 8), inchangés.

## 1. Conditions

- Machine, système et options de J1 (§ 9) ; relevé dans `mesures-catala-J3/environnement.txt`. Sur secteur, schéma Windows « Utilisation normale », mode non déclaré.
- Code : `0702937` et la tâche 11, pas encore commitée au moment de la mesure. La tâche 11 ne touche que `compare` : la simulation mesurée est celle de `0702937`.
- Scénario `reference`, 28 200 foyers (100 289 personnes à T0, 140 629 en 2071), 2020-2070, audit désactivé.
- Commande : `scripts/bench-catala.sh j3`. Le profil `perf` a été pris juste après, avec les mêmes commandes ; le script les enchaîne désormais.
- **Non rejoué** : les autres étapes de la campagne de J1, comme en J2.

## 2. Simulation complète

| | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) | Catala, 1 thread (3 rép.) |
| :- | -: | -: | -: |
| simulation, médiane | **13,91 s** (13,87 à 14,10) | 13,13 s (12,98 à 13,34) | 49,74 s (49,73 à 50,05) |
| dont législation | 6,90 s (49,6 %) | 6,65 s (50,6 %) | 42,64 s (85,7 %) |
| rejeu des droits à T0 | 5,82 s | 6,12 s | 8,33 s |

**Garde-fou de 15 s respecté**, avec 0,9 s de marge sur la répétition la plus lente. Fin de J2 : 10,72 s.

`HasardCale`, mesuré à part (natif, 1 thread, 3 rép.) : **16,43 s** (16,38 à 16,50). Il liquide deux fois plus de lignes à l'étape f (1,73 million contre 0,84). Le garde-fou ne porte que sur `TauxPlein`.

Par famille, natif à 1 thread, étapes e et f :

| Famille | servie par | temps (s) | lignes | µs par ligne |
| :- | :- | -: | -: | -: |
| **acquisition Agirc-Arrco** | Catala | **2,24** | 1 312 434 | 1,71 |
| réversion | Catala | 1,75 | 270 858 | 6,45 |
| acquisition | Catala | 0,87 | 3 081 485 | 0,28 |
| liquidation | natif | 0,81 | 934 384 | 0,87 |
| service | Catala | 0,74 | 2 250 187 | 0,33 |
| enfants | Catala | 0,18 | 1 294 792 | 0,14 |
| ASPA | tri natif, puis Catala | 0,12 | 978 036 | 0,12 |
| minimum contributif | Catala | 0,11 | 46 635 | 2,35 |
| réversion Agirc-Arrco | Catala | 0,05 | 18 606 | 2,51 |
| liquidation Agirc-Arrco | Catala | 0,04 | 48 723 | 0,87 |
| service Agirc-Arrco | natif | 0,01 | 1 152 183 | 0,01 |

Avec Catala seul, le service Agirc-Arrco coûterait 1,35 s et l'ASPA 1,71 s. Ces deux raccourcis natifs, décidés aux tâches 6 et 10, font tenir la simulation sous le garde-fou.

## 3. Confrontation aux critères

| Critère | Mesure | Lecture |
| :- | :- | :- |
| A. Part dans la simulation | p₁ = 49,6 % (min 49,5 %) ; si tout devenait natif, G = 1,93 | zone grise : leviers moins coûteux d'abord |
| B. `ValeurOption` (J5) | le module liquide des droits propres, déjà en natif | inchangé, à remesurer à J5 |
| C. Parallélisme | p₆ = 50,6 % (min 50,1 %), alors que p₁ < 50 % | le remède est le parallélisme par processus, déjà retenu en J1 (§ 19), pas un backend natif |
| D. Adaptateur | 1,6 à 17,3 % du temps de chaque famille ; 19,7 % au plus en borne haute (`perf.txt`, rejeu compris) | Catala dans la boucle (< 1/3) |

Famille par famille, le gain total que donnerait un backend natif, au mieux :

| Famille | part de la simulation | G (s = 37) |
| :- | -: | -: |
| acquisition Agirc-Arrco | 16,0 à 16,1 % | 1,19 |
| réversion (J2, rappel) | 12,5 à 12,6 % | 1,14 |
| ASPA | 0,8 à 0,9 % | 1,01 |
| minimum contributif | 0,8 % | 1,01 |
| réversion Agirc-Arrco | 0,3 à 0,4 % | 1,00 |
| liquidation Agirc-Arrco | 0,3 % | 1,00 |

**Décision : pas de nouveau backend natif.** Il faudrait p₁ ≥ 50 % et G ≥ 2 ; aucune des deux conditions n'est remplie. **Mais les deux seuils sont maintenant proches** (49,6 % et 1,93) : le prochain régime peut les franchir.

## 4. Leviers

- **Réversions multiples sans calcul inutile** (retenu, avant la tâche 10) : 0,3 à 0,4 s, sorties identiques. Détail dans [plan-J3.md](plan-J3.md), tâche 12.
- **Acquisition Agirc-Arrco** (à essayer en premier au J4, non fait) : 66 % de son temps est dans GMP. La règle fait trois arrondis décimaux par ligne. L'un d'eux, la valeur d'achat multipliée par le levier de réforme, ne dépend que de l'année : il pourrait être calculé une fois par lot. Gain non mesuré.

## 5. Réexamen

Les conditions du § 19 de J1 restent valables. À surveiller au J4 :

- la marge de 0,9 s sous le garde-fou, avant d'ajouter le régime de la fonction publique ;
- la durée du rejeu (5,8 s, contre 2,6 s à la fin de J2), hors garde-fou, dont la moitié vient de l'acquisition Agirc-Arrco (2,95 s).
