# Backend Catala-C : observations et mesures (J1)

Ce document répond aux points de SPEC.md § 7.4. La tâche 1 de `docs/plan-J1.md` en fournit les premières observations, faites sur Catala 1.3.2 avec le module d'essai `legislation/essais/essai_c.catala_fr`. Les mesures chiffrées et la recommandation sont celles de la tâche 12 : critères au § 8, écrits avant toute mesure, puis résultats aux § 9 à 19.

Sources : le C généré (`build/<preset>/catala/_targets/c/`) et le runtime livré par Clerk (`libcatala/catala_runtime.{h,c}`), lus directement.

## 1. Forme de l'interface C générée

Pour un module `Essai_c` contenant le champ d'application `Proratisation`, Clerk produit `essais/Essai_c.h` et `essais/Essai_c.c`. Le nom du module y devient `EssaiC`.

```c
typedef struct EssaiC__Proratisation_in {          /* entrées */
  CATALA_MONEY EssaiC__sam_in;                      /* entrée argent  → mpz_srcptr */
  CATALA_INT   EssaiC__trimestres_in;               /* entrée entier  → mpz_srcptr */
  const CATALA_OPTION(CATALA_TUPLE(CATALA_INT;CATALA_POSITION))
               EssaiC__duree_requise_in;            /* contexte entier */
  const CATALA_OPTION(CATALA_TUPLE(CATALA_DEC;CATALA_POSITION))
               EssaiC__taux_in;                     /* contexte décimal */
} EssaiC__Proratisation_in;

typedef struct EssaiC__Proratisation {             /* résultats */
  CATALA_MONEY EssaiC__pension;
} EssaiC__Proratisation;

const EssaiC__Proratisation* EssaiC__proratisation(const EssaiC__Proratisation_in*);
```

- **Une fonction C par champ d'application**, qui prend une structure d'entrées et rend un pointeur vers une structure de résultats. Les variables `interne` n'apparaissent pas.
- **Les variables `contexte` sont exposées** (point clé pour SPEC.md § 7.5) sous forme d'option :
  - `CATALA_NONE` : le code applique sa définition par défaut ;
  - `catala_some(catala_new_tuple(2, valeur, position))` : la valeur fournie remplace la définition.

  Les réformes paramétriques sans recompilation sont donc possibles, à condition que chaque paramètre réformable soit un `contexte` du champ d'application appelé.
- **Toutes les valeurs sont des pointeurs vers des objets GMP** : `entier` et `argent` sont des `mpz_t` (l'argent compté en centimes), `décimal` est un `mpq_t`. Ces objets sont alloués par `catala_new_int`, `catala_new_money`, `catala_new_frac`…
- **Le C généré est C89.** Les en-têtes générés supposent `catala_runtime.h` déjà inclus. Le code compile sans avertissement avec GCC 13. Clang signale `-Wabsolute-value` dans `catala_runtime.c` (`abs()` reçoit des `long`) : cela ne concerne que l'affichage des durées (choix du pluriel), aucun calcul.
- **Le code n'est pas tracé** : la génération de traces n'existe pas encore pour le backend C (notes de version 1.3.0).

## 2. Runtime et dépendances

- **GMP est obligatoire** : `catala_runtime.h` contient `#include <gmp.h>`, et le runtime se lie avec `-lgmp`. On l'obtient du paquet système `libgmp-dev`, trouvé par `pkg-config`.
- Les **dates** reposent sur `dates_calc.{h,c}`, livré avec le runtime : ce n'est pas une dépendance externe.
- Le **runtime est livré en sources** par `clerk build` dans `_targets/c/libcatala/`, avec la bibliothèque standard compilée en C (`Stdlib_fr.c`, `Money_fr.c`…, et leurs équivalents `_en`). Nous le compilons avec CMake dans `microsim_catala_c`, au lieu d'utiliser le Makefile généré.
- **La mémoire est gérée par blocs** :
  - `catala_malloc` découpe des blocs de 16 Kio, alloués dans un tas propre au thread ;
  - `catala_free` ne fait rien, et `catala_free_all()` libère tout d'un coup ;
  - `catala_init` installe cet allocateur **dans GMP pour tout le processus** (`mp_set_memory_functions`).

  Conséquences : un appel alloue au moins une structure par valeur, et la mémoire grandit jusqu'au `catala_free_all`. L'adaptateur l'appelle après chaque lot. La règle de `.claude/rules/core.md` (« aucune allocation dans les boucles chaudes ») ne peut donc pas être respectée à l'intérieur du code Catala : ce coût est mesuré au § 12.
- **Erreurs** : le runtime utilise `setjmp`/`longjmp`.
  - `catala_do(f)` installe le point de retour, appelle `f()`, et renvoie `NULL` en cas d'erreur (assertion, conflit, aucune valeur, division par zéro…).
  - Une erreur survenue **hors de `catala_do` appelle `abort()`**.
  - Un gestionnaire (`register_error_handler`) remplace le message sur stderr.
  - L'adaptateur passe toujours par `catala_do`, et ses fonctions de rappel ne créent aucun objet C++ non trivialement destructible.
  - Testé : une division par zéro remonte en `LegislationError::DivisionByZero`, et le runtime reste utilisable ensuite.
- **`catala_do` prend une fonction sans argument** (`void* (*)(void)`) : le lot en cours lui est passé par une variable `thread_local`. C'est un écart forcé à la règle « tout état passe en argument ».

## 3. État global et parallélisme

C'est ce qui conditionne la réponse au § 7.4 (« parallélisme par thread ou par processus »). Constats faits à la lecture du code. Le cas de `zconst_100` est confirmé par une reproduction minimale, décrite sous le tableau.

| État | Portée | Risque en multi-thread |
| :- | :- | :- |
| tas de `catala_malloc`, tampon `jmp_buf`, erreur levée, mode persistant | `__thread` | aucun |
| fonctions d'allocation de GMP (`mp_set_memory_functions`) | processus | toujours la même valeur écrite ; chaque thread alloue dans son propre tas |
| **`zconst_100`** (`static mpz_t`, la constante 100 servant aux arrondis monétaires) | **processus** | **réinitialisé par chaque `catala_do`, dans le tas du thread appelant**. Un thread qui appelle `catala_free_all` libère la mémoire qu'un autre thread est peut-être en train de lire. **Plantage constaté** (voir ci-dessous). |
| `error_handler`, `catala_language`, `catala_max_decimals` | processus | sans risque s'ils sont fixés une fois, avant tout calcul |
| `catala_type__…()` générés (`static catala_type ty` initialisé à la demande) | processus | initialisation paresseuse non protégée ; ces fonctions semblent réservées à l'introspection et à l'affichage, à vérifier |

**Reproduction** : 4 threads appellent chacun 10 000 fois `catala_do` sur `o_toint_mon` (arrondi d'un montant), suivi de `catala_free_all`. Résultats :
- 4 threads : erreur de segmentation dans 5 essais sur 5 ;
- 1 thread : 3 réussites sur 3 ;
- en déclarant seulement `zconst_100` en `__thread` : 10 réussites sur 10, et TSan ne signale rien.

**Conclusion** : en l'état, le runtime 1.3.2 **n'est pas sûr** si plusieurs threads appellent `catala_do` en même temps. Un correctif est rédigé pour l'amont (§ 4). Il y a trois options à évaluer à la tâche 12 :

1. Paralléliser par processus (SPEC.md § 7.4) ;
2. Faire accepter en amont le correctif du § 4 (supprimer `zconst_100`), ou l'appliquer localement en attendant ;
3. Sérialiser les appels.

**Choix provisoire (tâche 8)** : option 3. Tous les appels au runtime passent par un verrou de processus (`src/legislation/catala_glue.cpp`, `detail::run_rows`). Un appel depuis une région OpenMP est donc sûr, mais sérialisé ; le test `[omp]` de `tests/legislation/test_regime_general.cpp` le vérifie (4 threads, résultats identiques). La tâche 12 tranche entre le correctif local et le parallélisme par processus : voir § 13 et § 19.

## 4. Défaut constaté : fuite à l'initialisation

Au premier `catala_do`, `catala_init` alloue `zconst_100` avec le `malloc` par défaut de GMP, *avant* d'installer son propre allocateur. Les appels suivants le réinitialisent sans libérer ce premier bloc. Il en résulte une fuite de 8 octets, une seule fois par processus. LeakSanitizer la signale dès qu'un processus fait deux appels.

Elle est neutralisée de façon ciblée (`__lsan_default_suppressions`, motif `leak:catala_init`), définie une seule fois pour le processus dans `src/legislation/catala_glue.cpp`.

**Signalement en amont** (mis en attente à la clôture de J1 ; les correctifs locaux et le verrou restent en place) : deux issues sont rédigées, pas publiées, avec leurs reproductions minimales. La première couvre la fuite et le plantage multi-thread, qui ont la même cause (`zconst_100`) ; la seconde, le pointeur nul de `catala_malloc`. Le correctif proposé supprime `zconst_100` : on divise directement par 100 (`mpz_tdiv_qr_ui`, ou un `mpz_t` local), et on compare des tailles dans `catala_malloc`. Il règle les trois défauts, et donne des arrondis identiques octet pour octet à ceux du runtime actuel, de −1 000 € à +1 000 €.

### Comportement indéfini dans `catala_malloc`

Sur un tas vide (premier appel d'un thread), `catala_malloc` calcule `ptr + sz` alors que `ptr` vaut `NULL`, avant de tester la place restante. C'est formellement indéfini, sans effet en pratique. UBSan de Clang 19 l'arrête (« applying non-zero offset to null pointer ») ; GCC 13 ne le relève pas. Le contrôle `pointer-overflow` est retiré pour la seule bibliothèque `microsim_catala_c` (`cmake/catala.cmake`). C'est l'objet de la seconde issue.

### Appels de fermetures par un pointeur de type générique (tâche 10)

Le runtime appelle les fermetures du code généré par un pointeur de fonction de type générique (`const void *(*)(const void **, const void *)`), différent du type réel de la fonction (« call to function closure_annees_retenues through pointer to incorrect function type », `catala_runtime.c`). C'est formellement indéfini en C, et c'est la conception du backend C de Catala. Seul Clang le contrôle (`-fsanitize=function`, inclus dans `-fsanitize=undefined` pour le C depuis Clang 17) : la CI Clang dev échouait depuis la tâche 8 sur les quatre tests de liquidation, masqués ensuite par une erreur de compilation. Ce contrôle est retiré pour la seule bibliothèque `microsim_catala_c` (`cmake/catala.cmake`), comme `pointer-overflow`. Pas encore signalé en amont.

### Mois négatifs multiples de 12 dans `dc_add_months` (trouvé par le test différentiel du backend natif)

`dc_add_months` (`dates_calc.c`) calcule l'année et le mois d'arrivée par `month % 12 + 12` et `month / 12 - 1` dès que l'indice de mois est négatif. C'est faux pour un multiple négatif de 12 : −24 donne le mois 13 de l'année −3 au lieu du mois 1 de l'année −2. La date lue en sortie, une fois normalisée, est juste ; les **comparaisons**, faites champ par champ, sont fausses (« 2009-13-30 » < 2010-01-01).

Le cas se présente avec un levier `decalage_age_ouverture_droits` négatif. Exemple : né le 30 juin 1950, âge de 62 ans, décalage de −29 mois : 2012-06-30, puis 5 − 29 = −24 mois. L'ouverture tombe le 30 janvier 2010. Une pension au 1er janvier 2010 est pourtant liquidée, et le premier trimestre de l'année d'ouverture compte pour la surcote. L'**interpréteur** de Catala (`dates_calc.ml`, `add_months_to_first_of_month_date`) est juste : seul le runtime C s'en écarte.

Le défaut n'a été trouvé ni par les cas types Clerk ni par les tests C++ de la tâche 8 : aucun ne tombait sur ce cas. Le test différentiel natif/Catala (RapidCheck, 20 000 lots) l'a trouvé en quelques milliers de lots, puis l'a réduit à une ligne.

**Correctif toujours appliqué** (exactitude, pas d'option) : `cmake/catala_dates_patch.cmake` écrit une copie corrigée de `dates_calc.c` dans le dossier de construction (division par défaut), sur le modèle du correctif du runtime : le motif doit se trouver exactement une fois, sinon la construction échoue. Le C généré n'est pas touché. `clerk test` en C compile le runtime livré, non corrigé ; aucun cas type Clerk ne tombe sur ce cas. Le test « âge d'ouverture abaissé : multiple négatif de 12 mois » (`test_native_backend.cpp`) échoue pour le backend Catala sans le correctif, et passe avec. Le droit en vigueur et la réforme de la tâche 11 (décalage positif) ne sont pas concernés : les sorties de non-régression sont inchangées. **À signaler en amont** (troisième issue).

### Tas désaligné après une erreur (tâche 8)

`catala_malloc` est un allocateur par incrément qui **n'aligne pas** les blocs. Sur le chemin normal, les tailles demandées sont des multiples de 8 et l'alignement tient. Mais quand une `assertion` échoue, le code généré écrit la valeur fautive sur `stderr` (`catala_print`), et alloue au passage des chaînes de longueur quelconque. Les allocations suivantes sont alors désalignées (UBSan : « misaligned address … for type 'struct catala_array' »). L'adaptateur appelle `catala_free_all` après chaque ligne en échec, avant de reprendre : le tas repart d'un bloc neuf, aligné.

Conséquence visible : une assertion qui échoue écrit une ligne sur la sortie d'erreur (par exemple `date_effet = |2026-11-02|`). Le code est généré, on ne peut pas l'en empêcher.

## 5. Arithmétique et arrondis

- `entier` est à précision arbitraire (GMP), et `décimal` est un rationnel exact. L'adaptateur convertit les `mpz` en `int64` par `mpz_fits_slong_p` / `mpz_get_si`, et un dépassement remonte en `LegislationError::Overflow`.
- `argent × décimal` est arrondi au centime à **chaque** opération, les égalités s'éloignant de zéro (constaté : 0,01 € × 0,5 → 0,01 € ; −0,01 € × 0,5 → −0,01 €). L'expression `sam * taux * ratio` arrondit donc deux fois.
- `clerk test --backend c` confirme que le C et l'interpréteur donnent les mêmes résultats sur les cas types (3 sur 3).

## 6. Ergonomie de la conversion colonnes → structures Catala

Le premier essai (`src/legislation/essai_c.cpp`) donne une idée du coût. Pour chaque individu, il faut :
- une allocation GMP par entrée (`catala_new_money`, `catala_new_int`) ;
- remplir la structure `_in` ;
- relire chaque résultat `mpz`.

Les `contexte` communs au lot se construisent une seule fois. Le code est mécanique et pourrait être généré à partir de l'en-tête (tâche 8).

**Tâche 8** (`src/legislation/catala_backend.cpp`) :
- une entrée `liste de` structure devient en C un `const CATALA_ARRAY(Struct*)`, c'est-à-dire un `catala_array { size_t size; void const** elements; }`. L'adaptateur l'alloue dans le tas Catala (`catala_malloc`, public), avec une structure par ligne de carrière ;
- une date est un `const dc_date*` : `catala_new_date(a, m, j)` à l'aller, `dc_date_year/month/day` au retour ;
- un `contexte` de type durée prend `catala_new_duration(ans, mois, jours)` ; un décimal exact, `catala_new_frac(num, den)` (taux en cent-millièmes, coefficients en millièmes) ;
- un taux renvoyé (`mpq`) n'est accepté que s'il est un multiple exact de 1/100 000, sinon `NonRepresentable` ;
- finalement, les `contexte` sont **reconstruits à chaque ligne** : une valeur Catala ne survit pas à `catala_free_all`, appelé toutes les `kRowsPerFree` (1 024) lignes et après chaque échec. Leur coût est négligeable devant celui d'une liquidation ;
- une erreur sur une ligne est notée (`PersonId`, code), puis l'exécution reprend à la ligne suivante dans un nouveau `catala_do`. Les erreurs que détecte l'adaptateur lui-même (barème absent, dépassement) suivent le même chemin, sans passer par `longjmp`.

## 7. Mesures de la tâche 12 : plan du document

Les points listés ici à la tâche 1 (débit en mono-thread et multi-thread, allocations, fréquence de `catala_free_all`, coût de GMP face à l'int64, appels concurrents avec un runtime corrigé ou parallélisme par processus) sont mesurés aux § 9 à 17. Les critères de décision (§ 8) ont été commités seuls (commit `367854c`) avant la première mesure. La confrontation aux critères est au § 18, la recommandation au § 19.

## 8. Critères de décision (tâche 12)

**Écrits et validés avant toute mesure.** Ils sont commités seuls, avant le premier banc d'essai : le hash de ce commit prouve qu'ils précèdent les résultats. Ils ne changent plus. Si une mesure révèle un défaut des critères, ce défaut est discuté dans la recommandation, sans réécrire cette section.

### 8.1 Définitions

- **p₁** : part du temps total de la simulation de référence passée dans la législation.
  - Elle couvre les appels au backend : Catala généré, runtime, GMP et adaptateur (`catala_glue`, `catala_backend`).
  - La préparation des lots (`lots_rg`, bilan annuel) en est exclue : elle subsisterait avec un backend natif.
  - Configuration : 10⁵ personnes à T0, 2020-2070, scénario `reference`, un thread, audit désactivé. Le rejeu des droits à T0 est mesuré, mais rapporté à part.
- **p_N** : la même part à N = 6 threads (le nombre de cœurs P de la machine de mesure), avec le verrou actuel du runtime.
- **s** : facteur de gain natif / Catala, mesuré sur la règle la plus coûteuse réécrite en C++ avec des int64 (décote, et SAM s'il dépasse la moitié du coût de la liquidation).
- **G = 1 / ((1 − p₁) + p₁ / s)** : gain total qu'un backend natif apporterait au mieux sur la simulation (loi d'Amdahl).
- **C_VO** : coût législatif estimé du module `ValeurOption` (J5) pour 10⁵ personnes de 2025 à 2070, sous l'hypothèse centrale de l'extrapolation, avec le parallélisme réellement disponible.
- **Budget** : l'objectif indicatif de SPEC.md § 8.3, soit 10⁵ personnes de 2025 à 2070 en moins de 30 s sur un portable.

### 8.2 Seuils

| Critère | Catala dans la boucle | Zone grise : leviers moins coûteux d'abord | Backend natif justifié |
| :- | :- | :- | :- |
| A. Part dans la simulation | p₁ < 25 % (G < 1,33 quel que soit s) | 25 % ≤ p₁ < 50 %, ou G < 2 | p₁ ≥ 50 % **et** G ≥ 2 |
| B. `ValeurOption` (J5) | C_VO ≤ 15 s (moitié du budget) | 15 s < C_VO ≤ 60 s | C_VO > 60 s (deux fois le budget entier) |
| C. Parallélisme | p_N proche de p₁ | p_N ≥ 50 % alors que p₁ < 50 % : le remède est le parallélisme (correctif du runtime ou processus), pas un backend natif | — |
| D. Adaptateur | adaptateur < 1/3 du temps législatif | adaptateur ≥ 1/3 : on optimise d'abord notre code, sans test différentiel | — |

### 8.3 Règles de lecture

1. Un backend natif n'est recommandé que si A ou B tombe dans la dernière colonne, **et** si les leviers C et D, estimés à partir des mesures, ne suffisent pas à revenir sous le seuil. Il est alors **limité aux champs d'application dominants**, et validé par test différentiel contre Catala (SPEC.md § 7.3).
2. **Charge de la preuve** : le défaut de SPEC.md § 7.3 est Catala. Un seuil n'est franchi que si la borne prudente le franchit : le minimum de p₁ sur les répétitions, la borne basse de s. Un intervalle à cheval sur un seuil se lit comme « non franchi ».

### 8.4 Justification des seuils

- **25 %** : en dessous, même un backend natif infiniment rapide gagne moins d'un tiers du temps. Ce gain est à la portée du parallélisme par processus, que SPEC.md § 11 prévoit déjà pour les réplications et l'ABC.
- **50 % et G ≥ 2** : un backend natif double la maintenance du droit. Chaque réforme s'écrit deux fois, il faut un test différentiel, et le droit codé perd son lien avec le texte. Seul un gain d'au moins un facteur 2 sur la simulation entière paie ce prix.
- **15 s et 60 s** : budget de SPEC.md § 8.3.
  - Sous la moitié du budget, `ValeurOption` y tient avec le reste du modèle.
  - Au-delà de deux fois le budget entier, aucune optimisation de l'adaptateur ni de l'algorithme ne suffira vraisemblablement. Exemples de telles optimisations : réutiliser les acquisitions projetées, réduire les dates candidates comme le fait la propriété P de `TauxPlein`.
  - Entre les deux, on optimise d'abord, puis on remesure à J5 avec le vrai module.
  - L'ABC (10⁴ personnes, des milliers de simulations parallélisées par processus) passe à l'échelle linéairement : le critère B à 10⁵ personnes la couvre.
- **1/3 pour l'adaptateur** : c'est notre code. Le réduire ne demande ni test différentiel ni seconde copie du droit.
- **Stabilité** (SPEC.md § 7.3 cite aussi ce motif) : les défauts du runtime relevés au § 4 (`zconst_100`, tas désaligné, comportements indéfinis) sont traités par des contournements et des correctifs proposés en amont. À eux seuls, ils ne justifient pas un backend natif. Ce point est rappelé sans seuil.

## 9. Conditions de mesure

Relevé automatique : `scripts/bench-catala.sh env` → `docs/mesures-catala-J1/environnement.txt` ; contexte Google Benchmark dans chaque JSON.

| Élément | Valeur |
| :- | :- |
| Processeur | Intel Core Ultra 7 155H (hybride : 6 cœurs P avec hyperthreading, 8 cœurs E, 2 cœurs LP-E), 22 vCPU |
| Mémoire | 7,6 Gio visibles dans la VM |
| Système | WSL 3.0.5, noyau 6.18.58.1-microsoft-standard-WSL2, Windows 11 |
| Alimentation | sur secteur, mode Windows « Performances élevées » (déclaré, inchangé pendant les mesures), applications lourdes fermées |
| Compilateur | GCC 13.3.0, preset `release` : `-O3 -DNDEBUG`, `-ffp-contract=off -fno-fast-math` ; preset `profile` : en plus `-g -fno-omit-frame-pointer` |
| Bibliothèques | Catala 1.3.2, GMP 6.3.0, Google Benchmark v1.10.0 (épinglé par hash dans `cmake/deps.cmake`) |
| Profilage | perf 6.8 (`cpu-clock:u`, piles par pointeurs de cadre), valgrind 3.22 (callgrind) |

**Ce qu'implique WSL2** :
- l'invité est une machine virtuelle Hyper-V : l'hôte Windows ordonnance les vCPU, et un vCPU peut passer d'un cœur P à un cœur E sans que Linux le voie ;
- pas de `cpufreq` dans l'invité : la fréquence (turbo, limitation thermique) n'est ni lisible ni réglable ;
- pas de compteurs matériels : perf n'a que l'horloge logicielle, et `perf_event_paranoid = 2` limite l'échantillonnage à l'espace utilisateur (`cpu-clock:u`, `--user-callchains`) ;
- TSC invariant (`constant_tsc`, `nonstop_tsc`) : `steady_clock` est fiable.

**Parades** :
- bancs mono-thread épinglés (`taskset -c 2`) ;
- 20 répétitions de 0,2 s au moins, entrelacées au hasard (`--benchmark_enable_random_interleaving`) : une dérive de fréquence se répartit sur toutes les variantes ;
- médiane, écart absolu médian (MAD) et coefficient de variation (CV) rapportés, CV > 5 % signalé (⚠) ;
- comparaisons faites en rapports mesurés dans le même processus (Catala contre natif, avec et sans `contexte`, étapes de l'adaptateur) ;
- grandeurs exactes, sans bruit : décomptes d'allocations (runtime instrumenté, preset `bench-count`), instructions callgrind ;
- recoupements : `TimedBackend` contre perf contre callgrind (§ 15), débit multi-thread contre durée murale (§ 13).

Dispersion constatée : CV de 1 à 4 % sur presque tous les bancs. Exceptions, sans effet sur les médianes (MAD < 1 µs) : `Liquidation_free/16384` (CV 26 %, une répétition à 88,8 µs) et `Sam_etape` 2 et 3 (CV 9-11 %, quelques répétitions vers 32 µs).

**Entrées** : lignes réelles, pas synthétiques. Une population de 2 820 foyers (~10⁴ personnes) est générée puis rejouée ; un décorateur enregistre les lots envoyés au backend (acquisitions de toutes les années, liquidations du rejeu et de la planification des départs, revalorisations). Les bancs rejouent ces lignes (`bench/catala_bench.cpp`).

**Reproduire** : `scripts/bench-catala.sh` (toutes les étapes) ou `scripts/bench-catala.sh <étape>` ; tableaux : `scripts/bench-tables.py`. Données brutes : `docs/mesures-catala-J1/`.

## 10. Coût d'un appel

Release, vCPU 2, médiane de 20 répétitions, par ligne (`bench-release.json`) :

| Famille | lot de 1 | lot de 64 | lot de 1 024 | lot de 10 000 |
| :- | -: | -: | -: | -: |
| Acquisition (`AcquisitionAnnuelle`) | 386 ns | 287 ns | 294 ns | 297 ns |
| Liquidation (`LiquidationRg`) | 25,7 µs | 31,4 µs | 41,8 µs | 42,5 µs |
| Service (`RevalorisationRg`) | 450 ns | 339 ns | 342 ns | 341 ns |

- Le lot de 1 rappelle toujours la même ligne (cache chaud) et le lot de 64 prend les 64 premières lignes enregistrées : ils ne mesurent pas seulement l'effet de la taille du lot. L'effet propre de `catala_do` et de `catala_free_all` est isolé au § 12.
- **Débit** : environ 3,4 millions d'acquisitions et 24 000 liquidations par seconde et par cœur.
- **Une liquidation coûte autant que 140 acquisitions.** Elle domine tout le reste (§ 15).
- Par classe (`Liquidation_classe`) : les comptes ont tous au moins 30 lignes à la liquidation, les classes plus courtes sont vides. 30-41 lignes, droit non ouvert : 35,6 µs ; 42 lignes et plus : 44,3 µs (taux plein), 40,7 µs (décote), 39,5 µs (non ouvert). Le coût dépend peu du statut et de la longueur.

## 11. Surcoût de l'adaptateur

Bancs `*_etape` : la même boucle `run_rows`, arrêtée après chaque étape (`Liquidation_etape`, `Acquisition_etape`).

| Étape | Liquidation | Acquisition |
| :- | -: | -: |
| 0. ligne vide (boucle, `catala_do`) | 1,1 ns | 1,1 ns |
| 1. entrées construites | 3,89 µs | 32,5 ns |
| 2. entrées + champ d'application | 41,35 µs | 279,7 ns |
| 3. complet (+ lecture des sorties) | 41,54 µs | 296,8 ns |
| **Adaptateur (1 + 3 − 2)** | **4,1 µs, soit 9,8 %** | **50 ns, soit 17 %** |

- L'adaptateur de la liquidation coûte surtout par ses allocations : la carrière devient une liste Catala de structures, avec un objet GMP par champ (608 `catala_malloc` par ligne, § 12). perf n'attribue que 2,5 % du temps législatif au code de l'adaptateur lui-même ; le reste de son coût apparaît dans GMP et `catala_malloc`.
- **Critère D : adaptateur < 1/3** (9,8 % sur la liquidation, qui fait 97 % du temps législatif).

## 12. Allocations

Runtime instrumenté (preset `bench-count`, `MICROSIM_CATALA_COUNT_ALLOCS`) : compteurs propres au thread dans `catala_malloc`, qui sert aussi d'allocateur à GMP. Valeurs exactes, par ligne (`allocations.json`) :

| Appel | `catala_malloc` | octets | blocs de 16 Kio |
| :- | -: | -: | -: |
| Liquidation complète | 5 606 | 78 969 | 4,83 |
| dont entrées (adaptateur) | 608 | 9 723 | 0,59 |
| Acquisition | 46,7 | 622 | 0,04 |
| Service | 54 | 744 | 0,05 |
| `SamRg` seul | 2 623 | 37 866 | 2,31 |
| `DecoteRg` seul | 149 | 2 115 | 0,13 |
| SAM et décote natifs | 0 | 0 | 0 |

**Fréquence de `catala_free_all`** (`Liquidation_free`, mêmes 16 384 lignes, libération toutes les k lignes) :

| k | 1 | 64 | 1 024 (actuel) | 16 384 |
| :- | -: | -: | -: | -: |
| µs par ligne | 35,6 | 37,1 | 42,3 | 43,9 |

Libérer après chaque ligne est **16 % plus rapide** que toutes les 1 024 lignes : 79 Ko par ligne tiennent dans le cache L2, 80 Mo non. Le coût de `catala_do` et de `catala_free_all` à chaque ligne est négligeable (1,1 ns pour une ligne vide). C'est un levier gratuit : `kRowsPerFree = 1` (§ 19).

**Arithmétique exacte** : dans le temps législatif de la simulation complète (perf, § 15), runtime Catala (listes, fermetures, `catala_malloc`) 42,1 %, GMP 34,0 %, libc (`malloc`, `memset`) 13,5 %, code généré 3,4 %, adaptateur 2,5 %, bibliothèque standard Catala 2,1 %. Le coût de GMP face à l'int64 est mesuré règle par règle au § 16.

## 13. Parallélisme

`BM_Liquidation_threads` : chaque thread liquide son propre lot de 256 lignes avec le même backend. Débit agrégé, médiane de 20 :

| Threads ou processus | Verrou (production) | Runtime corrigé (`bench-patch`) | efficacité | Processus indépendants |
| :- | -: | -: | -: | -: |
| 1 | 22 235 (27 200 épinglé sur un vCPU) | 22 838 | 1,00 | 23 813 |
| 2 | — (32 595 affiché) | 48 140 | 1,05 | 46 790 |
| 4 | — (38 176 affiché) | 95 027 | 1,04 | 89 799 |
| 6 | **26 900 à 27 300 réels** (39 843 affiché) | **132 318** | **0,97** | 129 941 |
| 8 | — (33 600 affiché) | 158 608 | 0,87 | 149 869 |
| 12 | — (35 084 affiché) | 181 958 | 0,66 | 185 471 |
| 16 | — (34 932 affiché) | 207 179 | 0,57 | 206 477 |
| 22 | — (35 870 affiché) | 201 556 (248 000 au contrôle) | 0,40 | 239 414 |

- **Avec le verrou, aucun gain.** Google Benchmark affiche pourtant jusqu'à 1,8× : il divise la somme des lignes par la *moyenne* des temps réels des threads. Avec un verrou non équitable, les threads finissent l'un après l'autre, et cette moyenne sous-estime la durée du lot entier. Contrôle par la durée murale du processus (différence entre 120 et 20 itérations fixées, `threads-controle-mur.txt`) : 26 900 à 27 300 lignes par seconde à 6 threads, soit le débit d'un seul cœur. Les 6 threads épinglés sur un seul vCPU n'affichent d'ailleurs aucun gain (25 300 contre 27 200).
- **Runtime corrigé** (`MICROSIM_CATALA_RUNTIME_PATCH`, `zconst_100` propre au thread, sans verrou) : efficacité 0,97 jusqu'à 6 threads (les 6 cœurs P), puis coude (cœurs E, hyperthreading). Même contrôle par la durée murale : 136 000 lignes par seconde à 6 threads, 248 000 à 22, conformes à l'affichage. Le débit plafonne vers 200 000-250 000 lignes par seconde : moins de 11 cœurs équivalents.
- **Processus indépendants** : même courbe que le runtime corrigé jusqu'à 16, un peu meilleure à 22 (239 000).
- **Sûreté du runtime corrigé** : construction TSan avec Clang 19 et libomp (`-DMICROSIM_CATALA_RUNTIME_PATCH=ON`) : le test `[omp]` « Régime général : appels concurrents depuis OpenMP » passe, et le banc à 1-22 threads ne lève aucun avertissement. Sorties de `microsim run scenarios/reference.toml` (2 820 foyers) identiques octet pour octet entre `release` et `bench-patch`, à 1 et à 6 threads (`states`, `aggregates`, `alignment`, scénario canonique).
- **Dans la simulation**, le parallélisme n'apporte rien aujourd'hui : 52,8 s à 1 thread, 51,5 s à 6, 53,1 s à 22. Les modules `LegislationRg` (étape e) et `TauxPlein` (étape f) appellent le backend hors des régions parallèles, par lots annuels : la législation reste série avec ou sans verrou. p₆ = 89,4 % (min 88,2 %), proche de p₁.

## 14. Variables `contexte`

| Leviers | Liquidation (µs) | Acquisition (ns) |
| :- | -: | -: |
| aucun (`CATALA_NONE`) | 41,51 | 294,0 |
| tous fournis, aux valeurs par défaut | 41,51 | 315,6 |
| réforme `aod_plus_1an` | 41,85 | — |

Fournir les leviers coûte 22 ns par acquisition (+7 %) et rien de mesurable sur la liquidation ; la réforme `aod_plus_1an` coûte +0,8 %. Les réformes paramétriques par `contexte` (SPEC.md § 7.5) sont gratuites.

## 15. Part de la législation dans la simulation complète

`bench/sim_profile.cpp` : scénario `reference`, 28 200 foyers (100 289 personnes à T0, 140 643 en 2070), 2020-2070, audit désactivé, 5 répétitions. Un décorateur (`TimedBackend`) chronomètre chaque lot, par appelant et par famille (`sim-1e5-threads1.json`).

- **Simulation** : médiane 52,78 s (49,9 à 52,9).
- **Législation** : 46,80 s, **p₁ = 88,5 %** (min 87,9 %, max 88,9 %).
- Rejeu des droits à T0, rapporté à part : 4,05 s, dont législation 76 %.

| Appelant | Famille | temps (s) | lignes | µs par ligne |
| :- | :- | -: | -: | -: |
| étape e (`LegislationRg`) | acquisition | 0,71 | 2 381 324 | 0,30 |
| étape e | liquidation | 2,64 | 46 310 | 57,0 |
| étape e | service | 0,32 | 912 614 | 0,35 |
| étape f (`TauxPlein`) | acquisition projetée | 0,25 | 790 067 | 0,32 |
| étape f | **liquidation** | **42,88** | **836 019** | 51,3 |

**La liquidation fait 97 % du temps législatif** (45,5 s sur 46,8). L'étape f en fait 92 % à elle seule : pour trouver la date de départ, `TauxPlein` liquide environ 1,5 fois par an chaque personne de 55 à 69 ans non retraitée (836 019 liquidations, 11 012 personnes par an en médiane). En situation, la liquidation coûte 51 µs par ligne contre 42 µs au banc (lignes de fin de projection, lots et cache différents) : c'est le coût en situation que retient l'extrapolation (§ 17).

**Recoupements** :
- preset `profile` (pointeurs de cadre) : 49,6 s, p = 87,7 % : surcoût négligeable ;
- **perf**, même périmètre, 49 103 échantillons : législation (un cadre `run_rows` dans la pile) 85,8 %, contre 87,7 % par `TimedBackend` sur la même exécution, écart de 1,9 point, sous la tolérance de 5 points. Hors législation : préparation des lots 2,5 %, reste 11,7 % (`perf.txt`) ;
- **callgrind** (10⁴ personnes, 2020-2030, décompte d'instructions inclusif) : `liquidation_rg` 71,5 % des instructions, acquisition 8,3 % (`callgrind.txt`). Le périmètre plus court donne plus de poids au rejeu et aux acquisitions, sans changer l'ordre.

**Où va le temps de la liquidation** (perf sur `BM_Liquidation/1024`, vCPU 2, ~38 000 échantillons) :

| Part de l'appel de liquidation complet | avant extraction du SAM (ligne du C généré dans `liquidation_rg`) | après (`scripts/bench-catala.sh liqperf`, `liquidation-perf.txt`) |
| :- | -: | -: |
| SAM | 50,2 % | 49,9 % (`SamRg`) |
| surcote | 27,7 % (trimestres potentiels) | 23,3 % (`trimestres_civils_apres_ouverture` seule) |
| décote | 3,6 % | 3,4 % (`DecoteRg`) |
| entrées de l'adaptateur (carrière) | — | 9,7 % |

Callgrind donnait de 50 à 57 % pour le SAM. Le SAM pèse donc **la moitié** du coût de la liquidation, à la limite du seuil fixé avec la borne native (« SAM s'il dépasse la moitié ») ; c'est la plus grosse composante, deux fois la surcote : il est extrait comme la décote, et sa réécriture donne la borne la plus prudente (§ 16).

## 16. Borne du gain natif

Deux règles réécrites en C++ avec des int64 et les types du modèle (`bench/native_rules.cpp`), après extraction de leur champ d'application Catala dans `rg_liquidation.catala_fr` :
- **`DecoteRg`** (R. 351-27) : mois entamés, trimestres arrondis par excès, taux exact en cent-millièmes ;
- **`SamRg`** (R. 351-29) : salaires revalorisés exacts en 1e-5 €, n meilleures années par tri partiel, arrondi au centime avec égalités loin de zéro.

`LiquidationRg` appelle ces deux champs ; aucune règle ne change (cas types 10 et 11 de `test_rg_liquidation.catala_fr`, `clerk test` en interprété et en C ; cas types C++ et sorties de non-régression inchangés). **Coût de l'extraction** (`extraction-sous-champs.txt`, 6 tours entrelacés de 5 répétitions) : 43,16 µs tout en ligne, 43,64 µs avec `DecoteRg` seul (+1,1 %), 43,36 µs avec les deux (+0,5 %) : dans le bruit (min-max ± 4 %). Les mesures de simulation, faites avec `DecoteRg` seul, restent valables.

**Test différentiel** (`tests/legislation/test_native_bound.cpp`, `[fast]`) : natif = Catala exactement, échecs compris (assertion, barème manquant), sur les cas types et sur 100 lots aléatoires par règle (RapidCheck). Démonstration : un arrondi par défaut des trimestres de décote est détecté par le cas type et réduit par RapidCheck à une ligne (1 mois avant l'annulation) ; un filtre des années décalé de 1948 à 1949 est détecté par le test aléatoire (`Catala 4, natif 0`). Défauts retirés.

| Règle | Catala complet | dont champ seul | natif | s (médianes) | s prudent (min Catala / max natif) |
| :- | -: | -: | -: | -: | -: |
| Décote (`Decote_etape`) | 1,05 µs | 0,89 µs | 5,8 ns | 181 | **166** |
| SAM (`Sam_etape`) | 25,3 µs | 22,2 µs | 0,65 µs | 39 | **37** |

Mêmes entrées et mêmes sorties (types du modèle) des deux côtés ; le natif n'alloue rien. Le SAM est la règle la plus coûteuse réécrite : **s = 37** (borne prudente) pour les critères. Il reste le plus faible des deux : le tri et la somme en int64 coûtent davantage que les comparaisons de la décote.

## 17. Extrapolation à `ValeurOption` (J5)

`scripts/valeur-option.py`, à partir de la simulation à 10⁵ personnes : effectifs des 55-69 ans non retraités par an, de 2025 à 2070 (médiane 11 012), et coûts **en situation** de l'étape f (51,3 µs par liquidation, 0,32 µs par acquisition projetée, réutilisée entre candidats).

| Hypothèse | Dates candidates | liquidations | acquisitions projetées | C_VO, 1 thread | 6 threads (runtime corrigé, 0,97) | 22 threads (0,40) |
| :- | :- | -: | -: | -: | -: | -: |
| basse | une par an, de l'âge d'ouverture à 67 ans | 1,74 M | 3,30 M | 90 s | 15,5 s | 10,2 s |
| **centrale** | une par an, de l'âge courant à 70 ans | 4,73 M | 4,73 M | **244 s** | **41,9 s** | 27,7 s |
| haute | mensuelles jusqu'à 70 ans, × 10 trajectoires salariales | 567 M | 47 M | 29 120 s | 5 004 s | 3 309 s |

Avec le verrou actuel, le seul parallélisme disponible dans le processus est 1 : **C_VO = 244 s**. Avec un backend natif (s = 37) : 6,6 s à 1 thread.

## 18. Confrontation aux critères

| Critère | Mesure (borne prudente) | Colonne |
| :- | :- | :- |
| **A. Part dans la simulation** | p₁ = 88,5 % (min **87,9 %**) ; s = **37** ; G = 1 / (0,121 + 0,879 / 37) = **6,9** | **Backend natif justifié** (p₁ ≥ 50 % et G ≥ 2) |
| **B. `ValeurOption`** | C_VO = **244 s** (1 thread, verrou) | **Backend natif justifié** (> 60 s) |
| C. Parallélisme | p₆ = 89,4 % (min 88,2 %), proche de p₁ | Catala dans la boucle (le cas « p_N ≥ 50 % alors que p₁ < 50 % » ne se présente pas) |
| D. Adaptateur | 9,8 % du temps de la liquidation | Catala dans la boucle (< 1/3) |

**Règle 1 : les leviers moins coûteux suffisent-ils ?** Estimés à partir des mesures, au mieux et cumulés :
- **adaptateur** (critère D) : 9,8 % de la liquidation au plus ;
- **`kRowsPerFree = 1`** : −16 % sur la liquidation (§ 12) ;
- **parallélisme** (critère C), à N = 6 comme le fixent les critères : runtime corrigé, efficacité 0,97, et des appels législatifs répartis entre threads dans les étapes e et f, qui n'existent pas encore. Législation : 46,8 s / (6 × 0,97) × 0,84 ≈ 6,8 s, et le reste de la simulation, qui ne gagne presque rien à 6 threads (5,5 s), est inchangé.

| | p | G (s = 37) | A | C_VO centrale | B |
| :- | -: | -: | :- | -: | :- |
| Aujourd'hui | 87,9 % | 6,9 | natif justifié | 244 s | natif justifié |
| Tous les leviers, N = 6 | ≈ 55 % | ≈ 2,15 | **natif justifié** | ≈ 35 s | zone grise |

Les leviers sortent B de la dernière colonne, pas A. **Par les règles du § 8, un backend natif est justifié, limité aux champs d'application dominants.**

**Ce que les critères ne disent pas, et qu'il faut lire avec eux** (§ 8 : un défaut des critères se discute ici, sans les réécrire) :
- A se lit sur une **part**, pas sur une durée. Avec les seuls leviers, la simulation sans `ValeurOption` tiendrait dans le budget (≈ 6,8 + 5,5 ≈ 12 s pour 2020-2070, contre 30 s pour 2025-2070). C'est `ValeurOption` qui le fait déborder : ≈ 35 s de plus dans l'hypothèse centrale, et l'hypothèse haute reste hors de portée de tout parallélisme (≈ 3 300 s à 22 threads). Le budget complet ne tient qu'avec un backend natif (≈ 7 s pour la simulation, ≈ 7 s pour `ValeurOption` centrale, à 1 thread).
- A est fixé à N = 6, les cœurs P. Avec les 22 vCPU et tous les leviers, la part de la législation tomberait vers 40 % (zone grise : 46,8 s / 8,8 × 0,84 ≈ 4,5 s, contre 7,2 s pour le reste à 22 threads) ; mais ce débit (moins de 11 cœurs équivalents) se paie de toute la machine, que les réplications et l'ABC veulent déjà (SPEC.md § 11).
- G suppose que tout le temps législatif gagne le facteur s mesuré sur le SAM. Le résultat est robuste : G ≥ 2 dès s ≥ 2,3.

## 19. Recommandation

1. **Écrire un backend natif C++ pour `LiquidationRg` seulement**, validé par test différentiel contre Catala (réalisé : § 20, ×6,5 sur la simulation). Il porte 97 % du temps législatif de la simulation et la totalité du coût de `ValeurOption`. Gain attendu : simulation de référence de 52,8 s à ≈ 7 s à 1 thread ; `ValeurOption` centrale de 244 s à ≈ 7 s.
   - **Catala reste la source du droit.** Toute règle et toute réforme s'écrit d'abord en Catala, avec ses cas types Clerk ; le natif suit et doit donner **exactement** les mêmes sorties (Q7 : exactitude au centime, défaut du § 7.3, atteinte ici sur la décote et le SAM).
   - Test différentiel : carrières aléatoires (RapidCheck, comme `test_native_bound.cpp`) et population rejouée complète, sur le droit en vigueur et sur chaque jeu de leviers `ReformeRg`. Le backend natif accepte tous les leviers `contexte` de `LiquidationRg`.
   - **Choix du backend dans le scénario** (SPEC.md § 10) ; Catala reste disponible pour tout, et seul possible pour une réforme structurelle (module Catala alternatif, § 7.5) tant que le natif ne la couvre pas.
   - `AcquisitionAnnuelle` et `RevalorisationRg` restent en Catala : 3 % du temps législatif.
   - Le natif se compose des briques mesurées ici (`DecoteRg`, `SamRg`) et de la surcote (27,7 % de la liquidation), puis de l'ouverture du droit et de la durée d'assurance.
2. **Leviers gratuits, à appliquer en tout état de cause** :
   - `kRowsPerFree = 1` (−16 % sur chaque appel Catala, sans effet sur les sorties) ;
   - appels législatifs par lots répartis entre threads dans les étapes e et f : ils serviront aussi au backend natif.
3. **Parallélisme : question laissée ouverte à la tâche 8, tranchée.**
   - **Parallélisme par processus** pour les réplications et l'ABC (SPEC.md § 11) : même débit que le runtime corrigé, aucun runtime modifié.
   - **Correctif local du runtime : non activé en production.** L'option `MICROSIM_CATALA_RUNTIME_PATCH` reste disponible (désactivée par défaut) pour les mesures ; son intérêt disparaît dès que la liquidation est native (3 % du temps restant en Catala). Le verrou est conservé.
   - Le correctif reste proposé en amont (issues du § 4, à publier) : s'il est accepté, le verrou pourra être retiré.
4. **Conditions de réexamen** :
   - remesurer à J5 avec le vrai module `ValeurOption`, et à chaque nouveau champ d'application coûteux (J3, J4) : y appliquer les mêmes critères ;
   - une version de Catala nettement plus rapide (listes, allocations) ou un coût de maintenance du natif supérieur au gain feraient revoir la décision ;
   - si l'écart natif/Catala devient non nul sur un cas, c'est un défaut du natif : il se corrige, il ne se tolère pas.

## 20. Backend natif de la liquidation : réalisation et gain mesuré

Suite de la recommandation du § 19 (point 1).

**Code** :
- `src/legislation/native_liquidation.cpp` : `LiquidationRg`, `DecoteRg`, `SamRg` et les barèmes de `ParametresGeneration`, réécrits règle par règle ;
- `include/microsim/legislation/native_backend.hpp` : `NativeBackend`, acquisition et revalorisation déléguées à Catala ;
- `legislation.backend = "native"` dans le scénario.

**Arithmétique** : tout est entier et exact :
- salaires revalorisés en 1e-5 € (int64) ;
- taux en 1e-10 ;
- la pension est un seul quotient de deux entiers de 128 bits, arrondi au centime (égalités loin de zéro, comme `argent × décimal`).

Une ligne dont un calcul dépasserait 128 bits (leviers hors de toute valeur plausible) est confiée à Catala, qui calcule en précision arbitraire. Les échecs suivent l'ordre de Catala : barème manquant (adaptateur), assertion « 1er du mois », durée requise nulle, puis lecture des sorties (Overflow, NonRepresentable).

**Test différentiel** (`tests/legislation/test_native_backend.cpp`) : sorties **et** échecs identiques.

| Test | Contenu | Résultat |
| :- | :- | :- |
| `[fast]` RapidCheck | lots aléatoires : naissances 1925-2035, fins de mois et 29 février, effets hors du 1er du mois, carrières désordonnées, années absentes des tables, tous les leviers absents ou quelconques (décalages négatifs, durée requise nulle, taux nuls) ; 100 lots par exécution | identique |
| RapidCheck, campagne en release | même propriété, 5 graines × 20 000 lots | identique |
| Ordre des échecs | une ligne par cause, causes cumulées | identique |
| Repli au-delà de 128 bits | cas dédié | identique |
| `[slow]` simulation complète | 10⁴ personnes, 2020-2070, droit en vigueur et réforme de la tâche 11 | populations identiques au bit près |
| Bout en bout | `microsim run` avec chaque backend | tables décodées identiques |

Les cas types C++ de la liquidation passent par les deux backends (`TEMPLATE_TEST_CASE`).

**Défaut de Catala trouvé** : le test différentiel a révélé le défaut de `dc_add_months` (§ 4, mois négatifs multiples de 12). L'écart venait de Catala et non du natif : l'interpréteur Catala donne le résultat du natif. Le runtime C est corrigé à la construction.

**Gain** (`scripts/bench-catala.sh natif`, même séance et mêmes conditions que le § 9 ; Catala relancé pour contrôle). Banc, coût par ligne, médianes de 20 répétitions entrelacées (`natif-liquidation.json`) :

| Lot | Catala | natif | rapport |
| :- | -: | -: | -: |
| 1 ligne | 26,4 µs | 0,57 µs | 47 |
| 64 | 32,2 µs | 0,68 µs | 48 |
| 1 024 | 43,7 µs | 0,91 µs | 48 |
| 10 000 | 44,9 µs | 0,93 µs | 48 |
| classes de carrière (30 lignes et plus, 3 statuts) | 36,9 à 46,2 µs | 0,64 à 0,99 µs | 47 à 58 |

Le natif dépasse la borne prudente du § 16 (s = 37, SAM seul) : la surcote, l'ouverture du droit et la durée d'assurance y gagnent davantage que le SAM.

Simulation complète, 10⁵ personnes, 2020-2070, audit désactivé (`natif-sim-1e5-*.json`) :

| | Catala (contrôle, 3 rép.) | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) |
| :- | -: | -: | -: |
| simulation, médiane | 53,38 s | **8,23 s** (8,13 à 8,28) | 7,72 s |
| dont législation | 46,70 s (87,5 %) | 2,09 s (25,4 %) | 2,08 s (26,9 %) |
| dont liquidation, étape f | 42,86 s (51,3 µs par ligne) | 0,73 s (0,87 µs par ligne) | 0,74 s |
| rejeu des droits à T0 | 4,15 s | 2,19 s | 2,15 s |

- **Gain sur la simulation : ×6,5** à 1 thread, contre G = 6,9 prévu au § 18. La part restante de la législation (25 %) est aux deux tiers en Catala : acquisition et revalorisation, 1,32 s.
- **Budget du § 8.3** (10⁵ personnes de 2025 à 2070 en moins de 30 s) : la simulation de 2020 à 2070 tient en 8,2 s à 1 thread.
- **`ValeurOption`**, hypothèse centrale du § 17 (4,73 M liquidations et 4,73 M acquisitions projetées), avec les coûts en situation mesurés ici : 4,73 M × 0,87 µs + 4,73 M × 0,32 µs ≈ **5,6 s** à 1 thread, contre 244 s avec Catala. L'hypothèse haute (567 M liquidations) passe de 29 120 s à ≈ 510 s à 1 thread. Elle reste hors budget ; le parallélisme entre threads devient possible, puisque le natif n'a pas de verrou.
- **À 6 threads**, le gain est faible (7,7 s) : les appels législatifs restent séquentiels dans les étapes e et f, et le reste de la simulation profite peu des threads à cette taille. Le levier « appels législatifs répartis entre threads » du § 19 restait à appliquer (fait : « Leviers de la zone grise appliqués », ci-dessous).
- **Critères du § 8 à nouveau** : p₁ = 25,4 %, dans la zone grise (25 % ≤ p₁ < 50 %), au seuil bas. Les leviers suivants sont ceux de la zone grise : `kRowsPerFree = 1` sur l'acquisition Catala et parallélisme des appels. Rien ne justifie de porter l'acquisition en natif : elle coûte 0,31 µs par ligne, et Catala y est déjà rapide.

**Leviers de la zone grise appliqués** (§ 19, point 2) : appels législatifs répartis entre threads, et fréquence de `catala_free_all`.

*Appels par tranches* (`src/legislation/lots_rg.cpp`). Les trois lots du régime général (acquisition, liquidation, service) découpent leurs lignes en tranches consécutives, envoyées au backend depuis une boucle OpenMP (`schedule(dynamic, 1)`). Les échecs sont fusionnés dans l'ordre des tranches, donc du lot. Chaque ligne est calculée indépendamment des autres : les sorties et l'ordre des échecs sont ceux d'un appel unique, quel que soit le nombre de threads. Cela couvre les étapes e (`LegislationRg`) et f (`TauxPlein`), ainsi que le rejeu à T0.
- Liquidation : tranches de 64 lignes. Le natif n'a ni verrou ni état partagé, et les lots de la planification comptent environ 1 400 personnes.
- Acquisition et service : tranches de 16 384 lignes. Ces appels restent en Catala, sérialisés par le verrou de `detail::run_rows` ; le correctif du runtime n'est pas activé. Avec des tranches de 2 048 lignes, les passages du verrou d'un cœur à l'autre rendaient ces familles 10 à 25 % plus lentes à 6 threads qu'à 1. À 16 384, seuls les grands lots (étape e, rejeu) sont découpés.
- Contrat : le concept `LegislationBackend` admet désormais des appels simultanés sur des tranches disjointes. `TimedBackend` (bancs) compte le temps mural, c'est-à-dire l'union des intervalles des appels en cours, et non la somme de leurs durées. Ses `batches` comptent les appels (tranches) : les décomptes de cette mesure ne se comparent pas à ceux des mesures précédentes.

*Fréquence de `catala_free_all`* (`src/legislation/catala_glue.hpp`). Le runtime alloue son tas par blocs de 16 Ko mis à zéro (`calloc`). Le gain du § 12 ne vaut que pour une ligne lourde ; une ligne légère n'occupe qu'une fraction de bloc. Banc, coût par ligne, médianes de 20 répétitions entrelacées (`paralleles-free.json`) :

| Lignes par libération | 1 | 16 | 64 | 1 024 | 16 384 |
| :- | -: | -: | -: | -: | -: |
| liquidation | **36,2 µs** | | 38,0 µs | 43,6 µs | 44,7 µs |
| acquisition | 390 ns | 299 ns | **303 ns** | 309 ns | 327 ns |

- `kRowsPerFree = 1` pour la liquidation : −17 %.
- `kRowsPerFreeLight = 64` pour l'acquisition et le service. Libérer à chaque ligne y coûterait un `calloc` de 16 Ko par ligne, soit +26 % ; 64 lignes partagent un bloc.
- La recommandation « `kRowsPerFree = 1` sur chaque appel Catala » (§ 19, et le dernier point ci-dessus) est donc corrigée : elle ne vaut que pour les lignes lourdes.

*Sorties* : identiques au bit près avant et après le changement, à 1 et à 6 threads. Vérifié sur les fichiers Parquet (empreintes SHA-256, panel des pensions compris) de `microsim run` en natif à 10⁵ personnes et en Catala à 10⁴, et de `microsim compare` (réforme de la tâche 11). Un test `[omp]` (`tests/legislation/test_lots_rg.cpp`) fait passer des lots de plusieurs tranches, avec des échecs dans plusieurs d'entre elles, par 1 et 4 threads, et les compare à des lots d'une seule tranche.

*Gain* (`scripts/bench-catala.sh paralleles`, `paralleles-sim-1e5-*.json`). Simulation complète, 10⁵ personnes, 2020-2070, médianes :

| | natif, 1 thread (5 rép.) | natif, 6 threads (5 rép.) | Catala, 1 thread (contrôle, 3 rép.) |
| :- | -: | -: | -: |
| simulation, avant (mesure ci-dessus) | 8,23 s | 7,72 s | 53,38 s |
| simulation, après | 7,74 s (7,53 à 8,20) | **6,68 s** (6,58 à 6,85) | **39,91 s** |
| législation des étapes e et f, avant | 2,09 s | 2,08 s | 46,80 s |
| législation des étapes e et f, après | 2,03 s | **1,49 s** | 34,04 s |
| dont liquidation, étape f | 0,73 s | **0,19 s** | 30,95 s (37,0 µs par ligne) |
| dont acquisition et service, étapes e et f | 1,25 s | 1,29 s | 1,25 s |

- **À 6 threads : −1,04 s (−13 %)**, de 7,72 s à 6,68 s. Une mesure de l'état précédent dans la même séance donnait 7,16 s ; le gain propre aux leviers est donc d'environ 0,5 s, ce qu'économise la législation (2,08 → 1,49 s). La liquidation de l'étape f est divisée par 3,9 à 6 threads.
- **À 1 thread, pas de gain significatif** : 7,74 s contre 7,54 s pour l'état précédent mesuré dans la même séance, dans la dispersion des répétitions. La législation passe de 2,09 à 2,03 s, grâce aux 64 lignes par libération sur l'acquisition. L'écart avec les 8,23 s de la mesure ci-dessus tient aux conditions de la séance.
- **Backend Catala : −25 %** (53,4 → 39,9 s à 1 thread). La liquidation Catala gagne 28 % en situation (51,3 → 37,0 µs par ligne), plus qu'au banc (−17 %).
- **Ce qui reste** : à 6 threads, la législation ne pèse plus que 1,49 s sur 6,68 s, et l'acquisition et la revalorisation Catala sérialisées en font 1,29 s. Le reste de la simulation (environ 5,2 s) profite peu des threads à cette taille. C'est lui, désormais, qui borne le gain du parallélisme.

**Maintenance** : toute modification de `LiquidationRg`, de ses barèmes ou de ses leviers est reportée dans le natif dans le même commit (`.claude/rules/legislation.md`, `legislation/README.md`). Le test différentiel la vérifie.

