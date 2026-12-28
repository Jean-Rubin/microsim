# Coût de la législation à la fin du J4 bis

Suite de [mesures-catala-J4.md](mesures-catala-J4.md). Question : les règles ajoutées en J4 bis (carrières longues, cumul emploi-retraite, seconde pension, retraite progressive) demandent-elles un backend natif de plus ? Deux familles sont encore en Catala seul, même avec le backend natif : `nouvelle_pension_rg` et `fraction_progressive`. Les critères sont ceux de J1 ([mesures-catala-J1.md](mesures-catala-J1.md), § 8), inchangés.

## 1. Conditions

- Machine, système et options de J1 (§ 9) ; relevé dans `mesures-catala-J4bis/environnement.txt`. Sur secteur, schéma Windows « Utilisation normale », mode non déclaré : comme en J3 et J4.
- Code : `dfb412d`, sans modification locale au lancement. Le modèle n'a pas changé depuis la tâche 11.
- Scénario `reference`, 28 200 foyers (100 289 personnes à T0, 140 629 en 2071), 2020-2070, audit désactivé.
- Commande : `scripts/bench-catala.sh j4bis`, le 28 décembre 2026, un banc après l'autre. Aucune autre simulation ni compilation ne tournait ; la session ne faisait que lire et modifier des textes.
- **Nouveau** : les anciennes règles du cumul (`cumul_anciennes_regles.toml`) sont mesurées dans la même campagne.
- **Non rejoué** : les autres étapes de la campagne de J1, comme en J2, J3 et J4, et la réforme du traitement de référence.

## 2. Simulation complète

| | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) | Catala, 1 thread (3 rép.) |
| :- | -: | -: | -: |
| simulation, médiane | **16,29 s** (16,14 à 16,44) | 14,70 s (14,70 à 15,13) | 89,06 s (88,90 à 90,25) |
| dont législation | 5,45 s (33,4 %) | 4,50 s (30,4 %) | 77,61 s (87,0 %) |
| rejeu des droits à T0 | 4,31 s | 4,34 s | 19,60 s |

**Garde-fou de 20 s respecté**, avec 3,6 s de marge sur la répétition la plus lente. Fin de J4 : 12,79 s. J4 bis coûte donc 3,5 s, dont 1,5 s de législation.

Mesurés à part, natif, 1 thread, 3 répétitions ; le garde-fou ne porte que sur `TauxPlein` et le droit en vigueur :

- **`HasardCale`** : **20,78 s** (20,58 à 20,85), dont 7,26 s de législation (35,0 %). C'était 15,96 s à la fin de J4. Au-dessus de 20 s, mais hors du garde-fou.
- **Anciennes règles du cumul** : 16,75 s (16,73 à 16,82), dont 5,47 s de législation. Plus de secondes pensions (11 345 lignes contre 9 755) et de réversions.

Par famille, natif à 1 thread, étapes e et f. « Catala » : la même famille avec Catala seul.

| Famille | servie par | temps (s) | lignes | µs par ligne | Catala (s) |
| :- | :- | -: | -: | -: | -: |
| **réversion du régime général** | Catala | **1,98** | 295 676 | 6,70 | — |
| liquidation (carrières longues et progressive comprises) | natif | 1,54 | 2 427 457 | 0,63 | 57,51 |
| acquisition | Catala | 0,81 | 2 877 607 | 0,28 | — |
| coordination | Catala | 0,21 | 1 757 026 | 0,12 | — |
| enfants | Catala | 0,19 | 1 221 378 | 0,15 | — |
| minimum contributif | Catala | 0,15 | 48 058 | 3,03 | — |
| pension publique, minimum garanti compris | natif | 0,14 | 524 978 | 0,27 | 8,94 |
| ASPA | tri natif, puis Catala | 0,11 | 978 036 | 0,12 | 1,80 |
| **seconde pension (J4 bis)** | Catala | **0,054** | 9 755 | 5,54 | — |
| RAFP : points, liquidation, service | natif, sauf la liquidation | 0,05 | 1 149 175 | 0,05 | 0,84 |
| réversion Agirc-Arrco | Catala | 0,05 | 20 390 | 2,61 | — |
| liquidation Agirc-Arrco | Catala | 0,04 | 51 109 | 0,87 | — |
| service des pensions de base | natif | 0,03 | 3 774 100 | 0,01 | 1,25 |
| réversions publique et RAFP | Catala | 0,03 | 28 840 | 1,08 | — |
| acquisition Agirc-Arrco | natif | 0,02 | 1 334 837 | 0,01 | 1,88 |
| service Agirc-Arrco | natif | 0,01 | 1 294 100 | 0,01 | 1,54 |
| trimestres de services publics | Catala | 0,01 | 21 170 | 0,36 | — |
| cumul (J4 bis) | natif | 0,007 | 47 243 | 0,16 | 0,28 |
| **fraction de retraite progressive (J4 bis)** | Catala | **0,005** | 7 946 | 0,60 | — |
| début d'activité (J4 bis) | natif | 0,001 | 42 599 | 0,02 | 0,09 |

Le poste qui a grossi est la liquidation du régime général : 2,43 millions de lignes contre 1,62 à la fin de J4, et 0,63 µs par ligne contre 0,34. Explication probable, non mesurée à part : les carrières longues et la retraite progressive font essayer plus de dates, et chaque ligne calcule en plus la durée cotisée.

## 3. Confrontation aux critères

| Critère | Mesure | Lecture |
| :- | :- | :- |
| A. Part dans la simulation | p₁ = 33,4 % (min 33,3 %) ; si tout devenait natif, G = 1,48 | zone grise, loin des seuils (50 % et 2) |
| B. `ValeurOption` (J5) | le module liquide des droits propres : régime général et fonction publique sont en natif, carrières longues comprises | inchangé, à remesurer à J5 |
| C. Parallélisme | p₆ = 30,4 % (min 30,0 %) | proche de p₁ : rien à faire |
| D. Adaptateur | 5,5 % du temps législatif passé dans Catala ; 0 à 23,8 % par famille, 28,6 % au plus en borne haute (`perf.txt`, rejeu compris ; familles de moins de 15 échantillons écartées) | Catala dans la boucle (< 1/3) |

Le maximum du critère D est celui du rétablissement au régime général, sur 21 échantillons : l'ordre de grandeur seul compte. Seconde pension : 8,2 %, 14,8 % en borne haute, sur 61 échantillons. Fraction progressive : 8 échantillons, trop peu pour conclure.

Famille par famille, le gain total que donnerait un double natif, au mieux :

| Famille encore en Catala | part de la simulation | G (s = 37) |
| :- | -: | -: |
| réversion du régime général | 12,1 à 12,3 % | 1,14 |
| acquisition | 5,0 % | 1,05 |
| coordination | 1,3 % | 1,01 |
| enfants | 1,1 à 1,2 % | 1,01 |
| minimum contributif | 0,9 % | 1,01 |
| **seconde pension (J4 bis)** | 0,3 % | 1,00 |
| réversion et liquidation Agirc-Arrco | 0,3 % chacune | 1,00 |
| réversions publique et RAFP | 0,2 % | 1,00 |
| trimestres de services publics | moins de 0,1 % | 1,00 |
| **fraction de retraite progressive (J4 bis)** | moins de 0,1 % | 1,00 |

**Décision : pas de nouveau backend natif.** Rien n'est à faire pour `nouvelle_pension_rg` ni pour `fraction_progressive` : à elles deux, 0,06 s sur 16,3. Les doubles déjà écrits pendant le jalon (cumul, carrières longues et conditions de la retraite progressive dans les deux liquidations, début d'activité) suffisent. La règle du natif ne change pas : il suit Catala, dans le même commit.

## 4. Où va le reste du temps

Le moteur prend 67 % de la simulation, comme à la fin de J4 (69 %). Le profil l'attribue pour 28 % à la préparation des lots et du bilan, pour 49 % au reste, rejeu compris. La préparation des lots a grossi avec les départs essayés (21 % à la fin de J4). La prochaine économie reste là, plus dans un double natif.

## 5. Réexamen

Les conditions du § 19 de J1 restent valables. À surveiller à J5 :

- **`HasardCale` dépasse 20 s** : c'est le module à caler. Le garde-fou ne le couvre pas ; à trancher au plan de J5 ;
- **`ValeurOption`** : 4,5 s séparent `HasardCale` de `TauxPlein`, pour 1,67 million de liquidations du régime général et 0,70 million de liquidations publiques en plus. L'objectif de 30 s, `ValeurOption` comprise, garde 13,7 s de marge.
