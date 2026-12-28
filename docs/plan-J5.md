# Plan du jalon J5 : passé reconstitué, population calée, calibration

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. **J5 commence après la clôture de J4 bis**, dont le plan reste à écrire. Dernier jalon planifié avant celui-ci : [plan-J4.md](plan-J4.md).

Une tâche n'est close que si quatre conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe, puis la CI, sur la pull request en brouillon du jalon ;
3. si elle change les sorties, la référence de non-régression est régénérée et le message de commit explique l'écart ;
4. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

**Critère de fin du jalon** : moments de calage dans la tolérance fixée à la tâche 1 ; moments de validation publiés, échecs compris ; contrefactuels du dépôt rejoués avec des bandes d'incertitude décomposées ; CI verte.

**Règles de travail** (28 décembre 2026, tirées de J4 bis) :

1. **Pull request en brouillon dès la première tâche** ; chaque tâche close y est poussée et sa CI lue avant de commencer la suivante. La CI compile avec GCC 14 et la libstdc++ 14, plus stricts que le GCC 13 local : en J4 bis, une erreur de la tâche 2 n'a été vue qu'à la fin.
2. **Lectures juridiques validées avant le code.** Un texte ambigu dont l'enjeu est fort (ordre de grandeur : 1 % d'une masse de pensions) est soumis à l'utilisateur avec les lectures possibles et leur effet estimé. En attendant sa réponse, la règle en place est gardée et l'écart inscrit. En J4 bis, une lecture codée sans cet accord déplaçait de 11 % les réversions du régime général et a été défaite.
3. **Suite complète une fois par tâche**, à la clôture ; avant, tests ciblés sur ce qui change (`scripts/check-fast.sh`, puis les tests `[long]` et `[slow]` du domaine, y compris en `dev` et `tsan` pour les nouveaux). En cas d'échec, corriger et relancer d'abord les tests en cause. Les tests de `check-full.sh` durent une heure à la fin de J4 bis.

## Contexte

J1 à J4 ont construit la mécanique sur une population purement synthétique : les montants valident la chaîne, ils ne chiffrent aucune réforme. J5 doit rendre les résultats interprétables (SPEC.md § 4.3 phase 2, § 5.3 et § 8) :

- une population de 2020 qui ressemble à la France ;
- des comportements calibrés sur des moments publiés ;
- des bandes d'incertitude.

Le jalon a 16 tâches en quatre lots, avec une **clôture intermédiaire (J5-A)** après le lot A. Les règles historiques sont en effet un jalon à elles seules, et leur résultat est utile même si la suite glisse.

## Décisions prises avant de commencer (25 décembre 2026)

| Sujet | Décision | Conséquence |
| :- | :- | :- |
| Ordre | J4 bis d'abord | les carrières longues, le cumul et la retraite progressive sont dans le modèle avant le calage, qui n'est fait qu'une fois. Sans carrières longues, aucun départ au régime général avant l'âge légal ne serait possible |
| Q6, langage de la chaîne ABC | Python | environnement épinglé, avec numpy et pyarrow |
| Migrations (SPEC.md § 5.1) | module d'immigration nette | tâche 10 |
| Passé d'avant 2020 | séries réelles **et** règles historiques | lot A |
| Garde-fou de temps | **20 s** au lieu de 15 s (`TauxPlein`, 10⁵ personnes, 2020-2070, backend natif, 1 thread) | vaut aussi pour J4 bis. 7 s de marge sur les 12,8 s de la fin de J4 : pas d'optimisation tant qu'il est tenu. L'objectif de 30 s, `ValeurOption` comprise, ne change pas |

## Retours de J4 et suite donnée

| Retour | Suite |
| :- | :- |
| Versants, primes, catégories actives, unions arbitraires | tâches 7 et 8 |
| `HasardCale` arbitraire | tâche 14 |
| Carrières publiques trop courtes, 40 % des pensions publiques au minimum garanti | tâche 7 |
| Personnes sans carrière (EAD-035) | tâche 7 |
| Non-recours à l'ASPA (EAD-035) | tâche 12 |
| Patrimoine (EAD-035) | hors de J5, reste au registre |
| RAFP absente des projections du COR | retirée des comparaisons (tâches 1 et 15) |
| 69 % du temps dans le moteur ; coût de `ValeurOption` | tâches 11 et 16 |

## Constats qui structurent le plan

- **Le passé est en euros de 2020 constants** : les indices valent 1 jusqu'en 2020 (`include/microsim/macro/hypotheses.hpp`, EAD-015). Les salaires des épisodes sont déjà exprimés au niveau de 2020 : de vrais indices historiques suffisent, sans toucher aux épisodes.
- **Les générations d'avant 1958 ont les règles de 1958** (EAD-011), et le générateur ne fait partir personne avant 62 ans (`SyntheticParams::Retirement::min_age`).
- **Deux lois de carrière coexistent** : `SyntheticParams::Careers` pour le passé, `LabourParams` pour la simulation. Il y a donc une rupture à T0, et tout serait à caler deux fois.
- **Le salaire est uniforme par diplôme**, tiré à chaque embauche. L'effet individuel et la composante persistante de SPEC.md § 5.2 n'existent pas. Avec des carrières publiques trop morcelées, c'est la cause probable de la part trop élevée du minimum garanti (EAD-050).
- **L'unité à dupliquer est le foyer d'origine, pas le ménage.** Le générateur met les ex-conjoints et les enfants partis dans d'autres ménages : seul le foyer d'origine est fermé pour les unions et les filiations.
- **`TauxPlein` et `HasardCale` ne lisent aucun montant ; `ValeurOption` en lira.** Une réforme de montant changera alors des dates de départ, ce que `ReformScope` suppose impossible aujourd'hui.

## Dépendances

```
J4 bis ─> 1 ─> 2 ─> 3 ─> 4 ─> 5 ─> 6 (clôture J5-A) ─┬─> 7 ─> 8 ─> 9 ─> 10 ─┐
          │                                          └─> 11 ─> 12 ──────────┼─> 14 ─> 15 ─> 16
          └─> 13 (le moteur actuel suffit) ─────────────────────────────────┘
```

Les tâches 1 et 13 ne dépendent pas du code de J4 bis : elles peuvent commencer avant sa clôture. Seule la partie de la tâche 1 qui porte sur les carrières longues attend ses textes.

## Lot A : le passé

- [ ] **1. Sources, cibles et protocole** (`docs/sources-J5.md`, sur le modèle de [sources-J4.md](sources-J4.md))
  - **Règles historiques** : pour chaque période, article marqué « lu » ou « non lu ». Pistes : base LEGI, circulaires CNAV, barèmes de l'IPP (licence ouverte annoncée, à vérifier). Accès : voir [Documents](#documents).
  - **Cibles** :
    - Insee, projections de population de juin 2026 : hypothèses de mortalité jusqu'en 2125, scénario central, et scénario à solde migratoire nul ;
    - DREES : enquête annuelle auprès des caisses (EACR), échantillons interrégimes de retraités (EIR) et de cotisants (EIC, droits validés en cours de carrière), panorama 2026, dont les durées moyennes cotisées et validées par sexe et génération ;
    - COR, rapport de juin 2026, sans la RAFP ; DGAFP ; enquête Emploi.
  - **Protocole figé avant tout calage** : liste des moments, tolérance de chacun, et partage entre moments de calage et moments de **validation**, jamais montrés à l'ABC. Proposition : caler sur 2020-2023, valider sur 2024-2025, où la réforme de 2023 monte en charge.
  - À trancher par écrit : départ anticipé des fonctionnaires parents de trois enfants ; traitement de la surmortalité de 2020-2022.
  - *Fin* : chaque cible a une source lue, une définition calculable sur les sorties du modèle et une tolérance ; CSV chargés et testés ; aucun point à trancher restant.
- [ ] **2. Séries historiques**
  - Prix, salaire moyen, PASS et SMIC avant 2020, anciens francs et francs convertis en euros. Barèmes publiés jusqu'en 2026, projetés ensuite : aujourd'hui, les valeurs publiées de 2021 à 2026 ne servent pas à la simulation.
  - `params/hypotheses_macro.csv`, `src/macro/hypotheses.cpp`, `src/legislation/baremes_rg.cpp`.
  - Vérifier chaque endroit qui suppose un indice égal à 1 avant 2020 : euros constants des écarts appariés, déciles de carrière, barèmes de J3 et J4.
  - *Fin* : EAD-015 réduit ; SAM d'une carrière 1975-2015 recalculé à la main.
- [ ] **3. Régime général historique**
  - Champ : pensions prenant effet à compter du 1er avril 1983. Les plus anciennes reçoivent les règles de 1983 (registre) : parties à 60 ans ou plus, ces personnes ont au moins 96 ans en 2020.
  - Âge d'ouverture, durée requise et durée de proratisation, SAM de 10 à 25 années, décote et surcote, trimestres pour enfants, minimum contributif, revalorisation des salaires et des pensions.
  - Catala (`rg_parametres.catala_fr`, `rg_liquidation.catala_fr`) et natif (`native_liquidation.cpp`) dans le même commit, différentiel exact, aussi à 20 000 tirages.
  - *Fin* : un cas type par période (avant 1993, 1993-2003, 2003-2010, 2010-2023) ; EAD-011 levé pour le régime général ; pensions prenant effet à compter du 1er septembre 2023 inchangées à carrière égale.
- [ ] **4. Fonction publique historique**
  - Avant 2004 : 37,5 années, 2 % par année, pas de décote. Montée en charge des réformes de 2003, 2010 et 2014 ; ancien minimum garanti ; 15 ans de services actifs avant le passage à 17 ; valeurs réelles du point RAFP depuis 2005.
  - *Fin* : un cas type par période, sédentaire et actif ; EAD-011 levé ; `native_liquidation_fp.cpp` et `native_rafp.cpp` à jour, différentiel exact.
- [ ] **5. Complémentaires historiques**
  - Points Arrco et Agirc distincts avant 2019, taux et salaires de référence, conversion, coefficient de solidarité des pensions liquidées de 2019 à 2023.
  - Le modèle ignore le statut de cadre : règle d'imputation à choisir et à inscrire.
  - Les réversions ouvertes avant 2014 gardent leur traitement actuel (EAD-028).
  - *Fin* : cas types de carrières à cheval sur 2019 ; `native_agirc_arrco.cpp` à jour, différentiel exact ; EAD-001 réduit.
- [ ] **6. Départs passés et rejeu**
  - Le générateur tire les départs passés par génération, sexe et catégorie. L'âge plancher est demandé à la législation (`legislation/ouverture.hpp`), pas recopié.
  - `ValidationBounds` et les invariants d'âge au départ suivent.
  - *Fin* : aucun refus du rejeu à 10⁵ personnes sur 4 graines ; audit par recalcul sans écart ; golden régénéré, écart décomposé (séries, règles, dates) ; temps de rejeu mesuré.
  - **Clôture intermédiaire J5-A** : registre relu, temps `release` relevé, CI verte.

## Lot B : la population

- [ ] **7. Carrières et salaires réalistes**
  - **Une seule loi** : le générateur produit le passé avec les risques de `LabourParams` ; `SyntheticParams::Careers` disparaît.
  - **Salaire** : effet individuel permanent (nouvelle colonne de `Persons`), composante persistante d'un emploi à l'autre, profil par âge. Le profil est appliqué par `bilan` (`src/engine/bilan.cpp`), sans épisode de plus ; EAD-042 est à revoir.
  - **Emploi public** : mobilité faible avec le privé, parts des versants et des catégories actives calées, primes dispersées (EAD-036, EAD-037, EAD-046).
  - Diplôme par génération et sexe ; quelques personnes sans carrière.
  - *Fin* : pas de rupture des taux d'emploi à T0 ; part des pensions publiques au minimum garanti et part des rentes RAFP comparées aux valeurs publiées.
- [ ] **8. Démographie Insee**
  - Quotients de mortalité par âge à la place de la loi de Gompertz, mortalité différentielle par diplôme, fécondité, unions.
  - Cibles annuelles 2020-2070 par `alignment.source = "file"`, déjà pris en charge.
  - *Fin* : θ médian proche de 1 ; aucune cellule plafonnée hors des âges extrêmes ; espérance de vie comparée à l'Insee.
- [ ] **9. Calage et entiérisation**
  - **Ordre** : générer, rejouer le passé, **caler, dupliquer**, puis ASPA et départs de T0. Les cibles peuvent ainsi porter sur les durées et les pensions, et les copies divergent dès 2020. `src/population/replay.cpp` se scinde en deux.
  - **Poids** par foyer d'origine : calage sur marges, à rapports de poids bornés, en C++, en série, déterministe.
  - **Entiérisation** : arrondi aléatoire systématique, qui préserve l'espérance avec moins de variance que des tirages indépendants, sur un nouveau flux Philox. Chaque copie reçoit ses identifiants dans toutes les tables, droits et pensions compris.
  - Nouvelle section `[calage]`, désactivée par défaut : elle ne change ni `base.toml`, ni le golden. Nouveau `scenarios/base-calee.toml`.
  - *Fin* : marges tenues à leur tolérance ; tous les invariants et l'audit verts après duplication ; résultats identiques entre 1 et N threads ; dispersion des poids et nombre de copies publiés.
- [ ] **10. Immigration nette**
  - Module dans sa propre étape, après les naissances (skill `new-module`, flux dédié). Entrées annuelles par âge et sexe selon l'Insee. La carrière commence à l'arrivée : `Transitions` sait déjà ouvrir l'historique d'une personne qui n'en a pas.
  - Le module ne lit rien que la législation puisse changer : les arrivants sont identiques dans la référence et dans une réforme.
  - Au registre : émigration non simulée (seul le solde l'est), carrière étrangère ignorée, condition de résidence de l'ASPA.
  - `compare` : les arrivants entrent dans le champ.
  - *Fin* : population par âge comparée à l'Insee en 2030, 2050 et 2070.

## Lot C : les comportements

- [ ] **11. Module `ValeurOption`**
  - Troisième variante de `DepartureSlot` (`include/microsim/engine/departure.hpp`). Chaque année, la personne compare la valeur d'un départ à chaque date candidate : salaires jusqu'au départ, puis pension pondérée par la préférence pour le loisir, le tout actualisé et pondéré par la survie. Elle part si la meilleure date tombe dans l'année.
  - **Aléa** : un seul tirage par personne, permanent, sa préférence pour le loisir. Les nombres aléatoires communs restent intacts.
  - **Candidats** : les mois de l'année qui vient, puis un par an jusqu'à 70 ans. Pension de tous les régimes, sans réversion ni ASPA (registre).
  - **Anticipation** : le droit de référence est supposé connu d'avance (registre). Une réforme de scénario n'est connue qu'à partir d'une **date d'annonce**, nouveau levier : sans elle, une réforme de 2028 changerait des départs dès 2020.
  - *Fin* : comparaison exacte à un balayage naïf ; cas limites à la main (loisir sans valeur : départ le plus tardif) ; simulation en 30 s au plus à 10⁵ personnes (SPEC.md § 8.3). Critères de J1 réappliqués ; double natif de la liquidation Agirc-Arrco s'ils sont franchis.
- [ ] **12. Contrefactuels quand les montants changent les départs**
  - `ReformScope` (`include/microsim/output/paired.hpp`) : sous `ValeurOption`, est concernée toute personne qui n'est pas partie à la date d'annonce. Liens par la réversion et par l'ASPA revus, `divergence_kind` aussi.
  - Non-recours à l'ASPA : imputation par personne, flux dédié, taux publié.
  - *Fin* : écart nul hors concernés et liés, pour les quatre réformes du dépôt et les trois modules de départ ; résultats inchangés pour `TauxPlein` et `HasardCale` à non-recours nul.

## Lot D : calibration et projections

- [ ] **13. Chaîne ABC** (`calibration/`, Python)
  - Versions épinglées avec empreintes, tests en CI. La chaîne lance `microsim run` par processus avec des `--set`, lit les fichiers Parquet et calcule les moments. Elle reste séparée du moteur (SPEC.md § 8.2).
  - ABC séquentiel, puis ajustement par régression. Graine différente à chaque tirage. Un terme d'erreur de modèle évite des bandes trop étroites.
  - *Fin* : loi a posteriori exacte retrouvée sur un modèle jouet ; sur des données simulées par microsim, vrais paramètres couverts au taux nominal ; reprise après interruption ; coût d'un tirage mesuré, budget de calcul fixé à partir de cette mesure.
- [ ] **14. Calibration**
  - Douze paramètres au plus : `HasardCale`, `ValeurOption`, sorties d'emploi des seniors. Tout le reste vient directement des sources. Une calibration par module de départ.
  - Lois a priori de `ValeurOption` tirées de la littérature. Point de départ : le calibrage du modèle de Stock et Wise publié par Bachelet, Beffy et Blanchet (*Économie et Statistique* n° 441-442, 2011). Préférence pour l'inactivité à 60 ans de médiane 1,5 (hommes) et 1,8 (femmes), en hausse de 1 % par an ; dépréciation du futur de médiane 20 % ; substituabilité de 0,5. Ce sont des valeurs **calibrées, pas estimées** : les lois a priori restent larges. Les estimations de Mahieu et Blanchet les compléteraient ([Documents](#documents)).
  - *Fin* : moments de calage dans leur tolérance ; moments de validation publiés, échecs compris ; tirages a posteriori versionnés, avec les empreintes du code et des cibles.
- [ ] **15. Projections avec incertitude**
  - K tirages a posteriori × R réplications, avec `run` et `compare`, dont les `--set` s'appliquent déjà aux deux scénarios.
  - Variance décomposée : incertitude des paramètres d'un côté, Monte Carlo de l'autre.
  - *Fin* : les quatre contrefactuels du dépôt (`aod_plus_1an`, `reversion_sans_plafond`, `mico_releve`, `fp_traitement_reference`) rejoués avec leurs bandes, par génération, sexe et décile ; `HasardCale` et `ValeurOption` comparés ; écarts au COR expliqués.
- [ ] **16. Mesures et clôture**
  - Étape `j5` de `scripts/bench-catala.sh`, `docs/mesures-catala-J5.md`, critères de J1 réappliqués.
  - Registre relu en entier ; SPEC.md, CLAUDE.md, [scenarios.md](scenarios.md) et `legislation/README.md` à jour ; bilan et suites pour J6.
  - *Fin* : critère du jalon vérifié point par point, `scripts/check-full.sh` et CI verts.

## Documents

Accès vérifié le 25/12/2026. « Accessible » veut dire que l'adresse répond, pas que le contenu a été lu : la lecture est l'objet de la tâche 1.

| Source | Usage | Accès |
| :- | :- | :- |
| Insee, [hypothèses de mortalité](https://www.insee.fr/fr/statistiques/fichier/8990899/hyp_mortalite.xlsx) et [autres scénarios](https://www.insee.fr/fr/statistiques/8990858) | tâches 8 et 10 | accessible |
| DREES, [données ouvertes](https://data.drees.solidarites-sante.gouv.fr/) (EACR, EIR, EIC, minimum vieillesse) et [panorama 2026](https://www.vie-publique.fr/files/rapport/pdf/305111.pdf) | tâches 7, 9, 12 et 14 | accessible |
| COR (rapport de juin 2026), base LEGI, DGAFP | tâches 1, 4 et 15 | accessible |
| [*Économie et Statistique* n° 441-442](https://www.insee.fr/fr/statistiques/fichier/1377519/ES441G.pdf) ; [COR, 25/01/2012, document n° 4](https://www.cor-retraites.fr/sites/default/files/2019-06/doc-1624.pdf) | tâches 11 et 14 | accessible |
| Circulaires et barèmes de la CNAV | tâche 3 ; carrières longues (J4 bis) | site en maintenance (503) : réessayer |
| Agirc-Arrco : taux, salaires de référence et valeurs du point avant 2019 | tâche 5 | `reglementation.agirc-arrco.fr` répond, mais ses barèmes ne commencent qu'en 2019 ; `www.agirc-arrco.fr` ne répond pas : à fournir par l'utilisateur, sauf si les barèmes de l'IPP suffisent |
| Barèmes de l'IPP | tâches 2 à 5 | la page répond, tableaux non trouvés par téléchargement automatique : à fournir par l'utilisateur (classeurs « retraites ») |
| Mahieu et Blanchet, « Estimating Models of Retirement Behavior on French Data » (NBER, c10702) | tâche 14, utile sans être bloquant | refusé (403) : à fournir par l'utilisateur |

**Fournir un document** : le déposer dans `~/microsim-documents/`, hors du dépôt, qui est public. Garder le fichier d'origine (PDF, xlsx ou csv, pas de capture d'écran), et indiquer l'adresse et la date de téléchargement. Seules les valeurs reprises et leur référence entrent dans le dépôt, jamais le document.

## Au registre des écarts

À inscrire dans le commit qui crée l'écart : règles de 1983 appliquées aux pensions plus anciennes ; statut de cadre imputé ; émigration, carrière étrangère et condition de résidence ; anticipation parfaite du droit de référence ; réversion et ASPA absentes de la valeur d'option ; non-recours imputé.

## Hors de J5

Patrimoine, santé et invalidité, émigration individuelle, contractuels et Ircantec, indépendants, règles de réversion d'avant 2014, bouclage macroéconomique, interface web (J6).

## Risques

| Risque | Parade |
| :- | :- |
| Lot A trop long (textes anciens, trois régimes) | clôture J5-A ; un cas type par période, le reste au registre |
| Cible introuvable ou mal définie | tranché à la tâche 1. Les durées validées par génération existent (panorama 2026, source EIR 2020), mais seul le graphique a été trouvé : ses données restent à localiser |
| Surajustement | moments de validation figés d'avance ; douze paramètres au plus |
| Poids de calage extrêmes | générateur amélioré d'abord (tâche 7) ; rapports de poids bornés |
| Écart de golden illisible | tâches 2 à 6 : un commit par cause ; calage désactivé par défaut |
| Catala et natif divergents | même commit, différentiel exact |
| Temps et mémoire (7,6 Go de RAM) | ABC à 10⁴ personnes et horizon court ; une session par tâche, `-j4` |
| Garde-fou de 20 s (`TauxPlein`), que J4 bis entamera déjà | temps relevé à chaque tâche, sans optimiser tant qu'il est tenu ; la prochaine économie est dans le moteur ([mesures-catala-J4.md](mesures-catala-J4.md), § 4) |

## Vérification

À chaque tâche :

1. `scripts/check-fast.sh`, puis les tests `[long]` et `[slow]` du domaine touché ;
2. `./build/dev/tests/microsim_tests "[golden]"`, avec `scripts/regen-golden.sh` seulement si la tâche change les sorties ;
3. tests Clerk (`legislation/README.md`) et cas types C++ (skill `cas-type`) ; tests de `calibration/` à partir de la tâche 13 ;
4. un défaut volontaire par règle nouvelle, pour prouver que le test le détecte ;
5. `scripts/check-full.sh`, une fois, à la clôture ; puis push sur la pull request en brouillon et lecture de la CI.

De bout en bout à la tâche 15 : population calée, référence et réforme avec audit par recalcul sans écart, `compare` sur les tirages a posteriori, puis lecture de deux trajectoires de polypensionnés, l'un parti avant 2020 et l'autre après.
