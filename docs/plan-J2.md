# Plan du jalon J2 : ménages, enfants et réversion

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. Jalon précédent : [plan-J1.md](plan-J1.md), clos.

Une tâche n'est close que si quatre conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe, puis la CI ;
3. si elle change les sorties, la référence de non-régression (tâche 1) est régénérée et le message de commit explique l'écart ;
4. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

**Critère de fin du jalon** : cas types réversion, et un contrefactuel apparié sur la réversion.

## Décisions prises avant de commencer

- **Q4** : fenêtre d'appariement annuelle. Les personnes non appariées restent en recherche.
- **Enfants** : trimestres (L. 351-4 CSS), majoration de 10 % (L. 351-12), salaire annuel moyen sur 24 ou 23 ans et surcote parentale. Les carrières longues restent hors du jalon (EAD-005).
- **Contrefactuel** : la fin de J2 comprend une réforme de la réversion, exécutée avec `microsim compare`.

## Ce que J1 impose

- **Les effets passent désormais entre personnes.** En J1, un non-concerné avait la même trajectoire dans les deux scénarios. La veuve d'un concerné change maintenant de pension. La propriété se reformule sur les personnes **non liées** à un concerné. Le lien comprend l'époux, l'ex-époux et le partenaire de couple dont les ressources comptent ; il se propage de proche en proche (définition exacte : tâche 10).
- **L'appariement ne lit rien que la législation puisse changer** : ni état, ni salaire, ni pension. Sinon une réforme de l'âge recomposerait les couples et détruirait les nombres aléatoires communs. Critères permis : âge, sexe, diplôme, liens familiaux.
- **Étapes** : le registre interdit qu'un module lise ce qu'un autre écrit dans la même étape. `Births` lit les unions et les ménages : le module matrimonial tourne donc dans une étape antérieure.
- **Unicité des pensions** : la clé de `PensionDuplicate` est (personne, régime, type), or une personne peut avoir plusieurs conjoints décédés. La clé doit comprendre l'assuré d'origine.
- **Double natif** : toute modification de `LiquidationRg` est reportée dans `native_liquidation.cpp` dans le même commit, et le test différentiel reste exact.
- **`pensions::End`** (question de la tâche 5 de J1) : inutile. Une pension est en service si son titulaire est vivant ; une réversion peut tomber à 0, puis remonter.

## Dépendances

```
1 (non-régression) ──> toutes les tâches de code
2 (textes) ──────────> 6 ──> 7 ──> 8 ──> 9 ──┐
3 (unions) ──> 4 (appariement) ──> 5 (ménages) ──┴──> 10 (contrefactuel) ──> 11 (clôture)
```

La tâche 2 ne dépend de rien. Les branches 3-5 (moteur) et 6-9 (droit) sont indépendantes : les unions mariées et les filiations existent déjà à T0.

---

- [x] **1. Filet de non-régression**
  - Motif : SPEC.md § 12, point 6, demande des sorties de référence sur une petite population figée. J1 ne les a pas livrées (`tests/golden/` ne contient que le schéma des scénarios), et J2 va changer les trajectoires.
  - Figer dans `tests/golden/` les sorties de `microsim run` et de `microsim compare` sur une petite population, avec les backends natif et Catala. On fige le contenu décodé, en texte, colonnes entières seulement ; pas les octets Parquet, qui dépendent de la version d'Arrow.
  - La comparaison montre les lignes qui diffèrent. La régénération est une commande explicite, jamais un effet de bord du test (`.claude/rules/tests.md`).
  - *Fin* : test vert en CI avec GCC et Clang ; un centime altéré volontairement dans une pension est détecté.
  - *Notes* (référence : `docs/scenarios.md`, section « Non-régression ») :
    - **Figé** : 60 foyers, 2020-2035, 1 réplication ; 13 fichiers, 27 337 lignes, 1,0 Mo. `run` : 286 personnes, 30 naissances, 67 décès, 11 veuvages, 33 départs. `compare` (âge + 1 an) : 5 personnes divergentes sur 247. Horizon 2035, car la réforme n'agit qu'à compter de 2028.
    - **Une seule référence pour les deux backends.** Test `[slow]` : un test `[fast]` bloquerait le hook `Stop` à chaque tâche qui change les sorties, et pousserait à régénérer par réflexe. Le comparateur, lui, est testé en `[fast]`.
    - **Alignement et petite population** : la cible d'une cellule (un âge, un sexe) est arrondie à l'entier. À 60 foyers, l'alignement ramène les naissances de 30 à 1 (100 foyers : de 61 à 5 ; 200 foyers : de 108 à 34). `run` est donc figé sans alignement, `compare` avec. À retenir pour la tâche 5 : ne pas juger la fécondité alignée sur une petite population.
    - **Défaut trouvé** : `write_parquet` passait un pointeur nul à `memcpy` pour une table sans ligne, cas du journal d'alignement avec `alignment.source = "none"`, le défaut. Sans effet en release, arrêt sous UBSan. Corrigé, avec un test.
    - **Défaut volontaire** (1 centime de plus sur la pension liquidée, `module_rg.cpp`) : détecté avec les deux backends, dans 6 fichiers sur 13 ; `tests/golden/` intact après l'échec. Défaut retiré.
    - **Portée** : mêmes fichiers avec GCC 13.3 et Clang 19.1 (release), et avec `libm` sans FMA (`GLIBC_TUNABLES`, effet de la variable vérifié sur un programme témoin).
    - **Piège** : ne pas modifier de fichier suivi pendant `scripts/check-full.sh`. L'état git est inscrit dans le binaire : le hook `Stop` le relie en plein ctest, et les tests suivants ne se lancent pas (`BAD_COMMAND`).

- [x] **2. Textes et barèmes**
  - Relire, avec la version et la date d'effet :
    - enfants : L. 351-4, L. 351-12, R. 351-30, L. 351-1-2-1, R. 351-29, décrets n° 2026-699 et n° 2026-700 du 29 juillet 2026 ;
    - réversion : L. 353-1 à L. 353-6, R. 353-1 et suivants, D. 353-1 et suivants ;
    - revalorisation : L. 161-23-1 et L. 161-25, que EAD-018 promettait de relire avant J2.
  - Sources : base LEGI de la DILA pour les articles (Légifrance répond 403) ; circulaires, exposés et barèmes de `legislation.lassuranceretraite.fr`. Accès détaillés : [sources-J2.md](sources-J2.md), § 1.
  - Produire `docs/sources-J2.md` : règle, article, source, date d'effet, « lu » ou « non lu ».
  - **À établir** (tout a été trouvé, voir les notes) :
    - pension d'un assuré mort avant d'avoir liquidé (taux plein d'office ? date du calcul ?), ou parti avec une décote ;
    - maximum de la réversion ;
    - ordre d'application du minimum, du partage, des ressources et des majorations ;
    - effet du remariage du survivant ;
    - texte officiel du salaire annuel moyen sur 24 ou 23 ans, vu seulement dans des sources secondaires.
  - Barèmes en CSV, une source par ligne (`legislation/baremes/`) : minimum de réversion et plafond de la majoration de 11,1 %. Les plafonds de ressources et le maximum se calculent sur le SMIC et le PASS. Projection : EAD-015.
  - *Fin* : chaque règle des tâches 6 à 8 a un texte lu ou une entrée au registre des écarts ; EAD-018 mise à jour.
  - *Notes* (détail : [sources-J2.md](sources-J2.md)) :
    - **Défunt mort avant l'âge du taux plein automatique** : pension recalculée à 50 % (R. 353-6), même s'il était déjà parti avec une décote. La CNAV ne le dit que pour l'assuré sans pension ; on suit l'article.
    - **Maximum** : 54 % de 50 % du PASS, plus 54 % de la surcote. **Remariage** : sans effet sur le droit, mais les ressources du nouveau ménage comptent jusqu'à la dernière révision.
    - **Ordre** : partage, minimum, ressources, maximum, puis 10 % et 11,1 % sur le même montant. Reconstitué : aucun texte ne le donne en entier.
    - **SAM sur 24 ou 23 ans** : R. 173-3-2, pensions à compter du 1/9/2026.
    - **Registre** : EAD-014 a maintenant son texte (arrêté du 9/10/1986). EAD-017 change d'objet : l'exclusion du SAM est conforme, mais la durée devrait s'arrêter au trimestre civil précédant l'effet. EAD-018 : textes lus ; restent l'arrondi du montant et le plancher du coefficient.
    - **Aucun changement de calcul** : seuls des commentaires Catala sont corrigés.

- [x] **3. Vie des unions : mariage, séparation, veuvage**
  - Nouvelle étape `Stage::Unions` entre `Stage::Transitions` et `Stage::DatedEvents` (`engine/schedule.hpp`), avec un module `MarcheMatrimonial` (`engine/matrimonial.{hpp,cpp}` ; `Unions` est déjà l'étiquette de la table). Les skills qui listent les étapes sont mis à jour.
  - La fin d'union par veuvage quitte `Transitions` : un seul module ferme les unions, à la première des deux dates, séparation ou décès.
  - Séparation : risque selon l'ancienneté de l'union et le mariage. Mariage : risque des couples non mariés. Même noyau que J1 (`engine/hazard.hpp`), nouveau flux Philox, tirages indexés par le plus petit `PersonId` du couple.
  - La séparation d'un couple marié vaut divorce à la même date : registre des écarts.
  - *Fin* : durées conformes à la loi (test de Kolmogorov-Smirnov) ; `validate` vert chaque année ; la réforme de l'âge de J1 ne change aucune union.
  - *Notes* :
    - **Étape b dédoublée** : b1 `Stage::Unions`, b2 `Stage::DatedEvents`. Les lettres c à f, citées partout, ne bougent pas.
    - **Une horloge par risque, pas de tours** : au plus un mariage et une séparation par union et par an. Le mariage coupe le risque cumulé de l'horloge de séparation, sans nouveau tirage : exact en loi, même quand il tombe en cours d'année.
    - **Dates égales** : le veuvage l'emporte sur la séparation. Un mariage qui tomberait le jour de la fin de l'union n'est pas écrit.
    - **Paramètres** (`engine.unions`), arbitraires comme le reste de la phase 1 : séparation 6 %, 4 %, 2 % puis 0,5 % par an, coupures à 5, 15 et 30 ans d'ancienneté ; moitié moins à partir du mariage ; mariage 4 % par an.
    - **Tests** (`tests/engine/test_matrimonial.cpp`) : le module tourne seul, 4 000 couples, seuil KS à α = 0,001. Défaut volontaire (risque des mariés appliqué au 1er janvier suivant seulement) : détecté, D = 0,194 pour un seuil de 0,038. Défaut retiré.
    - **Réforme de l'âge** : dates de fin, motifs et mariages identiques (`tests/output/test_paired.cpp`), avec des séparations et des mariages après 2028 dans le test lent.
    - **Non-régression** : seules changent `run-reference/unions.csv` (5 séparations, dont une à la place d'un veuvage plus tardif ; 5 mariages) et `filiations.csv` (un enfant né après la séparation n'a plus de second parent). `compare` est inchangé.
    - **Coût** : simulation 2020-2070 à 10⁵ personnes, natif, 1 thread : 8,8 s (3 répétitions ; 7,74 s à la fin de J1, garde-fou 12 s). Le module n'y est pour rien : 2 ms sur les 51 années à 10⁴ personnes (`tests/engine/test_simulate_full.cpp`, étape b1). La législation, que cette tâche ne touche pas, est elle aussi 10 % plus lente dans cette séance.
    - **Pour la tâche 4** : seules les unions en cours au 1er janvier sont exposées, d'où un seul tirage par personne et par an. Une union formée dans l'année devra attendre l'année suivante, ou prendre un autre rang.
    - **Pour la tâche 5** : une séparation ne change encore ni `persons::Household` ni `filiations::Upbringing`. Les ex-partenaires restent dans le même ménage.

- [x] **4. Appariement annuel**
  - Colonne `persons::SearchSince` : date d'entrée en recherche, absente sinon. Risque d'entrée selon l'âge, le sexe et les unions passées.
  - Score symétrique par paire : écart d'âge, diplôme, et un bruit Philox propre à la paire. Les paires sont prises par score croissant. Sans égalité de scores, c'est l'unique appariement stable : il ne dépend ni de l'ordre de parcours ni des threads. Départage par identifiants.
  - Interdits : parent et enfant, fratrie, ex-conjoints, mineurs, personnes décédées avant l'union. Couples de même sexe : vivier tiré à l'entrée en recherche.
  - Date de l'union : la plus tardive des deux entrées en recherche.
  - Coût borné par une fenêtre d'écart d'âge ; à mesurer à 10⁵ et 10⁶ personnes.
  - *Fin* : 1 et 4 threads identiques ; stabilité vérifiée par RapidCheck ; effet du retrait d'une personne sur les autres couples mesuré et noté ; journal annuel des appariés et des restants.
  - *Notes* :
    - **Module `PartnerMatching`** (`engine/matching.{hpp,cpp}`), dans sa propre étape b1 bis, `Stage::Matching` : il ajoute des lignes à `Unions`, que `MarcheMatrimonial` lit et écrit. b1 et b2 gardent leur nom. Flux Philox `Appariement`.
    - **Entrée en recherche** : une horloge par personne et par an, à partir de la majorité et de la fin de la dernière union, même survenue dans l'année. Personne ne cherche à T0 : pas de tirage de plus dans le générateur, mais un stock de couples bas les premières années.
    - **Vivier sans colonne** : tiré dans la clé de l'année d'entrée, il se recalcule à partir de `SearchSince` et reste le même tant que la recherche dure.
    - **Appariement** par choix réciproques, en s'éloignant de sa date de naissance jusqu'à ce que l'écart d'âge seul dépasse le meilleur score trouvé. Résultat égal à « paires par score croissant » (RapidCheck, avec scores égaux, contre une version naïve).
    - **Date de l'union** : toujours dans l'année, car deux personnes admissibles l'une pour l'autre ne restent pas toutes deux seules : une paire compte au moins un nouvel entrant.
    - **Union formée dans l'année** : ni séparation ni mariage avant le 1er janvier suivant (exposition perdue, une demi-année en moyenne). Si un partenaire meurt après le début, la ligne est ajoutée déjà close, par veuvage.
    - **Paramètres** (`engine.matching`), arbitraires : entrée de 20 % par an au plus (25-34 ans), écart d'âge de 15 ans au plus, un niveau de diplôme vaut 3 ans d'écart, bruit de 0 à 10 ans.
    - **Retrait d'une personne** (4 000 personnes en recherche, 1 988 couples, 397 essais) : 2,9 autres couples défaits en moyenne, médiane 3, 9e décile 5, maximum 8. Retirer une personne restée seule ne change rien.
    - **Coût** (1 thread, sans législation) : 0,8 s sur 2020-2070 à 10⁵ personnes ; à 10⁶ personnes, 0,85 s la première année, 0,2 s ensuite. Simulation complète à 10⁵ personnes, natif : 8,7 s (3 répétitions, garde-fou 12 s).
    - **Part des majeurs en union** à 10⁵ personnes : 30 % fin 2020, 50 % en 2030, 60 % en 2070.
    - **Journal** : table `MatchingLog`, sortie `matching.parquet` ; invariants `SearchSinceInvalid` et `MatchingLogInconsistent`.
    - **Défauts volontaires** (arrêt trop précoce de la recherche du meilleur choix ; fin d'union de l'année ignorée) : détectés tous les deux, puis retirés.
    - **Non-régression** : `run-reference` gagne 45 unions, 12 seconds parents, la colonne `search_since` et `matching.csv` ; aucune ligne existante ne change. `compare` ne gagne que `matching.csv`.
    - **Pour la tâche 5** : les nouveaux partenaires gardent chacun leur ménage, et le nouveau-né celui de sa mère. L'invariant « pas de couple sur deux ménages » échouera tant que la mise en couple n'écrit pas `persons::Household`. Une union peut être ajoutée déjà close par veuvage.
    - **Pour la tâche 10** : retirer ou décaler une personne défait quelques couples voisins ; une réforme n'y touche pas, puisque l'appariement ne lit rien qu'elle change.

- [x] **5. Ménages et enfants**
  - Écritures de `persons::Household` : mise en couple, séparation, départ des enfants (18 à 28 ans), mineur orphelin rattaché à l'autre parent vivant.
  - `filiations::Upbringing` fixé à la séparation (élevé ou non par l'ex-parent), sur le principe du générateur (`p_raised_by_ex`).
  - Fécondité modulée par la vie en couple. Les cibles d'alignement des naissances restent respectées, à un jumeau près.
  - Nouveaux invariants, avec leurs mutateurs : pas de couple en cours réparti sur deux ménages, pas de mineur seul dans un ménage si un de ses parents vit. Vérifier d'abord que le générateur les respecte.
  - *Fin* : `validate` vert sur 2020-2070 à 10⁵ personnes ; rapport de couverture étendu (familles recomposées, veufs avec mineurs).
  - *Notes* :
    - **Module `HouseholdDynamics`** (`engine/households.{hpp,cpp}`), étape b3, `Stage::Households`, après `Births` : il écrit `persons::Household`, que `Births` lit (désormais `ReadsLagged` : le ménage du 1er janvier). Flux Philox `Menages`. En série : 0,17 s sur 2020-2070 à 10⁵ personnes. Simulation complète, natif, 1 thread : 9,7 à 10,0 s (3 répétitions ; 8,7 s après la tâche 4, garde-fou 12 s). Le module n'explique pas l'essentiel de la hausse, dont la cause n'a pas été isolée.
    - **Ordre des dates** : les événements de l'année sont triés, puis appliqués un par un. Le même jour : union, naissance, séparation, départ, décès. Une union ajoutée déjà close par veuvage, deux décès de parents ou une naissance entre une séparation et une nouvelle union n'ont donc pas de traitement à part.
    - **Mise en couple** : le couple fonde toujours un nouveau ménage, chacun avec sa descendance du même ménage. Un couple n'habite jamais chez les parents de l'un des deux : c'est ce qui permet de déplacer une personne avec sa descendance sans séparer un couple. `Households` ne fait que croître, les ménages quittés restent vides.
    - **Séparation** : un parent garde le logement et les enfants communs (la mère 8 fois sur 10 ; à parts égales dans un couple de même sexe). `Upbringing` de l'autre est tiré pour chaque enfant commun **mineur** (0,5, comme le générateur) ; un majeur reste « élevé ».
    - **Départ des enfants** : à chaque anniversaire de 18 à 28 ans, probabilité 1/(29 − âge). C'est exactement la loi du générateur (âge uniforme), sans colonne ni raccord à T0.
    - **Orphelins** : un mineur rejoint son autre parent vivant, qui l'élève désormais. Sans parent vivant, il reste où il est, seul parfois (EAD-030).
    - **`Upbringing` figé à 55 ans** : une séparation ou un décès ne change plus l'éducation donnée par un parent qui a atteint l'âge minimal de liquidation du modèle (`ValidationBounds::min_liquidation_age`). Elle ne change donc jamais après sa liquidation. Le critère est l'âge, pas la retraite, que la législation peut déplacer.
    - **Fécondité** : risque × 1,6 en couple, × 0,3 hors couple, coupé aux dates des unions. Arbitraire. Sans alignement, 0,038 naissance par femme de 15 à 44 ans en 2020 (29 % en couple), 0,06 ensuite (55 %). Part des enfants à deux parents : 56 % en 2020, 85 % en 2030.
    - **Cibles de naissances** (10⁵ personnes, 1 581 bandes sur 51 ans) : 1 557 exactes, 24 à un enfant près (jumeaux). θ de 0,29 à 4,39, dans ses bornes.
    - **Invariants** : `UnionSplitHousehold` (39) et `MinorAwayFromParents` (24). Le second est plus fort que prévu : un mineur qui a un parent vivant vit **avec** un parent vivant. Le générateur respecte les deux ; son âge minimal de départ doit maintenant atteindre la majorité. `MinorAwayFromParents` n'est pas jugé quand une référence de filiation est cassée : le parent gardien peut être celui qui manque.
    - **`validate` vert** chaque année de 2020 à 2070 à 10⁵ personnes (110 268 en 2020, 153 208 en 2071, vivants et morts).
    - **Couverture en 2071** (même simulation) : 1 540 familles recomposées, 277 veufs ou veuves avec mineur, 2 799 enfants majeurs chez un parent, 2 135 personnes avec des enfants de plusieurs unions, 40 mineurs sans parent vivant. Le dernier cas est le seul absent à T0.
    - **Défauts volontaires** (événements triés par type et non par date ; enfants communs emmenés par l'ex-parent ; orphelin laissé sur place ; fin d'union ignorée par la fécondité) : détectés tous les quatre, puis retirés.
    - **Non-régression**, en deux temps. Avec des multiplicateurs de fécondité à 1, seuls changent `household_id` (124 personnes) et un `upbringing`. Avec les valeurs par défaut, `run` passe de 30 à 25 naissances simulées, `compare` d'une naissance à zéro (une bande de 2024 dont la cible était nulle). Aucune union, aucun épisode, aucun droit, aucune pension ne change.
    - **Pour la tâche 6** (fusion) : `Upbringing` est stable après la liquidation, l'audit peut le relire. Les **naissances**, elles, ne le sont pas : un père peut avoir un enfant après sa liquidation. Le recalcul doit écarter les enfants nés après la date d'effet de la pension.
    - **Pour la tâche 9** : le ménage d'un décédé reste son dernier ménage ; le couple se lit dans `Unions`, pas dans les ménages.
    - **Pour la tâche 10** : ménages, éducation et fécondité ne lisent rien que la législation change (`test_paired.cpp`).

- [ ] **6. Trimestres pour enfants et salaire annuel moyen réduit**
  - Champ d'application Catala `DroitsEnfants` : par (parent, enfant), trimestres de maternité et d'éducation, naissances avant et après 2010. Sans choix exprimé, tout va à la mère : c'est la règle de L. 351-4 (le modèle suppose qu'aucun couple ne choisit : registre des écarts). Conditions à traiter ou à inscrire au registre : deux ans d'assurance pour chaque parent, résidence avec l'enfant, décès d'un parent avant la majorité, couple de même sexe.
  - `LiquidationRg` reçoit des totaux : trimestres pour enfants (durée, décote, prorata ; jamais les cotisés), et nombre d'enfants au titre desquels la personne **a** une majoration de durée (R. 173-3-2) : salaire moyen sur 24 ou 23 ans pour un effet à compter du 1/9/2026. Un père sans trimestre reste à 25 ans.
  - Reporter dans le natif, `TauxPlein`, le rejeu et l'audit. Vérifier que la propriété P de `engine/departure.hpp` tient à la bascule du 1/9/2026.
  - *Fin* : cas types en Catala et en C++ (0, 1, 2 et 3 enfants ; effets au 1/8/2026 et au 1/9/2026) ; test différentiel exact ; EAD-004 réécrite.

- [ ] **7. Surcote parentale et majoration de 10 %**
  - Surcote parentale : 1,25 % par trimestre cotisé dans l'année qui précède l'âge d'ouverture, 5 % au plus, pour les assurés qui ont la durée requise et au moins un trimestre pour enfant. Condition : âge d'ouverture d'au moins 63 ans (L. 351-1-2-1), donc natifs à compter du 1/4/1965 dans le droit actuel. La condition se code sur l'âge, pas sur la génération : « âge + 1 an » élargit la population concernée. Le compte ne connaît que des totaux annuels, comme pour EAD-010.
  - Majoration de 10 % à partir de trois enfants eus, sans condition d'éducation pour la filiation directe (circulaire CNAV n° 2022-26, § 2.1), calculée surcote comprise (§ 3.2). Les enfants du conjoint élevés neuf ans ne sont pas suivis : registre des écarts.
  - **Maximum de la pension** (EAD-014, à lever) : 50 % du PASS, avant la surcote. **Durée arrêtée au dernier trimestre civil** précédant l'effet (EAD-017, à lever ; R. 351-1). Les deux changent les sorties, natif et référence compris : un commit chacun.
  - Montants à conserver pour la réversion, revalorisés avec le total, avant maximum et hors 10 % : la pension de base (`pensions::BaseAmount`), sa part de surcote, et ce qu'elle vaudrait à 50 % (défunt parti avec décote, R. 353-6). Colonnes ou recalcul depuis les droits : à choisir ici.
  - *Fin* : cas types, dont l'exemple chiffré de la circulaire (600 + 22,50 + 62,25 €) ; test différentiel exact ; audit étendu à la nouvelle colonne.

- [ ] **8. Réversion en Catala**
  - Module `legislation/regime_general/rg_reversion.catala_fr` :
    - ouverture : mariage, 55 ans, effet au 1er du mois ;
    - montant : 54 % de la pension de base, partage au prorata de la durée des mariages en mois, minimum proratisé sous 60 trimestres, maximum (ordre : [sources-J2.md](sources-J2.md), § 3) ;
    - ressources : plafond pour une personne seule ou en couple, 3 puis 12 mois, revenus d'activité retenus à 70 % à partir de 55 ans, rejet si elles dépassent le plafond sans la réversion, sinon réduction au dépassement ; majoration de 10 % du survivant exclue ;
    - majorations de 10 % (plancher : un dixième du minimum, R. 353-2) et de 11,1 % (plafond trimestriel, 10 % compris) ;
    - date à laquelle le montant devient définitif.
  - `LiquidationRg` reçoit une entrée « taux plein d'office » pour l'assuré mort avant liquidation (R. 353-6), natif compris. Durée arrêtée au trimestre civil précédant le décès, salaire moyen et surcote selon les règles en vigueur à l'effet de la réversion. L'entrée servirait aussi à lever une partie d'EAD-006.
  - Chargement de `reversion_minimum.csv` et `reversion_plafond_majoration.csv` (dates d'effet en cours d'année) ; un test compare les plafonds calculés aux valeurs de la CNAV.
  - Leviers `contexte` : taux, âge, plafond de ressources, date d'effet de la réforme.
  - `LegislationBackend` gagne `reversion_rg`. Catala seul : le volume est faible, le backend natif délègue.
  - Au registre des écarts : pensions complémentaires (J3), patrimoine, enfant à charge, pension d'invalidité de veuve ou de veuf, demande supposée immédiate, et les deux lectures de [sources-J2.md](sources-J2.md), § 6.
  - *Fin* : au moins 10 cas types (skill `cas-type`), verts en Catala et en C++, dont : 54 et 55 ans, ressources sous et au-dessus du plafond, deux ex-conjoints, décès avant liquidation, survivant remis en couple, minimum au prorata.

- [ ] **9. Réversion dans la simulation**
  - `PensionKind::Reversion` ; colonne `pensions::Origin` (assuré d'origine, soi-même en droit propre) ; clé d'unicité étendue ; âge minimal selon le type de pension.
  - Table `DroitsReversion`, une ligne par (bénéficiaire, défunt) : part, montant avant ressources, revalorisé, et date où il devient définitif. Elle porte aussi les droits en attente des 55 ans. Le montant revalorisé est celui d'avant le maximum ; s'il a été réduit pour ressources à titre définitif, c'est le montant réduit (circulaire 105/90, § 22).
  - `LegislationRg` (étape e), après la liquidation et avant la revalorisation : ouverture au décès ou aux 55 ans, report de la part d'un bénéficiaire décédé, réexamen annuel des ressources jusqu'à la date définitive (périodicité au registre des écarts). Les ressources se calculent avec `bilan()` sur des fenêtres de 3 et 12 mois.
  - Le rejeu à T0 exécute le même module : il produit les réversions des veufs et des veuves de 2020.
  - Sorties : droit propre et réversion séparés dans les agrégats. `departures` et `pension_liq` ne comptent que le droit propre.
  - *Fin* : invariants et audit par recalcul complet ; simulation 2020-2070 à 10⁵ personnes sans échec législatif ; couverture : plusieurs ex-conjoints, décès des deux conjoints la même année, veuvage avant 55 ans.

- [ ] **10. Contrefactuel sur la réversion**
  - Scénario par défaut : suppression du plafond de ressources pour les réversions prenant effet à compter du 1/1/2028.
  - `compare` : les leviers de réversion sont admis comme différence entre scénarios ; colonne `linked` ; pension propre et réversion séparées ; écarts par sexe et génération.
  - Définir le lien par fermeture : époux, ex-époux, partenaire dont les ressources comptent, puis de proche en proche. Mesurer la part de la population liée : si elle est trop large, le test perd son pouvoir et la définition est à resserrer.
  - *Fin* : personnes ni concernées ni liées strictement identiques, pour cette réforme et pour « âge + 1 an » de J1 ; `other` = 0 ; tableau des écarts par génération et par sexe (R = 16) ; défaut volontaire détecté.
  - Commande : `./build/release/microsim compare scenarios/reference.toml scenarios/reversion_sans_plafond.toml --set run.replications=16`.

- [ ] **11. Mesures et clôture**
  - Rejouer `scripts/bench-catala.sh` à 10⁵ personnes. Appliquer à `reversion_rg` et à `DroitsEnfants` les critères de la tâche 12 de J1 (`docs/mesures-catala-J1.md` § 8) : natif seulement si les mesures le justifient.
  - Garde-fou : simulation 2020-2070 à 10⁵ personnes, backend natif, 1 thread, en 12 s au plus (7,74 s à la fin de J1). Au-delà, profiler avant de clore.
  - Relire le registre des écarts, SPEC.md et README.md.
  - Reports vers J3 : pensions complémentaires dans les ressources, minimum contributif, ASPA, indexation des tirages par (risque, k-ième occurrence).
  - *Fin* : CI verte sur le dernier commit ; bilan de clôture inscrit ici.
