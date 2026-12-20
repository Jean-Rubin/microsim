# Backend Catala-C : observations et mesures (J1)

Ce document répond aux points de SPEC.md § 7.4. La tâche 1 de `docs/plan-J1.md` en fournit les premières observations, faites sur Catala 1.3.2 avec le module d'essai `legislation/essais/essai_c.catala_fr`. Les mesures chiffrées (débit, allocations, coût de l'arithmétique exacte) viendront à la tâche 12.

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

  Conséquences : un appel alloue au moins une structure par valeur, et la mémoire grandit jusqu'au `catala_free_all`. L'adaptateur l'appelle après chaque lot. La règle de `.claude/rules/core.md` (« aucune allocation dans les boucles chaudes ») ne peut donc pas être respectée à l'intérieur du code Catala : c'est un coût à mesurer à la tâche 12.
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

**Choix provisoire (tâche 8)** : option 3. Tous les appels au runtime passent par un verrou de processus (`src/legislation/catala_glue.cpp`, `detail::run_rows`). Un appel depuis une région OpenMP est donc sûr, mais sérialisé ; le test `[omp]` de `tests/legislation/test_regime_general.cpp` le vérifie (4 threads, résultats identiques). La tâche 12 tranchera entre le correctif local et le parallélisme par processus.

## 4. Défaut constaté : fuite à l'initialisation

Au premier `catala_do`, `catala_init` alloue `zconst_100` avec le `malloc` par défaut de GMP, *avant* d'installer son propre allocateur. Les appels suivants le réinitialisent sans libérer ce premier bloc. Il en résulte une fuite de 8 octets, une seule fois par processus. LeakSanitizer la signale dès qu'un processus fait deux appels.

Elle est neutralisée de façon ciblée (`__lsan_default_suppressions`, motif `leak:catala_init`), définie une seule fois pour le processus dans `src/legislation/catala_glue.cpp`.

**Signalement en amont** : deux issues sont rédigées, pas encore publiées, avec leurs reproductions minimales. La première couvre la fuite et le plantage multi-thread, qui ont la même cause (`zconst_100`) ; la seconde, le pointeur nul de `catala_malloc`. Le correctif proposé supprime `zconst_100` : on divise directement par 100 (`mpz_tdiv_qr_ui`, ou un `mpz_t` local), et on compare des tailles dans `catala_malloc`. Il règle les trois défauts, et donne des arrondis identiques octet pour octet à ceux du runtime actuel, de −1 000 € à +1 000 €.

### Comportement indéfini dans `catala_malloc`

Sur un tas vide (premier appel d'un thread), `catala_malloc` calcule `ptr + sz` alors que `ptr` vaut `NULL`, avant de tester la place restante. C'est formellement indéfini, sans effet en pratique. UBSan de Clang 19 l'arrête (« applying non-zero offset to null pointer ») ; GCC 13 ne le relève pas. Le contrôle `pointer-overflow` est retiré pour la seule bibliothèque `microsim_catala_c` (`cmake/catala.cmake`). C'est l'objet de la seconde issue.

### Appels de fermetures par un pointeur de type générique (tâche 10)

Le runtime appelle les fermetures du code généré par un pointeur de fonction de type générique (`const void *(*)(const void **, const void *)`), différent du type réel de la fonction (« call to function closure_annees_retenues through pointer to incorrect function type », `catala_runtime.c`). C'est formellement indéfini en C, et c'est la conception du backend C de Catala. Seul Clang le contrôle (`-fsanitize=function`, inclus dans `-fsanitize=undefined` pour le C depuis Clang 17) : la CI Clang dev échouait depuis la tâche 8 sur les quatre tests de liquidation, masqués ensuite par une erreur de compilation. Ce contrôle est retiré pour la seule bibliothèque `microsim_catala_c` (`cmake/catala.cmake`), comme `pointer-overflow`. Pas encore signalé en amont.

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

## 7. À mesurer à la tâche 12

- Débit (appels par seconde) en mono-thread, et en multi-thread si `zconst_100` est contourné.
- Nombre d'allocations et mémoire par appel, et choix de la fréquence de `catala_free_all`.
- Coût de GMP par rapport à un calcul en `int64` équivalent.
- Parallélisme : selon la réponse en amont, appels concurrents sous TSan avec un runtime corrigé, ou parallélisme par processus.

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
