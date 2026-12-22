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

- [ ] **2. Textes et barèmes**
  - Relire, avec la version et la date d'effet :
    - enfants : L. 351-4, L. 351-12, R. 351-30, L. 351-1-2-1, R. 351-29, décrets n° 2026-699 et n° 2026-700 du 29 juillet 2026 ;
    - réversion : L. 353-1 à L. 353-6, R. 353-1 et suivants, D. 353-1 et suivants ;
    - revalorisation : L. 161-23-1 et L. 161-25, que EAD-018 promettait de relire avant J2.
  - Sources : circulaires en PDF de `legislation.lassuranceretraite.fr`, téléchargeables (Légifrance répond 403). Prérequis système pour les lire : `poppler-utils`.
  - Produire `docs/sources-J2.md` : règle, article, source, date d'effet, « lu » ou « non lu ».
  - **À établir, non trouvé pendant la préparation du plan** :
    - pension d'un assuré mort avant d'avoir liquidé (taux plein d'office ? date du calcul ?), ou parti avec une décote ;
    - maximum de la réversion ;
    - ordre d'application du minimum, du partage, des ressources et des majorations ;
    - effet du remariage du survivant ;
    - texte officiel du salaire annuel moyen sur 24 ou 23 ans, vu seulement dans des sources secondaires.
  - Barèmes en CSV, une source par ligne (`legislation/baremes/`) : minimum de réversion, plafonds de ressources, plafond de la majoration de 11,1 %. Leur projection suit EAD-015.
  - *Fin* : chaque règle des tâches 6 à 8 a un texte lu ou une entrée au registre des écarts ; EAD-018 mise à jour.

- [ ] **3. Vie des unions : mariage, séparation, veuvage**
  - Nouvelle étape `Stage::Unions` entre `Stage::Transitions` et `Stage::DatedEvents` (`engine/schedule.hpp`), avec un module `MarcheMatrimonial` (`engine/matrimonial.{hpp,cpp}` ; `Unions` est déjà l'étiquette de la table). Les skills qui listent les étapes sont mis à jour.
  - La fin d'union par veuvage quitte `Transitions` : un seul module ferme les unions, à la première des deux dates, séparation ou décès.
  - Séparation : risque selon l'ancienneté de l'union et le mariage. Mariage : risque des couples non mariés. Même noyau que J1 (`engine/hazard.hpp`), nouveau flux Philox, tirages indexés par le plus petit `PersonId` du couple.
  - La séparation d'un couple marié vaut divorce à la même date : registre des écarts.
  - *Fin* : durées conformes à la loi (test de Kolmogorov-Smirnov) ; `validate` vert chaque année ; la réforme de l'âge de J1 ne change aucune union.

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

- [ ] **6. Trimestres pour enfants et salaire annuel moyen réduit**
  - Champ d'application Catala `DroitsEnfants` : par (parent, enfant), trimestres de maternité et d'éducation, naissances avant et après 2010. Sans choix exprimé, tout va à la mère : registre des écarts.
  - `LiquidationRg` reçoit des totaux : trimestres pour enfants (durée, décote, prorata ; jamais les cotisés), et nombre d'enfants ouvrant droit au salaire moyen sur 24 ou 23 ans pour un effet à compter du 1/9/2026.
  - Reporter dans le natif, `TauxPlein`, le rejeu et l'audit. Vérifier que la propriété P de `engine/departure.hpp` tient à la bascule du 1/9/2026.
  - *Fin* : cas types en Catala et en C++ (0, 1, 2 et 3 enfants ; effets au 1/8/2026 et au 1/9/2026) ; test différentiel exact ; EAD-004 réécrite.

- [ ] **7. Surcote parentale et majoration de 10 %**
  - Surcote parentale : 1,25 % par trimestre cotisé dans l'année qui précède l'âge d'ouverture, 5 % au plus, pour les assurés qui ont la durée requise et au moins un trimestre pour enfant. Génération concernée : à relire (tâche 2). Le compte ne connaît que des totaux annuels, comme pour EAD-010.
  - Majoration de 10 % à partir de trois enfants eus, sans condition d'éducation pour la filiation directe (circulaire CNAV n° 2022-26, § 2.1), calculée surcote comprise (§ 3.2). Les enfants du conjoint élevés neuf ans ne sont pas suivis : registre des écarts.
  - Colonne `pensions::BaseAmount` (hors 10 %), revalorisée avec le total : la réversion se calcule sur la base.
  - *Fin* : cas types, dont l'exemple chiffré de la circulaire (600 + 22,50 + 62,25 €) ; test différentiel exact ; audit étendu à la nouvelle colonne.

- [ ] **8. Réversion en Catala**
  - Module `legislation/regime_general/rg_reversion.catala_fr` :
    - ouverture : mariage, 55 ans, effet au 1er du mois ;
    - montant : 54 % de la pension de base, minimum proratisé sous 60 trimestres, partage au prorata de la durée des mariages en mois ;
    - ressources : plafond pour une personne seule ou en couple, 3 puis 12 mois, revenus d'activité retenus à 70 %, réduction au dépassement ;
    - majorations de 10 % et de 11,1 % ;
    - date à laquelle le montant devient définitif.
  - `LiquidationRg` reçoit ce que la tâche 2 aura établi pour l'assuré mort avant liquidation, natif compris. Une entrée « taux plein d'office » servirait aussi à lever une partie d'EAD-006.
  - Leviers `contexte` : taux, âge, plafond de ressources, date d'effet de la réforme.
  - `LegislationBackend` gagne `reversion_rg`. Catala seul : le volume est faible, le backend natif délègue.
  - Au registre des écarts : pensions complémentaires (J3), patrimoine, enfant à charge, pension d'invalidité de veuve ou de veuf.
  - *Fin* : au moins 10 cas types (skill `cas-type`), verts en Catala et en C++, dont : 54 et 55 ans, ressources sous et au-dessus du plafond, deux ex-conjoints, décès avant liquidation, survivant remis en couple, minimum au prorata.

- [ ] **9. Réversion dans la simulation**
  - `PensionKind::Reversion` ; colonne `pensions::Origin` (assuré d'origine, soi-même en droit propre) ; clé d'unicité étendue ; âge minimal selon le type de pension.
  - Table `DroitsReversion`, une ligne par (bénéficiaire, défunt) : part, montant avant ressources, revalorisé, et date où il devient définitif. Elle porte aussi les droits en attente des 55 ans.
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
