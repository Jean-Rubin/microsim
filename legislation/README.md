# Législation (Catala)

Ce dossier contient la législation du modèle, écrite en Catala, en syntaxe française et en programmation littéraire.

Organisation (SPEC.md § 7.1), un sous-dossier par régime :

```
legislation/
  clerk.toml            configuration Clerk : dossiers, cibles compilées en C
  essais/               essai technique de l'outillage (tâche 1), pas du droit
  baremes/              séries annuelles sourcées (CSV), chargées par l'adaptateur
    pass_smic.csv              PASS (depuis 1930), SMIC horaire (depuis 1951), salaire validant un trimestre (1930-2013)
    avpf.csv                   assiette mensuelle des parents au foyer (L. 381-1), 1972-2026
    coefficients_salaires.csv  coefficients de revalorisation des salaires, effets 1949-1993 et 2026
    revalorisations.csv        revalorisations des pensions et des salaires, 1949-2026
    revalorisations_fp.csv     revalorisations des pensions publiques, 1955-2026
    majoration_exceptionnelle.csv  celle de septembre 2023, pour les pensions déjà servies
    revalorisation_2020.csv    celle de janvier 2020, réduite au-delà de 2 000 € de pension totale
    reversion_minimum.csv      minimum annuel de la réversion, par date d'effet, 2013-2026
    reversion_plafond_majoration.csv  plafond trimestriel de la majoration de 11,1 %, idem
                               (valeur à la date, et non à l'année : revalorisations en cours d'année)
    minimum_contributif.csv    montants annuels, simple et majoré, idem
    minimum_contributif_plafond.csv  plafond mensuel des pensions personnelles, idem
    aspa.csv                   montants annuels, seul et couple, idem
    agirc_arrco_valeur_achat.csv  prix d'un point : Arrco jusqu'en 2018, Agirc-Arrco depuis 2019
    agirc_arrco_valeur_service.csv  valeur de service du point, idem
    agirc_valeur_achat.csv, agirc_valeur_service.csv  mêmes valeurs à l'Agirc, jusqu'en 2018
    agirc_arrco_*.csv          autre série : plafond de la majoration pour enfants, depuis 2019
    csg_seuils_retraite.csv    seuils de revenu fiscal de la CSG sur les pensions, 2017 à 2024
    fp_ages_durees.csv         âges et durée requise des fonctionnaires, par catégorie, rédaction et génération (J4)
    minimum_garanti.csv        montant annuel pour 40 ans de services, depuis 1951 ; seules les valeurs de 2004 et 2026 sont lues
    rafp_valeurs_point.csv     valeurs d'acquisition et de service du point RAFP, depuis 2005
    rafp_coefficients.csv      majoration selon l'âge, conversion en capital (titulaire, conjoint)
    point_indice.csv           traitement annuel de l'indice majoré 100, depuis 1951
  regime_general/       régime général simplifié (tâche 8)
    rg_parametres.catala_fr    AOD, durée requise, âge d'annulation par génération et date d'effet
    rg_acquisition.catala_fr   bilan annuel : trimestres cotisés, de parent au foyer et assimilés, salaire porté au compte
    rg_enfants.catala_fr       trimestres de maternité et d'éducation, par parent et par enfant
    rg_carriere_longue.catala_fr  début d'activité, durée cotisée, départ anticipé, pour les deux régimes (J4 bis) ; âges : params/carriere_longue.csv
    rg_inaptitude.catala_fr    inapte au travail ou ex-invalide : date d'ouverture, taux plein (J5)
    rg_liquidation.catala_fr   SAM, taux, décote, surcote, proratisation, montant
    rg_minimum.catala_fr       minimum contributif : complément, durées tous régimes, plafond des pensions personnelles (publique et RAFP comprises)
    rg_reversion.catala_fr     réversion : ouverture, ressources, montant, majorations, dernière révision
    rg_service.catala_fr       revalorisation annuelle des pensions servies
    rg_retraite_progressive.catala_fr  retraite progressive : conditions, fraction servie, pour tous les régimes (J4 bis) ; paramètres : params/retraite_progressive.csv
    rg_nouvelle_pension.catala_fr  seconde pension, acquise en cumul intégral : trimestres, salaire de base, plafond, montant
    tests/                     cas types Clerk
  agirc_arrco/          retraite complémentaire du privé (J3)
    aa_acquisition.catala_fr   valeur d'achat du point ; bilan annuel : assiettes et points des deux tranches
    aa_avant_2019.catala_fr    points Arrco et Agirc d'une année, pensions prises avant 2019 (J5)
    aa_coefficients_temporaires.catala_fr  coefficients de solidarité et majorants, situation de CSG (J5)
    aa_reversion.catala_fr     réversion : ouverture, part, points reversés, fin par remariage
    aa_liquidation.catala_fr   anticipation, majoration pour enfants, valeur du point, montant mensuel
    tests/                     cas types Clerk
  fonction_publique/    régimes de l'État et de la CNRACL (J4) ; parts des versants et des primes : params/fonction_publique.csv
    fp_acquisition.catala_fr   services d'une année : jours et trimestres
    fp_coordination.catala_fr  droit à pension publique, rétablissement au régime général, régime de chaque enfant
    fp_liquidation.catala_fr   trimestres liquidables, décote, surcote, minimum garanti, majoration pour enfants, montant
    fp_rafp.catala_fr          retraite additionnelle : points d'une année, date d'ouverture, rente ou capital, service
    fp_reversion.catala_fr     réversion publique et de la RAFP : condition de mariage, partage, limite, rente ou capital
    tests/                     cas types Clerk
  commun/               minima sociaux (J3)
    aspa.catala_fr             ASPA d'un foyer : âge, ressources, plafond, partage
    cumul.catala_fr            cumul d'un emploi et d'une retraite : réduction et suspension d'une année
    tests/                     cas types Clerk ; ceux de la retraite progressive y réunissent tous les régimes
```

Le droit (règles, barèmes par génération, leviers de réforme en `contexte`) vit en Catala. Les séries longues (PASS, SMIC, coefficients de revalorisation) sont des **données** dans `baremes/`, une source citée par ligne : elles changent chaque année, et le scénario doit pouvoir les remplacer sans recompiler. L'adaptateur (`src/legislation/catala_backend.cpp`) choisit la valeur de l'année et la passe au champ d'application ; une valeur absente donne l'erreur `MissingBareme`, jamais une extrapolation.

Syntaxe : voir `docs/catala-aide-memoire.md`. Interface C et runtime : voir `docs/mesures-catala-J1.md`.

## Versions

| Outil | Version | Remarque |
| :- | :- | :- |
| opam | 2.6.1 | la documentation Catala exige opam ≥ 2.2 ; le paquet Ubuntu 24.04 est en 2.1.5 |
| OCaml | 4.14.2 | version du switch recommandée par la documentation Catala |
| Catala et Clerk | 1.3.2 | un seul paquet opam ; `cmake/catala.cmake` refuse toute autre version |
| GMP | paquet système `libgmp-dev` | exigé par le runtime C de Catala et par `zarith` |

## Installation (Ubuntu 24.04, WSL compris)

Procédure suivie le 12/12/2026, dans cet ordre.

1. Paquets système (GMP pour le runtime C, `pkg-config` pour que CMake le trouve) :

   ```sh
   sudo apt install -y libgmp-dev pkg-config
   ```

2. opam 2.6.1, binaire officiel. Le script d'installation officiel sert seulement à télécharger le binaire et à vérifier sa somme sha512. On l'installe ensuite dans `~/.local/bin`, qui passe avant `/usr/bin` dans le `PATH`, sans `sudo` :

   ```sh
   curl -fsSL https://opam.ocaml.org/install.sh -o install.sh
   sh install.sh --download-only          # télécharge et vérifie le sha512
   install -m 755 opam-2.6.1-x86_64-linux ~/.local/bin/opam
   opam --version                         # 2.6.1
   ```

   Somme sha512 attendue (aussi épinglée dans `.github/workflows/ci.yml`) :
   `7adebf18584ac60251a54ecc438bb865f03be4bd96d77d403d8b1ebd0f9965393b79c59efbb1b39e1e6ce6c76e9a7efdedb91e3bb02ba9614f424d15802e9cff`.

3. Initialisation d'opam avec un switch OCaml 4.14.2 (compile OCaml : quelques minutes) :

   ```sh
   opam init -y -c 4.14.2 --shell-setup
   eval $(opam env)
   ```

4. Catala, en version épinglée :

   ```sh
   opam install -y catala.1.3.2
   catala --version    # 1.3.2
   clerk --version     # 1.3.2
   ```

   Les dépendances `conf-pandoc`, `conf-npm`, `conf-openjdk` et `conf-python-3-dev` ne concernent que le mode de développement de Catala (`cataladevmode`) : elles ne sont pas installées.

## Commandes

Depuis `legislation/` (après `eval $(opam env)`) :

| Commande | Effet |
| :- | :- |
| `clerk typecheck essais/essai_c.catala_fr` | vérification de types d'un fichier |
| `clerk test` | exécute, avec l'interpréteur, tous les champs d'application marqués `#[test]` |
| `clerk test --backend c` | les mêmes tests, compilés en C ; échoue si le C diffère de l'interpréteur |
| `clerk build` | génère le C des cibles de `clerk.toml` dans `_targets/c/` (ignoré par git) |

`scripts/check-full.sh` et la CI lancent `clerk test` puis `clerk test --backend c`.

## Intégration dans la construction CMake

`cmake/catala.cmake` :

- trouve `catala` et `clerk`, y compris hors de `eval $(opam env)` (il interroge `opam var bin`), et vérifie que la version est 1.3.2 ;
- trouve GMP par `pkg-config` ;
- lance `clerk build` à la compilation, quand un `.catala_fr` ou `clerk.toml` change. Le C est généré dans `build/<preset>/catala/_targets/c/`, jamais dans les sources ;
- compile le C généré et le runtime (`libcatala/`) en une bibliothèque statique `microsim_catala_c`, sans nos avertissements (code généré, non modifiable) mais avec les sanitizers du preset ;
- remplace `dates_calc.c` par une copie corrigée (`cmake/catala_dates_patch.cmake` : mois négatifs multiples de 12, `docs/mesures-catala-J1.md` § 4).

L'adaptateur C++ (`src/legislation/`) est le seul code qui inclut les en-têtes Catala.

### Ajouter un module Catala compilé en C

1. Déclarer le module (`> Module Nom`) dans une cible de `clerk.toml`.
2. Ajouter son `.c` généré (`_targets/c/<cible>/<Nom>.c`) à `_module_sources` dans `cmake/catala.cmake`, et le dossier de la cible aux `target_include_directories`.

### Pièges

- Clerk doit trouver les outils OCaml du switch : sans `eval $(opam env)`, il prend ceux du système (`/usr/lib/ocaml`) et échoue (« Required OCaml library not found »). `cmake/catala.cmake` place le dossier `bin` du switch en tête du `PATH`.
- Les en-têtes générés supposent `catala_runtime.h` déjà inclus : l'inclure en premier.
- `<gmp.h>` doit être inclus avant le bloc `extern "C"` qui contient les en-têtes Catala.
- Un champ d'application de test doit être public (bloc `catala-metadata`) et sans `entrée`.
- Seuls les `contexte` du champ **appelé** sont exposés en C : un levier de réforme se déclare au niveau du champ appelé par l'adaptateur, puis se transmet au sous-champ.
- Pas de citation Markdown `>` dans le texte littéraire : réservé aux directives `> Module` et `> Usage de`.

## Backend natif

`LiquidationRg` (avec `DecoteRg`, `SamRg` et les barèmes de `ParametresGeneration`) est aussi écrite en C++ : `src/legislation/native_liquidation.cpp`, backend `native` du scénario (décision de la tâche 12, SPEC.md § 7.3). **Le Catala reste la source du droit.** Toute modification de ces champs ou de leurs barèmes, et tout nouveau levier `contexte`, se fait d'abord en Catala avec ses cas types, puis est reportée dans le natif. Le test différentiel `tests/legislation/test_native_backend.cpp` (entrées et leviers aléatoires, simulation complète) doit rester vert : un écart est un défaut du natif.

`LiquidationFp` (pension du SRE et de la CNRACL, `fonction_publique/fp_liquidation.catala_fr`) a aussi un double natif, `src/legislation/native_liquidation_fp.cpp` : une ligne par personne et par date de départ essayée. Mêmes règles ; test différentiel dans `tests/legislation/test_native_liquidation_fp.cpp`. La coordination entre régimes (`Fp_coordination`) et la réversion (`Fp_reversion`, une ligne par ouverture) restent en Catala seulement.

`AcquisitionRafp` et `ServiceRafp` (points d'une année et montant annuel des rentes de la retraite additionnelle, `fonction_publique/fp_rafp.catala_fr`) ont le leur, `src/legislation/native_rafp.cpp` : une ligne par personne et par année, pour quelques produits. Le plafond de l'assiette et le taux de cotisation y sont recopiés. `LiquidationRafp`, une ligne par prestation, reste en Catala. Test différentiel dans `tests/legislation/test_rafp.cpp`.

`RevalorisationRg` (revalorisation annuelle, `regime_general/rg_service.catala_fr`) a le sien, `src/legislation/native_service.cpp` : un produit et un arrondi par pension en cours. Test différentiel dans `test_native_backend.cpp`.

`ReversionRg` (réversion du régime général, `regime_general/rg_reversion.catala_fr`) a un double complet, `src/legislation/native_reversion.cpp` : une ligne par réversion et par date de calcul, soit 531 000 lignes par simulation de référence, rejeu compris. Une ligne que la règle refuse, ou aux valeurs négatives ou démesurées, est confiée à Catala. Test différentiel dans `tests/legislation/test_native_reversion.cpp`. `ReversionFp`, `ReversionRafp` et `ReversionPoints`, une ligne par ouverture, restent en Catala seulement.

Trois champs de l'Agirc-Arrco ont aussi un double natif, `src/legislation/native_agirc_arrco.cpp`. Mêmes règles ; tests différentiels dans `tests/legislation/test_agirc_arrco.cpp` :

- `AcquisitionPoints` (points acquis dans l'année, `agirc_arrco/aa_acquisition.catala_fr`) : une ligne par personne et par année, pour quelques produits. Ses constantes (taux, nombres de plafonds) sont recopiées dans le natif ;
- `AcquisitionPointsAvant2019` (points Arrco et Agirc d'une année d'avant 2019, `agirc_arrco/aa_avant_2019.catala_fr`) : même calcul, avec les taux de chaque année, recopiés eux aussi ;
- `ServicePoints` (montant mensuel d'une pension en points, `agirc_arrco/aa_liquidation.catala_fr`) : une ligne par pension et par année, pour un calcul de trois produits.

Les valeurs du point, réforme comprise (`ValeurAchatAppliquee` et `ValeurServiceAppliquee`), restent calculées par Catala, une fois par lot.

`Allocation` (ASPA, `commun/aspa.catala_fr`) n'a pas de double complet : `src/legislation/native_aspa.cpp` reprend seulement les deux conditions qui rendent l'allocation nulle à coup sûr (aucun membre n'a l'âge requis, ou les pensions atteignent le plafond) et confie les autres foyers à Catala. Test différentiel dans `tests/legislation/test_aspa.cpp`.

`Cumul` (`commun/cumul.catala_fr`) a un double complet, `src/legislation/native_cumul.cpp`. Une ligne que la règle refuse, ou aux montants démesurés, reste confiée à Catala. Différentiel exact sur 20 000 lignes tirées au hasard, leviers compris : `tests/legislation/test_cumul.cpp`. Ses paramètres sont dans `params/cumul_emploi_retraite.csv`.

`NouvellePensionRg` (seconde pension d'un retraité en cumul intégral, `regime_general/rg_nouvelle_pension.catala_fr`) reste en Catala seulement : une ligne par seconde pension, ou par décès avant elle. Tests : `tests/legislation/test_nouvelle_pension.cpp`.

`DureeCotisee` et `DepartAnticipe` (carrières longues, `regime_general/rg_carriere_longue.catala_fr`) sont appelés par les deux liquidations de base, dont les doubles natifs partagent le leur, `src/legislation/regles_carriere_longue.hpp`. `DebutActivite`, une ligne par personne l'année de ses 21 ans, a le sien, `src/legislation/native_carriere_longue.cpp`. Différentiel exact sur 20 000 carrières tirées au hasard : `tests/legislation/test_carriere_longue.cpp`. Leurs barèmes sont dans `params/carriere_longue.csv` et `params/duree_requise_avant_2023.csv`.

`DepartInaptitude` (inaptes et ex-invalides, `regime_general/rg_inaptitude.catala_fr`) est appelé par `LiquidationRg`. Son double est `src/legislation/regles_inaptitude.hpp`, comparé dans `tests/legislation/test_native_backend.cpp`.

`AcquisitionAnnuelle` (trimestres et salaire porté au compte d'une année, AVPF comprise, `regime_general/rg_acquisition.catala_fr`) a un double natif, `src/legislation/native_acquisition.cpp` : une ligne par personne et par année, au rejeu comme en simulation, et une par date de départ essayée. Un lot dont une ligne sort du domaine de la règle est confié en entier à Catala. Différentiel exact (barèmes, seuils et leviers aléatoires, lignes hors du domaine) : `tests/legislation/test_native_backend.cpp`.

`MinimumRg` (minimum contributif, `regime_general/rg_minimum.catala_fr`) n'a pas de double, seulement un **tri natif**, `src/legislation/native_minimum.cpp` : une pension avec décote, ou qui atteint déjà le montant majoré entier, a un complément nul sans appel à Catala. Toutes les autres lignes, et celles qui sortent du domaine de la règle, vont à Catala. Une nouvelle condition d'ouverture du minimum oblige à revoir ce tri. Test différentiel dans `tests/legislation/test_native_backend.cpp`.

`OuvertureProgressive` (conditions de la retraite progressive, `regime_general/rg_retraite_progressive.catala_fr`) est appelé par les deux liquidations de base. Leurs doubles natifs partagent le sien, `src/legislation/regles_retraite_progressive.hpp`. `FractionProgressive` reste en Catala seulement : une ligne par pension provisoire. Différentiel exact sur 20 000 lignes, liquidations provisoires et planchers compris : `tests/legislation/test_retraite_progressive.cpp`.

## Règles

Voir `.claude/rules/legislation.md` et le skill `cas-type`.
