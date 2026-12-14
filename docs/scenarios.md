# Scénarios, exécutions et sorties

Tâche 10 du plan J1. Référence : SPEC.md § 8.2, § 9 et § 10.

## Commandes

```sh
microsim run <scenario.toml> [--out DIR] [--threads N] [--set clé=valeur]...
microsim resolve <scenario.toml> [--set clé=valeur]...   # scénario résolu, forme canonique, puis son hash
microsim schema                                          # scénario par défaut complet, commenté
```

| Code | Signification |
| :-: | :- |
| 0 | succès |
| 1 | usage : arguments de la ligne de commande |
| 2 | scénario : tout ce qui est détecté **avant** de simuler (syntaxe, clé inconnue, type, valeur, fichier d'entrée illisible ou invalide, cibles d'alignement incohérentes). Rien n'est écrit. |
| 3 | simulation : échec du générateur, du rejeu des droits, d'un contrôle annuel (invariants, `checks.alignment = "fail"`, audit) ou du backend législatif |
| 4 | écriture : dossier de sortie, fichier Parquet, manifeste |

Avec les codes 3 et 4, le dossier d'exécution existe et son manifeste indique `status` et `error`, si le manifeste a pu être écrit.

## Une seule source de vérité

Les structures C++ (`include/microsim/scenario/scenario.hpp` et les structures de paramètres existantes) portent les types et les valeurs par défaut. Un descripteur par structure (`include/microsim/scenario/describe.hpp`) donne, pour chaque membre, sa clé TOML et sa documentation. Tout le reste en est dérivé :

- le décodage et ses contrôles de type ;
- la forme canonique et le hash ;
- le schéma commenté (`microsim schema`, figé dans `tests/golden/scenario-defaut.toml`).

Un membre oublié dans un descripteur fait échouer la compilation (`static_assert(fully_described<T>())`, dans `src/scenario/load.cpp`). Ce n'est pas un générateur de code : SPEC.md § 8.2 prévoyait des structures générées à partir du schéma ; c'est l'inverse, le schéma est généré à partir des structures.

Les contrôles de valeurs sont ceux du code : `check_params` (générateur et moteur), `check_alignment`, plus les contrôles propres au scénario (`check_scenario`).

## Fusion : base et surcouches

- **Chaîne explicite** : un fichier peut déclarer `extends = "autre.toml"` à sa racine. Le chemin est relatif au fichier qui le déclare. La chaîne est remontée jusqu'à un fichier sans `extends` ; elle compte au plus 16 fichiers ; un cycle est une erreur.
- **Ordre** : de la racine de la chaîne à la feuille, puis les `--set` dans l'ordre de la ligne de commande. Le dernier qui écrit une clé l'emporte.
- **Tables** : fusionnées en profondeur, clé par clé.
- **Tout le reste, tableaux compris** (y compris les tableaux de tables) : remplacé en entier, jamais concaténé ni fusionné élément par élément.
- **Clé inconnue** : erreur, avec la liste des clés valides à cet endroit. Pour attribuer chaque faute au bon fichier, chaque fichier et chaque `--set` est d'abord validé seul (clés et types), avant la fusion.
- **Types** : un entier est accepté pour un flottant (si |n| ≤ 2⁵³, donc exact) ; un flottant n'est jamais accepté pour un entier. Les tableaux de longueur fixe (`std::array`) doivent avoir exactement la longueur attendue.
- **Chemins d'entrée** (`legislation.baremes`, `legislation.hypotheses_macro`, `alignment.file`) : relatifs au fichier qui les **déclare**, pas à la feuille ; un `--set` est relatif au répertoire courant.
- **Clés obligatoires** : `name`, `legislation.baremes`, `legislation.hypotheses_macro`, et `alignment.file` si `alignment.source = "file"`. Toutes les autres ont un défaut.
- **`--set clé=valeur`** : la valeur est lue comme du TOML (`--set name='"x"'` pour une chaîne, `--set 'output.panel=["persons"]'` pour un tableau). Un `--set` est une surcouche d'une seule clé, appliquée après la chaîne ; `--set extends=…` est refusé.

Les erreurs donnent le fichier (ou `--set n°k`), la ligne et la colonne, le chemin complet de la clé, le type attendu et ce qui a été trouvé ; elles sont toutes rapportées, pas seulement la première.

## Forme canonique et hash

Le scénario **résolu** (après fusion, défauts compris) est sérialisé sous une forme canonique :

- une ligne `clé.pointée = valeur` par feuille, triée par segments ;
- flottants au plus court aller-retour (`std::to_chars`), avec `.0` si besoin ; entiers en décimal ;
- valeur facultative absente (`legislation.reforme_rg.*`) : ligne omise ;
- `alignment.file` omis si `alignment.source` n'est pas `file` ;
- un fichier d'entrée est remplacé par `"sha256:<contenu>"`, un dossier par une table `{nom_de_fichier = "sha256:…"}` de ses fichiers : le hash dépend du contenu des entrées, pas de leur emplacement.

Le hash du scénario est le SHA-256 de ce texte ; le hash court en est les 12 premiers caractères hexadécimaux. Deux fichiers qui ne diffèrent que par la mise en forme, l'ordre des clés, les commentaires ou la notation des nombres ont le même hash. Les `--set` n'entrent dans le hash que par leur effet : un `--set` et la surcouche équivalente donnent le même hash (testé), et les `--set` sont en plus inscrits tels quels dans le manifeste.

`microsim resolve` affiche cette forme ; elle est aussi écrite dans chaque dossier d'exécution (`scenario.canonical.toml`).

## Réplications

`run.replications = R` simule R populations indépendantes, de même graine. L'indice de réplication r occupe les bits 31..8 de `ctr[3]` dans tous les tirages Philox, génération de la population comprise (`include/microsim/rng/philox.hpp`). La réplication 0 reproduit exactement les tirages antérieurs à la tâche 10. Deux scénarios de même graine (référence et réforme) partagent donc, réplication par réplication, les mêmes nombres aléatoires.

## Dossier d'exécution

`<DIR>/<name>-<hash court>/`, créé par `create_directory`, qui échoue si le dossier existe : une exécution n'en écrase jamais une autre. Si le nom est pris, `-2`, `-3`… sont essayés. Le manifeste est écrit **en dernier** : un dossier sans manifeste est une exécution interrompue.

| Fichier | Contenu |
| :- | :- |
| `scenario.canonical.toml` | forme canonique du scénario |
| `aggregates.parquet` | une ligne par (réplication, année, sexe, génération, diplôme) ayant au moins une personne vivante au 1/1 ou née dans l'année : `alive_start`, `births`, `deaths`, `alive_end`, `departures` (pensions prenant effet dans l'année), `pensions_in_service` et `pension_monthly_sum` (au 1/1 suivant, titulaire vivant), `droits_rows`, `trimestres_cotises`, `trimestres_assimiles`, `salaire_porte_au_compte` (de l'année) |
| `states.parquet` | personnes vivantes au 1/1 suivant, par cellule et par état du dernier épisode |
| `alignment.parquet` | journal de l'alignement (tâche 7) : bande, exposés, cible, réalisé, θ, statut |
| `panel/<table>/rep-NNNN.parquet` | si `output.panel` liste la table : la table du schéma en fin de simulation, une colonne par colonne du schéma |
| `panel/pensions_annual.parquet` | si `output.panel` contient `pensions` : montant de chaque pension en service au 1/1 de chaque année |
| `manifest.json` | manifeste, ci-dessous |

Chaque table commence par `scenario` (dictionnaire) et `replication`. Les énumérations sont des colonnes dictionnaire dont le dictionnaire est toujours complet ; les montants sont en centimes (`int64`), les dates en `date32`, une date absente est nulle. Les **écarts appariés** (tâche 11) iront dans `paired/` ; le manifeste réserve leur place (`paired`, liste vide en J1 ; `scenarios` est déjà une liste).

## Manifeste

`manifest.json`, clés triées :

- `format_version`, `microsim_version`, `status`, `error` ;
- `run` : `directory`, `started_at`, `finished_at` (UTC), `duration_seconds`, `threads` ;
- `scenarios[]` : `name`, `sha256`, `short_hash`, `chain` (chemin et SHA-256 de chaque fichier), `sets`, `inputs` (chemin et SHA-256 de chaque fichier d'entrée), `seed`, `replications`, `households`, `persons_t0` ;
- `paired` : réservé à la tâche 11 ;
- `code` : `git_commit`, `git_dirty` (fichiers suivis modifiés), `git_diff_sha256` (SHA-256 de `git diff HEAD`). C'est l'état du dépôt **à la construction** du binaire (`cmake/build_info.cmake`, régénéré à chaque construction), donc celui du code exécuté ;
- `toolchain` : compilateur et version, type de build, options de compilation effectives, versions de Catala, GMP, Arrow, toml++, de la bibliothèque standard et d'OpenMP ;
- `outputs[]` : chemin, nombre de lignes et SHA-256 de chaque fichier, dans l'ordre d'écriture.

Seuls les champs de `run` diffèrent entre deux exécutions identiques.

## Déterminisme

Deux niveaux :

1. **Contenu décodé** : même schéma, mêmes lignes dans le même ordre, mêmes valeurs au bit près. Toujours exigé.
2. **Octets** : en plus, fichiers identiques octet pour octet, à réglages d'écriture épinglés : même version d'Arrow (elle figure dans le fichier, champ `created_by`), écriture sur un seul thread, taille des groupes de lignes (`output.row_group_rows`), compression et niveau (`zstd` 3), pas d'index de pages, métadonnées sans horodatage.

Le test (`tests/app/test_run.cpp`) vérifie le **niveau 2** : deux exécutions du même scénario, l'une avec 1 thread et l'autre avec 4, donnent des fichiers identiques octet pour octet, et des manifestes identiques hors champs de `run`. Il relit aussi les fichiers (niveau 1). L'ordre des lignes ne dépend pas des threads : les tables sont construites séquentiellement après chaque année, dans l'ordre des identifiants et des cellules.

Portée de la garantie :

- **même binaire** : résultats identiques au bit près, quel que soit le nombre de threads (SPEC.md § 9) ;
- **niveaux d'optimisation, GCC et Clang** : pas garanti par construction, mais les sources d'écart connues sont fermées. `-ffast-math`, `-Ofast` et apparentés sont interdits (refus à la configuration, `#error` dans `types.hpp`), la contraction en FMA est désactivée (`-ffp-contract=off`), x86-64 utilise SSE2 (pas de x87), pas de `-march=native`. Restent les fonctions de `libm` (`exp`, `log`, `pow` dans les hasards), dont le résultat peut différer d'une bibliothèque C à l'autre, et la bibliothèque standard (algorithmes et distributions ne sont pas utilisés pour l'aléa). Mesure de la tâche 10 : voir `docs/plan-J1.md`.

## Arrow

Arrow C++ 26.0.1 est construit **depuis les sources**, une seule fois par compilateur, dans `.deps-cache/` (variable `MICROSIM_DEPS_CACHE`), par `cmake/arrow.cmake` : construction minimale, statique, Release, dépendances embarquées (zstd, Thrift, Boost en en-têtes), sans jemalloc ni mimalloc ni SIMD à l'exécution. Arrow n'apparaît que dans `src/output/parquet.cpp`.
