---
name: new-module
description: Ajouter un module de simulation (comportemental, démographique, alignement, adaptation légale) au moteur. À utiliser dès qu'une tâche crée un nouveau module ou change les colonnes qu'un module lit ou écrit.
---

# Ajouter un module de simulation

1. **Situer le module** dans la boucle annuelle de SPEC.md § 2, c'est-à-dire choisir son étape : `Stage::Transitions` (a), `Unions` (b1), `Matching` (b1 bis), `DatedEvents` (b2), `Households` (b3), `Alignment` (c), `AnnualSummary` (d), `Legislation` (e), `Allocations` (e bis), `Arrivals` (e ter) ou `Retirement` (f).
2. **Déclarer ses accès** dans le module, qui est une struct sans état mutable :

   ```cpp
   struct Mortality {
       using access = Access<Reads<persons::BirthDate>, Writes<persons::DeathDate>>;
       void run(View<access> v, const YearContext& ctx) const noexcept;
   };
   ```

   - `Reads<C…>` : valeur de l'année en cours. Le producteur de C tourne dans une étape antérieure, ou C est une colonne initiale que personne n'écrit.
   - `ReadsLagged<C…>` : valeur de l'année précédente, voulue. Le producteur de C tourne dans une étape **postérieure**, et C figure dans `Initial` (sinon la première année n'a pas de valeur).
   - `Writes<C…>` : écriture ; donne aussi la lecture de l'état antérieur. Ne pas déclarer la même colonne dans `Reads`.
   - `Appends<Table…>` : ajout de lignes, par `v.append<Table>(Field<C>{…}…)`.
   - Les colonnes `WriteOnce` (clés, attributs qui définissent la ligne : `episodes::Person`, `episodes::Start`…) ne s'écrivent jamais : on ajoute une ligne.
   - Le module n'accède qu'à sa vue : `v.read<C>()`, `v.write<C>()`, `v.append<T>(…)`, `v.rows<T>()`. Tout le reste est une erreur de compilation (« use of deleted function », avec un commentaire `ERREUR : …` sur la ligne citée).
   - **Ne jamais conserver un `ColumnView` d'une table au-delà d'un `append` sur cette table** : redemander `v.read<C>()` après l'ajout. Ce n'est pas vérifié à la compilation ; ASan le détecte en dev.
   - Les ajouts se font en série (pas dans une région OpenMP), dans l'ordre des identifiants.
   - Si une colonne écrite n'existe pas encore :
     - l'ajouter au schéma de sa table ;
     - ajouter ses invariants à `validate(Population)` ;
     - décider si la population initiale la fournit. Si non, l'exclure de `InitialColumns` (`include/microsim/engine/annual_schedule.hpp`).
3. **Enregistrer le module** dans `AnnualSchedule` (`include/microsim/engine/annual_schedule.hpp`), dans le `Step<Stage::…>` de son étape. Les modules d'une même étape doivent être indépendants : ordre indifférent, parallélisables. Ne jamais contourner la vérification.
   - Si la compilation échoue, l'erreur cite une struct `schedule_error::<Manquement><Colonne, Module…>` :

     | Manquement | Conduite à tenir |
     | :- | :- |
     | `WriteConflict` | deux écrivains dans l'étape : fusionner les modules ou changer l'un d'étape |
     | `ReadWriteSameStep` | lecture de ce qu'un autre module de l'étape écrit : changer l'un d'étape |
     | `AppendConflict` | ajout à une table qu'un autre module de l'étape déclare : changer l'un d'étape |
     | `ImplicitLaggedRead` | lecture avant production : `ReadsLagged<C>` si la valeur de l'an dernier est voulue, sinon placer le lecteur après le producteur |
     | `LaggedButProducedEarlier` | la colonne est déjà produite dans l'année : `Reads<C>` |
     | `LaggedWithoutWriter` | personne n'écrit la colonne : `Reads<C>` |
     | `LaggedNotInitial` | pas de valeur à T0 : la fournir dans la population initiale, ou lire après le producteur |
     | `NeverProduced` | ajouter le producteur, ou la colonne à `Initial` |
     | `WriteToWriteOnce` | ajouter une ligne plutôt que modifier une colonne `WriteOnce` |
     | `DuplicateDeclaration` | une seule déclaration par colonne (`Writes` donne la lecture) |
     | `StagesOutOfOrder` | étapes dans l'ordre a, b1, b1 bis, b2, b3, c…f de SPEC.md § 2, une fois chacune |

   - Ajouter un `static_assert(ValidSchedule<…>)` n'est pas nécessaire : instancier `Scheduler<AnnualSchedule>` fait la vérification et produit le message.
   - **Module au choix du scénario** (exemple : le départ, `DepartureSlot`) : l'ajouter comme variante d'un emplacement `OneOf<ModuleA, ModuleB>`, à la place du module dans le `Step`.
     - Chaque combinaison de variantes est vérifiée comme si elle était seule. Le message d'erreur nomme la variante fautive.
     - Chaque variante déclare ses propres accès. Une colonne écrite par une seule variante et lue plus loin doit aussi être produite quand l'autre est choisie.
     - Pour le départ : ajouter la valeur à `DepartureModule` (`transition_params.hpp`), son nom dans `src/scenario/load.cpp`, la variante à `DepartureSlot` et son cas dans `make_departure` (`engine/departure.hpp`). Le registre et le rejeu à T0 passent tous deux par `make_departure` : ne pas construire le module ailleurs.
     - Le nombre de combinaisons est le produit des tailles des emplacements, et le temps de vérification le suit.
4. **Aléa** : réserver une clé de flux propre au module, et ne tirer qu'à travers l'API Philox.
5. **Paramètres** : les déclarer dans le schéma des paramètres, avec une valeur dans le jeu de paramètres par défaut. Rien en dur dans le code.
6. **Tests** :
   - un test unitaire `[fast]` sur une petite population construite à la main ;
   - si le module tire de l'aléa, un test statistique à graine fixée (voir `.claude/rules/tests.md`) ;
   - un test de déterminisme : même graine, même résultat, en 1 thread et en N threads.
7. **Écarts au droit** : si le module simplifie ou impute une notion juridique, ajouter l'entrée dans `docs/ecarts-au-droit.md`.
8. **Vérifier** : `cmake --build --preset dev && ctest --preset dev -L fast`. Montrer la sortie.
