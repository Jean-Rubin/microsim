# Plan du jalon J1 : squelette de bout en bout

**Jalon clos le 22 décembre 2026** (bilan en fin de fichier). Suite : [plan-J2.md](plan-J2.md).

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
    - Graine sur 32 bits : suffisant si les graines sont attribuées (graine de base + réplication). Indice de réplication : bits 31..8 de `ctr[3]`, décidé à la tâche 10.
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

- [x] **8. Régime général simplifié en Catala**
  - Acquisition : trimestres et salaires portés au compte.
  - Liquidation : salaire annuel moyen, taux, décote / surcote, proratisation.
  - Adaptateur `LegislationBackend` par lot (SPEC.md § 7.2).
  - Registre des écarts au droit à jour.
  - *Fin* : au moins 6 cas types (skill `cas-type`), dont des cas limites aux seuils, verts en Catala et en C++.
  - *Notes* :
    - **Sources** : Légifrance refuse les accès automatisés (HTTP 403). Les textes ont été lus dans des documents officiels téléchargeables, aucun article de presse :
      - LFSS 2026 (loi n° 2025-1403 du 30/12/2025), art. 105 : texte adopté n° 199 de l'Assemblée nationale, p. 125-131 ;
      - circulaires CNAV 2023-19 (barèmes LFRSS 2023), 2026-07 (barèmes pour un effet à partir du 01/09/2026, départ le 1er du mois, décote R. 351-27), 2025-29 (coefficients 2026), 2025-33 (SMIC 2026, 150 heures), 2026-01 (PASS 2026, pension maximale), 2018-04 (surcote), 2017-27 et 2026-18 (années du SAM), 2020-18 (chômage, 50 jours).
      - **Signalé, non deviné** : numéros des décrets SMIC avant 2026 non relevés (série INSEE + date du JO) ; fondement du montant maximum de pension non relu (EAD-014) ; aucun texte trouvé sur les arrondis du SAM et du montant (EAD-013).
    - **Trois points tranchés sur les textes** :
      - SAM : seules comptent les années ayant validé au moins un trimestre cotisé (circulaires 2017-27, 2026-18) ;
      - un assuré né le 1er du mois peut partir le jour même où il atteint l'âge (circulaires 2023-19 et 2026-07) ;
      - arrondis : partie entière pour les trimestres cotisés et assimilés, entier supérieur pour la décote par l'âge (R. 351-27), un seul arrondi au centime sur le montant mensuel (EAD-013).
    - **Écart au plan de session** : R. 351-27 ne plafonne pas la décote à 20 trimestres. Le levier `plafond_trimestres_decote` est retiré. Le maximum effectif vient de l'âge (17 trimestres, 39,375 % pour un AOD de 62 a 9 m). Le cas « plafond de la décote » devient donc ce maximum de génération, plus un levier d'âge abaissé de 3 ans, qui donne 26 trimestres.
    - **Droit** (`legislation/regime_general/`) :
      - `rg_parametres` : AOD, durée requise et âge d'annulation par génération et par date d'effet. Le barème LFRSS 2023 est étiqueté ; les exceptions LFSS 2026 s'appliquent à partir du 01/09/2026 ;
      - `rg_acquisition` : R. 351-9 (150 h de SMIC au 1er janvier), R. 351-12 (50 jours de chômage indemnisé), au plus 4 trimestres, salaire porté au compte écrêté au PASS ;
      - `rg_liquidation` :
        - SAM des 25 meilleures années revalorisées (tri avec départage par l'année), en décimal exact ;
        - taux plein par la durée ou par l'âge ; décote au minimum des deux manques ;
        - surcote d'après les totaux annuels (EAD-010) ; proratisation ;
        - pension nulle si le droit n'est pas ouvert.
      - Leviers en `contexte` sur les champs appelés : `decalage_age_ouverture_droits`, `decalage_duree_requise`, `age_annulation_decote`, `taux_plein`, `coefficient_minoration_par_trimestre`, `taux_surcote_par_trimestre`, `nombre_annees_sam`, `heures_smic_par_trimestre`, `jours_chomage_par_trimestre`, `trimestres_max_par_annee`.
    - **Barèmes en données** (`legislation/baremes/*.csv`, une source par ligne) :
      - PASS et SMIC au 1er janvier, de 2014 à 2026 ;
      - coefficients de revalorisation pour un effet en 2026 (salaires de 1930 à 2025), recoupés automatiquement avec le texte de la circulaire 2025-29.
      - Toute valeur absente donne `MissingBareme`. **Pour la tâche 9** : les salaires de l'année de la date d'effet n'ont pas de coefficient. La règle (exclusion du SAM ?) reste à relire avant de passer ces lignes à la liquidation.
    - **Schéma** : `droits_rg::TrimestresValides` est remplacé par `TrimestresCotises` + `TrimestresAssimiles`, puisque la surcote ne compte que les cotisés. L'invariant `TrimestresOutOfRange` devient : chacun ≥ 0, et leur somme ≤ 4. Générateur de test et mutateurs adaptés. Nouveaux types `Jours`, `Taux` (cent-millièmes) et `Coefficient` (millièmes).
    - **Adaptateur** :
      - `backend.hpp` contient le concept `LegislationBackend` et `BatchResult = expected<void, vector<LegislationFailure{PersonId, erreur}>>` ;
      - `CatalaBackend` :
        - `acquisition_rg(Year, …)` et `liquidation_rg(…)`, avec une carrière au format CSR ;
        - leviers `ReformeRg` ;
      - `catala_glue` :
        - verrou de processus ;
        - reprise à la ligne suivante après une erreur ;
        - `catala_free_all` toutes les 1 024 lignes et après chaque échec ;
        - suppression LSan définie une seule fois.
      - `essai_c` est réécrit sur la même glue.
    - **Défaut du runtime constaté** : le tas de `catala_malloc` reste désaligné après une assertion en échec (UBSan). Il est contourné par un `catala_free_all` après chaque échec (`mesures-catala-J1.md` § 4).
    - **Cas types** : Clerk, 15/15 en interprété et en C. Les cas 1 à 8 et le chômage sont rejoués via l'adaptateur dans `tests/legislation/test_regime_general.cpp` : mêmes résultats au centime. Les bornes de génération de `rg_parametres` ne sont testées qu'en Clerk.
      - Tests C++ en plus :
        - barème absent → `MissingBareme` sur la bonne personne, et les lignes avant et après sont calculées ;
        - assertion Catala → `AssertionFailed` ;
        - `SizeMismatch` ;
        - 4 threads OpenMP → résultats identiques.
      - Démonstration : une valeur attendue altérée (1 350,10 → 1 350,11 €) fait échouer Clerk ; le coefficient 1983 altéré dans le CSV fait échouer 4 assertions C++. Tout a été restauré.
    - GCC 13 à -O2 : `std::istreambuf_iterator` déclenche un faux positif de `-Wnull-dereference`. Le chargeur lit donc ligne à ligne (`std::getline`).
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 76/76, tsan 66/66 (sans `[omp]`), release 76/76, `clerk test` 15/15 en interprété et 15/15 en C.
      - Clang 19 non relancé : `libomp-19-dev` n'est pas installé sur la machine. La CI couvre Clang 19 en dev et en tsan, dont le test `[omp]` du backend sous TSan.

- [x] **9. Bilan annuel, droits rejoués, départ au taux plein**
  - Droits à T0 obtenus en rejouant l'acquisition sur les épisodes passés ; pensions des retraités de 2020 obtenues en rejouant la liquidation.
  - Module de départ `TauxPlein`.
  - *Fin* : invariant « droits = acquisition(épisodes) » testé ; simulation 2020-2070 complète sur 10⁴ individus.
  - *Notes* :
    - **Barèmes** (EAD-015) : salaires du modèle en euros de 2020 ; indices des prix I_p et du salaire moyen I_w (`macro/hypotheses.hpp`, paliers « à partir de l'année N », chargeur `charger_hypotheses`), égaux à 1 jusqu'en 2020 ; `baremes_depuis_hypotheses` construit PASS, SMIC, coefficients des salaires et revalorisation des pensions pour toute année. La couche d'adaptation convertit le bilan en euros courants (× I_w).
      - **Écart au plan de session** : coefficient des salaires I_p(E−1)/I_p(y−1), et non I_p(E−1)/I_p(y), pour retrouver la convention du tableau CNAV (coefficient 2025 pour un effet en 2026 = revalorisation du 1/1/2026).
      - `params/hypotheses_macro.csv` : scénario de référence du COR (RA juin 2026, p. 43-46) pour l'inflation à partir de 2025 (0,9 %, 1,9 %, 1,6 %, puis 1,75 % dès 2028) ; inflation 2021-2024 calculée sur l'indice INSEE hors tabac (série 001763852, indices mensuels lus par SDMX), le rapport ne la donnant pas ; croissance réelle 0,7 % dès 2021, la convergence 2026-2039 n'étant publiée qu'en graphique (choix validés en séance). La simulation complète [slow] tourne sous ces hypothèses ; les autres tests gardent des hypothèses de test (`test_hypotheses()`), stables quand le fichier change. La tâche 10 rendra le scénario choisissable (variantes de productivité 0,4 % et 1,0 %).
    - **Bilan** (`engine/bilan.hpp`) : fonction pure (épisodes d'une personne, fenêtre) → salaire par emploi et jours par état ; découpage par année civile ; salaire au prorata des jours de l'année civile, arrondi au centime par morceau (convention du modèle). Pas de module à l'étape d : trois fenêtres (année, année jusqu'au départ, projection). Couche d'adaptation `adaptation_rg.hpp` ; FP validée au RG jusqu'à J4 (EAD-016).
    - **Catala** :
      - salaires de l'année de la date d'effet : comptés pour la durée, exclus du SAM, règle non relue (EAD-017, cas type « Cas 1 bis ») ;
      - `rg_service` : `RevalorisationRg` au 1er janvier, sous-indexation en `contexte` ; textes non relus (EAD-018) ; 5 cas types ;
      - `service_rg` ajouté au concept `LegislationBackend` ; `LegislationBackendRef` (effacement de type, un appel indirect par lot) pour compiler modules, rejeu et audit une fois dans `microsim_core` ;
      - `LegislationError::DroitNonOuvert` : réservé au journal (départ effectif non liquidable) ; le backend renvoie toujours un statut.
    - **Schéma** : `persons::PlannedRetirement` (Initial, écrit par TauxPlein, lu décalé par Transitions) ; journal `LegislationLog` (année, personne, appel, erreur), hors `InitialColumns`. Invariants du socle avec mutateurs : `PlannedRetirementInvalid`, `LegislationLogPersonRef`, `LegislationLogInconsistent`.
      - **Écart au plan de session** : les invariants de cohérence épisodes ↔ droits (`DroitsRgMissingYear`, `DroitsRgOutsideHistory`, `RetirementWithoutPension`, `PensionWithoutRetirement`) sont dans `validate_droits`, pas dans `validate` : la greffe et le générateur RapidCheck produisent des droits sans lien avec les épisodes (précédent : `kBeforeReplayInvariants`). Testés directement (`tests/population/test_validate_droits.cpp`) ; `simulate` les contrôle avec validate.
    - **Modules** :
      - `LegislationRg` (étape e) : acquisition de t, liquidation des départs de t, revalorisation au 1/1/t+1 ; un seul module, parce que la liquidation relit les lignes ajoutées ; échecs dans `LegislationLog`, `simulate` s'arrête sur toute ligne nouvelle ;
      - `TauxPlein` (étape f) : plus petite date d de t+1 (1er du mois) liquidée sans décote ; durée = droits au 31/12/t + acquisition projetée de [1/1, d). Tout le droit reste en Catala ;
      - `Transitions` : `ReadsLagged<PlannedRetirement>` ; horizon min(décès, d) ; événements ≥ d censurés ; départ si décès > d ; aucun tirage.
      - **Écart au plan de session** : la recherche essaie d'abord le 1er décembre pour tous les candidats, puis janvier-novembre pour ceux qui y ont le taux plein (propriété P de `departure.hpp`, vérifiée contre un balayage des 12 mois en 2020, 2026 et 2027). Sans cela, l'étape f coûtait 270 ms par an pour 4 600 personnes (release), contre 35 ms.
      - `age_examen` (55 ans, `EngineParams::departure`) : filtre de coût, contrôlé par `check_params` et testé sous l'âge d'ouverture de Catala pour les générations 1950-2010.
    - **Rejeu** (`population/replay.hpp`) : exécute `LegislationRg` sur chaque année passée, puis `TauxPlein` comme à la fin de 2019 : une seule définition de l'acquisition. Législation de référence obligatoire ; refus `RetraiteAvantOuverture` sous « âge + 1 an » (testé).
      - **Générateur** : conforme, aucune correction. Aucun « droit non ouvert » sur 4 graines × 10⁵ personnes, ni sur une population où la moitié des retraités part à l'âge minimal du générateur.
    - **Audit** (`legislation/audit.hpp`) : recalcul par personne des droits (acquisition du bilan) et des pensions (liquidation puis revalorisations), portée `Full` ou `only(t)` ; `SimulationOptions::audit`. Il partage le bilan et le backend avec la production : il détecte une valeur stockée fausse, pas une erreur du bilan lui-même, couverte par les valeurs calculées à la main de `test_bilan.cpp`.
    - **Démonstrations** (retirées ensuite) :
      - 1 centime ajouté au salaire porté au compte stocké par `LegislationRg` : `simulate` s'arrête en 2020 sur l'audit ;
      - départ sans censure dans Transitions : `EpisodeEmpty`, `EpisodeOverlap`, `EpisodeOrder` dès 2020 ;
      - `Reads<PlannedRetirement>` au lieu de `ReadsLagged` : `schedule_error::ImplicitLaggedRead<persons::PlannedRetirement, Transitions, TauxPlein>`.
    - **Mesures** (release, GCC 13, `tests/engine/test_simulate_full.cpp`) : 9 871 personnes à T0 → 14 059 en 2071 ; 525 532 lignes de droits ; 4 481 départs de 2020 à 2070, dont 19 avec décote (projection démentie).
      - 1 thread : rejeu 0,39 s ; étapes a 0,09 s, b 0,01 s, e 0,44 s, f 4,63 s ; validate 0,26 s, validate_droits 0,40 s, audit annuel 0,45 s, audit complet 0,70 s (51 années cumulées).
      - 22 threads : étape a 1,02 s au lieu de 0,09 s. À 10⁴ personnes, les régions parallèles coûtent plus qu'elles ne rapportent ; à revoir avec les mesures de la tâche 12.
      - Rejeu de 10⁵ personnes : environ 5 s par graine, contrôles complets compris (≈ 3 × 10⁶ lignes de droits, 3 × 10⁴ pensions).
      - Âge au départ : 62 → 251, 63 → 187, 64 → 1 317, 65 → 312, 66 → 307, 67 → 2 081 ; 68-70 → 26 (personnes déjà au-delà de 67 ans à T0, non retraitées par le générateur).
      - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 99/99, tsan 87/87 (sans `[omp]`), release 99/99, `clerk test` vert en interprété et en C (36 min 49 s).
      - Tests `[fast]` : 10,5 s → environ 23 s (dev, ASan) : les tests moteur rejouent leur population (jusqu'à 3,5 s pour les deux tests « 1 et 4 threads », qui doivent dépasser 4 096 vivants).

- [x] **10. Scénarios et sorties**
  - Lecture TOML (toml++) avec base + surcouches.
  - `microsim run scenario.toml`.
  - Sorties Parquet (Arrow) et manifeste (hash git, hash des paramètres, graine, version Catala).
  - *Fin* : deux exécutions avec le même scénario produisent des sorties identiques octet pour octet (hors horodatage du manifeste).
  - *Notes* (référence : `docs/scenarios.md`) :
    - **Scénarios** : toml++ 3.5.1 (`TOML_EXCEPTIONS=0`). Chaîne explicite `extends` (relative au fichier, 16 fichiers au plus, cycles détectés) ; tables fusionnées en profondeur, tout le reste remplacé ; clé inconnue en erreur avec la liste des clés valides ; chaque fichier et chaque `--set` validé seul avant la fusion, pour attribuer chaque faute à sa source (fichier, ligne, colonne, chemin de la clé, type attendu et trouvé). Entier accepté pour un flottant (|n| ≤ 2⁵³), jamais l'inverse.
    - **Source de vérité** : les structures C++ portent types et défauts ; un descripteur par structure (`scenario/describe.hpp`) donne clés et documentation ; décodage, forme canonique et schéma commenté (`microsim schema`, figé dans `tests/golden/scenario-defaut.toml`) en sont dérivés. Membre non décrit : `static_assert(fully_described<T>())` (comptage des membres d'agrégat).
      - **Écart à SPEC.md § 8.2** : le schéma est dérivé des structures, pas l'inverse (SPEC mise à jour).
    - **Hash** : SHA-256 (FIPS 180-4, implémentation du projet) de la forme canonique du scénario résolu ; fichiers d'entrée remplacés par le hash de leur contenu. `--set` et surcouche équivalente : même hash et mêmes octets (testé).
    - **Réplications** : indice dans `ctr[3]` bits 31..8 (2²⁴ réplications), génération de la population comprise ; la réplication 0 redonne exactement les tirages antérieurs (valeur figée dans `test_rng.cpp`).
    - **Sorties** : agrégats par (réplication, année, sexe, génération, diplôme), états au 1/1 suivant, journal d'alignement (θ), panel en option (tables du schéma, pensions annuelles). Place des écarts appariés réservée (`paired` dans le manifeste). Dossier `runs/<nom>-<hash court>/` réservé par `create_directory`, suffixe `-2`, `-3`… : jamais d'écrasement ; manifeste écrit en dernier. Codes de retour : 1 usage, 2 scénario, 3 simulation, 4 écriture (testés en processus, par `app::main`).
    - **Manifeste** : hash du scénario, chaîne, `--set`, entrées, graine, réplications ; commit git, modifications non commitées et SHA-256 du diff, à la **construction** (`cmake/build_info.cmake`) ; compilateur, type de build, options effectives, versions de Catala, GMP, Arrow, toml++, libstdc++, OpenMP ; threads, horodatage. Seuls les champs de `run` diffèrent entre deux exécutions (testé).
    - **Arrow** : 26.0.1, construit depuis les sources une fois par compilateur dans `.deps-cache/` (statique, minimal, dépendances embarquées, sans SIMD à l'exécution), clé de cache CI par compilateur. Première configuration : 160 s (téléchargements compris) ; installation 53 Mo ; binaire +18 Mo (13,6 Mo sans symboles). Arrow n'apparaît que dans `src/output/parquet.cpp`.
    - **Déterminisme** : niveau vérifié par le test, octets identiques (réglages épinglés : version d'Arrow, un thread d'écriture, groupes de lignes, zstd 3, sans index de pages), plus relecture du contenu décodé. Flottants : `-ffp-contract=off -fno-fast-math`, options dangereuses refusées à la configuration, `#error` sur `__FAST_MATH__`.
      - Mesuré, scénario `reference` (2 820 foyers, 2020-2070), GCC 13.3 : mêmes octets pour les quatre fichiers en release (`-O3`) à 1 et 4 threads, en dev (`-O0`, ASan/UBSan) et en tsan (`-O2`, 1 thread).
      - GCC 13.3 contre Clang 19.1 (release, OpenMP réel : libgomp et libomp ; même libstdc++ 13 et même glibc ; Arrow construit par chaque compilateur) : mêmes octets pour les quatre fichiers à 1 et 4 threads, et pour les 17 fichiers d'une exécution à 2 réplications avec le panel complet (1 839 522 lignes ; GCC à 4 threads, Clang à 1). Constat sur cette plateforme, pas une garantie : une autre `libm` ou bibliothèque standard peut changer les résultats (SPEC.md § 9). La CI construit avec les deux compilateurs sans comparer leurs sorties.
    - **Mesures** (release, GCC 13, WSL2) : `microsim run scenarios/reference.toml` en 6,7 s (1 thread) et 6,9 s (4 threads), pic RSS 110 Mo, 9 871 personnes à T0 ; sorties 440 Kio (agrégats 30 802 lignes, états 80 528, alignement 11 781).
    - **Tests lents sous sanitizers** : populations divisées par 10 (`tests/support/test_scale.hpp`, `slow_test_size`) ; seuils de taille divisés d'autant ; bande « 10⁴ personnes » élargie de √10 (erreur relative d'échantillonnage). Le test χ² « θ = 1 » n'a plus de puissance à 10⁴ (aucune cellule à 20 décès attendus) : étiquette `[full_size]`, écarté sous sanitizers, vérifié en release. Tests `[slow]` en dev : 3 min 34 s (≈ 1 h estimée auparavant, d'après 138 s pour la seule simulation 10⁴) ; release inchangé.
    - **Compilation bornée par la mémoire** (`cmake/job_pools.cmake`) : le build tsan a été tué par le noyau (22 compilations de 550 à 700 Mio sur 7,7 Gio). Pools Ninja : 800 Mio par compilation, 2 Gio par édition de liens (9 et 3 ici), aussi pour la construction d'Arrow.
    - **Faux positif TSan** relevé : le binaire `microsim` (tsan, GCC) signale des courses à 4 threads entre une variable de pile écrite avant une région OpenMP et sa lecture dans la région (`transitions.cpp:203`) ; libgomp n'est pas instrumentée (même raison que l'exclusion des tests `[omp]`).
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 118/118, tsan 107/107 (sans `[omp]`), release 119/119, `clerk test` vert en interprété et en C.

- [x] **11. Premier contrefactuel**
  - Scénario « âge légal + 1 an », exécuté avec la référence en nombres aléatoires communs ; écarts appariés en sortie.
  - *Fin* : un individu non concerné par la réforme a exactement la même trajectoire dans les deux scénarios (test) ; tableau des écarts par génération.
  - *Notes* (référence : `docs/scenarios.md`, section `compare`) :
    - **Réforme** (`scenarios/aod_plus_1an.toml`) : âge d'ouverture + 12 mois pour les assurés nés à compter du 1/1/1965, sur les pensions prenant effet à compter du 1/1/2028 ; pas de montée en charge ; âge d'annulation de la décote inchangé. Deux `contexte` de date dans `rg_liquidation.catala_fr` (défaut 1800-01-01 : comportement antérieur). Date d'effet obligatoire si le décalage est présent, au 1er janvier (propriété P de `TauxPlein`, balayage de `test_departure` étendu à la réforme en 2027 et 2028) et postérieure à T0 (rejeu). Dates TOML locales ajoutées aux scénarios et à leur forme canonique. Cas types 9 et 9 bis (Clerk et adaptateur C++) : 1 041,67 € au 1/7/2028 contre 1 062,50 € au 1/7/2029 ; bornes de génération (31/12/1964, 1/1/1965) et de date d'effet (1/12/2027, 1/1/2028).
    - **Nouvelle colonne** `pensions::AmountAtStart` (montant à la date d'effet, avant revalorisation), invariant 76, audit `PensionAtStartMismatch`, mutateur.
    - **Exécution conjointe** : `microsim compare <référence> <réforme>` ; une population générée et rejouée par réplication, copiée, simulée sous chaque scénario. Les deux formes canoniques ne peuvent différer que par `name` et `legislation.reforme_rg.*` (code 2 sinon, clés listées). Briques partagées avec `run` dans `src/app/pipeline.{hpp,cpp}` ; sorties de `run` inchangées octet pour octet (`test_run`). Manifeste : `scenarios` à deux entrées, `paired` rempli (effectifs par catégorie de divergence).
    - **Sorties** : `paired/individuals`, `paired/aggregates` (sommes exactes par génération, sexe, décile de salaire de carrière figé dans la référence), `paired/by_generation` (R ≥ 2). Conventions d'indicateur (euros constants 2020, cumul mensuel des pensions) documentées, pas des règles de droit : aucune entrée au registre des écarts.
    - **Tests** (`tests/output/test_paired.cpp`, `tests/app/test_compare.cpp`) :
      - tout identique jusqu'à fin 2026 ; fin 2027, seuls les départs planifiés pour 2028 diffèrent ;
      - décès, naissances, filiations, unions et journal d'alignement (θ au bit près) identiques pour tous ; audits vides dans les deux scénarios ;
      - non-concernés : extraits par personne identiques, catégorie `none` ;
      - concernés : divergence au départ de référence (≥ 2028), épisodes antérieurs et droits des années antérieures identiques ; aucun `other` ;
      - déciles recalculés sur la réforme : identiques ; effectifs par décile égaux à ±1 ;
      - cas manuel moteur : départ décalé de 12 mois exactement, 365 jours d'emploi de plus ;
      - `compare` : octets identiques à 1 et 4 threads, codes 2, générations non concernées à écart exactement nul dans `by_generation`.
    - **Défaut volontaire** (condition de génération ignorée dans l'adaptateur) : détecté par le cas type 9 bis via l'adaptateur (2 assertions), et par le test lent « non-concernés identiques » **à taille réelle** (release, 2 820 foyers : natifs de juin et septembre 1964 partis en février et mars 2028, décalés). Non détecté par le test rapide (30 foyers) ni par le test lent sous sanitizers (282 foyers) : les générations antérieures à 1965 atteignent leur âge d'ouverture avant 2028, seuls les natifs de 1964 partant entre janvier et septembre 2028 révèlent le défaut. Défaut retiré.
    - **Constat** : `legislation_only` existe pour des concernés, mêmes dates de départ mais pension plus faible d'exactement 1,25 % : un trimestre de surcote de moins, la surcote ne comptant que les trimestres postérieurs à l'âge d'ouverture. Légitime.
    - **Rangs de tirage (point 5 du plan)** : disposition de la tâche 2 conservée. Pour cette réforme, aucune personne exposée au décalage des rangs (`other` = 0 sur 217 257 personnes-réplications, R = 16). Mesure secondaire, réforme de la tâche 6 « chômage indemnisé × 0,5 » (2 820 foyers, 2020-2030, release) : 1 784 personnes `other` sur 10 355, 11 901 personnes-années exposées. Les tirages décalés restent des uniformes valides : perte d'efficacité des nombres aléatoires communs, pas biais. Indexation (risque, k-ième occurrence) reportée à la première réforme comportementale (J3). SPEC.md § 9 mis à jour.
    - **Gain des nombres aléatoires communs** (test lent `[full_size]`, 1 000 foyers, 2020-2045, R = 16 paires, plus 16 réplications indépendantes de la réforme) : écart exactement nul pour les générations 1950-1964 ; rapport Var_indep / Var_crn de 10,2 (âge au départ, 1973) à 10⁴ (pension à la liquidation) pour 1965-1975 ; la variance de M_reforme(r + 16) − M_ref(r) recoupe `sd_indep`² (rapports de 0,39 à 2,27, dans [1/6, 6], quantiles à 0,05 % de F(15, 15)). Seuil du test : rapport ≥ 4.
    - **Critère de fin** (release, GCC 13, WSL2) : `./build/release/microsim compare scenarios/reference.toml scenarios/aod_plus_1an.toml --set run.replications=16` → 3 min 17 s (22 threads), pic RSS 490 Mo (tables de sortie des 32 simulations gardées en mémoire jusqu'à l'écriture) ; 217 257 personnes-réplications : 193 187 `none`, 23 813 `at_reference_departure`, 257 `legislation_only`, 0 `other`. Une réplication à 1 thread : 12,4 s et 141 Mo, contre 6,7 s et 110 Mo pour `run`.
    - **Écarts par génération** (`paired/by_generation.parquet`, R = 16 ; moyennes par tête, D = réforme − référence ; rapport = Var_indep / Var_crn) :

      | Génération | Pensions cumulées 2020-2070 (€ 2020) | sd_crn | sd_indep | rapport | Jours d'emploi | rapport | Âge au départ (mois) | sd_crn | rapport |
      | :-: | -: | -: | -: | -: | -: | -: | -: | -: | -: |
      | 1960-1964 | 0 | 0 | 9 260 à 11 985 | – | 0 | – | 0 | 0 | – |
      | 1965 | −3 143 | 531 | 10 374 | 381 | +78,7 | 52 | +3,43 | 0,57 | 31 |
      | 1966 | −3 867 | 631 | 8 527 | 183 | +95,0 | 136 | +4,23 | 0,62 | 20 |
      | 1967 | −3 894 | 604 | 14 146 | 548 | +93,4 | 67 | +4,09 | 0,43 | 20 |
      | 1968 | −4 019 | 501 | 9 644 | 371 | +99,2 | 55 | +4,31 | 0,45 | 16 |
      | 1969 | −4 337 | 420 | 13 917 | 1 097 | +105,3 | 111 | +4,58 | 0,54 | 12 |
      | 1970 | −4 111 | 529 | 10 637 | 405 | +98,1 | 222 | +4,36 | 0,52 | 12 |
      | 1972 | −4 044 | 671 | 10 835 | 261 | +98,9 | 169 | +4,36 | 0,56 | 14 |
      | 1975 | −4 044 | 476 | 10 209 | 459 | +99,9 | 225 | +4,30 | 0,41 | 9 |
      | 1980 | −4 013 | 588 | 10 851 | 340 | +99,1 | 259 | +4,17 | 0,57 | 11 |

      L'âge moyen au départ ne recule que de 4,3 mois : seuls les assurés au taux plein par la durée partent à l'âge d'ouverture ; les départs à 67 ans sont inchangés. Pension à la liquidation : +1,3 à +3,8 € par mois (une année de plus au compte), rapport 100 à 1 000. Génération 1965 : effet réduit, les natifs de janvier à mars qui partent avant 2028 gardent le droit en vigueur.
    - **TSan** : les tests appariés au-delà de 4 096 vivants ouvrent des régions OpenMP (générateur, moteur) ; avec GCC, libgomp n'est pas instrumentée (faux positifs dans `synthetic.cpp` : écriture d'un thread de travail lue après la barrière) : étiquette `[omp]`, comme les tests moteur de même taille.
    - **Tests `[fast]`** : `test_compare` 0,77 s (20 foyers, 2 réplications ; 40 foyers dépassaient la seconde) ; `test_paired` rapide 0,62 s (30 foyers, 2020-2030).
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 129/129, tsan 116/116 (sans `[omp]`), release 131/131, `clerk test` vert en interprété et en C (19/19).

- [x] **12. Mesures du backend Catala (SPEC.md § 7.4)**
  - Banc d'essai Google Benchmark : débit en mono-thread et multi-thread, allocations, coût de l'arithmétique exacte, redéfinition des variables `contexte`.
  - Synthèse dans `docs/mesures-catala-J1.md`.
  - *Fin* : recommandation argumentée : Catala dans la boucle, ou backend natif validé par test différentiel.
  - *Notes* (référence : `docs/mesures-catala-J1.md`, § 8 à 19 ; données brutes dans `docs/mesures-catala-J1/`) :
    - **Critères écrits avant toute mesure** et commités seuls (`367854c`) : part de la législation p₁ et gain d'Amdahl G, coût de `ValeurOption` C_VO, parallélisme, adaptateur ; seuils 25 % / 50 % et G ≥ 2, 15 s / 60 s, 1/3.
    - **Outillage** :
      - Google Benchmark v1.10.0 (`cmake/deps.cmake`, `MICROSIM_BUILD_BENCH`) ;
      - presets `profile` (pointeurs de cadre), `bench-patch` (runtime corrigé, sans verrou), `bench-count` (compteurs d'allocation) ;
      - copie corrigée du runtime à la construction (`cmake/catala_runtime_patch.cmake`, options `MICROSIM_CATALA_RUNTIME_PATCH` et `MICROSIM_CATALA_COUNT_ALLOCS`, désactivées par défaut ; chaque motif remplacé doit apparaître exactement une fois) ;
      - `bench/` : `microsim_bench` (bancs sur des lignes enregistrées au rejeu d'une population), `microsim_sim_profile` (simulation chronométrée par un décorateur `TimedBackend`), règles natives ;
      - `scripts/bench-catala.sh` (campagne par étapes), `bench-tables.py`, `perf-buckets.py`, `perf-liquidation.py`, `valeur-option.py`.
    - **Sous-champs d'application** `DecoteRg` et `SamRg` extraits de `LiquidationRg` (cas types 10 et 11, Clerk en interprété et en C) ; conversion de la carrière partagée (`detail::carriere_entree`). Aucune règle ne change, aucune entrée au registre des écarts. Coût de l'extraction : +0,5 %, dans le bruit.
    - **Résultats** (release, GCC 13, WSL2, Core Ultra 7 155H) :
      - liquidation 41,8 µs, acquisition 294 ns, revalorisation 342 ns par ligne ;
      - adaptateur 9,8 % de la liquidation ; 5 606 `catala_malloc` et 79 Ko par liquidation ;
      - `catala_free_all` à chaque ligne : −16 % ;
      - `contexte` : coût nul sur la liquidation, +7 % sur l'acquisition ;
      - runtime corrigé : efficacité 0,97 à 6 threads, comme des processus. Avec le verrou, aucun gain ; le 1,8× affiché par Google Benchmark est un artefact (moyenne des temps des threads), démenti par la durée murale ;
      - simulation à 10⁵ personnes : 52,8 s, **législation 88,5 %** (perf : 85,8 %), liquidation 97 % du temps législatif, SAM la moitié de la liquidation ;
      - borne native : décote ×166, **SAM ×37** (bornes prudentes) ; G = 6,9 ;
      - `ValeurOption`, hypothèse centrale : 244 s à 1 thread.
    - **Test différentiel** `tests/legislation/test_native_bound.cpp` (`[fast]`, 0,7 s sous ASan) : natif = Catala exactement, échecs compris. Démonstration : arrondi des trimestres de décote altéré, puis filtre des années du SAM décalé : tous deux détectés, puis retirés.
    - **Décision** (SPEC.md § 7.3, § 7.4, § 8.3, § 13 ; Q7 tranchée) : backend natif pour `LiquidationRg` seulement, test différentiel exact, Catala source du droit ; leviers `kRowsPerFree = 1` et appels législatifs parallèles à appliquer de toute façon ; correctif du runtime non activé en production, réplications et ABC par processus.
    - **Vérifications** : sorties de `microsim run` identiques octet pour octet avec et sans le runtime corrigé, à 1 et 6 threads ; runtime corrigé sous TSan (Clang 19, libomp) sans avertissement, test `[omp]` vert.
    - Vérifié en local : `scripts/check-full.sh` avec GCC 13 : dev 135/135, tsan 122/122, release 137/137, `clerk test` vert en interprété et en C (21/21) ; tests `[fast]` du banc (`bench.smoke`, `bench.sim_profile_smoke`) compris.
  - *Suite : backend natif de la liquidation* (`docs/mesures-catala-J1.md` § 20, SPEC.md § 7.3) :
    - `NativeBackend` (`src/legislation/native_liquidation.cpp`) : `LiquidationRg`, `DecoteRg`, `SamRg` et barèmes de génération en entiers exacts (int64, quotient final en 128 bits, repli sur Catala au-delà) ; acquisition et revalorisation déléguées à Catala ; `legislation.backend = "native"` (défaut : `catala`).
    - **Test différentiel exact** (`tests/legislation/test_native_backend.cpp`) : RapidCheck (entrées et leviers aléatoires ; 5 × 20 000 lots en release), ordre des échecs, repli, simulation complète 2020-2070 au bit près (droit en vigueur et réforme de la tâche 11), `microsim run` (tables identiques) ; cas types de la liquidation sur les deux backends.
    - **Défaut du runtime C de Catala trouvé** par ce test : `dc_add_months` faux pour les multiples négatifs de 12 mois (comparaisons de dates fausses avec un décalage d'âge négatif). L'interpréteur est juste. Correctif toujours appliqué à la construction (`cmake/catala_dates_patch.cmake`) ; test de non-régression qui échoue sans lui (démontré). À signaler en amont.
    - **Gain** : liquidation ×48 au banc (0,91 µs contre 43,7 µs) ; simulation à 10⁵ personnes 8,2 s au lieu de 53,4 s (×6,5) ; `ValeurOption` centrale estimée à 5,6 s au lieu de 244 s.
    - Vérifié en local : `scripts/check-full.sh` : dev 147/147, tsan 133/133, release 149/149, `clerk test` 21/21 en interprété et en C.
  - *Suite : leviers de la zone grise* (`docs/mesures-catala-J1.md` § 20, commit `211a5a9`) :
    - appels législatifs découpés en tranches entre threads (`src/legislation/lots_rg.cpp`), étapes e et f et rejeu ; sorties identiques au bit près à 1 et 6 threads ;
    - `catala_free_all` à chaque ligne pour la liquidation (−17 %), toutes les 64 lignes pour l'acquisition et la revalorisation ;
    - simulation à 10⁵ personnes, backend natif : 7,74 s à 1 thread, 6,68 s à 6 threads.

---

## Clôture du jalon (22 décembre 2026)

**J1 est clos.** Critère de SPEC.md § 13 :

- contrefactuel apparié reproductible : tâche 11 ;
- rapport de mesures du backend : tâche 12 et ses suites, `docs/mesures-catala-J1.md`.

CI verte sur le dernier commit du jalon (`211a5a9`, run 51188438348) : GCC 14 et Clang 19 × dev, tsan et release.

Points repris dans [plan-J2.md](plan-J2.md) :

- SPEC.md § 12, point 6 (sorties de référence sur une petite population figée) n'a pas été livré : tâche 1 de J2 ;
- la relecture des textes sur la revalorisation, promise avant J2 par EAD-018 : tâche 2 de J2 ;
- `pensions::End`, question laissée par la tâche 5 : inutile, une pension est en service si son titulaire est vivant.

Mis en attente : le signalement en amont des défauts du runtime C de Catala. Les correctifs locaux et le verrou restent en place.
