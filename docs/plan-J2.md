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

- [ ] **4. Appariement annuel**
  - Colonne `persons::SearchSince` : date d'entrée en recherche, absente sinon. Risque d'entrée selon l'âge, le sexe et les unions passées.
  - Score symétrique par paire : écart d'âge, diplôme, et un bruit Philox propre à la paire. Les paires sont prises par score croissant. Sans égalité de scores, c'est l'unique appariement stable : il ne dépend ni de l'ordre de parcours ni des threads. Départage par identifiants.
  - Interdits : parent et enfant, fratrie, ex-conjoints, mineurs, personnes décédées avant l'union. Couples de même sexe : vivier tiré à l'entrée en recherche.
  - Date de l'union : la plus tardive des deux entrées en recherche.
  - Coût borné par une fenêtre d'écart d'âge ; à mesurer à 10⁵ et 10⁶ personnes.
  - *Fin* : 1 et 4 threads identiques ; stabilité vérifiée par RapidCheck ; effet du retrait d'une personne sur les autres couples mesuré et noté ; journal annuel des appariés et des restants.

- [ ] **5. Ménages et enfants**
  - Écritures de `persons::Household` : mise en couple, séparation, départ des enfants (18 à 28 ans), mineur orphelin rattaché à l'autre parent vivant.
  - `filiations::Upbringing` fixé à la séparation (élevé ou non par l'ex-parent), sur le principe du générateur (`p_raised_by_ex`).
  - Fécondité modulée par la vie en couple. Les cibles d'alignement des naissances restent respectées, à un jumeau près.
  - Nouveaux invariants, avec leurs mutateurs : pas de couple en cours réparti sur deux ménages, pas de mineur seul dans un ménage si un de ses parents vit. Vérifier d'abord que le générateur les respecte.
  - *Fin* : `validate` vert sur 2020-2070 à 10⁵ personnes ; rapport de couverture étendu (familles recomposées, veufs avec mineurs).

- [x] **6. Trimestres pour enfants et salaire annuel moyen réduit**
  - Champ d'application Catala `DroitsEnfants` : par (parent, enfant), trimestres de maternité et d'éducation, naissances avant et après 2010. Sans choix exprimé, tout va à la mère : c'est la règle de L. 351-4 (le modèle suppose qu'aucun couple ne choisit : registre des écarts). Conditions à traiter ou à inscrire au registre : deux ans d'assurance pour chaque parent, résidence avec l'enfant, décès d'un parent avant la majorité, couple de même sexe.
  - `LiquidationRg` reçoit des totaux : trimestres pour enfants (durée, décote, prorata ; jamais les cotisés), et nombre d'enfants au titre desquels la personne **a** une majoration de durée (R. 173-3-2) : salaire moyen sur 24 ou 23 ans pour un effet à compter du 1/9/2026. Un père sans trimestre reste à 25 ans.
  - Reporter dans le natif, `TauxPlein`, le rejeu et l'audit. Vérifier que la propriété P de `engine/departure.hpp` tient à la bascule du 1/9/2026.
  - *Fin* : cas types en Catala et en C++ (0, 1, 2 et 3 enfants ; effets au 1/8/2026 et au 1/9/2026) ; test différentiel exact ; EAD-004 réécrite.
  - *Notes* :
    - **`DroitsEnfants` est une famille du backend à part** (`enfants_rg`, une ligne par couple parent-enfant), en Catala seulement : le natif la délègue, comme l'acquisition. `LotEnfantsRg` fait les totaux par personne, et `LotLiquidationRg::ouvrir` les exige.
    - **Enfants retenus** : ceux nés avant la date d'effet. Seuls des faits antérieurs à cette date comptent, donc le recalcul de l'audit est le même des années plus tard, et les trimestres ne font que croître avec la date essayée.
    - **Qui reçoit** : la mère. Le père survivant qui a élevé l'enfant reçoit l'éducation, si la mère est décédée avant la majorité (naissances à compter de 2010). Parents de même sexe : moitié chacun. Choix des parents, résidence, deux ans d'assurance et père seul : EAD-021.
    - **Quatre leviers** : `trimestres_maternite`, `trimestres_education`, `reduction_annees_sam_un_enfant` et `reduction_annees_sam_plusieurs_enfants`. Les deux derniers sont des années retranchées (1 et 2) : une réforme des 25 ans déplace aussi les 24 et 23 ans.
    - **Propriété P** : elle tient à la bascule. Le nombre d'années du salaire moyen ne joue ni sur la durée ni sur la décote (`tests/engine/test_departure.cpp`, balayage de 2020, 2026 et 2027 avec des mères).
    - **Tests** : cas 12 et 13 de `LiquidationRg`, trois tests de `DroitsEnfants`, repris en C++ sur les deux backends ; départs, pensions et audit dans `tests/legislation/test_enfants_rg.cpp`. Différentiel exact, aussi à 20 000 tirages. Défaut volontaire (24 ans au lieu de 23 dans le natif) : détecté par le cas 12 et par le différentiel. Défaut retiré.
    - **Non-régression** : seules des mères changent. 25 pensions sur 102 ont un autre montant, et 3 mères de plus partent avant fin 2035. Trois des 25 partent plus tôt (de 3 à 5 ans), avec une pension plus basse de 3 à 5 %, car leur carrière est plus courte. Les 22 autres gardent leur date et ont une pension plus élevée. Unions, filiations, naissances et décès sont inchangés. `compare` bouge pour les mêmes personnes.
    - **Défaut ancien corrigé dans `TauxPlein`** : une transition tirée le 31 décembre ouvre un épisode au 1er janvier. Une personne qui partait ce même jour laissait un épisode vide (`EpisodeEmpty`). Les trimestres pour enfants ont fait apparaître le cas (une personne en 2039, test lent à 10⁵ personnes). Elle part désormais en février. La référence n'en est pas changée.
    - **Coût** : simulation 2020-2070 à 10⁵ personnes, natif, 1 thread : 9,0 s, contre 8,9 s pour le code de la tâche 3 mesuré en alternance dans la même séance (médianes de 3 ; garde-fou 12 s). La famille coûte environ 0,2 µs par ligne, donc les totaux sont recalculés à chaque date essayée, sans cache.
    - **Pour la tâche 5** : `filiations::Upbringing` d'un enfant ne doit plus changer après la liquidation d'un de ses parents, sinon l'audit signale un écart de montant.
    - **Pour la tâche 7** : `nombre_enfants_majoration` ≥ 1 est la condition « au moins un trimestre pour enfant » de la surcote parentale. Les 10 % demandent un autre compte, celui des enfants eus.
    - **Pour les tâches 8 et 9** : `DroitsEnfants` ne connaît que le décès de l'autre parent. Pour les droits d'un défunt non retraité, la date d'effet à lui passer reste à choisir.

- [x] **7. Surcote parentale et majoration de 10 %**
  - Surcote parentale : 1,25 % par trimestre cotisé dans l'année qui précède l'âge d'ouverture, 5 % au plus, pour les assurés qui ont la durée requise et au moins un trimestre pour enfant. Condition : âge d'ouverture d'au moins 63 ans (L. 351-1-2-1), donc natifs à compter du 1/4/1965 dans le droit actuel. La condition se code sur l'âge, pas sur la génération : « âge + 1 an » élargit la population concernée. Le compte ne connaît que des totaux annuels, comme pour EAD-010.
  - Majoration de 10 % à partir de trois enfants eus, sans condition d'éducation pour la filiation directe (circulaire CNAV n° 2022-26, § 2.1), calculée surcote comprise (§ 3.2). Les enfants du conjoint élevés neuf ans ne sont pas suivis : registre des écarts.
  - **Maximum de la pension** (EAD-014, à lever) : 50 % du PASS, avant la surcote. **Durée arrêtée au dernier trimestre civil** précédant l'effet (EAD-017, à lever ; R. 351-1). Les deux changent les sorties, natif et référence compris : un commit chacun.
  - Montants à conserver pour la réversion, revalorisés avec le total, avant maximum et hors 10 % : la pension de base (`pensions::BaseAmount`), sa part de surcote, et ce qu'elle vaudrait à 50 % (défunt parti avec décote, R. 353-6). Colonnes ou recalcul depuis les droits : à choisir ici.
  - *Fin* : cas types, dont l'exemple chiffré de la circulaire (600 + 22,50 + 62,25 €) ; test différentiel exact ; audit étendu à la nouvelle colonne.
  - *Notes* :
    - **Maximum** : `LiquidationRg` reçoit le plafond de l'année d'effet (`plafond_annuel`, tiré de `BaremesRg` par l'adaptateur). La pension avant surcote est ramenée à 50 % de ce plafond, puis viennent la surcote et les 10 %. La comparaison n'est pas refaite à chaque revalorisation : EAD-014 est réduite à ce point, pas levée. Avec les barèmes du modèle, le maximum ne joue jamais : une carrière entière au plafond donne de 91 à 98 % du maximum après 2020.
    - **Arrêt du compte** : `arret_du_compte` et `fenetre_acquisition` (`adaptation_rg.hpp`) servent à l'acquisition, à l'audit et à `TauxPlein`. EAD-017 est levée et retirée du registre. La ligne `DroitsRg` d'un départ de janvier à mars existe toujours, avec zéro trimestre et zéro salaire.
    - **Propriété P** : toujours vraie, car l'arrêt du compte ne recule jamais quand la date candidate avance. Le balayage des 12 mois est vert avec la nouvelle règle. Dans un trimestre civil, seuls l'âge et les enfants distinguent encore deux dates.
    - **Surcote parentale** : la surcote court un an avant l'âge d'ouverture, si cet âge, décalage de la réforme compris, est d'au moins 63 ans et si `nombre_enfants_majoration` ≥ 1. Un né en mars 1965 (62 ans et 9 mois) y entre sous « âge + 1 an » : cas 15.
    - **Majoration de 10 %** : `DroitsEnfants` rend `enfant_ne`, d'où `MajorationsEnfantsRg::eus` (enfants eus, élevés ou non). Écarts : enfants du conjoint (EAD-022), enfant né après la date d'effet (EAD-023).
    - **Montants pour la réversion : des colonnes**, `BaseAmount`, `SurcoteAmount` et `BaseAmountTauxPlein`, revalorisées avec `MonthlyAmount`. Un recalcul demanderait à chaque décès de reliquider puis de refaire toutes les revalorisations. `LotServiceRg` n'envoie que les montants distincts d'une pension. L'audit les recalcule (`PensionComponentsMismatch`) ; deux invariants s'ajoutent (77 et 78).
    - **Leviers** : `taux_maximum_pension`, `age_ouverture_surcote_parentale`, `anticipation_surcote_parentale`, `nombre_enfants_majoration_pension`, `taux_majoration_enfants`.
    - **Tests** : cas 14 à 17 en Catala, repris en C++ sur les deux backends, dont les exemples des circulaires n° 2018-04 (1 634,50 + 347,33 = 1 981,83 €) et n° 2022-26 (600 + 22,50 + 62,25 €, et 1 655,50 € majorés à 1 821,05 €). Différentiel exact, aussi à 20 000 tirages. Défauts volontaires : « plus de 63 ans » au lieu d'« au moins » dans le natif, détecté par le cas 15 ; surcote non revalorisée, détectée par la référence. Le différentiel manquait le premier à 100 tirages : son générateur vise maintenant cette zone, et le trouve 4 fois sur 6.
    - **Non-régression** : maximum, aucun effet. Arrêt du compte, 15 pensions sur 105 changent, toutes d'effet en février ou mars ; sept de ces départs passent au 1er avril. Surcote parentale et 10 %, 33 pensions augmentent sans changer de date : 28 de 10 % (trois enfants eus) et six mères par la surcote parentale, dont une a aussi les 10 %.
    - **Coût** : simulation 2020-2070 à 10⁵ personnes, natif, 1 thread : 8,3 à 8,8 s (garde-fou 12 s).
    - **Pour la tâche 8** : la réversion part de `BaseAmount` + `SurcoteAmount`, ou de `BaseAmountTauxPlein` si le défunt est mort avant l'âge du taux plein automatique (une pension avec décote n'a pas de surcote). Le minimum, le maximum et les 10 % du survivant restent à appliquer. Pour un défunt sans pension, `arret_du_compte(date du décès)` donne la fin du compte. La pension du survivant hors 10 % est `BaseAmount` + `SurcoteAmount`, sauf si le maximum a joué.
    - **Pour la tâche 9** : ces montants ne sont plus revalorisés après le décès du titulaire, comme `MonthlyAmount`. Si le survivant attend ses 55 ans, c'est à `DroitsReversion` de porter le montant et de le revaloriser. Une ligne de réversion devra remplir les trois colonnes, et `LotServiceRg` rend au plus un échec par personne pour des lignes consécutives.

- [x] **8. Réversion en Catala**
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
  - *Notes* :
    - **Interface** : `reversion_rg` prend une ligne par (bénéficiaire, défunt, date de calcul). Une date de calcul égale à la date d'effet est une ouverture (ressources sur 3 puis 12 mois) ; plus tard, c'est une révision (3 mois seulement). Le résultat donne un statut : `Entiere`, `Reduite`, `EffetTropTot` (avec la première date d'effet possible) ou `RessourcesTropElevees` (rejet à l'ouverture, suspension à la révision).
    - **Assuré mort sans pension** : `LiquidationRg` reçoit la date du décès (`date_deces`) plutôt qu'un simple « taux plein d'office ». Elle donne le taux plein, ouvre le droit avant l'âge et arrête la surcote au décès. EAD-006 n'est pas levée : l'inaptitude donne le taux plein, mais pas l'ouverture avant l'âge.
    - **Mariages** : une liste par défunt (format CSR), en mois entiers de date à date. L'appelant n'y met que les ayants droit vivants : c'est ainsi que se fait le report de part.
    - **Ordre du calcul** : réduire avant ou après le maximum donne le même montant pour une seule réversion. L'ordre compte pour la revalorisation, qui porte sur le montant d'avant le maximum.
    - **Leviers** : `plafond_ressources_reversion` (`applique` ou `supprime`), `taux_reversion`, `age_reversion`, `heures_smic_plafond_reversion`, `coefficient_menage_reversion`, `abattement_activite_reversion`, `taux_majoration_reversion`. Ils ne valent que pour les réversions prenant effet à compter de `reversion_effet_a_partir_du`, obligatoire, un 1er janvier après T0. Les leviers communs avec la pension propre (maximum, 10 %, âge d'annulation de la décote, décalage de l'âge) s'appliquent aussi à la réversion.
    - **Barèmes** : le minimum et le plafond des 11,1 % sont des séries datées au jour, avec la valeur en vigueur à une date (`montant_en_vigueur`). La simulation les projette sur les prix depuis 2020 (EAD-015).
    - **Tests** : 14 cas types en Catala, repris en C++ sur les deux backends. Plafonds seul et ménage et maximum égaux aux valeurs de la CNAV, de 2014 à 2026. Exemples des circulaires n° 2005-17, 2010-15 et 2022-26 retrouvés, à deux exceptions : 169,07 € au lieu de 169,06 € (la circulaire tronque le plafond mensuel, EAD-013) et l'exemple du § 3.6 de la circulaire 2022-26, faux dans le texte. Différentiel de `LiquidationRg` exact, aussi à 20 000 tirages, avec un quart d'assurés morts sans pension ; surcote non arrêtée au décès dans le natif : détectée.
    - **Non-régression** : seul `scenario-defaut.toml` change (huit leviers).
    - **Écarts** : EAD-024 (ressources incomplètes, répartition entre réversions), EAD-025 (dispositifs absents), EAD-026 (demande immédiate), EAD-027 (lectures).
    - **Pour la tâche 9, montants** : passer `BaseAmount`, `BaseAmountTauxPlein` et `SurcoteAmount` du défunt, revalorisés jusqu'à la date de calcul ; le module choisit entre les deux premiers selon l'âge au décès. Pour un défunt sans pension, appeler d'abord `liquidation_rg` avec `date_deces`, l'effet de la réversion et un compte arrêté à `arret_du_compte(date du décès)`.
    - **Pour la tâche 9, ressources** : hors réversions et hors majorations de 10 %. Les revenus d'activité postérieurs à `debut_abattement_activite(naissance)` vont dans `activite_abattable`. Avec plusieurs réversions, deux appels : le premier donne chaque `montant_avant_ressources`, le second reçoit la somme des autres dans `autres_reversions`.
    - **Pour la tâche 9, dernière révision** : `date_definitive` est absente tant que des droits propres restent à demander. Ensuite, l'état passe à `DefinitiveEntiere`, ou à `DefinitiveReduite` avec `montant_apres_ressources` revalorisé. La majoration de 11,1 % reste à recalculer après cette date, car elle dépend de l'âge et du total des pensions. Restent à décider : la nouvelle demande après un rejet, et le sort d'une réversion suspendue à la date définitive.
    - **Pour la tâche 10** : `plafond_ressources_reversion = "supprime"` et `reversion_effet_a_partir_du = 2028-01-01`. Une réversion ouverte avant 2028 garde le plafond à chaque révision.

- [x] **9. Réversion dans la simulation**
  - `PensionKind::Reversion` ; colonne `pensions::Origin` (assuré d'origine, soi-même en droit propre) ; clé d'unicité étendue ; âge minimal selon le type de pension.
  - Table `DroitsReversion`, une ligne par (bénéficiaire, défunt) : part, montant avant ressources, revalorisé, et date où il devient définitif. Elle porte aussi les droits en attente des 55 ans. Le montant revalorisé est celui d'avant le maximum ; s'il a été réduit pour ressources à titre définitif, c'est le montant réduit (circulaire 105/90, § 22).
  - `LegislationRg` (étape e), après la liquidation et avant la revalorisation : ouverture au décès ou aux 55 ans, report de la part d'un bénéficiaire décédé, réexamen annuel des ressources jusqu'à la date définitive (périodicité au registre des écarts). Les ressources se calculent avec `bilan()` sur des fenêtres de 3 et 12 mois.
  - Le rejeu à T0 exécute le même module : il produit les réversions des veufs et des veuves de 2020.
  - Sorties : droit propre et réversion séparés dans les agrégats. `departures` et `pension_liq` ne comptent que le droit propre.
  - *Fin* : invariants et audit par recalcul complet ; simulation 2020-2070 à 10⁵ personnes sans échec législatif ; couverture : plusieurs ex-conjoints, décès des deux conjoints la même année, veuvage avant 55 ans.
  - *Notes* :
    - **Un seul cycle, deux appelants** : `legislation/reversion_rg.*` avance d'une année un ensemble de droits. Le module (étape e, donc aussi le rejeu) part des lignes de `DroitsReversion` ; l'audit repart du premier décès, sur des droits propres recalculés. Il vérifie donc ce que le module stocke et relit d'une année sur l'autre, pas les règles du cycle elles-mêmes : celles-ci sont couvertes par `test_reversion_simulation.cpp`, avec des montants calculés à la main.
    - **Dossiers** : un par personne mariée un jour au défunt et vivante le 1er du mois suivant, si le défunt avait une pension ou au moins un trimestre. Tout se déduit des dates des tables `Unions` et `Persons` ; le ménage n'est jamais lu.
    - **Colonnes non retenues** : la part et le montant avant ressources prévus par la tâche ne sont pas stockés. La part se déduit des unions, le montant se recalcule ; les stocker aurait fait deux sources à garder d'accord. La table porte les montants du défunt revalorisés, le montant réduit à titre définitif, et `ServiAnnee` (mensualités de la dernière année, car le montant change en cours d'année).
    - **Rejet et suspension** (les deux choix laissés par la tâche 8) : nouvelle demande chaque 1er janvier après un rejet ; réversion suspendue à la date définitive éteinte pour toujours. EAD-029.
    - **Veufs de 2020** : aucune réversion avant le 1/1/2014, où les droits plus anciens s'ouvrent avec le droit en vigueur. EAD-028.
    - **Compte d'un assuré mort sans pension** : arrêté au dernier trimestre civil avant le décès, comme pour un départ. La ligne `DroitsRg` de l'année du décès change donc, seul effet de la tâche sur les droits propres.
    - **« Non-concerné identique » reformulé** : la réforme de l'âge change la pension d'un conjoint survivant. Dans `test_paired.cpp`, l'identité bit à bit vaut pour les personnes ni concernées ni unies un jour à un concerné. Pour une personne non concernée mais liée, tout sauf la réversion reste identique au bit près. Monte Carlo : D = 0 exact pour l'âge et la pension à la liquidation des générations 1950-1964 ; leur pension cumulée suit la règle des générations concernées (variance divisée par 4 au moins).
    - **Couverture** (`reversion_coverage`, 10⁴ personnes, 2020-2070) : ouvertures l'année du décès 1 168, veuvages avant 55 ans 181, plusieurs ayants droit 68, reports de part 71, plusieurs réversions 109, défunts sans pension 308, rejets puis ouverture 115, réductions définitives 806, extinctions 6, couples morts la même année 18.
    - **Coût** (10⁵ personnes, natif, 1 thread) : simulation 9,65 à 9,93 s sur trois mesures, contre 8,3 à 8,8 s avant la tâche. `reversion_rg` : 235 649 lignes, 1,51 s, soit 6,4 µs par ligne en Catala.
    - **Non-régression** : pensions de droit propre identiques, une par une et année par année. Changent : 27 réversions ajoutées dans `run-reference`, 9 lignes `droits_rg` d'années de décès, 3 colonnes d'agrégats, la pension cumulée de 17 personnes. `scenario-defaut.toml` : la table `droits_reversion` parmi les panels possibles.
    - **Pour la tâche 10** : le recalcul d'une réversion ne lit que la pension propre du bénéficiaire, du défunt et du partenaire du moment, plus les décès des autres ayants droit. Les réversions du partenaire ne comptent pas : l'effet d'une réforme s'arrête donc au premier degré, et la fermeture de proche en proche n'est pas nécessaire tant que cela reste vrai. `linked_to_concerned` (`test_paired.cpp`) est cette définition courte. Pour une réversion, `divergence_date` est la date d'effet du droit, pas celle du premier montant différent. `pension_cumul` mêle droit propre et réversion : à séparer.
    - **Pour la fusion avec les tâches 4 et 5** : une union qui commence le jour du calcul ne compte pas, pour que l'audit retrouve le même ménage plus tard. La situation « survivant remis en couple » (`SurvivantEnMenage`) est à zéro sur cette branche ; après la fusion, retirer l'exception dans `test_simulate_full.cpp`. Référence à régénérer et à relire.

- [ ] **10. Contrefactuel sur la réversion**
  - Scénario par défaut : suppression du plafond de ressources pour les réversions prenant effet à compter du 1/1/2028.
  - `compare` : les leviers de réversion sont admis comme différence entre scénarios ; colonne `linked` ; pension propre et réversion séparées ; écarts par sexe et génération.
  - Définir le lien par fermeture : époux, ex-époux, partenaire dont les ressources comptent, puis de proche en proche. Mesurer la part de la population liée : si elle est trop large, le test perd son pouvoir et la définition est à resserrer.
  - *Fin* : personnes ni concernées ni liées strictement identiques, pour cette réforme et pour « âge + 1 an » de J1 ; `other` = 0 ; tableau des écarts par génération et par sexe (R = 16) ; défaut volontaire détecté.
  - Commande : `./build/release/microsim compare scenarios/reference.toml scenarios/reversion_sans_plafond.toml --set run.replications=16`.
  - *Notes* (préparation, avant la fusion avec les tâches 4 et 5 ; la case reste ouverte) :
    - **Lien retenu** (`ReformScope`, `output/paired.hpp`), lu dans la population de référence :
      - *concerné* : pour l'âge, né à compter de la génération visée ; pour la réversion, titulaire d'un droit pas encore ouvert à la date de la réforme, s'il y vit encore ;
      - *lié* : a un droit à réversion dont le défunt est visé par la réforme de l'âge, ou dont un partenaire l'est, si l'union n'est pas close au premier jour du mois suivant le décès.
    - **Pas de fermeture de proche en proche** : `reversion_rg.cpp` ne lit que trois pensions propres (bénéficiaire, défunt, partenaire du moment), et aucune réversion d'une autre personne (EAD-028). Les parts entre ayants droit, et leur report, ne dépendent que des dates de mariage et de décès. L'effet s'arrête donc au premier degré, et une réforme de la réversion ne lie personne. Si une règle lit un jour la réversion d'autrui, la relation est à refermer. La définition vaut pour les unions formées pendant la simulation : elle lit les dates des unions, pas le ménage de 2020.
    - **Cas types** (`test_reversion_simulation.cpp`) : deux ayants droit d'un même défunt, report de part, ressources du ménage, séparation avant le décès, second degré, champ de la réforme au jour près.
    - **Part liée sans être concernée** (R = 16, 217 257 personnes) : « âge + 1 an » 0,39 % (856 personnes, dont 199 changent), à côté de 72,5 % de concernés ; fin du plafond 0 %, à côté de 6,1 % de concernés. Restent 58 877 et 204 060 personnes ni concernées ni liées, toutes identiques ; `other` = 0.
    - **Défaut trouvé par cette mesure** : une personne morte le 1/1/2028 était touchée sans être comptée concernée. La législation la tient pour vivante ce jour-là (`vivant_le`), le champ ne le faisait pas. Corrigé, avec un cas type.
    - **Défauts volontaires**, retirés ensuite : partenaire oublié dans le lien, et réversions déjà ouvertes oubliées dans le champ : détectés par le test sur 10⁴ personnes. Réversion du partenaire ajoutée aux ressources (second degré) : **non détectée** par ce test, la situation étant trop rare ; détectée par le cas type du second degré, réécrit pour cela.
    - **Tableau provisoire** (R = 16, `run.replications=16`, à refaire après la fusion). Réversion cumulée 2020-2070 par tête de la génération, bénéficiaire ou non, en euros constants ; écart = réforme − référence, ± une erreur type entre réplications. La pension propre ne change pour personne. Regroupé par décennie depuis `paired/individuals.parquet` ; les moyennes de `by_generation.parquet`, année par année et par sexe, ont été recoupées.

    | Génération | F : concernées (%) | F : réversion de référence | F : écart | H : concernés (%) | H : réversion de référence | H : écart |
    |---|---|---|---|---|---|---|
    | 1920-1929 | 0,7 | 6 003 | 123 ± 25 | 0,1 | 3 198 | 19 ± 15 |
    | 1930-1939 | 5,6 | 11 438 | 1 550 ± 172 | 2,0 | 6 975 | 297 ± 49 |
    | 1940-1949 | 12,6 | 17 358 | 4 875 ± 313 | 7,3 | 10 683 | 1 493 ± 149 |
    | 1950-1959 | 16,0 | 21 274 | 4 293 ± 228 | 10,7 | 13 150 | 1 652 ± 97 |
    | 1960-1969 | 19,0 | 20 940 | 5 040 ± 215 | 11,7 | 11 493 | 2 294 ± 140 |
    | 1970-1979 | 21,4 | 21 108 | 4 856 ± 280 | 13,7 | 11 319 | 2 577 ± 143 |
    | 1980-1989 | 15,3 | 13 333 | 3 285 ± 138 | 9,8 | 7 779 | 1 446 ± 151 |
    | 1990-1999 | 5,6 | 3 512 | 1 140 ± 107 | 3,3 | 1 932 | 486 ± 60 |
    | 2000-2009 | 0,2 | 70 | 83 ± 33 | 0,1 | 58 | 12 ± 11 |
    | Toutes | 7,6 | 8 579 | 1 931 ± 40 | 4,6 | 4 858 | 806 ± 29 |

    - **Lecture** : la réversion cumulée augmente de 20 % (femmes 22,5 %, hommes 16,6 %). 3,2 % des personnes touchent davantage. Les générations 1910 changent à peine, celles d'après 2010 pas du tout sur l'horizon. Les unions de 2020 évoluent (mariage, séparation, veuvage), mais aucune ne se forme : ni remise en couple, ni union nouvelle.
    - **Sorties** : `pension_cumul` ne compte de nouveau que le droit propre ; `reversion_cumul` s'ajoute ; `linked` par personne ; effectifs concernés, liés et bénéficiaires dans les agrégats ; `sex` dans `by_generation`. Une réversion dont seules les mensualités passées diffèrent est désormais classée `legislation_only`.
    - **Non-régression** : colonnes ajoutées à deux tables de `compare-aod_plus_1an` ; la pension cumulée des 17 personnes changées par la tâche 9 retrouve exactement ses valeurs d'avant. Rien d'autre ne change.
    - **À refaire après la fusion** :
      1. régénérer `tests/golden/` et relire l'écart (unions, `persons`, réversions, agrégats) ;
      2. remesurer la part liée : les unions nouvelles l'augmentent, surtout pour « âge + 1 an » ;
      3. refaire le tableau et sa lecture ;
      4. retirer l'exception `SurvivantEnMenage` dans `test_simulate_full.cpp`, et le commentaire de `coverage.hpp` ;
      5. relancer les tests appariés des deux réformes, et ajouter un cas type d'union formée après le décès, avec un partenaire visé ;
      6. relire l'argument du premier degré si la tâche 5 fait lire le ménage à la législation.
  - *Fusion* (estimée en comparant les lignes modifiées de part et d'autre depuis `bdc8471` ; aucune fusion essayée ; `main` à `cdb97f1`, tâche 4 seule) :
    - **Conflits de texte probables**, tous par ajouts voisins, à garder des deux côtés : `enums.hpp`, `schema.hpp`, `types.hpp`, `validate.hpp`, `validate.cpp`, `tests/support/golden.cpp`, `tests/support/mutators.cpp`, `docs/ecarts-au-droit.md` (EAD-020 avant EAD-021), `docs/scenarios.md`.
    - **À renuméroter** : `ViolationEntity` vaut 8 des deux côtés (`MatchingLog` et `DroitsReversion`), de même que le rang 8 de `EntityRef` et son `static_assert`. Les numéros d'invariants ne se recouvrent pas.
    - **Sans conflit de texte, à vérifier** : nombre de fichiers attendu dans `test_run.cpp` ; ordre des modules dans `sim_profile.cpp` et `test_simulate_full.cpp` ; égalités d'unions ajoutées par `main` à `check_pair` dans `test_paired.cpp`, à reprendre dans `check_reversion_pair`.
    - **Référence** : `run-reference/persons.csv` est en conflit ; régénérer plutôt que résoudre à la main.
    - La tâche 5 n'est pas encore sur `main` : ses conflits ne sont pas estimés.

- [ ] **11. Mesures et clôture**
  - Rejouer `scripts/bench-catala.sh` à 10⁵ personnes. Appliquer à `reversion_rg` et à `DroitsEnfants` les critères de la tâche 12 de J1 (`docs/mesures-catala-J1.md` § 8) : natif seulement si les mesures le justifient.
  - Garde-fou : simulation 2020-2070 à 10⁵ personnes, backend natif, 1 thread, en 12 s au plus (7,74 s à la fin de J1). Au-delà, profiler avant de clore.
  - Relire le registre des écarts, SPEC.md et README.md.
  - Reports vers J3 : pensions complémentaires dans les ressources, minimum contributif, ASPA, indexation des tirages par (risque, k-ième occurrence).
  - *Fin* : CI verte sur le dernier commit ; bilan de clôture inscrit ici.
