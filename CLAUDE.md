# microsim

Modèle de microsimulation dynamique des retraites, en C++23, avec une législation en Catala.

- La spécification de référence est `SPEC.md`.
- J1, J2, J3, J4 et J4 bis sont clos (`docs/plan-J1.md`, `docs/plan-J2.md`, `docs/plan-J3.md`, `docs/plan-J4.md`, `docs/plan-J4-bis.md`). Jalon en cours : J5, calibration (SPEC.md § 13 ; plan : `docs/plan-J5.md`), sur la branche `claude/j5`, une tâche par session.

## Commandes

- Configurer : `cmake --preset dev` (Debug + ASan/UBSan). Autres presets : `tsan`, `release`.
- Compiler : `cmake --build --preset dev`
- Tests rapides, ceux du hook (`[fast]` sans `[long]`, environ 1 min) : `scripts/check-fast.sh`
- Tous les tests `[fast]`, `[long]` compris (environ 12 min) : `ctest --preset dev -L fast`
- Un seul test : `./build/dev/tests/microsim_tests "<nom du TEST_CASE>"`
- Non-régression : `./build/dev/tests/microsim_tests "[golden]"` ; régénérer `tests/golden/` : `scripts/regen-golden.sh`, seulement si la tâche change les sorties (`.claude/rules/tests.md`)
- Vérification complète (dev + tsan + release, tous les tests) : `scripts/check-full.sh`
- Chaîne ABC (Python, `calibration/README.md`) : installer, `calibration/installer.sh` ; tester, `calibration/tester.sh` (moins d'une minute, hors du hook)
- Catala : voir `legislation/README.md`
- Bancs du backend législatif (preset `release`) : `./build/release/bench/microsim_bench --benchmark_filter=<regex>` ; campagne complète et données brutes : `scripts/bench-catala.sh [étape]` (méthode : `docs/mesures-catala-J1.md` ; derniers résultats : `docs/mesures-catala-J4bis.md`)

Le hook `Stop` lance `scripts/check-fast.sh` (compilation, 4 tâches à la fois par défaut, + tests `[fast]` sans `[long]`). Tu ne peux pas terminer tant qu'il échoue.

## Conventions

- **Langue** :
  - Identifiants en anglais.
  - Les notions juridiques françaises gardent leur nom, sans accents : `Trimestres`, `decote`, `sam`, `aspa`, `reversion`.
  - Commentaires et documentation en français.
- **Types forts** : `include/microsim/types.hpp`.
  - Jamais de `double` ni d'entier nu pour de la monnaie (`Cents`), une durée légale (`Trimestres`) ou un identifiant (`PersonId`…).
  - Une nouvelle grandeur s'ajoute comme nouveau type, pas comme alias d'entier.
- **Données en colonnes** :
  - Pas de `struct Individu` ni de vecteur d'objets.
  - Une table est un ensemble de colonnes de même longueur. Un module est une fonction sur des colonnes qui déclare ce qu'il lit et ce qu'il écrit (SPEC.md § 11).
- **Aléa** :
  - Uniquement via l'API Philox du projet (`include/microsim/rng/`).
  - Jamais `rand`, `std::random_device`, `std::mt19937`, ni un générateur partagé entre threads.
- **Écarts au droit** : toute simplification ou imputation par rapport à la législation est inscrite dans `docs/ecarts-au-droit.md`, dans le même commit.
- **Dépendances** : uniquement via `cmake/deps.cmake`, version épinglée, et seulement quand la tâche en cours en a besoin.
- **Erreurs** : `std::expected` pour le chargement de données et de paramètres. Pas d'exceptions dans les boucles de simulation.

## Pièges

- `-Werror` est actif, y compris `-Wconversion` et `-Wsign-conversion` : convertir explicitement, ne jamais désactiver un avertissement localement sans le justifier en commentaire.
- Les dépendances sont déclarées `SYSTEM` dans `FetchContent` : leurs en-têtes ne doivent pas déclencher nos avertissements. Toute nouvelle dépendance suit le même modèle.
- Sanitizers : ASan et TSan sont incompatibles, d'où deux presets distincts.
