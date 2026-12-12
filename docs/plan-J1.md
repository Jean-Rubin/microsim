# Plan du jalon J1 : squelette de bout en bout

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches.

Une tâche n'est close que si trois conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe ;
3. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

Le choix des tâches 1 et 2 est délibéré : ce sont les incertitudes techniques (Catala, génération aléatoire) qui se lèvent en premier.

---

- [x] **0. Mise en route**
  - Faire compiler le squelette avec GCC et Clang, et passer la CI au vert.
  - Ajouter `LICENSE` : texte officiel Apache-2.0, récupéré sur apache.org, sans le retaper.
  - Vérifier que le hook `Stop` bloque bien la fin de tour en cas d'erreur.
  - *Fin* : CI verte ; démonstration du hook (introduire une erreur, constater le blocage, l'enlever).
  - *Notes* :
    - En local, GCC 13 + TSan plantait au démarrage (« unexpected memory mapping ») à cause de la forte entropie ASLR des noyaux récents. Les tests TSan passent donc par `setarch -R` (`CROSSCOMPILING_EMULATOR` dans `tests/CMakeLists.txt`). Clang 18 et GCC 14 n'en ont pas besoin, mais ce réglage ne les gêne pas.
    - Vérifié : en local, GCC 13 et Clang 18 × dev, tsan et release ; en CI (run 48912458323), GCC 14 et Clang 18 × dev, tsan et release.
    - `LICENSE` provient de https://www.apache.org/licenses/LICENSE-2.0.txt (sha256 `cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30`).
    - Hook démontré avec une conversion `size_t` → `int` volontaire : `-Werror=conversion` fait échouer la compilation, le script sort avec le code 2 et la fin de tour est bloquée ; une fois l'erreur retirée, il sort avec le code 0.

- [x] **1. Outillage Catala**
  - Installer Catala (opam) et Clerk, et documenter la procédure exacte dans `legislation/README.md`.
  - Rédiger `docs/catala-aide-memoire.md` : un résumé, dans nos propres mots, de la syntaxe française utile au projet, à partir de la documentation officielle. Pas une copie.
  - Écrire un champ d'application trivial avec un cas type, le compiler en C, l'appeler depuis un test C++ par un adaptateur minimal.
  - Noter dans `docs/mesures-catala-J1.md` les premières observations : forme de l'interface C générée, runtime, dépendances (GMP ?), état global éventuel.
  - *Fin* : `clerk test` vert ; test C++ `[fast][legislation]` vert, qui appelle le code compilé.
  - *Notes* :
    - Versions : opam 2.6.1 (binaire officiel : la documentation Catala exige opam ≥ 2.2, Ubuntu 24.04 fournit 2.1.5), OCaml 4.14.2, Catala et Clerk 1.3.2 (un seul paquet opam). GMP (`libgmp-dev`) et `pkg-config` sont des paquets système. Procédure dans `legislation/README.md`.
    - Choix : le C est généré à la compilation (`cmake/catala.cmake` appelle `clerk build` vers `build/<preset>/catala/`), jamais versionné. `cmake/catala.cmake` refuse une autre version de Catala.
    - Essai technique : `legislation/essais/essai_c.catala_fr` (pas du droit), 3 cas types Clerk, adaptateur `src/legislation/essai_c.cpp`, 3 tests C++ `[fast][legislation]` (dont la redéfinition d'un `contexte` et la remontée d'une erreur Catala).
    - Constats (détail dans `docs/mesures-catala-J1.md`) :
      - les `contexte` sont exposés dans l'interface C sous forme d'entrées optionnelles, ce qui confirme SPEC.md § 7.5 ;
      - le runtime n'est pas sûr en multi-thread : un `mpz_t` global (`zconst_100`) est réinitialisé à chaque appel, et le plantage est reproduit avec 4 threads. Un correctif et deux issues sont rédigés pour l'amont, pas encore publiés ; le choix entre threads et processus se fera à la tâche 12 ;
      - deux défauts du runtime sont neutralisés de façon ciblée : une fuite de 8 octets dans `catala_init` (suppression LSan) et l'arithmétique sur un pointeur nul dans `catala_malloc` (`-fno-sanitize=pointer-overflow` sur la seule bibliothèque Catala).
    - Arrondi de l'argent constaté : au centime le plus proche, égalité loin de zéro, à chaque multiplication.
    - Clang 18 ne fournit pas `std::expected` avec libstdc++ (`__cpp_concepts` = 201907). La CI passe à Clang 19 ; elle installe aussi opam et Catala (cache de `~/.opam`) et lance `clerk test` puis `clerk test --backend c`.
    - Vérifié en local :
      - `scripts/check-full.sh` avec GCC 13 (dev, tsan, release, `clerk test` sur l'interpréteur et en C) ;
      - Clang 19 × dev, tsan et release ;
      - configuration et tests sans `eval $(opam env)`.

- [x] **2. Générateur aléatoire**
  - Intégrer Random123 (Philox) via `cmake/deps.cmake`, en version épinglée.
  - API typée : clé = (graine, module, année), compteur = (`PersonId`, rang de l'événement) → uniforme dans ]0, 1[.
  - *Fin* : tests `[fast][rng]` de déterminisme ; test vérifiant que des flux différents donnent des suites différentes ; test d'indépendance au nombre de threads (OpenMP).
  - *Notes* :
    - Random123 v1.14.0, épinglé par commit (`726a093`), en-têtes seulement : cible `random123` INTERFACE à en-têtes SYSTEM, liée à `microsim_core`. `deps.cmake` est désormais inclus avant `microsim_core` ; Catch2 reste conditionné aux tests. OpenMP par `find_package`.
    - API : `include/microsim/rng/philox.hpp` (Philox4x32-10) et `include/microsim/rng/streams.hpp` (`enum class StreamId`). Disposition des bits documentée en tête de `philox.hpp` :
      - clé = graine (32 bits) | module (16) | année (16) ;
      - compteur = id (32) | rang (32) | bloc de tirages (32) | type d'entité (8, puis 24 bits réservés à 0).
    - Écart au plan de session : l'année ne va que de 0 à 32 767, borne de `std::chrono::year` (`Year{65535}` vaut −1). Le champ de 16 bits couvre tout ce domaine.
    - Extensions par rapport à SPEC.md § 9, ajoutées sans rien changer aux champs prévus : indice de tirage (`ctr[2]`) et type d'entité (`ctr[3]`, personne, ménage ou union). § 9 complété d'une ligne.
    - Uniformes à 52 bits sur la grille (2m + 1) · 2⁻⁵³ : exactes, dans [2⁻⁵³, 1 − 2⁻⁵³], 2 par appel Philox. La variante naïve à 53 bits atteint 1.0 (`static_assert` à l'appui).
    - Garde-fou des identifiants de modules : `stream_name` est un `switch` sans `default`. Démonstration : `Salaires = 4` (doublon de `MarcheTravail`) donne `streams.hpp:40:9: error: duplicate case value` avec GCC 13 ; une fois la valeur remise, la compilation repasse.
    - Valeur figée de `uniform(...)` recalculée indépendamment par un Philox réécrit en Python (validé sur les vecteurs de référence `kat_vectors`, lignes 27 à 29).
    - Graine sur 32 bits : suffisant si les graines sont attribuées (graine de base + réplication). Où placer l'indice de réplication reste à décider à la tâche 10 ; les 24 bits réservés de `ctr[3]` peuvent l'accueillir.
    - TSan et OpenMP : `libgomp` n'est pas instrumentée, d'où un faux positif de GCC + TSan sur le test multi-thread (barrière de fin de région invisible). Choix retenu :
      - avec Clang, Archer (`libarcher_static.a`, lié dans le binaire de test) et une suppression limitée à `libomp` (`tests/tsan_suppressions.cpp`, `called_from_lib:libomp.so.5`) ;
      - sans Archer, 10 avertissements ; avec Archer, 2, internes à `libomp` (verrou initialisé puis pris au démarrage des threads) ; avec la suppression, 0 ;
      - une course volontaire dans un programme OpenMP reste détectée avec la suppression ;
      - avec GCC, les tests `[omp]` sont écartés du preset tsan seulement.
    - Dépendance système : `libomp-19-dev` pour Clang (ajoutée à la CI).
    - Durée du fichier `[rng]` en dev (ASan) : environ 0,65 s, dont 0,29 s pour le contrôle statistique (N = 2²⁰).
    - Vérifié en local :
      - `scripts/check-full.sh` avec GCC 13 : dev 14/14, tsan 13/13 (sans `[omp]`), release 14/14, `clerk test` vert ;
      - Clang 19 × dev, tsan et release : 14/14, avec `libomp` 19.1.1 extrait du paquet Ubuntu, faute de l'avoir installé.

- [x] **3. Tables en colonnes et invariants**
  - Créer les tables de SPEC.md § 4.1 et la fonction `validate(Population)` avec les invariants de SPEC.md § 4.3.
  - Intégrer RapidCheck.
  - *Fin* : tests de propriétés montrant que `validate` accepte les populations valides et rejette chaque violation d'invariant, chaque cas étant construit séparément.
  - *Notes* :
    - Colonnes : une colonne est un type étiquette (`struct BirthDate : Column<Persons, Date> {}`), rangé dans l'espace de noms de sa table (`persons::`, `episodes::`…). `Table<Tag, Col…>` (`include/microsim/table/table.hpp`) est un tuple de vecteurs privés ; on y accède par type (`get<C>()`, `get_mut<C>()`, ou `pop.get<C>()` quelle que soit la table), et la vue renvoyée s'indexe par l'identifiant de la table seulement.
    - Longueur commune garantie par l'API, pas contrôlée à l'exécution :
      - vues de longueur fixe ;
      - `append(Field<C>{v}…)` exige chaque colonne exactement une fois, dans n'importe quel ordre, et réserve toutes les colonnes avant d'en toucher une.
      - Prouvé par des concepts à `false` dans `tests/test_table.cpp` : colonne manquante, en double ou étrangère ; `push_back`/`resize` ; indice nu ou `Id` étranger.
    - Longueur variable par personne : tables en ajout seul, chronologiques par personne. L'accès par personne passe par un index CSR dérivé (`GroupIndex`, tri par dénombrement stable en O(clés + lignes)), construit à la demande et jamais stocké dans `Population`.
    - Droits : une table par régime, longue dans le temps (`DroitsRg` : personne, année, salaire porté au compte, trimestres). Pensions : une table longue (personne, régime, type). SPEC.md § 4.1 mis à jour ; `valider` devient `validate` dans SPEC.md.
    - Nouveaux identifiants : `FiliationId`, `EpisodeId`, `DroitsRgId`, `PensionId`. `Households` n'a aucune colonne en J1 ; sa composition se déduit de `persons::Household`.
    - `validate` (`src/core/validate.cpp`, `microsim_core` devient STATIC) :
      - 37 invariants typés (`InvariantId`), renvoyés tous, triés et dédoublonnés, chacun avec l'entité fautive (`EntityRef`) ;
      - phase A : références ; une ligne à référence cassée est retirée de la phase B, ce qui évite les cascades ;
      - linéaire pour une population valide, O(n log n) au pire ;
      - un `static_assert` vérifie que toute colonne de type `Id` a son contrôle de référence.
    - Bornes de plausibilité (`ValidationBounds`), pas des règles de droit, donc pas d'entrée au registre des écarts.
    - RapidCheck : commit `2c3c436` (master du 5 octobre 2026), via `rc::check`. Sous ctest, `RC_PARAMS="seed=20201 max_success=100 max_size=100"` ; lancé directement, le binaire tire une graine au hasard.
    - Tests (`tests/support/`) :
      - générateur = plan d'entiers bruts + `build()` déterministe, valide par construction ;
      - un mutateur par invariant : greffe d'un fragment valide, cible choisie parmi toutes les lignes éligibles, une seule modification ;
      - propriété : `validate` renvoie exactement `{ (invariant, entité attendue) }` ;
      - `[fast]` : 100 populations, chacune mutée pour un quart des invariants (environ 25 cas par invariant) ;
      - `[slow]` : 100 générations indépendantes par invariant.
      - Coût sous ASan, en Debug : génération environ 1,6 ms, `validate` 0,36 ms ; le fichier `test_validate` met 0,80 s en `[fast]`.
    - Démonstrations (chaque modification retirée ensuite) :
      - contrôle `EpisodeOverlap` désactivé : la propriété échoue (« attendu EpisodeOverlap(2) ; obtenu 0 violation(s) », après 7 tests et 6 réductions) ;
      - `append` sans `persons::Diploma` : « constraints not satisfied » ;
      - `case EpisodeOrder` retiré de `mutate` : `-Werror=switch` ;
      - `RefCheck<episodes::Person>` retiré : `static_assert` « une colonne de type Id n'a pas de contrôle de référence ».
    - Exploration : 5 graines aléatoires × `max_success=1000`, en release, sans contre-exemple.
    - Laissé pour la suite :
      - tâche 4 : colonnes clés en écriture unique, statut d'`append` dans `Reads`/`Writes` et ordre des ajouts ;
      - tâche 5 : générateur de production, historique écrit dans l'ordre chronologique par personne (requis par `EpisodeOrder`), mesure de `validate` sur 10⁵ personnes ;
      - tâche 6 : état courant, « toute personne vivante a un épisode en cours », cache des index, appel de `validate` après chaque année ;
      - tâche 9 : « droits = acquisition(épisodes) », âge minimal légal par génération, cohérence épisode `Retirement` ↔ pension ;
      - J2 : réversion.
    - Vérifié en local :
      - `scripts/check-full.sh` avec GCC 13 : dev 24/24, tsan 23/23 (sans `[omp]`), release 24/24, `clerk test` vert ;
      - Clang 19 × dev, tsan et release : 24/24, avec `libomp` 19.1.1 extrait du paquet Ubuntu.

- [ ] **4. Registre des modules**
  - Déclarations `Reads<…>` / `Writes<…>` et registre `constexpr` qui détecte les conflits d'écriture et les lectures avant production.
  - *Fin* : des `static_assert` positifs ; des cas négatifs démontrés par des *concepts* évalués à `false` (même technique que `test_types.cpp`).

- [ ] **5. Générateur de population synthétique (phase 1, sans droits)**
  - Personnes, ménages, unions, filiations, historique d'épisodes jusqu'à T0 = 2020.
  - *Fin* : `validate` passe sur 10⁵ individus générés, avec plusieurs graines (test `[slow]`) ; temps de génération mesuré.

- [ ] **6. Moteur temporel**
  - Épisodes emploi / chômage en risques concurrents constants par morceaux, traités par tours (SPEC.md § 3.2).
  - Mortalité et naissances.
  - *Fin* :
    - durées simulées conformes aux lois théoriques (test statistique à graine fixée) ;
    - `validate` passe après chaque année ;
    - résultats identiques en 1 et N threads.

- [ ] **7. Alignement démographique**
  - Mise à l'échelle des risques par cellule, sur des cibles fictives.
  - *Fin* : totaux alignés sur les cibles à la tolérance fixée ; nombres aléatoires communs préservés.

- [ ] **8. Régime général simplifié en Catala**
  - Acquisition : trimestres et salaires portés au compte.
  - Liquidation : salaire annuel moyen, taux, décote / surcote, proratisation.
  - Adaptateur `LegislationBackend` par lot (SPEC.md § 7.2).
  - Registre des écarts au droit à jour.
  - *Fin* : au moins 6 cas types (skill `cas-type`), dont des cas limites aux seuils, verts en Catala et en C++.

- [ ] **9. Bilan annuel, droits rejoués, départ au taux plein**
  - Droits à T0 obtenus en rejouant l'acquisition sur les épisodes passés ; pensions des retraités de 2020 obtenues en rejouant la liquidation.
  - Module de départ `TauxPlein`.
  - *Fin* : invariant « droits = acquisition(épisodes) » testé ; simulation 2020-2070 complète sur 10⁴ individus.

- [ ] **10. Scénarios et sorties**
  - Lecture TOML (toml++) avec base + surcouches.
  - `microsim run scenario.toml`.
  - Sorties Parquet (Arrow) et manifeste (hash git, hash des paramètres, graine, version Catala).
  - *Fin* : deux exécutions avec le même scénario produisent des sorties identiques octet pour octet (hors horodatage du manifeste).

- [ ] **11. Premier contrefactuel**
  - Scénario « âge légal + 1 an », exécuté avec la référence en nombres aléatoires communs ; écarts appariés en sortie.
  - *Fin* : un individu non concerné par la réforme a exactement la même trajectoire dans les deux scénarios (test) ; tableau des écarts par génération.

- [ ] **12. Mesures du backend Catala (SPEC.md § 7.4)**
  - Banc d'essai Google Benchmark : débit en mono-thread et multi-thread, allocations, coût de l'arithmétique exacte, redéfinition des variables `contexte`.
  - Synthèse dans `docs/mesures-catala-J1.md`.
  - *Fin* : recommandation argumentée : Catala dans la boucle, ou backend natif validé par test différentiel.
