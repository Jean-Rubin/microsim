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

- [x] **4. Registre des modules**
  - Déclarations `Reads<…>` / `Writes<…>` et registre `constexpr` qui détecte les conflits d'écriture et les lectures avant production.
  - *Fin* : des `static_assert` positifs ; des cas négatifs démontrés par des *concepts* évalués à `false` (même technique que `test_types.cpp`).
  - *Notes* :
    - Fichiers : `include/microsim/engine/` (`access.hpp`, `view.hpp`, `schedule.hpp`, `annual_schedule.hpp`) et `include/microsim/table/table_set.hpp`. `Population` hérite désormais de `TableSet<AllTables>`, sans changer d'API.
    - Accès imposé par la déclaration :
      - un module (`using access = Access<Reads<…>, Writes<…>, ReadsLagged<…>, Appends<…>>`) ne reçoit qu'une `View`, un simple pointeur vers le stockage, jamais la `Population` ;
      - `read<C>` est permis pour Reads, ReadsLagged et Writes ; `write<C>` pour Writes seulement ; `append<T>` pour Appends ; `rows<T>` dès qu'une colonne de T est déclarée ;
      - hors déclaration, la surcharge choisie est `= delete`. Le concept vaut alors `false` (testable), et l'erreur cite la ligne `= delete`, qui porte un commentaire `ERREUR : …`. Un `static_assert` dans le corps aurait été une erreur dure, impossible à tester par concept ;
      - `Writes<C>` donne aussi la lecture ; déclarer C deux fois est refusé.
    - Écriture unique : marqueur `WriteOnce` (`table.hpp`) posé sur les clés et sur les attributs qui définissent la ligne :
      - persons : `Sex`, `BirthDate` ;
      - unions : `PartnerA`, `PartnerB`, `Start` ;
      - filiations : `Parent`, `Child` ;
      - episodes : `Person`, `Start`, `State` ;
      - droits_rg : toutes les colonnes ;
      - pensions : `Person`, `Regime`, `Kind`, `Start`.
      - Aucun module ne peut les écrire : un `GroupIndex` n'est donc invalidé que par un ajout. `Table::get_mut` reste disponible pour le générateur et les mutateurs de test.
    - Étapes : `Stage` a…f (SPEC.md § 2), dans l'ordre strict, chacune au plus une fois.
      - Les modules d'une étape sont indépendants par contrat (ordre indifférent, parallélisables). Le registre interdit, dans une étape : deux écrivains d'une colonne, une lecture de ce qu'un autre écrit, un ajout à une table qu'un autre module déclare.
      - Exécution en J1 : en série, dans l'ordre de déclaration ; le parallélisme est à l'intérieur des modules (OpenMP), sans parallélisme imbriqué.
      - Un test exécute chaque étape dans l'ordre inverse et obtient la même population.
    - Décalage : `ReadsLagged<C>` exige un écrivain dans une étape postérieure, aucun dans une étape antérieure, et C dans `Initial<…>` (sinon pas de valeur la première année). Un `Reads<C>` dont le seul producteur tourne plus tard est refusé (`ImplicitLaggedRead`). Une colonne lue sans producteur doit être initiale. En production, `InitialColumns` = toutes les colonnes du schéma actuel.
    - Ajouts :
      - l'ensemble des lignes n'entre pas dans l'analyse de décalage, car les tables ne font que croître ;
      - au plus un module ajoute à une table donnée par étape, et l'exécution est en série : identifiants déterministes ;
      - non vérifié à la compilation : ne pas garder un `ColumnView` au-delà d'un `append` sur la même table. C'est documenté dans `view.hpp` et le skill ; ASan le détecte en dev.
    - Vérification en deux phases (`schedule.hpp`) :
      - `diagnose<S>()` est `consteval`, sans erreur dure, et sert au concept `ValidSchedule<S>` ;
      - `Scheduler<S>` instancie `schedule_error::<Manquement><Colonne, Modules…>`, dont le `static_assert` porte un message littéral. Les types fautifs apparaissent dans le contexte d'instanciation. GCC 13 n'accepte pas de message calculé (P2741).
      - 11 manquements : `StagesOutOfOrder`, `DuplicateDeclaration`, `WriteToWriteOnce`, `WriteConflict`, `ReadWriteSameStep`, `AppendConflict`, `ImplicitLaggedRead`, `LaggedButProducedEarlier`, `LaggedWithoutWriter`, `LaggedNotInitial`, `NeverProduced`.
    - Identité des types dans `diagnose` : c'est l'indice dans l'« univers » du registre, la liste des types qu'il mentionne. L'adresse d'une variable gabarit, essayée d'abord, échoue avec GCC 13 sous `-fsanitize=undefined` : « `(&type_tag<Income>) == (&type_tag<Alive>)` is not a constant expression ».
    - Exécution : `run_year` déplie les modules à la compilation et les appelle directement, avec `run` `noexcept`. Garanties vérifiées par `static_assert` :
      - `View` de la taille d'un pointeur et trivialement copiable ;
      - exécuteur non polymorphe, et vide quand les modules sont sans état ;
      - `run_year` `noexcept`.
    - Tests :
      - `tests/engine/test_registry.cpp` `[fast][engine]` :
        - registre jouet de 4 modules (`tests/engine/toy_modules.hpp`) ;
        - concepts de vue à `false` ;
        - un registre fautif par manquement, avec `diagnose<S>().kind` vérifié ;
        - trois années calculées à la main ;
        - ordre inversé des modules.
      - `tests/compile_fail/` : trois cas (conflit d'écriture, lecture implicitement décalée, écriture d'une colonne en lecture seule), lancés par `cmake/expect_compile_failure.cmake`. Le témoin sans la faute doit compiler, puis la variante fautive doit échouer avec chaque expression attendue, avec GCC comme avec Clang. Étiquette ctest `compile`, hors du hook.
    - Démonstrations :
      - `ctest --preset dev -L compile` : 3/3. Avec GCC 13, `Reads<Alive>` à la place de `ReadsLagged<Alive>` donne `In instantiation of 'struct microsim::schedule_error::ImplicitLaggedRead<microsim::toy::Alive, microsim::toy::EarningsNoLag, microsim::toy::Mortality>'` puis « static assertion failed: registre : colonne lue avant d'etre produite dans l'annee (lecture implicitement decalee). Declarer ReadsLagged<C> […] ». Clang 19 donne le même message, avec les types dans « due to requirement ».
      - `Writes<episodes::Person>` sur le vrai schéma : `schedule_error::WriteToWriteOnce<microsim::episodes::Person, MovesEpisodes>`, « registre : Writes sur une colonne WriteOnce […] ».
      - Écriture d'une colonne déclarée en `Reads` : avec GCC, « use of deleted function […] write() const [with C = microsim::toy::Age …] » ; avec Clang, « call to deleted member function 'write' ». Les deux citent la ligne `// ERREUR : colonne C absente de Writes du module (lecture seule ?)`.
    - Coût de compilation :
      - `scripts/registry-compile-time.py` génère un registre valide de N modules (4 lectures et 2 écritures au plus par module, étapes en tourniquet) sur K colonnes réparties en 4 tables.
        - Il compare la compilation des mêmes modules appelés à la main (« direct ») et via `Schedule` + `Scheduler`.
        - Options exactes de chaque build ; meilleur de 5 essais ; WSL2.
      - Écart dû au registre, en secondes :

        | N × K | GCC 13 dev | Clang 19 dev | GCC 13 release |
        | :- | -: | -: | -: |
        | 4 × 20 | 0,04 | 0,20 | 0,02 |
        | 15 × 100 | 0,22 | 0,32 | 0,20 |
        | 30 × 100 | 0,60 | 0,46 | 0,48 |
        | 60 × 100 | 0,77 | 0,96 | 0,68 |
        | 30 × 200 | 1,25 | 1,21 | 0,72 |
        | 60 × 200 | 1,60 | 1,79 | 1,33 |

      - Registre jouet : `test_registry.cpp` compile en 2,6 s, contre 0,8 s pour `test_types.cpp` (GCC 13, dev). Ce fichier instancie une vingtaine de registres et inclut Catch2 et la population.
      - Évolution : pour la cible de J1 et au-delà (≈ 30 modules, ≈ 100 colonnes), on attend environ 0,5 s, payées une fois, dans l'unité de traduction qui instancie `Scheduler<AnnualSchedule>`.
        - La croissance est à peu près linéaire en N, plus forte en K : la liste `Initial<…>` entre dans l'univers des types et dans tous les noms instanciés (les informations de débogage coûtent environ 0,8 s à 60 × 200).
        - Si cela gêne, deux leviers : réduire `Initial` aux colonnes réellement lues sans producteur, et confiner l'instanciation du registre à un seul `.cpp`.
      - Pistes essayées sans gain mesurable :
        - registre déclaré comme type nommé plutôt qu'alias ;
        - `__is_same` à la place de `std::same_as` ;
        - concaténation par paquets de 8.
        - Les boucles de `diagnose` ont été rendues linéaires (plages par module et par étape, premier et dernier écrivain par type) ; c'est une garantie pour les grands registres, même si le gain mesuré est faible.
    - Contradictions avec SPEC.md § 11, corrigées :
      - lecture avant production permise si elle est déclarée (`ReadsLagged`) ;
      - règles d'étape plus strictes (lecture et écriture croisées, ajouts exclusifs) ;
      - `System<…>` devient `Access<…>`.
    - Reste ouvert (noté dans SPEC.md § 11, **[Q]**) : SPEC.md § 5.3 et § 10 font choisir les modules par le scénario, à l'exécution, alors que le registre est statique. Parade pressentie pour J3 (`HasardCale`) : un emplacement à variantes, chacune vérifiée, avec un `std::visit` par an.
    - Vérifié en local :
      - `scripts/check-full.sh` avec GCC 13 : dev 29/29, tsan 28/28 (sans `[omp]`), release 29/29, `clerk test` vert ;
      - Clang 19 × dev, tsan et release : 29/29 ;
      - les 29 tests comprennent les 3 tests `compile`.

- [x] **5. Générateur de population synthétique (phase 1, sans droits)**
  - Personnes, ménages, unions, filiations, historique d'épisodes jusqu'à T0 = 2020.
  - *Fin* : `validate` passe sur 10⁵ individus générés, avec plusieurs graines (test `[slow]`) ; temps de génération mesuré.
  - *Notes* :
    - Fichiers :
      - `include/microsim/population/{synthetic.hpp, synthetic_params.hpp, coverage.hpp}` ;
      - `src/population/{synthetic.cpp, synthetic_params.cpp, coverage.cpp}` ;
      - tests : `tests/population/{test_synthetic.cpp, test_coverage.cpp}`, `tests/support/population_equal.hpp`.
    - Le générateur ne passe pas par le registre : il ne tourne dans aucune étape, il produit les colonnes `Initial`. Le skill new-module ne s'appliquait qu'à la nouvelle colonne `unions::MarriageDate`.
    - **Valide par construction**. Unité de génération : le foyer d'origine (un référent vivant à T0, ses conjoints successifs, ses enfants), tiré dans l'ordre causal :
      1. référent ;
      2. unions en chaîne, chacune suivie des enfants qui en naissent ;
      3. enfants du référent seul ;
      4. ménages à T0 ;
      5. épisodes de chaque personne.
      - Chaque date est tirée par inversion dans un intervalle calculé d'avance. Un intervalle vide supprime l'événement avant tout tirage. Aucun rejet, aucun appel à `validate`.
      - Bornes construites avec `add_years`, la fonction même de `validate`.
    - **Décédés conservés** (décision du point 2) :
      - conjoints veufs (`Widowhood`, décès = fin de l'union) et enfants décédés ;
      - ménage = dernier ménage (celui du survivant), épisodes jusqu'au décès ;
      - composition courante d'un ménage = membres vivants (SPEC.md § 4.1).
      - Ajout pour la réversion : `unions::MarriageDate` (optionnelle, pas `WriteOnce`), invariant `UnionMarriageOutOfRange`.
      - Pour la tâche 9 et J2 : le rejeu couvre aussi les décédés ; une pension est « en service » si son titulaire est vivant (déduit). J2 dira s'il faut `pensions::End`.
    - **Épisodes** :
      - contigus de 16 ans jusqu'au décès ou à T0 ;
      - un seul épisode en cours par personne vivante (testé côté générateur, en prévision de la tâche 6) ;
      - études selon le diplôme (sans diplôme : fin à 16-18 ans, d'où des carrières commencées avant 20 ans) ;
      - matrice de transition arbitraire : le chômage indemnisé ne suit qu'un emploi, ce que `check_params` vérifie ;
      - épisodes courts (1 à 120 jours) avec une probabilité de 0,15.
      - Retraite : au 1er du mois, de 62 à 70 ans, obligatoire au-delà de 70 ans. 62 ans majore l'âge légal de toutes les générations parties avant 2020. Pas de départ anticipé : c'est un choix de comportement de la population synthétique, pas une règle de droit simplifiée, donc pas d'entrée au registre des écarts (le générateur ne calcule aucun droit).
    - **Invariants** : 5 de plus, 42 au total.
      - `RetirementBeforeMinAge` et `RetirementNotFirstOfMonth`, sur les épisodes, avec leurs mutateurs ;
      - `UnionMarriageOutOfRange`, avec son mutateur ;
      - `DroitsRgBeforeReplay` et `PensionBeforeReplay`, testés directement et exclus du harnais des mutateurs (`kBeforeReplayInvariants`).
      - Harnais adapté : la greffe gagne un retraité isolé ; les mutateurs qui déplacent les dates d'une union visent des unions non mariées ; `episode_before_birth` écarte les retraites.
    - **Avant rejeu** : type `PopulationBeforeReplay` (`population.hpp`), renvoyé par le générateur, refusé par le moteur.
      - `validate(PopulationBeforeReplay)` = socle commun + tables `DroitsRg` et `Pensions` vides : plus strict, jamais moins.
      - `into_population_for_replay()` est réservé à la tâche 9, qui ajoutera à `validate(Population)` la cohérence droits ↔ épisodes et retraite ↔ pension.
    - **Aléa** : clé (graine, `PopulationSynthetique`, T0), entité `HouseholdId{u}` du foyer d'origine.
      - Rang = personne locale (8 bits) | motif (8 bits, `DrawPurpose`) | séquence (16 bits). `UnitRng` est le seul point de tirage ; `check_params` garantit les bornes (≤ 255 personnes par foyer, ≤ 65 535 épisodes).
      - Ménages principaux 0..U−1, puis ménages secondaires (ex-conjoints, enfants partis) dans l'ordre des foyers.
      - Parallélisme : blocs de 256 foyers en OpenMP (`if (n_chunks > 1)`), puis assemblage en série dans l'ordre des blocs. Test : populations identiques avec 1 et 4 threads, colonne par colonne.
    - **Paramètres** : `SyntheticParams`, avec ses initialiseurs comme jeu par défaut. Lois uniformes bornées, Bernoulli, catégorielles.
      - `check_params` renvoie un `std::expected` ; il vérifie les probabilités, les sommes de la matrice, l'ordre des bornes, l'inclusion dans `ValidationBounds` et les champs du compteur.
      - Pas de TOML (tâche 10).
    - **Couverture** : `coverage(Population)`, observateur indépendant du générateur, 32 cas.
      - Il compte ce qui est dans les tables, occurrences naturelles comprises.
      - Test à la main : comptes exacts pour les 32 cas sur une population construite.
      - Test `[fast]` : chaque cas limite, forcé seul à la probabilité 1, apparaît.
      - Sur 10⁵ personnes, les cas les plus rares (`ParentGapAtMax`, `ParentGapAtMin`, `BirthOnPartnerDeath`) apparaissent de 234 à 282 fois par graine.
    - **Mesures**, avec 31 000 foyers d'origine : environ 110 400 personnes, dont 104 200 vivantes, 72 700 ménages, 30 200 unions, 86 000 filiations et 755 000 épisodes.
      - Release, GCC 13, WSL2, 22 threads logiques :
        - génération : 0,06 s avec 1 thread, 0,04 s avec 2 ou 4 threads, mais 0,1 à 0,3 s avec 22 threads. Au-delà de 4 threads, l'allocation des tampons et l'assemblage en série dominent. C'est un coût ponctuel : pas d'optimisation pour l'instant ;
        - `validate` : 0,02 à 0,07 s (point laissé ouvert par la tâche 3) ;
        - couverture : 0,015 à 0,025 s ;
        - mémoire : 32 Mio de valeurs de colonnes ; pic RSS du processus de test, environ 85 Mio.
      - Dev (ASan + UBSan), par graine : génération 1,3 s, `validate` 1,7 s, couverture 1,1 s ; le test lent dure 16,7 s.
      - Fichiers `[fast]` sous ASan : `test_synthetic` 0,64 s, `test_coverage` 0,2 s. Les petites populations tiennent en un bloc, donc sans équipe de threads, qui coûte cher sous ASan.
    - TSan + GCC : le test lent ouvre une région OpenMP, d'où le faux positif connu de libgomp (vecteur alloué avant la région, lu dans la région). Il porte donc l'étiquette `[omp]`, comme convenu à la tâche 2. Avec Clang + Archer, il passe sous TSan.
    - Démonstrations (chaque modification retirée ensuite) :
      - forçage de l'écart parent-enfant maximal désactivé : `ParentGapAtMax` tombe à 0 sur 3 graines sur 4 (une occurrence fortuite, issue d'un autre cas limite, sur la quatrième), et le test lent comme le test de forçage échouent. Le 29 février, prévu dans le plan de session, ne convenait pas : il apparaît aussi naturellement (environ 1 naissance sur 1 461) ;
      - conjoint admis à 17 ans : la propriété RapidCheck échoue après 19 cas, « 1 violation(s) : UnionPartnerNotAdult(1) » ;
      - `case SingleParent` retiré de `coverage_case_name` : « enumeration value 'SingleParent' not handled in switch [-Werror=switch] ».
    - Vérifié en local :
      - `scripts/check-full.sh` avec GCC 13 : dev 42/42, tsan 39/39 (sans `[omp]`), release 42/42, `clerk test` vert ;
      - Clang 19 × dev, tsan et release : 42/42, avec `libomp` 19.1.1 extrait à nouveau du paquet Ubuntu.

- [x] **6. Moteur temporel**
  - Épisodes emploi / chômage en risques concurrents constants par morceaux, traités par tours (SPEC.md § 3.2).
  - Mortalité et naissances.
  - *Fin* :
    - durées simulées conformes aux lois théoriques (test statistique à graine fixée) ;
    - `validate` passe après chaque année ;
    - résultats identiques en 1 et N threads.
  - *Notes* :
    - Vérifications préalables sur la tâche 5 (sans modification) :
      - couverture : le test `[slow]` exige chaque cas sur 10⁵ personnes vivantes × 4 graines ; minimum observé 234 (`ParentGapAtMax`) ;
      - conjoints décédés avant 2020 : prévus par le schéma et déjà produits (≈ 5 600 par graine) ;
      - `validate` avant rejeu : aucune ligne retirée de `validate.cpp` par la tâche 5.
    - Fichiers :
      - `include/microsim/engine/{hazard, hazard_scales, draws, transition_params, transitions, births, simulate}.hpp` ;
      - `src/engine/{transition_params, transitions, births}.cpp` ;
      - tests : `tests/engine/test_{hazard, transitions, simulate, simulate_threads}.cpp`, `tests/support/engine_support.hpp`.
    - **Temps en jours** : un événement tiré à τ prend effet le jour origine + ⌈τ⌉. Conséquences : jamais d'épisode vide, au plus un événement par jour, survie exacte aux jours entiers. La date de décès est la borne exclusive de la vie (SPEC.md § 3.3).
    - **Risques concurrents, méthode (a)** : un temps latent par risque, indexé par la destination (`draws.hpp` : `DrawIndex` = risque << 8 | sous-indice). Rang = n-ième événement de la personne dans l'année, ≤ 366.
      - Démonstration : la méthode (b) (temps du risque total, cause au prorata), substituée le temps d'un essai, passe les tests KS, χ² et par morceaux, ainsi que le critère « jamais exposé ». Elle échoue en revanche au critère fort : 154 personnes chez qui la cause réformée ne s'est jamais réalisée changent de trajectoire.
      - Décès : une horloge par personne et par année (flux `Mortalite`, rang 0). Les décès et les naissances sont identiques entre référence et réforme du marché du travail (test).
    - **Modules** :
      - `Transitions` (étape a) : décès, entrée dans l'historique au 16e anniversaire, marché du travail par tours, salaire à l'entrée en emploi, veuvage au décès.
      - `Births` (étape b) : au plus deux accouchements par an (`min_gap` ≥ 183 jours), deux emplacements par mère, ajouts en série dans l'ordre canonique, ménage de la mère, second parent = partenaire de l'union en cours si l'écart d'âge est dans les bornes.
      - Risques du nouveau-né l'année suivante : pas de décès l'année de naissance, biais assumé en phase 1.
      - Retraite absorbante, aucune entrée avant la tâche 9.
      - Les modules gardent un pointeur `const` vers `EngineParams` ; `make_annual_scheduler(params)`.
    - **État courant déduit** : dernier épisode de chaque personne, par un balayage des épisodes à chaque année, sans colonne ni cache. Coût inclus dans les mesures ci-dessous ; il ne justifie pas de cache.
    - **Alignement préparé** : `HazardScales` (famille × sexe × âge, 1 par défaut), passé par `YearContext::scales` et appliqué à chaque risque.
    - **Pilote** : `Population::advance_year()`, `simulate(pop, scheduler, options)` → `std::expected<void, YearFailure>` ; `validate` après chaque année par défaut si `!NDEBUG`.
    - **Invariants** : 2 de plus, 44 au total.
      - `EpisodeGap` : carrières continues.
      - `AliveWithoutOpenEpisode` : personne vivante avec un historique, sans épisode en cours.
      - **Écart au plan de session** : l'invariant ne vise que les personnes qui ont déjà un historique, et non « toute personne vivante de 16 ans ou plus ». La version large aurait imposé une carrière à toutes les personnes isolées du harnais de mutation (tâche 3), dont plusieurs mutateurs dépendent. L'entrée au 16e anniversaire est vérifiée par un test du moteur, et `ValidationBounds::history_start_age` n'a pas été ajouté.
      - Harnais adapté :
        - générateur RapidCheck à carrières contiguës, dernier épisode ouvert pour les vivants ;
        - greffe d'un salarié isolé ;
        - cibles restreintes pour `break_reference<episodes::Person>`, `episode_empty`, `episode_after_as_of` (désormais : début repoussé après `as_of`) et `retirement_not_first_of_month` ;
        - deux mutateurs nouveaux.
        - Exploration : 2 graines × `max_success=1000`, sans contre-exemple.
    - **Tests statistiques** (graine 20201, valeurs observées) :
      - KS sur le noyau (N = 20 000) : D = 0,0072 pour un seuil de 0,0138 ;
      - KS de bout en bout sur les durées en jours (N = 4 000, dix 1er janvier traversés) : D = 0,0091 pour un seuil de 0,031 ;
      - χ² des causes (1:2:3) : 0,34 pour un seuil de 13,8 ;
      - survie par morceaux aux jours 182, 366, 500 et 700 : écarts de 0,0007, 0,0075, 0,0014 et 0,0049, pour des tolérances à 4σ de 0,026 à 0,032 ;
      - risque extrême : 360 à 366 événements par personne en 2020, `validate` vide.
    - **Nombres aléatoires communs** : réforme « entrée en chômage indemnisé × 0,5 » sur 2020-2030. Trajectoires identiques pour les jamais exposés et pour toutes les personnes chez qui la cause ne s'est pas réalisée ; décès et filiations identiques pour tous.
    - **Mesures** (10⁵ personnes vivantes en 2020, 2020-2070, release, GCC 13, WSL2) :
      - moteur : 1,42 s avec 1 thread, 0,71 s avec 4, 1,73 s avec 22 (surabonnement) ;
      - `validate` : 1,6 à 1,8 s en tout, sur 51 années ;
      - année la plus lente : 0,05 s ;
      - au plus 7 épisodes ajoutés à une même personne dans une année ;
      - 110 268 personnes et 753 859 épisodes en 2020, 157 360 personnes (dont 73 473 vivantes) et 1 671 750 épisodes en 2071. La population décroît avec la fécondité par défaut, sans importance en phase 1.
    - `docs/ecarts-au-droit.md` : EAD-002, durée d'indemnisation du chômage.
    - Test lent en dev (ASan + UBSan) : 3 min 26 s (moteur 48 s, `validate` 157 s). Mêmes comptes de personnes et d'épisodes qu'en release.
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 56/56, tsan 51/51 (sans `[omp]`), release 56/56, `clerk test` vert. Clang 19 non relancé pour cette tâche.

- [x] **7. Alignement démographique**
  - Mise à l'échelle des risques par cellule, sur des cibles fictives.
  - *Fin* : totaux alignés sur les cibles à la tolérance fixée ; nombres aléatoires communs préservés.
  - *Notes* :
    - **Méthode retenue : quantile des temps latents** (SPEC.md § 5.1). L'événement a lieu ssi θ ≥ Eᵢ/Λᵢ, à la date H⁻¹(Eᵢ/θ) ; θ est la moyenne géométrique du palier où le compte égale la cible, jamais sa borne (sinon l'événement marginal tomberait pile à la fin de l'exposition). Totaux exacts, mêmes tirages, aucun flux Philox nouveau.
      - Écartées : l'alignement en espérance (Newton), dont les totaux ne sont pas exacts et dont l'espérance du second accouchement n'a pas de forme close ; le tri sur un score (sidewalk), qui dépend de l'ordre de parcours ou tire la date à part et ne fournit pas de θ. La méthode retenue est un tri dont le score est le seuil latent.
      - Les tests propres à la méthode en espérance (tolérance binomiale, θ = 1 « en espérance ») sont remplacés par leurs équivalents exacts.
    - **Cellule = sexe × âge atteint dans l'année** : une personne reste dans sa cellule toute l'année, alors qu'avec l'âge exact les θ de deux âges seraient couplés. Le risque de base garde l'âge exact.
    - **Ordre** : θ des décès dans `Transitions` (étape a), en trois passes : seuils, θ par bande, dates. θ des naissances dans `Births` (étape b), après les décès, qui bornent l'exposition des mères. L'étape c reste vide.
      - Naissances : seuil du premier accouchement en forme close, pondéré par les jumeaux. Seuil du second par dichotomie sur le code de tirage lui-même, pour les seules mères sous un majorant de coupure (solution « premiers accouchements seuls »). Total exact à un jumeau près.
      - Nés dans l'année : aucune exposition (biais de la tâche 6), donc une cible de décès à l'âge atteint 0 donne `NoExposure`.
    - **Cibles** (`AlignmentParams` dans `EngineParams`) : bandes d'âges atteints, en compte ou en taux par tête des vivants au 1er janvier ; une bande de plusieurs âges est un regroupement déclaré.
      - Aucune cible par défaut : le moteur est alors celui de la tâche 6, et ses tests passent sans modification.
      - `fictive_alignment` : décès par âge de 1 à 99 ans, puis 100-120 regroupés, Gompertz de base − 1 % par an ; naissances 15-45 ans en cloche autour de 30 ans. Le scénario par défaut de la tâche 10 l'activera.
    - **Cellules impossibles** : θ borné à [0,1 ; 10]. Statuts `NoExposure`, `CappedHigh`, `CappedLow` (plafonnement et signalement), `AlignedOffByJump` (jumeau marginal). Mode strict : `SimulationOptions::alignment_check = AlignmentCheck::Fail`, et `YearFailure::alignment` désigne les lignes du journal en cause. Pas de regroupement automatique.
    - **Diagnostic** : table `AlignmentLog` dans la population (hors `InitialColumns`), une ligne par (année, événement, sexe, bande), avec θ. Deux invariants, 46 au total : `AlignmentLogOverlap`, `AlignmentLogInconsistent` ; mutateurs et greffe adaptés. Nouveaux types `Count` et `AlignmentLogId`.
    - **Marges multiples** : raking prévu dans l'API (seuils divisés par un multiplicateur a priori de la personne), pas implémenté.
    - `HazardScales` reste le multiplicateur exogène de scénario ; l'alignement s'applique par-dessus.
    - Fichiers : `include/microsim/engine/alignment.hpp`, `src/engine/alignment.cpp`, `tests/engine/test_alignment.cpp` ; modifiés : `transitions`, `births`, `simulate`, `transition_params`, `schema`, `validate`, harnais de test.
    - **Tests** (graine 20201) :
      - solveur : sélection exacte, égalités, seuils nuls et infinis, poids 2, bornes ;
      - θ = 1 retrouvé au niveau du solveur (10⁵ seuils, |θ − 1| ≤ 4σθ par la méthode delta) ;
      - totaux recomptés dans la population (400 foyers, 2020-2021, bandes de 10 et 5 ans) : toutes les bandes exactes, sauf 3 à un jumeau près dans le jeu à 20 % de jumeaux, et aucune plafonnée ;
      - nombres aléatoires communs : avec une réforme du marché du travail, décès, naissances et journal identiques ; une cible changée dans une cellule ne change aucun décès hors de cette cellule ;
      - cellules impossibles, en mode signalement et en mode strict ;
      - 1 et 4 threads identiques avec alignement.
    - **Écart au plan de session** : le test des totaux exigeait d'abord zéro cellule plafonnée sur 150 foyers et des cellules d'un seul âge. C'était faux : une cellule de 1 à 4 personnes a une cible en taux arrondie à 0, et un seuil sous θmin suffit à la plafonner (`CappedLow`, comportement voulu). Le test passe donc à des bandes regroupées sur 400 foyers. Une cible nulle plafonnée reste admise, mais avec ses contrôles (`CappedLow`, θ = θmin, réalisé ≤ 2).
    - **Tests lents** (10⁵ personnes vivantes, release) :
      - θ = 1 par cellule, cibles = espérance de base : Σz² = 56,4 sur 68 cellules (≥ 20 décès attendus), pour un quantile 99,9 % de 109,9 ;
      - dérive sous les cibles fictives 2020-2070 : pente de log θ −0,00959 pour log 0,99 = −0,01005 attendu (erreur-type 0,00038) ;
      - 82 lignes plafonnées sur 11 781, toutes des `CappedLow` de décès, dont 70 à cible nulle : petites cellules aux âges extrêmes. À regrouper davantage quand les cibles réelles arriveront (J5).
    - **Coût** (10⁵ personnes, 2020-2070, release) : moteur 1,37 → 1,62 s avec 1 thread (+18 %), 0,64 → 0,83 s avec 4 threads (+30 %). C'est plus que les « quelques % » annoncés au plan de session.
      - Le reste du coût est le calcul des Λ de toute la population exposée.
      - Décès seuls, 1 thread : la première version ajoutait +31 % (1,38 → 1,80 s). La sélection `nth_element` en O(n), au lieu d'un tri complet, gagne peu (1,76 s). L'essentiel vient de ne plus recalculer morceaux et tirages pour les non-retenus dans la passe des dates (1,50 s).
      - La région parallèle sur les bandes a été retirée, et celle des seconds accouchements ne porte plus que sur les mères candidates.
      - Avec 22 threads (surabonnement, voir tâche 6), les mesures sont trop bruitées pour conclure.
    - Deux tests d'alignement portent `[omp]` : 400 et 31 000 foyers font passer la génération synthétique par sa région parallèle. Sous TSan avec GCC, c'est la fausse course connue de libgomp (tâche 0), constatée au premier passage de `check-full.sh`.
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 67/67, tsan 58/58 (sans `[omp]`), release 67/67, `clerk test` vert. Clang non relancé pour cette tâche.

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
