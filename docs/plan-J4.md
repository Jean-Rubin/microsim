# Plan du jalon J4 : fonction publique et polypensionnés

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. Jalon précédent : [plan-J3.md](plan-J3.md), clos.

Une tâche n'est close que si quatre conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe, puis la CI ;
3. si elle change les sorties, la référence de non-régression est régénérée et le message de commit explique l'écart ;
4. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

**Critère de fin du jalon** : cas types polypensionnés (public + privé, sédentaire et actif) en Catala et en C++ ; EAD-012 levé et EAD-016 réduit aux contractuels ; contrefactuel apparié sur le traitement de référence ; garde-fou de 15 s tenu.

## Contexte

J3 est clos (`b6ca8b2`). Son bilan laisse à J4 (SPEC.md § 13) le SRE, la CNRACL, les catégories actives et les polypensionnés, avec deux avertissements :

- **Performance** : 13,91 s de simulation pour un garde-fou de 15 s, et un backend natif au bord de ses seuils (p₁ = 49,6 % pour 50 %, G = 1,93 pour 2). À traiter avant d'ajouter un régime.
- **Écarts au droit** : l'emploi public est validé au régime général (EAD-016) et la durée tous régimes se réduit à la durée RG (EAD-012). Les deux faussent le taux plein.

J4 change presque toutes les sorties. Dans la population de la référence figée (255 personnes), 27 % des jours d'emploi sont publics, et 25 des 35 départs depuis 2020 sont ceux de polypensionnés (au moins 2 ans de services publics, plus du privé). L'échantillon est petit et synthétique.

**Résultat attendu** : chaque personne reçoit les pensions des régimes où elle a cotisé, chacune à sa date ; des cas types polypensionnés calculés à la main le prouvent ; un contrefactuel apparié sur le traitement de référence clôt le jalon.

## Décisions prises avant de commencer

- **Une date d'effet par régime.** Départ à l'ouverture du droit public ; RG et Agirc-Arrco prennent effet plus tard, au taux plein. La retraite reste un état absorbant.
- **RAFP incluse**, car sa montée en charge a lieu pendant la projection.
- **Contrefactuel** : pension publique calculée sur la moyenne des 25 meilleures années au lieu des six derniers mois. Dates de départ inchangées.
- **Lecture de « ouverture du droit public »** : sous `TauxPlein`, c'est la première date où la pension publique est due **sans décote**, comme pour le RG aujourd'hui. Un actif à durée incomplète attend donc au plus son âge d'annulation (62 ans). Sous `HasardCale`, le départ peut avoir lieu avec décote dès l'âge d'ouverture.
- **Régimes** : `Regime::Sre`, `Regime::Cnracl` et `Regime::Rafp`. SRE et CNRACL partagent les mêmes règles. Le versant est imputé une fois par personne, par un flux Philox dédié (valeur 10), sans mobilité entre versants.
- **Catégorie active** : portée par les épisodes existants (`EmploymentFpActive`). Droit ouvert à 17 ans de services actifs. Les super-actifs sont hors champ.
- **Traitement et primes** : le salaire du modèle est un brut total. Une part de primes paramétrée, déterministe, donne le traitement indiciaire et l'assiette de la RAFP.
- **Moins de 2 ans de services** : rétablissement au RG, sur le **traitement seul** et non sur le salaire total comme aujourd'hui (corrigé par la tâche 2 : D. 173-16 CSS). L'Ircantec reste hors champ.
- **Backend** : Catala seul pour les nouvelles familles ; natif selon les critères de J1. Un double natif existant change dans le même commit que sa source Catala.

## Retours de J3 et suite donnée

| Retour | Suite |
| :- | :- |
| 0,9 s de marge sous le garde-fou | tâche 1, puis mesure à chaque tâche |
| Seuils du backend natif presque atteints | critères réappliqués à la tâche 12 |
| EAD-012, durée tous régimes | tâches 5 (règle) et 6 (bascule), à lever |
| EAD-016, emploi public au RG | tâches 3 (services) et 6 (bascule), à réduire |
| EAD-033, durée du minimum contributif | tâche 8 |
| EAD-024, EAD-028, EAD-035, ressources | tâches 9 et 10 |
| Paramètres arbitraires, non-recours, patrimoine | J5 |
| Cumul, retraite progressive, carrières longues | J4 bis |

## Ce que J3 impose

- **Des filtres traitent « pas RG » comme « Agirc-Arrco »** et seront faux sans erreur dès la première pension publique : `src/output/tables.cpp:168`, `src/output/paired.cpp:408`, et des cas voisins dans `module_rg.cpp`, `validate.cpp`, `audit.cpp`, `coverage.cpp`. À corriger avant toute nouvelle pension (tâche 3).
- **L'invariant « épisode Retirement ⇔ pension RG à la même date »** (`src/core/validate.cpp`, vers 1145-1180) devient faux (tâche 4).
- **`liquider_droits_propres`** (`src/legislation/droits_propres.cpp`) enchaîne RG, Agirc-Arrco et minimum avec un seul `effet`. Module, audit et réversion la partagent : elle reste le point unique, avec une date par régime.
- **`Essais::essayer`** (`src/engine/departure.cpp`) n'essaie que le RG. Les propriétés démontrées pour `TauxPlein` et `HasardCale` sont à redémontrer.
- **`End` n'est plus définitif** : la réversion publique se rétablit quand la nouvelle union cesse.

## Ordre des calculs dans l'année

1. acquisition : RG, Agirc-Arrco, services publics, points RAFP ;
2. pension publique, puis minimum garanti ;
3. RG, avec la durée tous régimes ;
4. Agirc-Arrco, puis RAFP ;
5. minimum contributif : son plafond lit toutes les pensions propres ;
6. réversions publique et RAFP, puis RG (ressources), puis Agirc-Arrco ;
7. service au 1er janvier suivant ; ASPA dans sa propre étape.

La tâche 2 a confirmé cet ordre dans les textes, points 5 et 6 compris ([sources-J4.md](sources-J4.md), § 6).

## Dépendances

```
1 (performance) ─┐
                 ├─> 3 (filtres, services) ─> 4 (dates) ─> 5 (durée) ─> 6 (pension) ─┐
2 (textes) ──────┘                                                                   │
        ┌────────────────────────────────────────────────────────────────────────────┘
        ├─> 7 (RAFP) ─> 8 (minima) ─┐
        └─> 9 (réversion publique) ─┴─> 10 (ressources, sorties) ─> 11 (contrefactuel) ─> 12
```

Les tâches 1 et 2 sont indépendantes. 7, 8 et 9 modifient `module_rg.cpp` : l'une après l'autre.

**Liste de contrôle d'une nouvelle table ou colonne** (tâches 3, 4, 6 à 9) : schéma ; `validate` et son mutateur ; rejeu ; audit ; `tests/support/person_trajectory.hpp` ; panel et [scenarios.md](scenarios.md) ; référence figée, ou colonne écartée nommément dans `tests/support/golden.cpp`.

## Tâches

- [x] **1. Marge de performance**
  - Acquisition Agirc-Arrco (2,24 s, dont 66 % dans GMP) : la valeur d'achat multipliée par le levier de réforme est arrondie à chaque ligne alors qu'elle ne dépend que de l'année. La calculer une fois par lot (`legislation/agirc_arrco/aa_acquisition.catala_fr`, `points_row` dans `src/legislation/catala_agirc_arrco.cpp`).
  - Si la simulation reste au-dessus de 13 s : double natif de cette acquisition, avec test différentiel exact sur le modèle de `tests/legislation/test_native_backend.cpp`.
  - Ajouter l'étape `j4` à `scripts/bench-catala.sh`.
  - *Fin* : simulation ≤ 13 s sur un thread, golden identique à l'octet près.
  - *Notes* :
    - **Résultat : 11,99 s** (11,94 à 12,06), contre 14,08 s avant la tâche, soit 3 s sous le garde-fou. Natif, 1 thread, `TauxPlein`, 28 200 foyers (100 289 personnes à T0), 2020-2070, 5 répétitions, même protocole que [mesures-catala-J3.md](mesures-catala-J3.md) :

      | | avant | levier 1 : valeur d'achat par lot | levier 2 : double natif |
      | :- | -: | -: | -: |
      | simulation, médiane | 14,08 s | 13,73 s | **11,99 s** |
      | dont acquisition Agirc-Arrco | 2,25 s | 1,79 s | 0,01 s |
      | part de la législation (p₁) | 49,3 % | 47,4 % | 39,3 % |
      | rejeu des droits à T0 | 5,83 s | 5,21 s | 2,89 s |

      À part, après la tâche : 11,1 s à 6 threads, 14,5 s pour `HasardCale`, 49,9 s avec Catala seul (une répétition).
    - **Levier 1** : nouveau champ d'application `ValeurAchatAppliquee`, sur le modèle de `ValeurServiceAppliquee`. `AcquisitionPoints` reçoit la valeur, levier de réforme compris ; `coefficient_valeur_achat` n'est plus un de ses `contexte`. Insuffisant seul : le double natif prévu par le plan a donc été écrit.
    - **Levier 2** : `NativeBackend::acquisition_agirc_arrco` (`native_agirc_arrco.cpp`), en entiers de 64 bits. La valeur d'achat reste demandée à Catala, une fois par lot. Un lot dont une ligne sort du domaine (montant négatif, un jour de trop, taux négatif ou de plus de 1 000 %) va à Catala en entier.
    - **Sorties identiques** : golden inchangé ; à 10⁵ personnes, les 28 fichiers Parquet (référence, et réforme des taux et de la valeur d'achat en 2028) sont identiques octet pour octet avant et après, en natif et avec Catala.
    - **Tests** : différentiel sur entrées et leviers aléatoires (`test_agirc_arrco.cpp`), exact aussi à 20 000 tirages ; simulation complète sous une réforme de l'acquisition (`test_native_backend.cpp`) ; cas d'arrondi et d'échec passés dans les deux backends.
    - **Défauts volontaires**, tous détectés : dans le natif, égalité arrondie vers le bas, limite du chômage à 5 plafonds, levier actif avant sa date, année bissextile ignorée, jour de trop accepté, taux de 17,001 % ; dans l'adaptateur Catala, levier de la valeur d'achat actif avant sa date, ou oublié. Le premier et le cinquième échappaient d'abord au tirage aléatoire (seuls les cas types les voyaient) : tirage renforcé.
    - **Étape `j4`** de `scripts/bench-catala.sh` : mêmes mesures que `j3`, essayée à 10³ personnes. La campagne reste à faire à la tâche 12.
    - **Vérification** : dev 307/307, tsan 266/266, release 309/309, Catala 82/82 dans les deux modes ; clang 19 (`release`) : compilation, et tests de l'Agirc-Arrco et du backend natif. CI : non lancée.

- [x] **2. Textes et barèmes** ([sources-J4.md](sources-J4.md), sur le modèle de [sources-J3.md](sources-J3.md))
  - Lire dans LEGI : CPCMR L. 5, L. 12, L. 12 bis, L. 12 ter, L. 13 à L. 18, L. 25 bis, L. 38 et suivants ; décret CNRACL n° 2003-1306 ; RAFP, décret n° 2004-569 ; CSS R. 173-15, R. 173-4-3, L. 173-2, R. 353-1, D. 173-1 et suivants ; décrets n° 2026-344 et 2026-345.
  - Barèmes sourcés en CSV : âge d'ouverture et durée des sédentaires et des actifs (avant et après la suspension de la LFSS 2026), minimum garanti, points RAFP depuis 2005, coefficients d'âge et de conversion en capital, point d'indice, parts de primes et parts des versants. Pour chacun, la règle de projection (EAD-015).
  - **Points à trancher par écrit** :
    - enfants nés dès 2004 : combien de trimestres de majoration s'ajoutent au trimestre de bonification ;
    - régime qui attribue les trimestres pour enfant ;
    - SAM d'un polypensionné public + RG : 25 ans non proratisés, à confirmer ;
    - réversion publique et RAFP dans les ressources de la réversion RG et de l'ASPA ;
    - âge de la surcote d'un actif ;
    - barèmes RAFP : Service-Public et la presse divergent (conversion à 62 ans : 27,11 ou 24,62) ; retenir la délibération de l'ERAFP ;
    - **article 72 du PLF 2027** : ouverture anticipée de la RAFP au 1/7/2027, avec décote et sur option. Vérifier s'il est promulgué. Par défaut, le modèle garde la RAFP à l'âge légal et inscrit l'option au registre.
  - Écrire à la main les cas types polypensionnés du jalon, avant tout code.
  - *Fin* : chaque règle des tâches 3 à 11 est rattachée à un article marqué « lu » ou « non lu » ; CSV chargés et testés ; aucun point à trancher restant.
  - *Notes* :
    - **Points tranchés** (motifs : [sources-J4.md](sources-J4.md), § 6) : un seul trimestre s'ajoute au trimestre de bonification ; le régime public attribue les trimestres pour enfant dès 2 ans de services, et le RG ceux que le régime public ne peut pas donner ; SAM sur 25 années, non proratisées ; toutes les pensions publiques et RAFP comptent dans les ressources, sauf la majoration pour enfants de la pension propre (réversion RG) et les capitaux RAFP ; surcote d'un actif à l'âge d'ouverture + 5 ans ; conversion RAFP à 27,11 à 62 ans ; article 72 non promulgué au 24/12/2026, RAFP à l'âge légal. Ordre des calculs confirmé.
    - **Écarts avec les décisions du plan**, reportés dans les tâches concernées : rétablissement sur le traitement seul ; enfants du régime public sans effet sur le nombre d'années du SAM ; durée requise d'un actif inférieure à celle du RG pour la même personne ; assiette RAFP toujours au plafond avec des parts de primes moyennes ; réversion RAFP le plus souvent en capital ; écrêtement du minimum garanti sans décret d'application, donc non appliqué.
    - **Barèmes** : droit dans `legislation/baremes/` (convention existante), parts des versants et des primes dans `params/fonction_publique.csv`. Chargés par `baremes_fp.hpp`, sur le lecteur de `baremes_rg.cpp` (déplacé dans `src/legislation/baremes_csv.hpp`). Aucun module ne les lit : sorties inchangées. La projection est fixée par écrit (EAD-015) ; chaque tâche code celle du barème qu'elle branche.
    - **Non établi** : arrondi des points RAFP ; minimum garanti de 2004 à 2013 (absent), et de 2013 à 2025 (calculé) ; conversion RAFP d'un conjoint de 85 ans (absente du document de l'ERAFP) ; durée des actifs nés avant 1961 ; position de la CNAV sur les enfants et la réversion RAFP (site en maintenance).
    - **Cas types** : P1 à P11, [sources-J4.md](sources-J4.md), § 9, vérifiés par un script indépendant.
    - **Vérification** : 17 défauts volontaires (lecture, arrondi, parts, une valeur changée dans chaque CSV), tous détectés ; deux échappaient d'abord aux tests, renforcés depuis. Golden identique ; dev 314/314, tsan 273/273, release 316/316, Catala 82/82 dans les deux modes ; clang 19 (`release`) : compilation et tests rapides de la législation. CI : non lancée.

- [x] **3. Filtres de régime, versant et services publics**
  - *Commit 1, sans effet* : `Regime` étendu ; chaque filtre devient un `switch` exhaustif ou un test positif. Golden inchangé.
  - *Commit 2* : versant par personne (tirage identique entre référence et réforme) ; part des primes ; table `DroitsFp`, une ligne par personne et par année (traitement, jours sédentaires, jours actifs, trimestres).
  - Les droits publics sont enregistrés mais pas encore liquidés. L'emploi public reste compté au RG jusqu'à la tâche 6 : aucun état intermédiaire ne perd de droits.
  - *Fin* : invariants et rejeu à T0 couvrent `DroitsFp` ; les pensions du golden ne changent pas ; un filtre faux volontaire est détecté.
  - *Notes* :
    - **Commit 1** (`4a1f35f`) : deux filtres comptaient une pension publique dans l'Agirc-Arrco, dans les agrégats annuels et dans le cumul des écarts appariés. Tous les usages de `Regime` sont relus ; les pensions publiques sont ignorées explicitement jusqu'à la tâche 10, sauf dans l'ASPA, qui compte déjà toutes les pensions. `tests/output/test_regimes.cpp` en ajoute à la main ; les anciens filtres, remis un à un, le font échouer.
    - **Versant** (`persons::Versant`) : absent tant que la personne n'a pas d'emploi public, tiré par `LegislationRg` avec la première ligne `DroitsFp`, jamais réécrit. Flux `VersantFp` = 10, d'année fixe : le tirage ne dépend que de la graine, de la réplication et de la personne. Le rejeu reçoit donc la vraie graine, et non plus zéro.
    - **Table `DroitsFp`** : traitement en euros courants, **perçu dans l'année** et non annualisé ; jours calendaires (365 ou 366) ; trimestres par `Fp_acquisition` (Catala seul : un appel par nombre de jours distinct, 0,01 s en tout). Le plafond de 4 trimestres n'est jamais atteint avec 366 jours au plus.
    - **Scénario** : nouvelle clé obligatoire `legislation.fonction_publique` (parts des versants et des primes), fournie par `scenarios/base.toml`. L'empreinte des scénarios change, à résultats égaux.
    - **Sorties** : golden, colonne `versant` dans `persons.csv` et nouveau `droits_fp.csv` ; toutes les colonnes préexistantes sont identiques, pensions comprises. Même contrôle à 10⁵ personnes sur toutes les tables, pour la référence et `aod_plus_1an`.
    - **Coût** : simulation 11,88 s (11,75 à 12,08), contre 11,57 s juste avant la tâche, même protocole que la tâche 1 ; rejeu 2,86 s contre 2,80 s ; pic mémoire de la mesure : 449 Mio.
    - **Écarts** : EAD-036 (versant), EAD-037 (primes), EAD-038 (services).
    - **Pour la tâche 4** : `validate_droits` exige encore « épisode Retirement ⇔ pension RG », et l'audit ne vérifie aucune ligne de pension publique.
    - **Pour la tâche 6** : le décompte final des services (R. 26) part de la somme des jours, pas de celle des trimestres annuels ; ces jours sont calendaires, donc 27 années pleines font 9 861 ou 9 862 jours, et non 27 × 360 : la conversion est à choisir.
    - **Vérification** : 17 défauts volontaires sur le commit 2 (règle Catala, primes, indice, jours, versant, rejeu, audit, invariants, appariement, sorties), tous détectés. dev 327/327, tsan 285/285, release 329/329, Catala 85/85 dans les deux modes ; clang 19 (`release`) : compilation, golden et tests rapides de la population, des écarts appariés et de la fonction publique. CI : non lancée.

- [x] **4. Une date d'effet par régime dans le moteur**
  - Le module de départ planifie la date de départ et la date d'effet RG/Agirc-Arrco (colonnes à côté de `persons::PlannedRetirement`, lues avec retard). `LegislationRg` liquide un régime l'année de son effet, et non plus l'année de l'épisode Retirement.
  - Invariants refondus : toute pension propre prend effet au départ ou après ; au moins une pension au départ, dès qu'un droit existe ; Agirc-Arrco à la date du RG.
  - Décès entre le départ et l'effet : les droits du défunt restent « en attente » pour la réversion (`DroitsPersonnels::EnAttente`, `src/legislation/reversion_rg.cpp`).
  - Un actif parti sans décote peut attendre 67 ans au RG : pour les générations nées avant 1971, sa durée publique est plus courte que celle du RG, de 1 à 4 trimestres (cas P2). L'écart entre les deux dates va jusqu'à 10 ans.
  - Rejeu, audit et `compare` suivent la même date. Tant qu'aucune pension publique n'existe, les dates coïncident.
  - *Fin* : golden inchangé ; tests sur populations construites à la main, dates distinctes comprises (rejeu, décès intermédiaire, audit) ; propriétés de `TauxPlein` et `HasardCale` réécrites dans `departure.hpp`.
  - *Notes* :
    - **Colonne** `persons::PlannedEffetRg` : effet au RG et à l'Agirc-Arrco pour l'année qui vient, au plus un an à l'avance, comme `PlannedRetirement`. Une personne partie sans pension RG est réexaminée chaque année ; une date au-delà de l'horizon n'est donc jamais planifiée.
    - **Règle**, commune aux deux modules et sans tirage : sans pension publique de base, effet au départ, décote comprise ; avec elle, premier mois au taux plein du RG, au départ ou après. La projection s'arrête au départ. Écart inscrit : EAD-039 (demande supposée).
    - **Propriétés** (`departure.hpp`) : (P) et (O) sont énoncées par régime et tiennent aussi après le départ, où la durée est constante. « Un risque plus faible ne fait jamais partir plus tôt » vaut pour le départ, **pas** pour l'effet RG : partir plus tard peut avancer le taux plein. Vérifié par un balayage des 12 mois sur quatre années, réforme de l'âge comprise.
    - **Endroits qui supposaient départ = effet RG**, corrigés :
      - module de départ, avec l'arrêt de la projection ;
      - `LegislationRg` : liquidation et arrêt du compte, clos par l'effet et non plus par le départ ;
      - `liquider_droits_propres` : `effet_rg`, dont suivent l'Agirc-Arrco et le minimum contributif ;
      - rejeu : effets planifiés pour chaque année passée ;
      - audit : clôture du compte ;
      - `validate` et `validate_droits` ;
      - agrégat `departures`, qui comptait des pensions RG ;
      - écarts appariés : sommes et moyennes de `pension_liq`, divisées par les partants ;
      - trajectoires, mutateurs, panel.
    - **Déjà justes**, vérifiés sans changement : revalorisation et service (date de chaque pension) ; réversions RG et Agirc-Arrco (un défunt parti sans pension RG est traité comme un assuré mort sans pension ; une bénéficiaire dans ce cas garde une réversion révisable) ; ASPA (pensions en service) ; cumuls ; `ReformScope` ; déciles de carrière.
    - **Invariants** : `PlannedEffetRgInvalid` (25) ; `RetirementWithoutPension` : aucune pension de base (RG, SRE, CNRACL) le jour du départ ; `PensionWithoutRetirement` : pension propre, tous régimes, avant le départ.
    - **Audit** : `EffetRgMismatch` (pension différée avec décote, ou absente alors que le taux plein était acquis le 1er janvier de la dernière année passée) ; `PensionNonVerifiee` signale toute pension publique, que l'audit ne recalcule pas encore.
    - **Sorties** : golden, colonnes ajoutées seulement (`planned_effet_rg`, `pensions_opened`, `effet_rg_*`, `with_pension_rg_*`). À 10⁵ personnes, référence et `aod_plus_1an` : 13 fichiers Parquet sur 17 identiques octet pour octet ; dans les 4 autres, toutes les colonnes préexistantes sont identiques, et chaque nouvelle colonne égale sa jumelle du départ.
    - **Coût** : simulation 12,03 s (11,93 à 12,11), contre 11,88 s (11,77 à 11,98) pour le binaire de la tâche 3, mesurés en alternance, 5 répétitions, même protocole que la tâche 1 ; rejeu 3,07 s contre 2,88 s. Pic mémoire de `compare` à 10⁵ personnes, panel complet, 4 threads : 2,0 Gio, inchangé.
    - **Tests** : les pensions publiques sont posées à la main (`add_pension_publique`), au jour du départ : `tests/engine/test_effet_rg.cpp`, `test_reversion_simulation.cpp`, `test_paired.cpp`, `test_regimes.cpp`, `test_validate_droits.cpp`.
    - **Pour la tâche 6** :
      - la planification reconnaît une pension publique à sa ligne dans `Pensions`. Or celle d'un départ de t+1 n'existe pas encore à la fin de t : il faut lui passer le résultat de l'essai public, dans la simulation comme dans le rejeu ;
      - P et O sont à vérifier pour l'essai public ;
      - remplacer `PensionNonVerifiee` par le recalcul des pensions publiques ;
      - une personne sans aucun trimestre au RG ne doit pas attendre de pension RG.
    - **Pour les tâches 9 et 10** : `situation()` (`reversion_rg.cpp`) tient pour « demandés » les droits d'une personne qui n'a rien au RG ; à revoir pour un pur fonctionnaire. Entre le départ et l'effet, l'ASPA peut être servie à qui n'a pas demandé sa pension RG (EAD-039).
    - **Vérification** : 31 défauts volontaires, tous détectés ; l'un (réversion publique prise pour une pension propre) a demandé un test de plus. dev 339/339, tsan 294/294 (trois des nouveaux tests ouvrent une région OpenMP, écartés de ce preset avec GCC), release 341/341, Catala 85/85 dans les deux modes ; clang 19 (`release`) : compilation, golden et tests rapides du moteur, de la population, de la réversion et des écarts appariés. CI : non lancée.

- [x] **5. Durée tous régimes au RG**
  - `LigneCarriere` et `LiquidationRg` reçoivent les trimestres des autres régimes, avec un plafond de 4 par an tous régimes. Le taux lit la durée tous régimes, la proratisation la seule durée RG.
  - Fonction unique « carrière effective » (rétablissement si moins de 2 ans de services, attribution des trimestres enfants), partagée par le départ, le module, l'audit et la réversion.
  - Précisions de la tâche 2 : le rétablissement reporte le traitement, pas le salaire total. Les enfants attribués au régime public ne réduisent pas le nombre d'années du SAM ; ceux que le RG attribue le réduisent. Le RG garde ses trimestres pour un enfant que le régime public ne peut pas prendre.
  - Catala (`rg_liquidation.catala_fr`) et natif (`native_liquidation.cpp`) dans le même commit. La simulation passe encore zéro trimestre d'autres régimes.
  - *Fin* : cas types RG d'un polypensionné calculés à la main ; différentiel exact, aussi à 20 000 tirages ; golden inchangé.
  - *Notes* :
    - **Liquidation RG** : chaque ligne de carrière reçoit `trimestres_autres_regimes`, chaque personne `majorations_enfants_autres_regimes`, et `duree_tous_regimes` s'ajoute aux résultats. Par année, les autres régimes complètent le RG jusqu'à 4 trimestres (levier `trimestres_max_par_annee`) ; les majorations pour enfants s'ajoutent hors limite.
    - **Qui lit quoi** :
      - durée tous régimes : décote, et excédent qui borne la surcote ;
      - durée RG : proratisation, minimum contributif, réversion ;
      - **surcote** : les trimestres cotisés dans un autre régime comptent (L. 351-1-2, lu ; circulaires CNAV 2004-37 et 2018-04, **lues par extraits seulement**) ;
      - **surcote parentale** : un trimestre pour enfant accordé par le régime public l'ouvre aussi (L. 351-1-2-1 et R. 351-2-1, lus) ;
      - **SAM** : réduit par les seuls enfants que le RG attribue ;
      - **minimum contributif** : inchangé, laissé à la tâche 8.
    - **Coordination**, nouveau module `Fp_coordination` : droit à pension publique, rétablissement d'une année, régime de chaque enfant. Pas de double natif : ces calculs ne concernent que les personnes qui ont des services publics.
    - **Carrière effective** : `LotCarrieresRg` (`include/microsim/legislation/carriere_effective.hpp`), entre les droits et `LotLiquidationRg`. Le départ, `liquider_droits_propres`, l'audit et les deux réversions passent par elle. Sans service public, elle ne fait aucun appel de plus (testé).
    - **Jours et trimestres** : cette tâche n'a besoin des jours que pour le seuil de 2 ans, fixé à 730 jours calendaires. La durée d'assurance lit les trimestres annuels de `DroitsFp`. La conversion de toute la carrière en trimestres liquidables (R. 26) reste à choisir en tâche 6.
    - **Attente d'un test modifiée** : pour une ligne qui cumule deux erreurs (durée requise nulle **et** effet hors du 1er du mois), le code produit par Catala rend désormais `DivisionByZero` au lieu de `AssertionFailed`. La nouvelle variable change l'ordre d'évaluation. Le natif suit, et le test « échecs dans l'ordre de Catala » aussi. Chaque erreur prise seule est inchangée.
    - **Sorties** : golden inchangé, non régénéré. À 10⁵ personnes, `compare` entre la référence et `aod_plus_1an`, panel complet : 19 fichiers sur 20 identiques octet pour octet à ceux de la tâche 4 ; le dernier est `manifest.json` (dates, commit, durée).
    - **Coût** : simulation 12,52 s (12,46 à 12,56), contre 12,06 s (12,02 à 12,14) pour le binaire de la tâche 4, mesurés en alternance, 5 répétitions, même protocole que la tâche 1 ; rejeu 3,13 s contre 3,11 s. Pic mémoire de `compare` à 10⁵ personnes, 4 threads : 2,0 Gio, inchangé.
    - **Cas types** : 19 à 24 du RG (P1, P2, P3, P11, plafond annuel, surcote, enfants au régime public) et 5 pour la coordination, en Catala et en C++.
    - **Écarts** : EAD-040 (coordination) ; EAD-010 et EAD-012 mis à jour. EAD-012 n'est pas levé : la simulation passe encore zéro trimestre d'autres régimes.
    - **Pour la tâche 6** :
      - passer les services à `LotCarrieresRg::services` dans **tous** les appelants, avec le recrutement et l'effet **public** ; au départ, ajouter l'année projetée ;
      - retirer en même temps l'emploi public du compte RG, sinon il compte deux fois ;
      - `services` coûte au moins un appel Catala par personne et par essai de départ : mémoïser par personne si le temps dépasse le garde-fou ;
      - revoir les propriétés P et O du départ : franchir 2 ans de services fait passer du rétablissement à la pension publique, et la durée RG baisse alors.
    - **Pour la tâche 8** : `cotises_rg` ne compte que le RG et les années rétablies ; le seuil de 120 trimestres et le dénominateur tous régimes restent à écrire.
    - **Pour la tâche 9** : la réversion d'un agent mort en activité avec moins de 2 ans de services passe par le même rétablissement.
    - **Vérification** : 37 défauts volontaires (21 en Catala, 16 en C++). 35 détectés d'emblée ; un autre (plafond d'une mauvaise année) a demandé un test de plus ; le dernier (sortie anticipée retirée) ne change aucun résultat ni aucun appel. Différentiel exact à 20 000 tirages. dev 353/353, tsan 308/308, release 355/355, Catala 96/96 dans les deux modes ; clang 19 (`release`) : compilation, golden et tests rapides. CI : non lancée.

- [x] **6. Pension publique** (`legislation/fonction_publique/`)
  - Catala : 75 % du traitement des six derniers mois × services et bonifications / durée requise, 80 % au plus avec les bonifications ; décote et surcote ; bonifications et majoration pour enfants ; sédentaires et actifs. Traitement d'un agent parti avant la retraite revalorisé sur les prix.
  - Précisions de la tâche 2 : durée des actifs par génération, distincte de celle des sédentaires (`fp_ages_durees.csv`) ; surcote d'un actif à partir de l'âge d'ouverture + 5 ans ; majoration de 10 % pour trois enfants, plus 5 % par enfant suivant, pension majorée plafonnée au traitement ; actifs nés avant 1961 au barème de 1961 (EAD-011 à compléter).
  - `src/legislation/catala_fonction_publique.cpp`, `cmake/catala.cmake`, `clerk.toml` ; insertion dans `liquider_droits_propres`.
  - **Bascule** : l'emploi public quitte le compte RG, le départ lit le droit public, la durée tous régimes devient réelle. EAD-012 levé, EAD-016 réduit.
  - Mesurer combien d'anciens actifs passés au privé partent dès l'ouverture du droit public ; inscrire ce comportement au registre.
  - *Fin* : cas types sédentaire, actif, polypensionnés et moins de 2 ans, en Catala et en C++ ; golden régénéré, écart décomposé dans le commit (dates, RG, public) ; simulation < 15 s.
  - *Notes* (deux commits : la règle, sans effet sur les sorties, puis la bascule) :
    - **Règle** : `Fp_liquidation`, avec les barèmes de `fp_ages_durees.csv` choisis par l'adaptateur. Trimestres liquidables : somme des jours calendaires × 16 / 1 461, arrondie au plus proche (EAD-041). Une division par 90 donnerait deux trimestres de trop en 32 ans.
    - **Où va l'emploi public** : `carriere_effective.*` décide du sort de la personne. Dès 730 jours de services, pension publique (`pension_publique.*`) ; en dessous, services rétablis au régime général. Le départ, la liquidation, l'audit, les deux réversions et le rejeu lisent ce même sort. `DroitsRg` ne contient plus que l'emploi privé et le chômage. Test de conservation : chaque jour d'emploi compte dans un seul régime.
    - **Agirc-Arrco** : aucun point pour l'emploi public, ni pour les services rétablis (la part complémentaire relève de l'Ircantec, absente ; EAD-016).
    - **Départ** : l'essai public décide dès deux ans de services à la date essayée, l'essai RG sinon (EAD-044). Le résultat est transmis au planificateur, en simulation comme au rejeu. Sans trimestre RG, pas d'attente. Si les faits démentent le droit public planifié, la pension RG prend effet au départ.
    - **Propriétés P et O** : elles valent régime par régime, pas au passage de l'un à l'autre. Le franchissement des deux ans est donc essayé chaque mois. Les jours projetés comptent comme sédentaires pour les dix-sept ans d'actif : ce droit s'ouvre à 57 ans et, refermé par une transition, il n'aurait rien pour le remplacer. Le passage de 171 à 172 trimestres au 1/9/2026 ne touche que des actifs nés dès 1971, qui n'ont pas encore l'âge.
    - **Audit** : `PensionPubliqueMismatch` recalcule chaque pension publique et remplace `PensionNonVerifiee`. Invariants : `DroitsRgWithoutPrivateActivity` (107), `PensionPubliqueMismatch` (157).
    - **Double natif anticipé** : `native_liquidation_fp.cpp`, différentiel exact, aussi à 20 000 tirages. Avec Catala seul, la simulation prenait 23,4 s (environ 574 000 lignes d'essai).
    - **Coût** : simulation 14,20 s (14,18 à 14,29), contre 12,32 s (12,27 à 12,33) pour le binaire de la tâche 5, mesurés en alternance, 5 répétitions, même protocole que la tâche 1 ; rejeu 4,39 s contre 3,10 s. **Marge : 0,8 s.** `microsim run` à 10⁵ personnes, 4 threads, exécution complète : `TauxPlein` 21,7 s, pic 1 096 Mo ; `HasardCale` 24,0 s, pic 1 080 Mo (tâche 5 : 17,6 et 20,6 s, 1 050 Mo). Non mesurés : `HasardCale` à 1 thread, pic de `compare`.
    - **Sorties à 10⁵ personnes** (`TauxPlein`) : 29 098 personnes n'ont ni service public, ni lien avec quelqu'un qui en a ; **aucune différence** dans aucune table du panel (même résultat avec `HasardCale`, 29 118 personnes). Les conjoints ne diffèrent que par la réversion et l'ASPA. 10 958 dates de départ changent, toutes chez des personnes qui ont des services : 3 842 plus tôt, 6 635 plus tard, les autres apparues ou disparues sur l'horizon. À même date, les 38 644 polypensionnés passent de 2 197 € du seul RG à 1 094 € de pension publique et 1 248 € du RG.
    - **Anciens actifs passés au privé** : 1 069 départs sur 45 821 (`TauxPlein`), à 61,5 ans au lieu de 64,9 (EAD-044).
    - **Écarts** : EAD-012 levé, EAD-016 réduit aux contractuels, EAD-044 ajouté ; EAD-015, 033, 039 et 040 mis à jour.
    - **Provisoire** :
      - réversion publique absente : un pur fonctionnaire ne laisse rien à son conjoint (tâche 9) ;
      - ressources de la réversion RG sans pensions publiques : 8 % de réversions RG en plus (tâche 10) ;
      - minimum contributif calculé sur le seul RG, minimum garanti absent (tâche 8) ;
      - `pension_liq`, cumuls appariés, gain net et agrégats sans préfixe : RG seul (tâche 10). L'ASPA compte déjà toutes les pensions.
    - **Tests appariés modifiés** (`test_paired.cpp`) : les contrôles d'avant restent tels quels pour qui n'a pas de pension publique. Pour un polypensionné parti le même jour malgré un âge relevé, contrôles propres : pension publique au plus égale, effet RG jamais avancé. Avec un minimum relevé, une réversion ne peut augmenter que si son ouverture recule : le partenaire mieux servi la retarde, et son montant se fige sur d'autres ressources (cas lu à la main).
    - **Pour la tâche 7** : la RAFP suit l'âge légal, pas l'effet RG, qui attend le taux plein ; il lui faut sa propre date.
    - **Pour la tâche 8** : le minimum garanti s'insère dans `LotLiquidationFp`, dont `montants` rend un minimum nul ; tout ajout à `LiquidationFp` se fait aussi dans le natif.
    - **Pour la tâche 12** : la marge de temps restante est faible ; le rejeu a pris 1,3 s.
    - **Vérification** : 77 défauts volontaires (21 en Catala, 56 en C++), tous détectés ; quatorze ont demandé des tests de plus. dev 381/381, tsan 333/333, release 383/383, Catala 103/103 dans les deux modes ; clang 19 (`dev`) : 359 tests rapides. Deux balayages du départ ouvrent désormais une région OpenMP : TSan de GCC y voit de fausses courses, ils portent donc `[omp]` ; TSan de clang 19 avec Archer n'en trouve aucune. CI : non lancée.

- [x] **7. RAFP**
  - Points : (primes plafonnées à 20 % du traitement) × 10 % / valeur d'acquisition, depuis 2005, arrondis selon le texte.
  - Liquidation à l'âge légal de droit commun ou au départ s'il est plus tardif : troisième date d'effet, coefficient selon l'âge.
  - Rente à partir de 5 125 points, capital en dessous. Le capital est un versement unique, dans sa propre colonne, jamais additionné aux pensions mensuelles.
  - Précisions de la tâche 2 : aucun texte ne fixe l'arrondi des points ; majoration à l'âge révolu, conversion interpolée au mois. Avec une part de primes unique par versant (24 à 26 % du salaire), l'assiette est toujours au plafond de 20 % : à inscrire au registre, avec le capital versé en deux fois.
  - *Fin* : cas types rente, capital et actif parti avant l'âge légal ; part des nouveaux retraités publics en rente, par année d'effet, publiée comme contrôle de la montée en charge.
  - *Notes* (deux commits : les gains de temps, sans effet sur les sorties, puis la RAFP) :
    - **Gains de temps** : les essais de départ ne portent plus que sur qui a l'âge d'ouvrir un droit (`LotOuverture`) ; `ServiceRg` a un double natif. Simulation 14,05 → 11,50 s, rejeu 4,32 → 3,73 s, sorties identiques octet pour octet à 10⁵ personnes (`TauxPlein` et `HasardCale`).
    - **Règle** : `Fp_rafp` (points, liquidation, service). `AcquisitionRafp` et `ServiceRafp`, une ligne par personne et par an, ont un double natif dès leur création (`native_rafp.cpp`, différentiel exact) ; la liquidation reste en Catala.
    - **Troisième date d'effet** : premier 1er du mois où l'agent est parti et a l'âge légal de droit commun (`dater_rafp`). Elle se déduit chaque année du départ et de l'âge : pas de colonne de planification. Un décalage de l'âge légal s'y applique.
    - **Colonnes** : `droits_fp::PointsRafp` et `pensions::Capital`. Un capital a des montants mensuels nuls : il n'entre ni dans les sommes de pensions, ni dans `pensions_annual`, ni dans l'ASPA. Mesures `rafp_*` dans `aggregates` ; indicateur = `rafp_rentes_opened` / (`rafp_rentes_opened` + `rafp_capitaux_opened`).
    - **Correction de la tâche 2** : la majoration est interpolée au mois, comme la conversion en capital, et non lue à l'âge révolu. Preuve : un exemple du rapport annuel 2025 de l'ERAFP, 1,03 à 62 ans et 9 mois, retrouvé au centime (7 417,02 €). P2, P4, P5 et P9 recalculés dans [sources-J4.md](sources-J4.md).
    - **Rétablissement** : un agent de moins de deux ans de services garde ses points et les liquide avec la pension du régime général (art. 6 du décret).
    - **Décès avant l'effet** : rien n'est liquidé ; les points restent dans `DroitsFp` pour la tâche 9.
    - **Invariants** : `PensionCapitalInconsistent` (136), `PensionRafpMismatch` (158 : points = total de `DroitsFp`), aucun point avant 2005, majoration ≥ 1 pour un droit propre. Les invariants posés en tâche 3 tenaient, sauf « coefficient > 0 », trop faible. L'audit recalcule date, points, forme et montants. Défaut de la tâche 6 corrigé : `PensionPubliqueMismatch` désignait une ligne de `DroitsFp` au lieu d'une pension.
    - **Montée en charge** (référence, 10⁵ personnes, `TauxPlein`, rejeu compris) :

      | Années d'effet | Prestations | En rente | Points, moyenne |
      | :- | -: | -: | -: |
      | 2005-2019 | 6 063 | 11,5 % | 2 498 |
      | 2020-2025 | 2 388 | 26,5 % | 3 944 |
      | 2026-2030 | 2 641 | 36,1 % | 4 801 |
      | 2031-2040 | 6 576 | 41,6 % | 5 508 |
      | 2041-2050 | 7 369 | 50,5 % | 6 680 |
      | 2051-2060 | 6 948 | 55,2 % | 7 521 |
      | 2061-2070 | 6 148 | 56,6 % | 7 805 |

    - **Vraisemblance** : le sens est bon, le niveau est trop bas. En 2025, 31 % des prestations sont des rentes, contre 66,7 % observés (ERAFP, 80 116 sur 120 128). La règle n'est pas en cause : parmi les agents en emploi public sans interruption depuis 2005, 82 % ont une rente en 2025. L'écart vient des carrières publiques fictives, trop morcelées : 10 années de services en moyenne depuis 2005, sur 20 possibles. À caler au J5. Rente moyenne : 547 € par an, contre 536 € observés ; capital moyen : 3 525 €, contre 4 365 €.
    - **Sorties à 10⁵ personnes** : hors des 38 133 lignes RAFP, la table des pensions (régime général, Agirc-Arrco, publiques, réversions) est identique sur toutes ses colonnes, sauf `id` ; droits, épisodes, unions et réversions aussi. Seule l'ASPA change : 270 allocataires, tous avec une rente RAFP dans le foyer. Même résultat avec `HasardCale` (38 163 lignes, 355 allocataires).
    - **Coût** : simulation 12,10 s (12,07 à 12,14), contre 11,73 s (11,65 à 11,77) avant la RAFP, mesurés en alternance, 5 répétitions, même protocole que la tâche 1 ; rejeu 3,91 s contre 3,79 s. Binaire commité, trois répétitions seules : 12,17 à 12,24 s. `microsim run`, 4 threads : `TauxPlein` 18,4 s, pic 1 133 Mo ; `HasardCale` 21,2 s, pic 1 127 Mo. **Marge : 2,8 s.** Restent à prendre : réversion RG en Catala (1,7 s), index de `DroitsRg` par personne (environ 1,4 s, rejeu compris), double natif d'`AcquisitionRg` (0,85 s).
    - **Écarts** : EAD-045 à EAD-049 ajoutés, EAD-015 complété.
    - **Pour la tâche 8** : la RAFP est ouverte dès l'âge légal, donc jamais après la pension du régime général ; mais elle est liquidée **après** les droits propres dans l'étape e. Le plafond du minimum contributif, qui la compte, devra la lire dans `ouvrir_rafp`, ou inverser les deux.
    - **Pour la tâche 9** : `service_rafp` ne revalorise que les droits propres ; `conversion` du conjoint déjà chargée (`capital_conjoint`, `coefficient_rafp`). Pour une liquidation fictive, la majoration se lit à l'âge légal en mois.
    - **Pour la tâche 10** : `pension_liq`, cumuls appariés et gain net ignorent encore la RAFP.
    - **Tests appariés étendus** (`test_paired.cpp`) : une réforme de l'âge peut ne changer que la RAFP d'une personne partie le même jour. Contrôle propre (`check_rafp`) : prestation jamais avancée, reculée de 12 mois au plus ou perdue par décès ou fin d'horizon, mêmes points, majoration au moins égale ; la date de divergence est celle de la première pension changée.
    - **Vérification** : 52 défauts volontaires (17 en Catala, 35 en C++), tous détectés, dont cinq après l'ajout d'un test. dev 402/402, tsan 354/354, release 404/404, Catala 111/111 dans les deux modes ; clang 19 (`release`) : 382 tests rapides. CI : non lancée.

- [x] **8. Minimum garanti et minimum contributif tous régimes**
  - Minimum garanti (L. 17 CPCMR) : taux plein ou âge d'annulation, barème selon la durée de services, montant dans sa propre colonne.
  - Minimum contributif : plafond comptant pension publique et RAFP ; durée tous régimes au dénominateur quand elle dépasse la durée requise, seuil de 120 trimestres cotisés tous régimes (EAD-033 à revoir).
  - Précisions de la tâche 2 : l'écrêtement du minimum garanti (L. 17) n'a pas de décret d'application, il n'est pas appliqué ; barème lu au trimestre ; services effectifs seulement, sans les bonifications.
  - *Fin* : cas types sous et au-dessus de 15 ans de services ; cas d'un polypensionné écrêté par sa pension publique.
  - Notes de réalisation :
    - **Minimum garanti** : dans `Fp_liquidation`, après la surcote et avant la majoration pour enfants, donc dans la liquidation elle-même. Cas 7 (P6 et P7, 80 et 40 trimestres, de part et d'autre de 15 ans) et cas 8. Le complément prend la colonne `minimum_amount`, déjà là pour le minimum contributif. Quand le minimum dépasse le traitement, le minimum l'emporte sur la limite de L. 18 (EAD-050).
    - **Barème** : lu au 1/1/2026 (16 396,19 € par an), projeté depuis cette ligne avec les prix, vers l'avant et vers l'arrière. Les autres lignes du fichier, d'avril 2013 à 2025, sont calculées et non lues : la simulation ne les prend pas (EAD-015). Avant le 1/4/2013, la série du fichier donne `MissingBareme`.
    - **Durées du minimum contributif** : la durée tous régimes remplace la durée requise seulement si la durée au régime général ne l'atteint pas ; sinon D. 351-2-1 donne le montant entier. `LiquidationRg` rend une durée de plus, `trimestres_cotises_tous_regimes`, dans les deux backends.
    - **Plafond** : pension publique avec minimum garanti et majoration pour enfants, sans surcote ; rente RAFP ; capital exclu. Montants du **mois de l'effet au régime général** (R. 173-7) : une pension publique plus ancienne compte revalorisée. Aucune révision ensuite, parce qu'aucune pension ne prend effet après celle du régime général (EAD-033).
    - **Ordre de l'étape e** : `ouvrir_rafp` est appelé avant les droits propres ; ses lignes et ses échecs sont écrits à la même place qu'avant. Le module lit les pensions déjà servies dans leurs lignes ; l'audit les recalcule à leur date, puis les revalorise jusqu'à l'effet (`pensions_deja_servies`), aussi pour les réversions.
    - **Test apparié revu** : une surcote publique plus faible peut être compensée au centime par le minimum garanti (personne 7477 du test à 10⁴). `test_paired.cpp` compare donc aussi la surcote, et contrôle le sens de chaque composante.
    - **Minimum garanti, sorties à 10⁵ personnes** : 19 214 lignes de pension changent sur 276 838, toutes publiques et de droit propre, aucune à la baisse. 38 % des pensions publiques sont portées au minimum (`TauxPlein`), 30 % avec `HasardCale`, pour une hausse moyenne de 45 % : trop, faute de lien entre salaire et emploi public dans la population synthétique (EAD-050, J5). ASPA : 1 740 allocataires changent, tous dans un foyer dont une pension change.
    - **Minimum contributif, sorties à 10⁵ personnes** : 6 375 pensions du régime général changent (6 534 avec `HasardCale`), toutes de titulaires d'une pension publique, et par le seul complément : 3 314 hausses (seuil de 120 trimestres), 3 061 baisses, dont 2 405 compléments annulés. Aucune personne sans service public n'a de pension propre changée. Par lien : 183 dossiers de réversion et une réversion de plus, 311 allocataires de l'ASPA ; à chaque fois, la personne ou un partenaire a une pension changée. Épisodes, droits, points et services identiques à l'octet.
    - **Golden** : pensions, 23 lignes sur 360 pour le minimum garanti, puis 5 pour le minimum contributif, toutes de polypensionnés ; ASPA de deux personnes. Détail dans les messages de commit.
    - **Coût** : simulation 11,85 s (11,84 à 11,94), contre 11,88 s (11,84 à 11,91) avant la tâche ; rejeu 3,90 s contre 3,83 s ; alternance, 5 répétitions, même protocole que la tâche 1. `microsim run`, 4 threads : `TauxPlein` 18,1 s, pic 1 130 Mo ; `HasardCale` 21,2 s, pic 1 136 Mo. **Marge : 3,1 s.**
    - **Écarts** : EAD-050 ajoutée ; EAD-033 réécrite ; EAD-015 et EAD-037 complétées.
    - **Pour la tâche 9** : lire dans L. 38 et L. 17 si les 50 % portent sur la pension du défunt portée au minimum garanti. Les colonnes `base`, `surcote` et `minimum_amount` permettent les deux lectures. La réversion n'entre pas dans le plafond du minimum contributif : ce n'est pas une pension personnelle.
    - **Pour la tâche 10** : la réversion du régime général lit déjà le total de la pension propre du régime général, complément compris ; elle ignore encore la pension publique et la RAFP.
    - **Vérification** : 62 défauts volontaires (32 en Catala, 30 en C++). Un est équivalent au code ; les 61 autres sont détectés, dont cinq après l'ajout d'un cas. Double natif = Catala : 20 000 tirages pour chaque propriété. dev 414/414, tsan 366/366, release 416/416, Catala 113/113 dans les deux modes ; clang 19 (`release`) : 392 tests hors `[slow]`. CI : non lancée.

- [x] **9. Réversion publique et RAFP**
  - 50 % de la pension du défunt, sans condition d'âge ni de ressources ; condition de mariage ; partage au prorata des durées de mariage ; la part d'un ayant droit décédé ne revient pas aux autres.
  - Suspension en cas de remariage ou de concubinage, rétablissement à la fin de l'union : nouvel état dans `DroitsReversion`, invariants et rejeu compris.
  - RAFP : 50 % de la rente, rien après un capital. Décès avant l'âge légal : liquidation fictive à l'âge légal.
  - Précisions de la tâche 2 : la réversion RAFP est un capital quand la part du conjoint est sous 5 125 points (table des conjoints), cas le plus fréquent ; la réversion publique comprend la moitié de la majoration pour enfants et ne dépasse pas 50 % du traitement ; mariages comptés en mois révolus ; ex-conjoint remarié au décès sans part ; pas de décote si le décès précède la liquidation. Le complément au niveau de l'ASPA (L. 38) est couvert par l'étape ASPA : écart à inscrire.
  - *Fin* : cas types conjoint unique, deux ex-conjoints, suspension puis rétablissement ; décès avant l'effet des pensions RG.
  - Notes de réalisation :
    - **Minimum garanti** : les 50 % portent sur la pension portée au minimum garanti. L. 17 et l'article 22 du décret CNRACL en font un plancher de la pension elle-même ([sources-J4.md](sources-J4.md), § 6, h).
    - **Règles** : `fp_reversion.catala_fr`, en Catala seulement (une ligne par ouverture). Cinq cas types (P9 et ses limites, exemple de partage du service des retraites de l'État retrouvé au centime). `LiquidationFp` prend la date du décès : droit ouvert à tout âge, sans décote ; elle rend aussi le traitement mensuel, pour la limite de la CNRACL. Double natif à jour.
    - **Correction de la tâche 2** : dans P9, la rente fictive d'un agent mort à 55 ans se liquide à 64 ans, à 1,08 et non 1,00 : 5 142,89 €.
    - **Unions** : mariage, PACS et concubinage suspendent la réversion (L. 46). Toutes les unions du modèle comptent, alors que l'Agirc-Arrco n'est perdue que par un remariage.
    - **L. 88 CPCMR**, absent du plan : un conjoint ne cumule pas deux réversions publiques. La dernière ouverte est servie, l'autre reste suspendue (EAD-054).
    - **État** : une ligne de `DroitsReversion` par (bénéficiaire, défunt, `Regime`), colonnes `Regime` et `MajorationAmount` ajoutées, état `Suspendue`. `BaseAmount` y est la réversion du bénéficiaire, revalorisée pendant la suspension ; au régime général, elle reste celle du défunt. `pensions::End` s'efface à la reprise : elle n'est définitive que pour l'Agirc-Arrco.
    - **Cycle** (`reversion_publique.hpp`) : mois par mois, ouvertures, puis suspensions et reprises. Partagé par l'étape e, le rejeu et l'audit. Il passe avant la réversion du régime général, qui ne lit pas encore ses montants. La suspension du 1er janvier est décidée à la fin de l'année précédente ; l'ouverture et la reprise de ce jour, au cycle suivant (EAD-053).
    - **Cas limites** : mort en activité (condition de mariage du b de L. 39, pension fictive sans décote) ; mort entre le départ et l'effet du régime général ou de la RAFP ; moins de deux ans de services (RAFP seule) ; ex-conjoint en couple au décès (droit en attente, ouvert à la fin de l'union si aucun autre ne l'a) ; décès avant 2014 (effet au 1/1/2014, EAD-028).
    - **Invariants** : `ReversionPubliqueMismatch` et `ReversionPubliqueNonSuspendue`. Audit : `ReversionPubliqueMismatch` et `ReversionRafpMismatch`, sur toutes les lignes quelle que soit la portée.
    - **Réforme** : le conjoint d'un défunt concerné est lié par le mariage, et non par la ligne de `DroitsReversion`, que la réforme peut créer.
    - **Test apparié revu** : la RAFP propre se cherche parmi les droits propres, et la date de divergence attendue compte la première réversion changée. À 10⁴ personnes, la réforme de l'âge recule la liquidation fictive d'un défunt (majoration 1,08 puis 1,12) et change le capital de sa veuve, à droits égaux (personne 2041).
    - **Sorties à 10⁵ personnes** (`TauxPlein`, puis `HasardCale`) : 17 174 et 17 120 réversions ajoutées. Les 276 839 (276 538) autres pensions et les 22 477 (22 473) droits du régime général sont identiques, comme les épisodes, les droits, les points et les alignements. ASPA : 117 (162) allocataires changent, tous titulaires d'une nouvelle réversion, et à la baisse : l'étape ASPA lisait déjà toutes les pensions. Deux tiers des réversions RAFP sont des capitaux.
    - **Golden** : lignes ajoutées seulement. 11 réversions dans `run-reference` (7 SRE, 3 CNRACL, 1 RAFP) et leurs 11 droits, 12 dans `compare` ; 55 mensualités annuelles ; deux colonnes de plus dans `droits_reversion.csv`. Agrégats et ASPA inchangés.
    - **Coût** : simulation 12,47 s (12,37 à 12,51), contre 12,12 s (12,03 à 12,15) pour la version précédente le même jour ; rejeu 4,00 s contre 4,00 s ; même protocole. `microsim run`, 4 threads : `TauxPlein` 19,0 s, pic 1 145 Mo ; `HasardCale` 22,3 s, pic 1 135 Mo. **Marge : 2,5 s.**
    - **Écarts** : EAD-051 à EAD-054 ajoutés ; EAD-028 et EAD-049 complétés.
    - **Pour la tâche 10** : les ressources de la réversion RG ignorent encore les réversions publiques. Elles changent chaque mois ; `servi_annee` donne le total de l'année, `BaseAmount + MajorationAmount` le montant mensuel, suspendu ou non. Agrégats, cumuls appariés et `total_cumul` ne comptent ni pension publique ni réversion publique ; le cumul de réversion se limite au régime général.
    - **Vérification** : 117 défauts volontaires (31 en Catala, 86 en C++). Un est équivalent au code : il visait une condition redondante, supprimée depuis. Les 116 autres sont détectés, dont une vingtaine après l'ajout d'une vérification. dev 435/435, tsan 387/387, release 437/437, Catala 119/119 dans les deux modes ; clang 19 (`dev`) : 413 tests rapides. CI : non lancée.

- [x] **10. Ressources et sorties**
  - Ressources de la réversion RG et de l'ASPA étendues aux pensions publiques, à la RAFP et à leurs réversions, selon la décision de la tâche 2 : tout compte, sauf la majoration pour enfants de la pension publique propre (réversion RG) et les capitaux RAFP.
  - Agrégats, panel et [scenarios.md](scenarios.md) par régime ; indicateur de pension totale par personne, et part des polypensionnés.
  - *Fin* : la somme des régimes égale le total dans tous les tableaux ; cas types ASPA et réversion RG d'un polypensionné.
  - Notes de réalisation :
    - **Commit 1** (`04137e1`) : ressources. **Commit 2** : sorties par régime.
    - **Ressources de la réversion RG** (R. 353-1) : pension publique propre sans majoration pour enfants, minimum garanti compris, et rente RAFP, pour le survivant et son partenaire, au nombre de mensualités dues dans la fenêtre de 3 ou 12 mois ; réversions publiques et de la RAFP du survivant, majoration comprise, à la mensualité due le jour du calcul (zéro si elles sont suspendues) ; jamais un capital, ni les réversions du partenaire. Montants de l'année t pour l'examen du 1er janvier t+1 (EAD-028).
    - **Lecture non confirmée** : R. 353-1 vise les trois mois précédents. À la lettre, une réversion publique ouverte le même jour (5 148 couples sur 6 817 à 10⁵ personnes) ne compterait pas à l'ouverture, ni jamais si la réversion RG est aussitôt définitive. Le modèle la compte (EAD-024). La circulaire CNAV n'a pas pu être relue : site en maintenance.
    - **Réexamens** (R. 353-1-1) : à l'effet de chaque pension propre et à l'ouverture d'une réversion publique ou RAFP. Définitive trois mois après la dernière pension propre, tous régimes ; un capital RAFP compte alors comme un droit demandé. Une suspension ou une reprise en cours d'année attend le 1er janvier (EAD-029).
    - **ASPA** : déjà conforme, code inchangé : aucune réversion suspendue, aucun capital. Une personne entre son départ et son effet RG peut la recevoir : 10 % des années d'allocation (`TauxPlein`), 21 % (`HasardCale`) (EAD-039).
    - **Réversion recalculée seulement si ses entrées changent** : optimisation absente du code, non ajoutée, le temps ne la demande pas. L'audit recalcule toutes les nouvelles ressources.
    - **Surabondance de la tâche 6** (+ 8 %) : plus que corrigée. Réversions RG servies au 1er janvier : 3 114 → 2 030 en 2030 (− 35 %), − 23 % en 2050, − 21 % en 2069. Cette ampleur vient de la population fictive, où plus de la moitié des retraités ont une pension publique : elle ne vaut pas pour la France.
    - **Preuve à 10⁵ personnes** : carrières, droits, départs, autres pensions et autres réversions identiques. Les 12 570 droits changés (12 369 avec `HasardCale`) touchent tous un agent public. L'ASPA change chez 3 et 4 personnes.
    - **Sorties** : `sre_…`, `cnracl_…` et `rafp_reversion_…` dans les agrégats, avec `retraites`, `polypensionnes`, `total_pension_monthly_sum` et `total_reversion_monthly_sum` ; `regime` et `kind` dans `pensions_annual` ; dans `compare`, pension à la liquidation et cumuls par régime, `total_pension_liq`, `total_cumul` sur les cinq régimes et l'ASPA. Capitaux RAFP à part (`rafp_capital_cumul`), dans aucun total. Définitions : [scenarios.md](scenarios.md).
    - **Polypensionné** : une pension propre du régime général **et** une de base de la fonction publique. 56 % des retraités en 2020, 59 % en 2030, 69 % en 2070 : les parts viennent de la population fictive.
    - **Date de divergence corrigée** : les pensions se comparaient rang par rang, ce qui donnait une date trop ancienne quand l'une d'elles reculait. C'est maintenant la date de la première pension absente de l'autre scénario.
    - **Critère de fin** : `tests/app/test_compare.cpp`, « la somme des régimes égale le total dans tous les tableaux » : `aggregates` contre `pensions_annual`, `paired/individuals`, `paired/aggregates` contre `individuals`, `paired/by_generation`. Un capital ajouté au total ou un régime mal rangé le font échouer. Cas types : réversion RG (cas 15) et ASPA (cas 11) de P10.
    - **Test Monte Carlo (R = 16)** : les cumuls ajoutés suivent les mêmes règles, sauf les rentes de réversion RAFP : 0,3 par génération et par réplication, trop peu pour un rapport de variances. Aucun seuil existant n'a changé.
    - **Golden** : commit 1, 13 droits RG sur 38 dans `run-reference`, tous liés à un agent public (9 réversions disparaissent, 1 s'ouvre, 4 baissent, 1 monte). Commit 2, colonnes ajoutées seulement, sauf `total_cumul`, dont l'écart est exactement la somme des nouveaux cumuls.
    - **Coût** : simulation 12,28 s (12,26 à 12,31), contre 12,17 s (12,14 à 12,25) pour la version de la tâche 9 le même jour ; rejeu 3,87 s contre 3,89 s ; même protocole. `microsim run`, 4 threads : `TauxPlein` 18,6 s, pic 1 156 Mo ; `HasardCale` 21,7 s, pic 1 139 Mo. **Marge : 2,7 s.**
    - **Écarts** : EAD-024, EAD-027, EAD-028, EAD-029, EAD-035 et EAD-039 revus.
    - **Pour la tâche 11** : polypensionnés à part, se lisent dans `paired/individuals` (`pension_liq` et `sre_` ou `cnracl_pension_liq` non nulles). `ReformScope` : une réforme de la pension publique change les ressources de la réversion RG du survivant et de celle de son partenaire ; le lien par le partenaire concerné existe déjà, celui par le défunt aussi.
    - **Pour la tâche 12** : relire la circulaire CNAV sur les réversions publiques ouvertes le même jour ; majoration de 11,1 % sans les réversions Agirc-Arrco dans son plafond (EAD-024).
    - **Vérification** : 42 défauts volontaires en C++ (23 sur les ressources et la divergence, 19 sur les sorties), tous détectés, dont un après l'ajout d'une vérification. dev 451/451, tsan 403/403, release 453/453, Catala 121/121 dans les deux modes ; clang 19 (`dev`) : tests rapides. CI : non lancée.

- [x] **11. Contrefactuel : traitement de référence**
  - Levier `contexte` en Catala : moyenne des 25 meilleures années de traitement revalorisées, pour les pensions publiques prenant effet à compter du 1/1/2028. Scénario `scenarios/fp_traitement_reference.toml`, sur le modèle de `mico_releve.toml`.
  - `ReformScope` (`include/microsim/output/paired.hpp`) : concernés = pensions publiques à partir de 2028 ; liés par minimum contributif, réversion et ASPA.
  - *Fin* : R = 16 réplications ; dates de départ identiques ; écart nul hors concernés et liés ; gagnants et perdants par génération et par sexe, polypensionnés à part, minimum garanti isolé.
  - Notes de réalisation :
    - **Portée** : la population est synthétique. Ces résultats valident la chaîne, ils ne chiffrent pas la réforme.
    - **Définition** (aucun texte ne la donne) : traitement de chaque année civile de services, sans primes, **ramené à une année pleine**, revalorisé sur les prix avec les coefficients des salaires du régime général, arrondi au centime ; moyenne des 25 plus élevés. Avec moins de 25 années : moyenne de toutes, sans année à zéro. La durée incomplète compte déjà dans le pourcentage de liquidation.
    - **Portée du levier** : il remplace le traitement de L. 15 partout où la règle le lit, donc aussi la pension du **défunt mort sans pension** (date d'effet : celle de la réversion), la limite de la pension majorée pour enfants (L. 18) et celle de la réversion CNRACL. Inchangés : âges, durées, décote, surcote, minimum garanti, RAFP.
    - **Clés** : `legislation.reforme_fp.annees_traitement_reference` et `effet_a_partir_du`, obligatoires ensemble.
    - **`ReformScope`** : `publique_from`. *Concerné* : pension publique propre à compter de 2028 dans la référence. Son minimum contributif est celui de la même personne : il compte chez le concerné et ne lie personne. *Liés* : ex-époux d'un défunt concerné, ou mort sans pension avec une réversion due à compter de 2028 ; bénéficiaire d'une réversion RG dont le partenaire est concerné ; ASPA au second degré, datée de l'effet de la pension.
    - **Dates de départ** : aucun module de départ ne lit de montant (statut, décote et surcote seulement). Preuve : populations identiques au bit près jusqu'à fin 2027, départs planifiés pour 2028 compris, puis épisodes, droits, départs, effets de toutes les pensions (hors réversion RG) et rentes RAFP identiques pour chaque personne, avec `TauxPlein` et avec `HasardCale`.
    - **Critère de fin** : `./build/release/microsim compare scenarios/reference.toml scenarios/fp_traitement_reference.toml --set run.replications=16 --set checks.audit='"yearly"'`, 2 820 foyers comme en J3, Catala, 4 threads : 5 min 06 s, pic 1,7 Gio, 130 Mo sur disque.
      - Audit par recalcul sans écart dans les deux scénarios et les 16 réplications ; `other` = 0 ; aucune date de départ ni d'effet RG changée.
      - 217 247 personnes : 46 589 concernées (21,4 %) ; 12 530 liées sans l'être, dont 2 607 changent ; **les 158 128 autres ont un écart strictement nul**.
    - **Écarts cumulés 2020-2070** (€ de 2020 par personne, ± erreur type sur 16 réplications ; « réversions » : publiques et RG) :

      | Générations | Sexe | concernées | gagnantes | perdantes | pension publique | réversions publiques | réversion RG | gain net |
      | :- | :- | -: | -: | -: | -: | -: | -: | -: |
      | 1950-1959 | F | 0 % | 0,5 % | 0,4 % | 0 | +44 | +1 | +45 ± 19 |
      | | H | 0 % | 0,2 % | 0,3 % | 0 | +2 | +2 | +3 ± 11 |
      | 1960-1969 | F | 39,5 % | 7,8 % | 17,0 % | −1 376 | −44 | +98 | −1 320 ± 206 |
      | | H | 38,3 % | 6,5 % | 14,6 % | −1 244 | −27 | +71 | −1 197 ± 187 |
      | 1970-1979 | F | 61,7 % | 11,7 % | 31,1 % | −3 242 | −83 | +57 | −3 246 ± 378 |
      | | H | 55,6 % | 9,7 % | 24,4 % | −2 122 | −94 | +98 | −2 119 ± 225 |
      | 1980-1989 | F | 66,3 % | 11,7 % | 38,7 % | −5 309 | −420 | +357 | −5 334 ± 353 |
      | | H | 58,7 % | 9,6 % | 31,3 % | −3 621 | −247 | +112 | −3 746 ± 298 |
      | 1990-1999 | F | 71,6 % | 12,1 % | 43,7 % | −4 106 | −339 | +155 | −4 256 ± 241 |
      | | H | 63,9 % | 10,4 % | 36,8 % | −2 897 | −113 | +88 | −2 899 ± 135 |
      | 2000-2009 | F | 45,2 % | 7,9 % | 27,5 % | −919 | −23 | +28 | −907 ± 89 |
      | | H | 39,6 % | 5,7 % | 22,4 % | −738 | −24 | +5 | −752 ± 97 |
      | **Ensemble** | | 21,4 % | 3,7 % | 11,3 % | −1 045 ± 40 | −56 ± 8 | +44 ± 4 | **−1 051 ± 42** |

      La baisse des ressources relève la réversion RG et, pour 701 concernés, change le minimum contributif : +5 € ± 1 en moyenne. L'ASPA : +1 €. Générations postérieures à 1990 : retraite tronquée par l'horizon.
    - **Polypensionnés** (concernés ayant une pension RG, 95 % d'entre eux) : 15,0 % gagnent, 49,1 % perdent, gain net −4 845 € ± 182 (femmes −5 455 ± 187, hommes −4 160 ± 239) :

      | Générations | F | H |
      | :- | -: | -: |
      | 1960-1969 | −3 856 ± 502 | −3 164 ± 472 |
      | 1970-1979 | −5 693 ± 518 | −3 753 ± 364 |
      | 1980-1989 | −7 781 ± 481 | −5 840 ± 478 |
      | 1990-1999 | −5 447 ± 288 | −4 535 ± 248 |
      | 2000-2009 | −1 787 ± 193 | −1 704 ± 241 |

      Concernés sans pension RG (2 133) : 26 % gagnent, 53 % perdent, −5 021 € ± 1 125.
    - **Minimum garanti isolé** (pension mensuelle à l'effet, concernés) : 13,5 % gagnent, 46,7 % perdent, 39,8 % ne changent pas ; −33,3 € ± 1,1 par mois en moyenne. Hors minimum garanti, 68,4 % perdraient. Il efface **31,8 % ± 0,3** de ces pertes, en réduit 9,6 %, et amortit **23,5 % ± 0,3** de leur montant (112 € par mois avant, 85 € après). Il annule aussi 45 % des gains. Il porte 40 % des pensions dans la référence, 43 % sous la réforme : cette part élevée vient de la population fictive.
    - **Biais** : sans avancement dans les carrières du modèle, les pertes sont sans doute sous-estimées (EAD-042).
    - **Deux effets inattendus, vérifiés** : la réforme abaisse aussi la limite L. 18, donc parfois le complément du minimum garanti d'une famille nombreuse. Une pension avec surcote qui passe au minimum garanti peut baisser et réduire le minimum contributif (9 cas sur 701) : le plafond ne déduit la surcote que hors minimum garanti (tâche 8).
    - **De bout en bout, une trajectoire lue** (réplication 0, personne 8561, née le 30/12/1977, CNRACL, catégorie active, services du 2/4/2006 au 10/6/2025, 77 trimestres liquidables sur 172, puis salariée du privé) :

      | Date | Événement | Référence | Réforme |
      | :- | :- | -: | -: |
      | 1/1/2040, 62 ans | départ et pension CNRACL ; elle pouvait partir à 59 ans, `TauxPlein` attend l'annulation de la décote des actifs | 1 854,41 € | 1 186,72 €, dont 8,17 € de minimum garanti |
      | 1/1/2042, 64 ans | RAFP à l'âge légal : 8 564,15 points, coefficient 1,08, rente | 57,69 € | 57,69 € |
      | 1/1/2045, 67 ans | régime général au taux plein, et Agirc-Arrco | 1 054,82 € et 1 094,33 € | identiques |
      | 28/4/2058 | décès, marié depuis 2004 ; réversions au 1/5/2058 : CNRACL | 1 278,31 € | 818,05 € |
      | | réversion RAFP, moitié des points, en capital | 5 889,64 € | 5 889,64 € |
      | | réversion RG, sous condition de ressources | 439,18 € | 718,28 € (entière) |
      | | réversion Agirc-Arrco, 60 % des points | 807,34 € | 807,34 € |

      Pension publique refaite à la main : dernier traitement 66 277,05 € × 75 % × 77 / 172 / 12 = 1 854,41 € ; moyenne de ses 20 années 42 121,69 €, soit 1 178,55 € plus le minimum garanti. En attendant sa pension RG, elle reçoit l'ASPA en 2044, dès 2043 sous la réforme (EAD-039).
    - **Sorties de la référence** : golden inchangé, sauf la section `legislation.reforme_fp` ajoutée au schéma (`scenario-defaut.toml`) ; à 10⁵ personnes, tables Parquet identiques à l'octet à celles du binaire d'avant la tâche, même hash de scénario.
    - **Coût** : simulation 12,37 s (12,32 à 12,59), contre 12,32 s (12,29 à 12,35) avant la tâche, en alternance, 5 répétitions, même protocole que la tâche 1 ; rejeu 3,93 s contre 3,92 s. **Marge : 2,6 s.**
    - **Runtime Catala** : une assertion en échec qui lit au moins deux variables écrit à une adresse non alignée en les imprimant (`catala_runtime.c`, 1.3.2) ; UBSan arrête le programme. L'assertion de la réforme n'en lit donc qu'une. D'autres assertions plus anciennes en lisent plusieurs. *Précisé à la tâche 12* : il faut qu'une des variables soit `interne`, donc ces assertions-là ne sont pas touchées ([catala-aide-memoire.md](catala-aide-memoire.md)).
    - **Pour la tâche 12** : à la campagne `j4`, ajouter la pension publique sous réforme ; le tableau des années n'est converti en Catala que si le levier agit.
    - **Vérification** : 40 défauts volontaires (7 en Catala, 33 en C++), tous détectés, dont 4 après l'ajout d'une vérification (lot de plusieurs tranches, date du lien ASPA, transmission du levier par `compare`). Différentiel natif = Catala exact sur 20 000 tirages, levier compris, et sur la simulation complète. dev 462/462, tsan 409/409, release 464/464, Catala 122/122 dans les deux modes ; clang 19 (`dev` et `release`) : 439 tests rapides. CI : non lancée.

- [x] **12. Mesures et clôture**
  - Campagne `scripts/bench-catala.sh j4`, `mesures-catala-J4.md`, critères de J1 réappliqués. S'ils sont franchis : natif pour la famille la plus coûteuse, avec différentiel exact.
  - Registre relu en entier, SPEC.md, CLAUDE.md et `legislation/README.md` à jour, bilan et suites pour J4 bis et J5.
  - *Fin* : critère du jalon vérifié point par point, `scripts/check-full.sh` et CI verts.
  - *Notes* :
    - **Mesures** ([mesures-catala-J4.md](mesures-catala-J4.md)) : simulation native à 1 thread **12,79 s** (12,61 à 12,83), marge de 2,2 s ; 11,75 s à 6 threads ; 44,1 s avec Catala seul. À part : `HasardCale` 15,96 s, réforme du traitement de référence 12,76 s.
    - **Pas de nouveau backend natif** : p₁ = 30,8 % (49,6 % en J3, seuil 50 %), G = 1,43 (seuil 2), adaptateur 6,2 % du temps Catala, 21 % au plus par famille (seuil 1/3). Aucune famille encore en Catala ne ferait gagner plus de 15 %.
    - **Programme de mesure corrigé** : il ignorait les réformes du scénario et mesurait donc toujours le droit en vigueur. Les campagnes de J1 à J3 mesuraient la référence : elles restent valables.
    - **Règle corrigée** (`4c9e2b3`) : les majorations pour enfants comptent désormais dans les ressources de la réversion RG, sauf celles des pensions de base du bénéficiaire (circulaire CNAV 2006-6, § 13). À 10⁵ personnes : 2 051 droits à réversion RG changent sur 22 477, 100 disparaissent, masse −1,3 % en 2030 et −0,9 % en 2069. Golden régénéré.
    - **Contrefactuel relancé après cette correction**, mêmes options qu'à la tâche 11 : 5 min 02 s, pic 1,35 Gio. Mêmes conclusions : 46 589 concernées, 12 530 liées dont 2 599 changent (2 607 avant), 158 128 autres toutes à écart nul ; gain net −1 051 € ± 43 ; polypensionnés −4 845 € ± 182. Les tableaux de la tâche 11 datent d'avant ; ils bougent de 1 € environ.
    - **Relecture** : registre comparé au code pour chaque écart touché par J4. Corrigés : EAD-010, 019, 024, 027, 036, 045, 050 et 054 (chiffres d'avant la bascule, ou règle décrite trop largement). SPEC.md, README.md, CLAUDE.md, `scenarios.md` et `legislation/README.md` mis à jour.
    - **Points signalés par les tâches précédentes** :
      - circulaire CNAV 2005-17, lue : le minimum de la réversion RG se calcule sur la seule durée du défunt au régime général (§ 222), comme le modèle. La circulaire 2008/42 qui la complète n'a pas été lue ;
      - majoration de 11,1 % : la correction demande d'inverser l'ordre entre réversion RG et réversion Agirc-Arrco. 18 réversions sur 9 635, moins de 0,01 % des montants : laissée au registre (EAD-024) ;
      - décision du Conseil constitutionnel 2026-919 DC (loi de finances pour 2027) : pas rendue au 25/12/2026. Le site législatif de la CNAV était en maintenance ce jour-là ;
      - `scripts/regen-golden.sh` réécrit aussi `scenario-defaut.toml` (`4f8a410`).
    - **Runtime Catala** : cause, condition exacte, exemple minimal et parade dans [catala-aide-memoire.md](catala-aide-memoire.md). Aucune assertion du projet n'est touchée. Rien n'a été publié ni signalé à l'extérieur.
    - **Mémoire** (`microsim run`, 10⁵ personnes, 4 threads) : pic de 1,16 Go, 19 s avec `TauxPlein`, 22 s avec `HasardCale`.
    - **Défauts volontaires** : 4 sur la règle corrigée, tous détectés puis retirés.
    - **Vérification** : `scripts/check-full.sh` sur l'arbre commité, 27 min 46 s : dev 462/462, tsan 409/409, release 464/464, Catala 122/122 dans les deux modes. clang 19 : dev 462/462, release 464/464.
    - **Tests `[omp]` sous TSan** : le preset `tsan` de GCC les écarte. Avec clang 19, libomp et Archer, la suite entière passe, 462/462 dont les 55 `[omp]`, sans aucun avertissement de TSan (4 min 40 s, 4 threads).
    - **CI** : verte sur `35b5e0f` (run 51844320502, [PR n° 3](https://github.com/Jean-Rubin/microsim/pull/3)) : GCC 14 et Clang 19 × dev, tsan et release. Elle vaut pour les tâches 1 à 12, dont les notes disent « non lancée » : la branche n'a été poussée qu'à la fin.

## Clôture du jalon (25 décembre 2026)

**J4 est clos.** CI verte sur `35b5e0f` (run 51844320502, [PR n° 3](https://github.com/Jean-Rubin/microsim/pull/3)) : GCC 14 et Clang 19 × dev, tsan et release. Le commit qui coche la tâche 12 ne change que de la documentation.

Critère de fin, point par point, sur l'arbre de clôture :

| Point | Commande | Sortie |
| :- | :- | :- |
| Cas types polypensionnés en C++, avec Catala et avec le backend natif (P1 à P3, P9 à P11, sédentaire et actif) | `build/release/tests/microsim_tests` avec les filtres ci-dessous | 718 assertions, 28 tests, tous verts |
| Les mêmes en Catala | `clerk test` sur `test_fp_coordination`, `test_fp_liquidation` et `test_rg_liquidation` ; puis tous les fichiers, dans les deux modes | 39/39 ; 122/122 deux fois |
| EAD-012 levé | `grep -c "^### EAD-012" docs/ecarts-au-droit.md` | 0 ; l'écart figure parmi les levés (tâche 6) |
| EAD-016 réduit aux contractuels | test « pension publique : chaque jour d'emploi compte dans un seul régime » | 54 591 assertions vertes ; titre du registre : « Agents publics contractuels comptés comme fonctionnaires » |
| Contrefactuel sur le traitement de référence | `microsim compare` (options de la tâche 11), 16 réplications, audit annuel | code 0 ; aucune date de départ changée ; 158 128 personnes ni concernées ni liées, toutes à écart nul |
| Garde-fou de 15 s | `microsim_sim_profile --backend native --households 28200 --threads 1 --repetitions 5` | 12,57 s (12,40 à 12,64) ; 12,79 s dans la campagne |

Filtres C++ : « carrière effective : \* », « Pension publique : P1\* », « pension publique : polypensionn\* », « minimum contributif : cas types d'un polypensionné\* », « Régime général : durée tous régimes\* », « Réversion : survivant polypensionné\* », « réversion publique : cas type P9\* », « ressources de la réversion : cas\* », « ressources de l'ASPA : cas\* », « RAFP : cas types\* ».

Ce que J4 apporte : chaque personne reçoit les pensions des régimes où elle a cotisé, chacune à sa date (fonction publique, régime général, Agirc-Arrco, RAFP), puis les réversions de chacun. La simulation est plus rapide qu'à la fin de J3 (12,8 s contre 13,9 s) avec un régime de plus.

**Portée** : la population est synthétique et ses paramètres publics (versants, primes, catégories actives) ne sont pas calés. Les montants valident la chaîne, ils ne chiffrent aucune réforme.

Points laissés à J4 bis :

- **cumul emploi-retraite, retraite progressive, carrières longues** (EAD-005, EAD-007) : plusieurs dates par régime et davantage de liquidations par personne, à mesurer dès la première tâche ;
- **réversion publique ouverte le même jour que celle du RG** : compte-t-elle dans les ressources ? La circulaire 2006-6 ne traite pas ce cas (EAD-024) ;
- **majoration de 11,1 %** : calculer la réversion Agirc-Arrco avant celle du RG (EAD-024) ;
- **textes à relire** : décision 2026-919 DC et article 72 du PLF 2027, LFSS 2027 (décision 2026-918 DC), circulaire CNAV 2008/42.

Points laissés à J5 :

- **calage** : versants, part des primes, catégories actives, unions, `HasardCale` (tous arbitraires) ;
- **carrières publiques trop courtes et trop morcelées** dans la population synthétique : le minimum garanti porte 40 % des pensions publiques, ce qui amortit toute réforme de leur calcul ;
- **non-recours, patrimoine, personnes sans carrière** (EAD-035) ;
- **comparaison au COR** : retirer la RAFP, qu'il ne compte pas ;
- **performance** : 69 % du temps est désormais dans le moteur, pas dans la législation. À remesurer avec `ValeurOption`.

## Au registre des écarts (à partir de EAD-036)

Versant imputé sans mobilité ; part des primes déterministe ; super-actifs, militaires, invalidité et orphelins absents ; contractuels et Ircantec ; NBI et rachats d'études ; option de RAFP anticipée ; anciens actifs partis dès le droit public. Chaque écart s'inscrit dans le commit qui le crée.

## Hors de J4

- **J4 bis** : cumul, retraite progressive, carrières longues ; les questions de réversion listées dans la clôture.
- **J5** : calage des parts d'actifs, de versants et de primes ; non-recours ; patrimoine. Le COR ne compte pas la RAFP dans ses projections : elle sera à retirer avant toute comparaison.

## Risques

| Risque | Parade |
| :- | :- |
| Dépassement des 15 s | tâche 1 d'abord ; temps `release` relevé à la fin de chaque tâche ; natif anticipé si la marge passe sous 0,5 s |
| Écart de golden illisible à la bascule | tâches 3 à 5 sans effet sur les pensions ; un seul commit de bascule (tâche 6) |
| Catala et natif divergents | même commit, différentiel exact |
| Droit de 2026 instable (suspension, PLF 2027) | dates de lecture dans `sources-J4.md`, barèmes en CSV |
| Échec de compilation en CI avec clang 19 | pas de comparaison de `std::tuple` dans un `CHECK` |

## Vérification

À chaque tâche :

1. `cmake --build --preset dev && ctest --preset dev -L fast` ;
2. `./build/dev/tests/microsim_tests "[golden]"`, avec `scripts/regen-golden.sh` seulement si la tâche change les sorties ;
3. tests Clerk (`legislation/README.md`) et cas types C++ (skill `cas-type`) ;
4. un défaut volontaire par règle nouvelle, pour prouver que le test le détecte ;
5. `scripts/check-full.sh`, puis la CI.

De bout en bout à la tâche 11 : simulation de référence et de réforme, audit par recalcul sans écart, `compare` sur 16 réplications, puis lecture d'une trajectoire de polypensionné actif : départ public, RAFP, RG et Agirc-Arrco à leurs dates, réversion au décès.
