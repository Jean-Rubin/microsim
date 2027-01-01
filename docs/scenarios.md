# Scénarios, exécutions et sorties

Écrit aux tâches 10 et 11 du plan J1, tenu à jour depuis. Référence : SPEC.md § 8.2, § 9 et § 10.

## Commandes

```sh
microsim run <scenario.toml> [--out DIR] [--threads N] [--set clé=valeur]...
microsim compare <reference.toml> <reforme.toml> [--out DIR] [--threads N] [--set clé=valeur]...
microsim resolve <scenario.toml> [--set clé=valeur]...   # scénario résolu, forme canonique, puis son hash
microsim schema                                          # scénario par défaut complet, commenté
```

| Code | Signification |
| :-: | :- |
| 0 | succès |
| 1 | usage : arguments de la ligne de commande |
| 2 | scénario : tout ce qui est détecté **avant** de simuler (syntaxe, clé inconnue, type, valeur, fichier d'entrée illisible ou invalide, cibles d'alignement incohérentes ; pour `compare`, deux scénarios qui diffèrent hors `name` et les clés de réforme, ou de même nom). Rien n'est écrit. |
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
- **Chemins d'entrée** (`legislation.baremes`, `legislation.hypotheses_macro`, `legislation.fonction_publique`, `legislation.carriere_longue`, `legislation.duree_requise_avant_2023`, `legislation.cumul_emploi_retraite`, `legislation.retraite_progressive`, `legislation.taux_emploi`, `legislation.demographie`, `alignment.file`, `immigration.file`, `calage.population`, `calage.moments`) : relatifs au fichier qui les **déclare**, pas à la feuille ; un `--set` est relatif au répertoire courant.
- **Clés obligatoires** : `name`, `legislation.baremes`, `legislation.hypotheses_macro`, `legislation.fonction_publique` (parts des versants et des primes), `legislation.taux_emploi` (taux d'emploi observés, qui règlent l'accès à l'emploi), `legislation.carriere_longue` (âges abaissés), `legislation.duree_requise_avant_2023` (durée requise de la rédaction de 2014), `legislation.cumul_emploi_retraite` (seuils et dates du cumul), `legislation.retraite_progressive` (âge, durée et quotité), `legislation.demographie` (dossier : mortalité, fécondité, situation conjugale), `alignment.file` si `alignment.source = "file"`, `immigration.file` si `immigration.source = "file"`, et `calage.population` et `calage.moments` si `calage.marges` n'est pas vide. Toutes les autres ont un défaut.
- **`--set clé=valeur`** : la valeur est lue comme du TOML (`--set name='"x"'` pour une chaîne, `--set 'output.panel=["persons"]'` pour un tableau). Un `--set` est une surcouche d'une seule clé, appliquée après la chaîne ; `--set extends=…` est refusé.

Les erreurs donnent le fichier (ou `--set n°k`), la ligne et la colonne, le chemin complet de la clé, le type attendu et ce qui a été trouvé ; elles sont toutes rapportées, pas seulement la première.

## Forme canonique et hash

Le scénario **résolu** (après fusion, défauts compris) est sérialisé sous une forme canonique :

- une ligne `clé.pointée = valeur` par feuille, triée par segments ;
- flottants au plus court aller-retour (`std::to_chars`), avec `.0` si besoin ; entiers en décimal ;
- valeur facultative absente (`legislation.reforme_rg.*`) : ligne omise ;
- `alignment.file` ignoré et omis si `alignment.source` n'est pas `file` : une surcouche peut changer la source sans retirer le fichier de sa base ;
- de même pour `immigration.file` si `immigration.source` n'est pas `file` ;
- section `calage` remise à ses défauts si `calage.marges` est vide : elle est alors sans objet ;
- un fichier d'entrée est remplacé par `"sha256:<contenu>"`, un dossier par une table `{nom_de_fichier = "sha256:…"}` de ses fichiers : le hash dépend du contenu des entrées, pas de leur emplacement.

Le hash du scénario est le SHA-256 de ce texte ; le hash court en est les 12 premiers caractères hexadécimaux. Deux fichiers qui ne diffèrent que par la mise en forme, l'ordre des clés, les commentaires ou la notation des nombres ont le même hash. Les `--set` n'entrent dans le hash que par leur effet : un `--set` et la surcouche équivalente donnent le même hash (testé), et les `--set` sont en plus inscrits tels quels dans le manifeste.

`microsim resolve` affiche cette forme ; elle est aussi écrite dans chaque dossier d'exécution (`scenario.canonical.toml`).

## Emploi des retraités : `engine.cumul_emploi`

Risques exogènes et arbitraires jusqu'au calage de J5 (EAD-058). Le risque annuel de reprise d'un emploi privé est `reprise_annual_rates[tranche d'âge] × anciennete_multiplier[tranche] × diploma_multiplier[diplôme]` ; l'ancienneté se compte depuis `date_depart`. Celui de quitter cet emploi est `arret_annual_rates[tranche d'âge]`. Les tranches d'âge sont les mêmes (`age_cuts`, en années : avant la première coupure, entre deux, à partir de la dernière). L'emploi est à temps partiel avec la probabilité `p_temps_partiel`, à une quotité uniforme sur `quotite_partielle` ; son salaire est celui du dernier emploi avant le départ, à cette quotité.

Pour retirer ces emplois : `--set 'engine.cumul_emploi.reprise_annual_rates=[0.0, 0.0, 0.0, 0.0]'`. Rien ne change alors avant les départs, ni dans les départs et les pensions propres ; la réversion du régime général et l'ASPA, dont les ressources comptent ces salaires, sont plus élevées.

## Sorties d'emploi des seniors : `engine.sorties_seniors`

Levier neutre par défaut (J5, tâche 13 bis). Il multiplie les risques de quitter un emploi pour un état sans emploi (chômage, maladie, inactivité).

| Clé | Défaut | Sens |
| :- | :- | :- |
| `ages` | `[55, 60]` | début de la première tranche d'âge, puis de la seconde, en ans révolus |
| `multiplicateur` | `[[1.0, 1.0], [1.0, 1.0]]` | par sexe (hommes, puis femmes), puis par tranche ; 0 interdit ces sorties |

- **Portée** : la simulation seulement, à partir de `synthetic.t0`. Le générateur ne lit pas ce levier : les carrières d'avant T0 et les durées validées à cette date restent les mêmes.
- **Ce qu'il ne change pas** : l'accès à l'emploi, les changements d'emploi, la fin des emplois de retraité (`engine.cumul_emploi`), ni les risques de départ en retraite. Les départs peuvent changer par les durées validées, ou par les revenus d'activité avec `valeur_option`.
- **Produit** : il s'ajoute aux facteurs d'`engine.labour` (diplôme, âge, enfants, génération).

## Inaptes et ex-invalides : `engine.labour.inaptitude`

Chaque personne reçoit une fois pour toutes un état, `aucune`, `inapte` (au travail) ou `ex_invalide` (pensionné d'invalidité), et l'année où il commence (J5, tâche 13 ter ; EAD-092 ; valeurs : [sources-J5.md](sources-J5.md), § 17).

| Clé | Sens |
| :- | :- |
| `active` | `false` : personne n'est dans ces états, et toutes les sorties sont celles d'avant la tâche, à l'empreinte du scénario et aux deux colonnes de `persons` près |
| `inaptes`, `ex_invalides` | pour chaque état : part d'une génération par sexe (`part`), âges du début (`ages`, `part_avant`), multiplicateurs de l'accès à l'emploi et de sa perte, avant puis après le début (`acces`, `perte`) |
| `age_carriere` | âge à partir duquel la carrière s'écarte de celle des autres |
| `diplome` | risque relatif d'être dans l'un des deux états, par diplôme |
| `cessation`, `reprise` | risques annuels d'un invalide de cesser un emploi privé et d'en reprendre un |

- **Portée** : les carrières d'avant T0 et la simulation. Les taux d'emploi par sexe, âge et année restent ceux des séries : l'accès des autres personnes est recalculé.
- **Droits** : un ex-invalide valide quatre trimestres assimilés par an, cotisés compris (R. 351-12, 3° CSS).
- **Départ** : `departure.delai_inaptes` donne la part des inaptes qui partent dans chacune des années suivant l'âge où le droit s'ouvre. Les modules de départ ne choisissent ni pour eux, ni pour les invalides sans emploi.

## Départs d'avant T0 : `departure.passes`

Le générateur produit des carrières sans retraite ; le rejeu tire les départs passés, année par année, comme `hasard_cale` : un risque mensuel dès que la législation de l'année ouvre le droit (EAD-057). `passes.hommes` et `passes.femmes` ont les mêmes clés que `departure.hasard`. Ces départs ne dépendent ni de `departure.module`, ni de `departure.hasard` : tous les scénarios d'une même graine ont le même passé.

`passes.emploi_de_retraite_depuis` est la première année où un retraité peut reprendre un emploi, avec les risques d'`engine.cumul_emploi` (EAD-058). Une année à partir de `synthetic.t0` retire ces emplois du passé.

## Retraite progressive : `departure.progressive`

Comportement exogène et arbitraire (EAD-065), commun aux trois modules de départ. `propension` est la probabilité, par sexe, d'être disposé à demander une retraite progressive ; `quotite` borne la quotité du temps partiel, uniforme en points entiers. Les deux sont tirées une fois par personne. Qui y est disposé la prend au premier mois, dès 2026, où ses régimes la lui accordent, s'il occupe un emploi à temps plein et ne part pas dans l'année. Une quotité hors de 40 à 80 % est refusée par la loi : le tirage est alors sans effet.

Pour retirer ces retraites progressives : `--set 'departure.progressive.propension=[0.0, 0.0]'`.

## Départ par comparaison des dates : `departure.valeur` et `legislation.date_annonce`

Avec `departure.module = "valeur_option"`, chacun part à la date dont la valeur est la plus grande (EAD-089) : salaires jusqu'au départ, puis pensions de tous ses régimes pondérées par sa préférence pour le loisir. Les clés de `departure.valeur` sont des points de départ tirés de la littérature, pas encore calés (EAD-090) :

- `preference_mediane` et `preference_premier_centile`, par sexe (hommes, femmes) : loi de la préférence à 60 ans, tirée une fois par personne ; `hausse_preference`, sa croissance par année d'âge ;
- `escompte` (dépréciation annuelle du futur) et `aversion` (au risque, de 0 compris à 1 exclu), les mêmes pour tous ;
- `part_nette_salaire`, `part_nette_pension`, `allocation_chomage` : passage du brut au net ;
- `age_limite` : dernier âge envisagé.

`legislation.date_annonce` est le jour où les réformes du scénario deviennent connues. Une décision du 31 décembre suit le droit connu ce jour-là. Elle ne peut pas suivre la première date d'effet d'une réforme. Sans elle, `valeur_option` connaît les réformes depuis toujours : une réforme de 2028 peut changer des départs dès 2020. Les autres modules ne regardent pas au-delà de l'année qui vient, et l'ignorent.

Une réforme de montant (minimum contributif, points, traitement de référence) change donc des dates de départ avec ce module, et `microsim compare` en tient compte (ci-dessous, « départ à décider »). Une réforme de la réversion, de l'ASPA ou du cumul n'en change aucune : la valeur d'une date ne compte que les pensions de droit propre, sans retenue (EAD-089).

## Non-recours à l'ASPA : `legislation.non_recours_aspa`

Une partie de ceux qui ont droit à l'ASPA ne la demandent pas (EAD-091). `personnes_seules` et `couples` donnent la probabilité de ne pas la demander, par tranche de 100 € du montant mensuel dû, en euros de 2016 : les taux publiés par la DREES pour les personnes seules ([sources-J5.md](sources-J5.md), § 15), repris pour les couples faute de mieux. `coefficient` les multiplie tous : 100 000 dans `scenarios/base.toml`, **0 par défaut**, et alors chacun demande.

Pour couper l'imputation : `--set legislation.non_recours_aspa.coefficient=0`. Aucune pension, aucun départ et aucune réversion n'en dépendent : seules changent les allocations.

Chaque personne a un rang, tiré une fois pour toutes. `microsim compare` exige les mêmes clés dans les deux scénarios : les rangs y sont donc les mêmes, et un écart sur l'ASPA vient de la réforme. Une réforme qui change le montant dû peut changer de tranche, donc faire demander, ou renoncer.

## Dates d'effet des leviers

Les leviers de l'âge d'ouverture, de la durée requise, de la réversion, du minimum contributif, de l'Agirc-Arrco, de l'ASPA et de la pension publique exigent leur date d'effet : un 1er janvier, après `synthetic.t0`. Le rejeu suit en effet le droit en vigueur, et l'audit recalcule ses pensions avec la loi du scénario. Pour la durée requise : `decalage_duree_effet_a_partir_du` (pensions prenant effet à compter de cette date).

Les autres leviers de `legislation.reforme_rg` (acquisition, trimestres pour enfants, taux, décote, surcote, salaire annuel moyen, revalorisation) n'ont pas de date : ils valent pour toutes les pensions, rejeu compris. Les associer à `checks.audit` donne donc le code 3.

## Règles du cumul : `legislation.reforme_cumul`

Quatre leviers facultatifs ; absents, le droit en vigueur s'applique (`legislation/commun/cumul.catala_fr`) :

- `date_application` : première date d'effet d'une pension de base soumise aux nouvelles règles, un 1er janvier, au plus tôt celui de 2027. Une date lointaine garde les anciennes règles pour tous ;
- `coefficient_seuil` : multiplie le seuil annuel de revenus, en cent-millièmes ;
- `part_avant_age_legal` et `part_apres_age_legal` : part du revenu, puis de son dépassement du seuil, retenue sur les pensions, en cent-millièmes (au plus 100 000).

Ils ne changent que `reductions_cumul`, sauf la date d'application. Celle-ci déplace aussi le cumul intégral, donc `droits_cumul`, les nouvelles pensions et leurs réversions, et les ressources de la réversion du régime général et de l'ASPA (nouvelles pensions, pension publique suspendue). Aucun comportement n'en dépend (EAD-058) : `microsim compare` mesure donc un **effet mécanique**.

Scénario livré : `scenarios/cumul_anciennes_regles.toml`, les anciennes règles maintenues après 2027. Son écart avec la référence est l'opposé de l'effet de la LFSS 2026.

## Calage : `[calage]`

Désactivé par défaut. `scenarios/base-calee.toml` l'active ; une réforme se compare à cette base en la prenant pour référence (`extends = "base-calee.toml"`). Marges, mesures et choix : [sources-J5.md](sources-J5.md), § 12.

| Clé | Défaut | Sens |
| :- | :- | :- |
| `marges` | `[]` | familles de marges à tenir, parmi `population`, `situation_conjugale`, `durees` et `pensions` ; vide : ni calage, ni duplication |
| `personnes` | `0` | personnes vivantes visées à T0 ; 0 : autant que la population générée par `run.households` |
| `rapport_min`, `rapport_max` | `0.2`, `5.0` | bornes du rapport entre le poids d'un foyer et le poids commun de départ : 0 ≤ min < 1 < max |
| `population`, `moments` | | fichiers de cibles, au format de `params/cibles/moments.csv` ; seuls les usages `entree` et `calage_population` sont lus |

- **Place** : après le rejeu du passé, avant l'ASPA et les départs de T0. Les copies d'un foyer partagent leur passé et divergent dès T0.
- **Appariement** : le calage lit la population rejouée avec le droit en vigueur, jamais la réforme ni le module de départ. `compare` cale une seule fois et copie la population ; des clés `calage.*` différentes dans les deux scénarios sont refusées (code 2).
- **Échec** : une marge hors d'atteinte, ou des marges incompatibles dans ces bornes, arrêtent l'exécution (code 3) en les nommant. En dessous de 2 000 foyers, cela peut arriver avec les quatre familles réunies. Une cible absente du fichier est une erreur de scénario (code 2).
- **Tirage** : un seul par réplication, pour l'arrondi des poids (flux `Calage`).

## Immigration nette : `[immigration]`

Activée dans `scenarios/base.toml`, donc dans tous les scénarios livrés ; le défaut du schéma est `none`.

| Clé | Défaut | Sens |
| :- | :- | :- |
| `source` | `"none"` | `"none"` : personne n'arrive après T0 ; `"file"` : le solde migratoire de `file` |
| `file` | | cibles au format de `params/cibles/moments.csv` ; le moment `solde_migratoire` et la population de T0 sont lus |

- **Place** : après la législation de l'année (étape e ter). Les personnes arrivées dans l'année t sont datées du 1er janvier t+1 (`persons.arrivee`), comme dans les comptes de l'Insee.
- **Volume** : solde de l'année, ramené à la taille simulée par le rapport des populations à T0. Une année absente du fichier prend le solde de la dernière année publiée.
- **Qui arrive** : `engine.immigration` (diplômes, emploi à l'arrivée, âges). Sources et choix : [sources-J5.md](sources-J5.md), § 13, et EAD-087.
- **`compare`** : les arrivants sont les mêmes dans la référence et la réforme, et entrent dans le champ. Des clés `immigration.*` ou `engine.immigration.*` différentes dans les deux scénarios sont refusées (code 2).
- **Couper** : `--set 'immigration.source="none"'` redonne exactement la population fermée.

## Parents au foyer : `[legislation.avpf]`

L'assurance vieillesse des parents au foyer (AVPF) valide des trimestres et un salaire au régime général. Qui en relève est imputé (EAD-088 ; [sources-J5.md](sources-J5.md), § 14).

| Clé | Défaut | Sens |
| :- | :- | :- |
| `affiliation` | `"imputee"` | `"aucune"` : l'AVPF n'existe ni dans le passé, ni dans la simulation |
| `part_meres_avant_1978` | `75000` | part des mères éligibles affiliées, en cent-millièmes, de 1972 à 1977 |
| `part_jeune_enfant` | `87700` | idem depuis 1978, avec un enfant de moins de trois ans |
| `part_famille_nombreuse` | `100000` | idem, avec au moins trois enfants, tous de trois ans ou plus |
| `part_peres` | `22000` | pères, dans les deux cas, depuis 1985 |

- **Passé et simulation** suivent les mêmes valeurs. `compare` refuse donc deux scénarios qui diffèrent sur ces clés.
- **Tirage** : un rang par personne (`persons.rang_avpf`, flux `Avpf`), tiré même quand l'affiliation est coupée : la couper ne change ni les naissances, ni les carrières.
- **Effet des enfants sur l'emploi de leur mère** : `engine.labour.enfants`, sans lien avec ce levier.

## Réplications

`run.replications = R` simule R populations indépendantes, de même graine. L'indice de réplication r occupe les bits 31..8 de `ctr[3]` dans tous les tirages Philox, génération de la population comprise (`include/microsim/rng/philox.hpp`). La réplication 0 reproduit exactement les tirages antérieurs à la tâche 10. Deux scénarios de même graine (référence et réforme) partagent donc, réplication par réplication, les mêmes nombres aléatoires.

## Dossier d'exécution

`<DIR>/<name>-<hash court>/`, créé par `create_directory`, qui échoue si le dossier existe : une exécution n'en écrase jamais une autre. Si le nom est pris, `-2`, `-3`… sont essayés. Le manifeste est écrit **en dernier** : un dossier sans manifeste est une exécution interrompue.

| Fichier | Contenu |
| :- | :- |
| `scenario.canonical.toml` | forme canonique du scénario |
| `aggregates.parquet` | une ligne par (réplication, année, sexe, génération, diplôme) ayant au moins une personne vivante au 1/1, née ou arrivée dans l'année : `alive_start` (une personne morte le 1/1 comprise), `births`, `arrivals` (immigration nette de l'année, datée du 1/1 suivant : comptée dans `alive_end`, pas dans `alive_start`), `deaths` (du 1/1 au 31/12), `alive_end`, `departures` (départs en retraite de l'année, un par personne au plus : un retour en retraite après un emploi de retraité n'en est pas un), `pensions_opened` (pensions de droit propre prenant effet dans l'année : le jour du départ, ou plus tard), `pensions_in_service` et `pension_monthly_sum` (droit propre au 1/1 suivant, titulaire vivant), `reversions_opened`, `reversions_in_service` et `reversion_monthly_sum` (mêmes comptes pour la réversion ; une réversion suspendue, de montant nul, n'est pas en service), `droits_rows`, `trimestres_cotises`, `trimestres_avpf` (ce que l'assurance vieillesse des parents au foyer ajoute aux précédents), `trimestres_assimiles`, `salaire_porte_au_compte` (de l'année), `aa_pensions_in_service` et `aa_pension_monthly_sum` (droit propre Agirc-Arrco au 1/1 suivant), `aa_reversions_opened`, `aa_reversions_in_service` et `aa_reversion_monthly_sum` (réversion Agirc-Arrco ; une réversion éteinte par un remariage n'est plus en service), `sre_…` et `cnracl_…` (les six mesures de pension du régime général, pour chaque régime de base de la fonction publique ; une réversion suspendue par une vie en couple n'est pas en service), `rafp_rentes_opened` et `rafp_capitaux_opened` (prestations RAFP de droit propre prenant effet dans l'année, selon leur forme : la part des nouveaux retraités publics en rente est rentes / (rentes + capitaux)), `rafp_rentes_in_service` et `rafp_rente_monthly_sum` (rentes en service au 1/1 suivant), `rafp_capital_sum` (capitaux versés dans l'année, une seule fois : dans aucune somme mensuelle ni aucun total), `rafp_reversion_…` (les cinq mêmes mesures pour la réversion de la RAFP), `retraites` (personnes ayant au moins une pension de droit propre en service au 1/1 suivant, quel que soit le régime ; une pension nulle, celle de qui part sans aucun trimestre, compte), `polypensionnes` (celles qui en ont une du régime général **et** une du SRE ou de la CNRACL : ni une complémentaire, ni la RAFP, ni une réversion n'y suffisent), `total_pension_monthly_sum` et `total_reversion_monthly_sum` (droit propre et réversion, somme des cinq régimes, capitaux exclus), `aspa_in_service` et `aspa_monthly_sum` (allocataires de l'ASPA au 1/1 suivant et leurs montants, jamais compris dans une somme de pensions). Les comptes de droits et de pensions sans préfixe sont ceux du régime général : une pension Agirc-Arrco, qui prend effet le même jour, n'est pas comptée dans `pensions_opened`. **Pension totale moyenne** : `total_pension_monthly_sum` / `retraites` ; **part des polypensionnés** : `polypensionnes` / `retraites`. Une personne partie qui attend sa pension du régime général (EAD-039) n'est pas encore polypensionnée. Une seconde pension et sa réversion entrent dans ces sommes, et dans aucun de ces effectifs (EAD-063) ; de même, la fraction d'une retraite progressive. Leurs propres mesures, et celles du cumul, sont dans la section « Cumul, retraite progressive et secondes pensions ». Les services publics ne donnent aucun droit au régime général, sauf ceux de qui part sans droit à une pension publique (moins de deux ans de services, ou de quinze pour qui a quitté la fonction publique avant 2011) : ils sont rétablis à la liquidation, sans changer `droits_rg` |
| `states.parquet` | personnes vivantes au 1/1 suivant, par cellule et par état du dernier épisode. Un retraité qui travaille à cette date est compté en `employment_private`, comme une personne en retraite progressive dans son état d'emploi : `aggregates` les distingue |
| `alignment.parquet` | journal de l'alignement (tâche 7) : bande, exposés, cible, réalisé, θ, statut |
| `matching.parquet` | journal de l'appariement annuel, une ligne par (réplication, année, vivier, sexe) : `searching` (déjà en recherche au 1/1), `entered` (entrées de l'année), `matched`, `deceased` (morts en recherche), `remaining` (encore en recherche au 1/1 suivant) |
| `panel/<table>/rep-NNNN.parquet` | si `output.panel` liste la table : la table du schéma en fin de simulation, une colonne par colonne du schéma. Tables : `persons`, `unions`, `filiations`, `episodes`, `droits_rg`, `droits_agirc_arrco`, `droits_fp` (services publics, une ligne par personne et par année), `pensions`, `droits_reversion`, `allocations` (ASPA : une ligne par période de service, `end` nulle si elle est en cours ou servie jusqu'au décès), `reductions_cumul` (une ligne par retraité et par année civile où il travaille après son départ, une pension de base ayant pris effet, même si rien n'est réduit), `droits_cumul` (droits acquis en cumul intégral, une ligne par personne et par année du premier emploi qui en donne). Dans `persons`, `effet_salaire` est l'écart permanent de salaire, en millièmes de logarithme, et `rang_avpf` le rang qui décide de l'affiliation des parents au foyer, de 0 à 99 999 ; `inaptitude` vaut `aucune`, `inapte` ou `ex_invalide`, et `debut_inaptitude` est le 1er janvier où cet état commence, nul sans lui. Dans `episodes`, `wage` est le salaire annuel de 45 ans, hors profil par âge (`engine.salaire.profil`). Dans `persons`, `planned_retirement` et `planned_effet_rg` sont le départ et l'effet au régime général planifiés pour l'année qui suit l'horizon (nuls s'il n'y en a pas) ; `versant` est nul pour qui n'a jamais eu d'emploi public ; `debut_activite` (`avant_16_ans`, `avant_18_ans`, `avant_20_ans`, `avant_21_ans`) est la condition de début d'activité la plus stricte que la personne remplit pour un départ pour carrière longue, connue à la fin de l'année de ses 21 ans, et nulle avant ou si elle n'en remplit aucune ; `depart_anticipe` vaut `carriere_longue` si le départ, fait ou planifié, n'était ouvert à sa date que par cette voie, et est nul sinon (dans `compare`, une réforme de l'âge légal peut changer cette seule marque, sans déplacer le départ : ce n'est pas une divergence) ; `date_depart` est la date du départ en retraite, début du premier épisode de retraite, nulle avant. `planned_progressive` est l'effet d'une retraite progressive planifié pour l'année qui suit l'horizon. Dans `episodes`, `quotite` est la quotité de travail en centièmes d'un temps complet (100 hors emploi ; moins de 100 avant le départ pour une retraite progressive seulement, `departure.progressive`, et après lui pour un emploi de retraité à temps partiel, `engine.cumul_emploi`), et `wage` le salaire annuel à cette quotité. Dans `droits_fp`, `traitement` est le montant perçu dans l'année, sans les primes, en centimes courants, et `points_rafp` les points de la retraite additionnelle acquis dans l'année, en centièmes (nuls avant 2005) ; `traitement_temps_plein` est ce traitement ramené au temps complet, base de la pension, et `jours_liquidables` les jours pondérés par la quotité, en centièmes de jour (à temps plein : `traitement`, et cent fois les jours). Dans `pensions`, `minimum_amount` est la part du minimum contributif (régime général) ou du minimum garanti (pension publique) comprise dans `monthly_amount`, sans majoration, `capital` le capital RAFP versé à la date d'effet (nul partout ailleurs ; les montants mensuels de sa ligne sont nuls), `coefficient` la minoration Agirc-Arrco ou la majoration RAFP, `trimestres_manquants` les trimestres qui manquaient à la durée requise, tous régimes, à la date d'effet d'une pension de base de droit propre (nul ailleurs), et `end` la date à laquelle un remariage a éteint une réversion Agirc-Arrco, ou à laquelle une vie en couple a suspendu une réversion publique ou de la RAFP (elle s'efface si la réversion reprend), ou à laquelle une retraite progressive a pris fin, avec l'emploi ou au départ (nulle ailleurs, même après un décès). `kind` vaut `droit_propre`, `reversion`, `nouvelle_pension` (seconde pension, acquise en cumul intégral ; régime général et Agirc-Arrco) ou `reversion_nouvelle` (sa réversion, à côté de celle de la première) ; `retraite_progressive` est la fraction servie pendant une retraite progressive, une ligne par régime : `montant_entier` est la pension provisoire entière, revalorisée, dont `monthly_amount` est la part (nul une fois la fraction éteinte), et `plancher`, au régime général, le montant en dessous duquel la pension complète ne pourra pas descendre, revalorisé jusqu'à son effet et nul ensuite ; ces deux colonnes sont nulles pour les autres types. Dans `droits_reversion`, une ligne par bénéficiaire, défunt, `regime` (`rg`, `sre`, `cnracl`, `rafp` ; la réversion Agirc-Arrco n'en a pas) et `kind` (`reversion` ou `reversion_nouvelle`). Hors du régime général, `etat` vaut `en_attente` (l'ayant droit vit en couple), `definitive_entiere` (servie) ou `suspendue` ; `base_amount` et `majoration_amount` sont la réversion mensuelle du bénéficiaire et sa part de la majoration pour enfants, gardées et revalorisées pendant une suspension ; `servi_annee` ne compte pas un capital. Au régime général, `base_amount` reste celle du défunt et `majoration_amount` est nul. Dans `reductions_cumul`, `regle` vaut `anciennes` ou `nouvelles` (première pension de base dès 2027), `revenu` est le salaire brut de l'année tiré des emplois d'après le départ, `reduction_base` et `reduction_complementaire` ce qui est retenu dans l'année sur les pensions de base et sur les complémentaires, `suspension_base` les mensualités de pension de base non versées parce que suspendues, et `mois_suspendus` ces mois, un bit par mois (janvier : 1, décembre : 2048). Dans `droits_cumul`, `debut` est le premier jour de l'année qui donne des droits, `salaire_porte_au_compte` et `trimestres_cotises` ceux du régime général, `jours` la durée en trentièmes de mois (360 pour l'année), arrêtés au trimestre civil de l'effet, et `points` ceux de la tranche 1 Agirc-Arrco, pour tout l'emploi. `pensions.monthly_amount` et tous les agrégats restent les montants **dus** : servi = dû − réductions − suspension. Dans `droits_agirc_arrco`, avant 2019, `points_tranche_1` compte des points de l'Arrco et `points_tranche_2` des points de l'**Agirc**, qui valent 0,347791548 point du régime unifié : ne pas les additionner |
| `panel/pensions_annual.parquet` | si `output.panel` contient `pensions` : montant de chaque pension en service au 1/1 de chaque année, tous régimes, droit propre et réversion : `pension_id` (ligne de `panel/pensions`), `person_id`, `regime`, `kind`, `monthly_amount`. La pension totale d'une personne est la somme de ses lignes d'une année (un capital RAFP n'y figure pas ; montant nul : réversion suspendue, ou éteinte par un remariage, ou retraite progressive finie) |
| `calage.csv` | si le calage est actif : une ligne par (réplication, marge), séparateur `;` : `cible`, `tolerance`, puis la valeur `avant` calage, avec les `poids` calés, et avec les `copies`, c'est-à-dire dans la population simulée. Effectifs pour 100 000 personnes, parts en pour cent, pensions en euros par mois, durées en trimestres. La dispersion des poids et le nombre de copies par foyer sont affichés par `run` et `compare` |
| `manifest.json` | manifeste, ci-dessous |

Chaque table commence par `scenario` (dictionnaire) et `replication`. Les énumérations sont des colonnes dictionnaire dont le dictionnaire est toujours complet ; les montants sont en centimes (`int64`), les points Agirc-Arrco et RAFP en centièmes de point (`int64`), les dates en `date32`, une date absente est nulle. Les **écarts appariés** (tâche 11) sont dans `paired/` (section suivante).

### Cumul, retraite progressive et secondes pensions

Mesures de `aggregates.parquet` ajoutées par J4 bis. Les effectifs sont des personnes ; « en service » se lit au 1/1 suivant, comme ailleurs.

| Mesure | Contenu |
| :- | :- |
| `departures_carriere_longue` | départs de l'année à l'âge anticipé pour carrière longue, compris dans `departures` |
| `progressives_opened`, `progressives_in_service` | personnes dont une retraite progressive commence dans l'année ; personnes qui en ont une en cours. Une personne compte pour une, quel que soit le nombre de régimes |
| `progressive_monthly_sum`, `aa_progressive_monthly_sum`, `sre_…`, `cnracl_…` | fractions servies, par régime ; comprises dans les sommes de droit propre |
| `nouvelles_pensions_opened`, `nouvelles_pensions_in_service`, `nouvelle_pension_monthly_sum`, et les mêmes en `aa_…` | secondes pensions, acquises en cumul intégral ; leurs montants sont compris dans les sommes de droit propre |
| `reversions_nouvelles_opened`, `reversions_nouvelles_in_service`, `reversion_nouvelle_monthly_sum`, et les mêmes en `aa_…` | réversions de ces pensions, comprises dans les sommes de réversion |
| `cumulants_in_service` | personnes qui ont une pension de droit propre et un emploi. Jamais une personne en retraite progressive : elle n'a pas de pension complète |
| `cumulants_annee`, `cumulants_nouvelles_regles` | lignes de `reductions_cumul` de l'année, même si rien n'est retenu ; celles aux règles de 2027 |
| `pensions_reduites`, `pensions_suspendues` | personnes dont une pension est réduite, ou suspendue, dans l'année |
| `reduction_base_sum`, `reduction_complementaire_sum`, `suspension_base_sum` | montants non versés de l'année |
| `pension_due_sum`, `pension_servie_sum` | pensions de droit propre de l'année, tous régimes, retraites progressives et secondes pensions comprises, capitaux de la RAFP exclus : mensualités dues, mois du décès compris ; puis **servi = dû − réductions − suspension** |

Toutes les autres sommes de pensions sont des montants dus, avant réduction et suspension.

## Contrefactuel apparié : `microsim compare` (tâche 11)

`compare` simule une référence et une réforme **sur la même population**, avec les mêmes nombres aléatoires (SPEC.md § 9), et calcule les écarts **personne par personne**.

- **Contrôle avant de simuler.** Les `--set` s'appliquent aux deux scénarios ; pour n'en modifier qu'un, on écrit une surcouche. Les deux formes canoniques résolues ne doivent différer que par `name` et les clés `legislation.reforme_rg.*`, `legislation.reforme_agirc_arrco.*`, `legislation.reforme_aspa.*`, `legislation.reforme_fp.*` et `legislation.reforme_cumul.*` : même graine, même taille, mêmes réplications, mêmes barèmes et hypothèses, donc même population et même rejeu. Sinon : code 2, avec la liste des clés qui diffèrent. Les deux noms doivent différer.
- **Exécution, par réplication** : génération et rejeu des droits (droit en vigueur) **une seule fois** ; copie de la population ; simulation de la référence, puis de la réforme, dont les départs de T0 sont d'abord replanifiés avec sa loi (un levier sans date vaut dès T0) ; `run` fait de même pour un scénario réformé ; appariement sur les deux populations finales (les tables ne font que croître : toute l'histoire y est). L'appariement est donc garanti par construction.
- **Dossier** : `<DIR>/<référence>-vs-<réforme>-<hash court>/`, où le hash court est le début du SHA-256 de la concaténation des deux hash (référence d'abord). C'est aussi la métadonnée `microsim.scenario_sha256` des fichiers Parquet.

| Fichier | Contenu |
| :- | :- |
| `reference.canonical.toml`, `reforme.canonical.toml` | formes canoniques des deux scénarios |
| `calage.csv` | comme pour `run` : la population de départ est commune aux deux scénarios |
| `aggregates.parquet`, `states.parquet`, `alignment.parquet`, `matching.parquet`, `panel/…` | comme pour `run`, avec les lignes des deux scénarios : colonne `scenario` à deux modalités (référence, réforme) ; un fichier de panel par réplication contient les deux scénarios |
| `paired/individuals.parquet` | une ligne par (réplication, personne du champ) |
| `paired/aggregates.parquet` | une ligne par (réplication, génération, sexe, décile) non vide |
| `paired/by_generation.parquet` | si R ≥ 2 : incertitude Monte Carlo, une ligne par (génération, sexe ou ensemble, indicateur) |

### Champ et sous-populations

- **Champ** : personnes vivantes au 1er janvier de T0, ou nées ensuite.
- **Génération** (année de naissance) et **sexe**.
- **Décile de salaire de carrière** dans la génération (1 à 10 ; nul : non classé). Salaire de carrière : somme des salaires du bilan, en euros de l'année de base, sur [16 ans, min(55 ans, décès, fin d'horizon)), divisée par le nombre d'années civiles qui y comptent au moins un jour d'emploi ; tri par (salaire, identifiant), décile = ⌊10 · rang / n⌋ + 1. Non classé : aucune année d'emploi dans la fenêtre. Les générations nées après `last_year` − 55 ont une fenêtre tronquée par l'horizon.
- Le décile est calculé **une fois, sur la référence**, et appliqué aux deux scénarios : personne ne change de groupe, les écarts ne mêlent pas d'effet de composition. La fenêtre close à 55 ans le rend de plus invariant pour une réforme de l'âge de départ (testé).
- **Concerné** (`concerned`) : visé par la réforme. Pour un relèvement de l'âge d'ouverture : né à compter de `decalage_aod_nes_a_partir_du`, ou tout le monde si cette date est absente ou si un autre levier de la pension propre est actif. Les leviers des **deux** scénarios sont lus, dans un ordre indifférent : un levier réglé de la même façon des deux côtés ne vise personne ; sinon, le champ est la réunion de ceux que vise chacun. Les leviers d'âge et de durée valent aussi pour la fonction publique. Pour les leviers de la réversion : titulaire, dans la référence, d'un droit à réversion ouvert à compter de `reversion_effet_a_partir_du`, ou pas encore ouvert à cette date. Pour les leviers du minimum contributif : pension propre du régime général prenant effet à compter de `minimum_effet_a_partir_du`, ou pas encore liquidée à cette date (personne vivante). Pour un levier de la pension publique (`legislation.reforme_fp.*`) : pension propre du SRE ou de la CNRACL prenant effet, dans la référence, à compter de `effet_a_partir_du` ; si les dates ne dépendent d'aucun montant, ce sont exactement les mêmes personnes sous la réforme. Leur minimum contributif, dont le plafond compte la pension publique, peut changer aussi : c'est le leur, il ne lie personne d'autre. Pour un levier de l'ASPA : en âge d'être examiné (60 ans) un 1er janvier, à compter de la date d'effet. Pour un levier de l'Agirc-Arrco : tout le monde, car la valeur du point change aussi les pensions en cours. Pour un levier du cumul (`legislation.reforme_cumul.*`) : retraité qui travaille après son départ, une pension de base ayant pris effet (au moins une ligne de `reductions_cumul`), et dont la première entrée en jouissance d'une pension de base, retraite progressive comprise, est postérieure ou égale à la première des deux dates d'application (1er janvier 2027 sans levier). Si seules les dates diffèrent, elle doit aussi précéder la seconde. C'est le seul champ lu dans les **deux** scénarios : comparer les anciennes règles à la référence, ou l'inverse, vise les mêmes personnes.
- **Départ à décider** (`departure.module = "valeur_option"` seulement) : est aussi concerné qui peut changer de date de départ parce qu'un montant change. Trois conditions, lues dans la référence :
  - ne pas être parti avant le premier jour où un départ peut différer : le 1er janvier qui suit `legislation.date_annonce`, ou l'effet de la réforme s'il vient avant. **Sans date d'annonce**, la réforme est connue depuis toujours : dès les départs de T0 (2020), que `compare` replanifie avec la loi réformée. Les départs d'avant T0 sont rejoués avec le droit en vigueur : ils ne changent jamais ;
  - être encore en vie le jour où la personne devient candidate, avant la fin de l'horizon : le 1er janvier de l'année de ses 55 ans (`departure.age_examen`), ou le jour ci-dessus s'il est plus tard ;
  - pouvoir envisager une date à laquelle la réforme s'applique : effet antérieur ou égal au premier jour du mois où la personne a `age_limite` (70 ans). Pour l'âge, la durée et l'Agirc-Arrco : génération visée. Pour la pension publique : avoir des services publics.
  - Avec la date d'un départ changent toutes les pensions, les salaires, le cumul et la retraite progressive de la personne, donc les réversions qu'elle laisse et les ressources de son partenaire : elle **lie** comme défunt et comme partenaire, même pour le minimum contributif, et dès sa candidature, avant l'effet de la réforme.
  - Ce champ dit qui *pourrait* changer, pas qui change : il est large. `compare` affiche, pour chaque groupe, l'effectif et le nombre de personnes dont quelque chose change. Un écart hors du champ serait un défaut du modèle : la ligne se termine par leur nombre, qui doit être nul.
- **Lié** (`linked`), à l'un des deux titres :
  - **par la réversion** : a un droit à réversion dont le calcul lit les pensions propres d'une personne concernée, quel que soit leur régime. C'est soit l'assuré décédé (sauf pour le minimum contributif : la réversion se calcule sur la pension avant minimum), soit un partenaire dont l'union n'est pas close au premier jour du mois suivant le décès. Tout ancien époux d'un défunt né dans le champ est lié aussi, à cause des réversions de la fonction publique et de la RAFP, qui comptent dans les ressources de celle du régime général. Pour un levier de la pension publique, le défunt compte s'il avait une pension publique concernée, ou s'il est mort sans pension après des services publics et que la réversion est due à compter de la date d'effet. Pour les règles du cumul, seule la **date d'application** lie : elle déplace la seconde pension du défunt ou du partenaire, et la suspension d'une pension publique. Le seuil et les parts ne changent que des réductions, qui n'entrent dans aucune ressource (EAD-060) : ils ne lient personne ;
  - **par l'ASPA** : un 1er janvier après la date d'effet, a au moins 60 ans et vit en couple avec une personne dont les pensions ont pu changer, qu'elle soit concernée ou liée par la réversion. C'est un lien du second degré : l'allocation dépend de la réversion du partenaire, qui dépend elle-même d'un défunt.
  - Le lien s'arrête là : rien ne lit l'ASPA, et aucune réversion ne lit celle d'une autre personne. Une personne peut être concernée et liée. `compare` affiche les deux effectifs, hors personnes concernées.
- **Garantie testée** : une personne ni concernée ni liée est strictement identique dans les deux scénarios, ASPA comprise ; pour une personne liée par l'ASPA seulement, seule l'allocation peut changer. Testé pour les cinq réformes du dépôt et les trois modules de départ, `valeur_option` avec et sans date d'annonce (`tests/output/test_paired.cpp`), et sur la population calée (`tests/app/test_compare.cpp`).

### `paired/individuals`

| Colonne | Contenu |
| :- | :- |
| `scenario`, `replication`, `reference` | réforme, réplication, référence |
| `person_id`, `generation`, `sex`, `decile`, `concerned`, `linked` | identité et sous-population |
| `departure_ref`, `departure_reforme`, `delta_departure_months` | date du premier épisode de retraite ; écart en mois (nul si l'un manque) |
| `effet_rg_ref`, `effet_rg_reforme` | date d'effet de la pension propre du régime général : le jour du départ, ou plus tard (EAD-039) ; nulle sans cette pension, même pour une personne partie |
| `pension_liq_ref`, `pension_liq_reforme`, `delta_pension_liq` | pension mensuelle du régime général à cette date (`pensions.amount_at_start`), en centimes d'euros constants |
| `aa_pension_liq_…`, `sre_pension_liq_…`, `cnracl_pension_liq_…`, `rafp_pension_liq_…` (trois colonnes, comme ci-dessus) | pension de droit propre de chaque autre régime, à sa date d'effet ; nulle si elle n'est pas ouverte, ou si la RAFP a versé un capital |
| `total_pension_liq_…` | **pension totale** : somme de ces cinq pensions, chacune à sa date d'effet ; nulle sans aucune pension |
| `pension_cumul_ref`, `pension_cumul_reforme`, `delta_pension_cumul` | pensions de droit propre du régime général servies sur l'horizon, minimum contributif compris, en centimes d'euros constants |
| `reversion_cumul_…` (trois colonnes, comme ci-dessus) | réversions du régime général |
| `aa_pension_cumul_…` | pensions Agirc-Arrco de droit propre |
| `aa_reversion_cumul_…` | réversions Agirc-Arrco |
| `sre_pension_cumul_…`, `sre_reversion_cumul_…`, `cnracl_pension_cumul_…`, `cnracl_reversion_cumul_…` | pensions et réversions des régimes de base de la fonction publique |
| `rafp_pension_cumul_…`, `rafp_reversion_cumul_…` | rentes de la RAFP |
| `aspa_cumul_…` | ASPA |
| `total_cumul_…` | somme des dix cumuls de pension et de réversion et de l'ASPA : montants **dus**, avant toute retenue du cumul |
| `rafp_capital_cumul_…` | capitaux de la RAFP versés sur l'horizon, droit propre et réversion : **à part**, dans aucun total |
| `reduction_base_cumul_…`, `reduction_complementaire_cumul_…`, `suspension_cumul_…` | ce que le cumul d'un emploi et d'une retraite retient sur l'horizon : réductions des pensions de base, puis des complémentaires (RAFP comprise), et mensualités de pension de base suspendues (`reductions_cumul`). Montants positifs, **à part** : dans aucune des colonnes ci-dessus |
| `total_servi_cumul_…` | `total_cumul` moins ces trois retenues : ce qui est **versé**. `delta_total_servi_cumul` est le **gain net** de la personne, baisse des réversions et de l'ASPA déduite. Sans emploi après le départ, il est égal à `delta_total_cumul` |
| `jours_emploi_ref`, `jours_emploi_reforme`, `delta_jours_emploi` | jours d'emploi salarié du bilan, emplois de retraités compris, sur [1/1/T0, 1/1/(`last_year` + 1)) ; « années travaillées » = jours / 365,25 à la lecture |
| `divergence_date`, `divergence_kind` | début de la divergence et sa catégorie (ci-dessous) |

Conventions d'indicateur (pas du droit) :

- **Euros constants** : montant divisé par l'indice des prix de l'année (base 2020), arrondi au centime.
- **Réversion cumulée** (régime général, fonction publique, RAFP) : les mensualités changent en cours d'année, leur somme est tenue par la législation (`droits_reversion.servi_annee`) ; conversion et arrondi une fois par (droit, année).
- **Pension cumulée** (droit propre) : pour chaque mois m d'une année simulée, si le 1er de m est postérieur ou égal à la date d'effet et antérieur ou égal au décès (le mois du décès est dû en entier), le montant mensuel en vigueur pendant l'année (montant à la date d'effet l'année de la liquidation) ; conversion et arrondi une fois par (pension, année). C'est un montant **dû** : les réductions et suspensions du cumul n'en sont pas déduites, elles ont leurs propres colonnes.
- **Retenues du cumul** : montants de l'année (`reductions_cumul`), convertis et arrondis une fois par (personne, année).
- **Avant J4 bis, tâche 11**, le gain net se lisait dans `delta_total_cumul`. Cette colonne garde son sens et ses valeurs, mais ignore les retenues : après une réforme qui change des emplois de retraités ou leurs retenues, les deux diffèrent.
- **Agirc-Arrco cumulée** : même règle ; une réversion éteinte par un remariage compte jusqu'à sa date de fin.
- **Capital de la RAFP** : compté une fois, l'année de son effet.
- **ASPA cumulée** : le montant est fixé au 1er janvier pour toute l'année ; il est dû chaque mois jusqu'à celui du décès, compris.

`divergence_kind` :

| Modalité | Sens |
| :- | :- |
| `none` | trajectoires identiques : épisodes, droits, pensions, ASPA, réductions de cumul, décès |
| `at_reference_departure` | première différence le jour où la référence part en retraite |
| `legislation_only` | épisodes identiques, droits, pensions, ASPA ou réductions de cumul différents (exemples : même date de départ, un trimestre de surcote de moins ; même départ, effet au régime général décalé ; réversion plus élevée ; réversion d'un conjoint survivant, même né avant la première génération concernée). Pour l'ASPA, la date est le début de la période d'allocation. Pour une réduction de cumul, c'est le 1er janvier de son année, sauf si une pension change la même année : la date est alors celle de la pension. Une réforme de l'âge légal peut ne changer que la réduction, chez un retraité parti pour carrière longue. Un changement de règles du cumul fait diverger **toute** personne concernée, même si rien n'est retenu : la colonne `regle` diffère. Pour une réversion, la date est celle de son effet, ou du décès de l'assuré si elle n'est pas ouverte |
| `other` | ailleurs : la référence ne part pas ce jour-là. Avec `departure.module = "hasard_cale"`, une réforme de l'âge en produit : une personne dont la surcote commence plus tard peut partir plus tôt (SPEC.md § 5.3). Avec `valeur_option`, toute réforme qui compte dans la valeur d'un départ peut en avancer : on les reconnaît à `divergence_date = departure_reforme`. Un départ reculé reste `at_reference_departure`. Avec l'un ou l'autre module, un départ que la réforme recule d'une année civile laisse place, l'année du départ de référence, à une retraite progressive (jamais prise l'année d'un départ) : rare, 9 personnes sur 9 686 concernées quand chacun y est disposé. Effets réels de la réforme compris : cet effectif ne mesure pas l'efficacité des nombres aléatoires communs (SPEC.md § 9) |

### `paired/aggregates`

Par (réplication, génération, sexe, décile) : effectifs (`persons`, `concerned`, `linked` (liés sans être concernés), `diverged`, `departed_ref`, `departed_reforme`, `departed_both`, `with_pension_rg_ref`, `with_pension_rg_reforme`, `with_pension_rg_both` (pension propre du régime général ouverte : effectifs des sommes de `pension_liq`), les mêmes pour chaque autre régime (`with_pension_aa_…`, `with_pension_sre_…`, `with_pension_cnracl_…`, `with_pension_rafp_…`) et pour un régime au moins (`with_pension_…`), `with_reversion_ref`, `with_reversion_reforme` (régime général), `with_aspa_ref`, `with_aspa_reforme`) et **sommes exactes** en `int64` (âges au départ en mois, écarts de date, pensions à la liquidation et cumuls, par régime et au total, jours d'emploi), jamais de moyennes : une moyenne se recalcule exactement à toute agrégation. `sum_delta_…_pension_liq` ne porte que sur les personnes dont la pension est ouverte dans les deux scénarios.

**Somme des régimes** : sur chaque ligne d'`aggregates`, de `paired/individuals` et de `paired/aggregates`, le total est exactement la somme des cinq régimes, plus l'ASPA pour `total_cumul` (et moins les trois retenues pour `total_servi_cumul`) ; de même, aux arrondis des flottants près, pour les cumuls par tête de `paired/by_generation` (testé, `tests/app/test_compare.cpp`). Deux colonnes n'ont pas cette propriété, car leur champ change avec le régime : `sum_delta_total_pension_liq` et l'indicateur `total_pension_liq`.

### `paired/by_generation` : incertitude Monte Carlo

Pour une génération g, les deux sexes ensemble (`sex` nul) ou un seul, un indicateur et une réplication r : moyenne par tête dans chaque scénario, sur sa propre population, M_ref(g,r) et M_reforme(g,r), puis D(g,r) = M_reforme − M_ref.

| Indicateur | Moyenne |
| :- | :- |
| `pension_cumul` | pensions de droit propre du régime général, cumulées par tête (centimes constants) |
| `reversion_cumul`, `aa_…_cumul`, `sre_…_cumul`, `cnracl_…_cumul`, `rafp_…_cumul`, `aspa_cumul`, `total_cumul`, `rafp_capital_cumul`, `reduction_…_cumul`, `suspension_cumul`, `total_servi_cumul` | autres cumuls par tête, définis comme dans `paired/individuals` |
| `jours_emploi` | jours d'emploi par tête |
| `age_departure_months` | âge au départ, en mois, parmi les partants du scénario |
| `pension_liq` | pension du régime général à la liquidation, parmi les personnes du scénario qui en ont une (centimes constants) |
| `total_pension_liq` | pensions propres de tous les régimes, chacune à sa date d'effet, parmi les personnes du scénario qui en ont au moins une |

Colonnes : `replications` (réplications où l'indicateur est défini dans les deux scénarios), `mean_ref`, `mean_reforme`, `mean_delta` ; `sd_crn`, écart-type empirique de D (dénominateur R − 1), et `se_crn` = `sd_crn` / √R ; `sd_indep` = √(Var M_ref + Var M_reforme), l'écart-type qu'aurait D avec des graines indépendantes (les réplications sont indépendantes entre elles par construction) ; `variance_ratio` = `sd_indep`² / `sd_crn`², le gain des nombres aléatoires communs, nul si `sd_crn` = 0 (génération non touchée). Ce sont des statistiques en `float64`, pas des montants du modèle.

## Manifeste

`manifest.json`, clés triées :

- `format_version`, `microsim_version`, `status`, `error` ;
- `run` : `directory`, `started_at`, `finished_at` (UTC), `duration_seconds`, `threads` ;
- `scenarios[]` : `name`, `sha256`, `short_hash`, `chain` (chemin et SHA-256 de chaque fichier), `sets`, `inputs` (chemin et SHA-256 de chaque fichier d'entrée), `seed`, `replications`, `households`, `persons_t0` ; un scénario pour `run`, deux pour `compare` (référence, puis réforme) ;
- `paired[]` : vide pour `run` ; pour `compare`, `reference`, `scenario`, `persons` (lignes de `paired/individuals`), `diagnostics` (effectifs de chaque `divergence_kind`, sommés sur les réplications) et `files` ;
- `code` : `git_commit`, `git_dirty` (fichiers suivis modifiés), `git_diff_sha256` (SHA-256 de `git diff HEAD`). C'est l'état du dépôt **à la construction** du binaire (`cmake/build_info.cmake`, régénéré à chaque construction), donc celui du code exécuté ;
- `toolchain` : compilateur et version, type de build, options de compilation effectives, versions de Catala, GMP, Arrow, toml++, de la bibliothèque standard et d'OpenMP ;
- `outputs[]` : chemin, nombre de lignes et SHA-256 de chaque fichier, dans l'ordre d'écriture.

Seuls les champs de `run` diffèrent entre deux exécutions identiques.

## Déterminisme

Deux niveaux :

1. **Contenu décodé** : même schéma, mêmes lignes dans le même ordre, mêmes valeurs au bit près. Toujours exigé.
2. **Octets** : en plus, fichiers identiques octet pour octet, à réglages d'écriture épinglés : même version d'Arrow (elle figure dans le fichier, champ `created_by`), écriture sur un seul thread, taille des groupes de lignes (`output.row_group_rows`), compression et niveau (`zstd` 3), pas d'index de pages, métadonnées sans horodatage.

Les tests (`tests/app/test_run.cpp`, `tests/app/test_compare.cpp`) vérifient le **niveau 2** : deux exécutions du même scénario, l'une avec 1 thread et l'autre avec 4, donnent des fichiers identiques octet pour octet, et des manifestes identiques hors champs de `run`. Il relit aussi les fichiers (niveau 1). L'ordre des lignes ne dépend pas des threads : les tables sont construites séquentiellement après chaque année, dans l'ordre des identifiants et des cellules.

Portée de la garantie :

- **même binaire** : résultats identiques au bit près, quel que soit le nombre de threads (SPEC.md § 9) ;
- **backend législatif** (`legislation.backend`, `"catala"` par défaut ou `"native"`) : contenu décodé identique (niveau 1) ; les octets diffèrent par le hash du scénario, inscrit dans chaque fichier. Le backend natif calcule en C++ les règles les plus appelées, dont les deux liquidations, exactement comme le Catala, qui reste la source du droit et garde les autres (liste : SPEC.md § 7.3 ; simulation de référence à 10⁵ personnes : 12,8 s au lieu de 44,1 s, [mesures-catala-J4.md](mesures-catala-J4.md)). Vérifié par `tests/app/test_run.cpp` et `tests/legislation/test_native_backend.cpp`. `compare` exige le même backend des deux côtés ;
- **niveaux d'optimisation, GCC et Clang** : pas garanti par construction, mais les sources d'écart connues sont fermées. `-ffast-math`, `-Ofast` et apparentés sont interdits (refus à la configuration, `#error` dans `types.hpp`), la contraction en FMA est désactivée (`-ffp-contract=off`), x86-64 utilise SSE2 (pas de x87), pas de `-march=native`. Restent les fonctions de `libm` (`exp`, `log`, `pow` dans les hasards), dont le résultat peut différer d'une bibliothèque C à l'autre, et la bibliothèque standard (algorithmes et distributions ne sont pas utilisés pour l'aléa). Mesure de la tâche 10 : voir `docs/plan-J1.md`.

## Non-régression : `tests/golden/`

Le contenu décodé des sorties est figé en texte (`;`, dates ISO, champ vide pour une valeur absente) sur les scénarios du dépôt, réduits à 90 foyers, 2020-2035, une réplication. Les backends Catala et natif sont comparés aux mêmes fichiers (`tests/app/test_golden.cpp`).

| Dossier | Commande | Particularité |
| :- | :- | :- |
| `run-reference/` | `run scenarios/reference.toml`, panel complet | `alignment.source = "none"` |
| `compare-aod_plus_1an/` | `compare` de la référence et de « âge + 1 an » | cibles des scénarios ; journal d'alignement figé |

- **Deux chemins d'alignement** : la cible d'une bande d'âges est arrondie à l'entier, avec un décalage réparti entre les bandes et les années. À 90 foyers, neuf cibles de naissance sur dix valent 0, mais leur somme garde l'ordre de grandeur attendu : 38 naissances visées de 2020 à 2035 dans le scénario de référence de `compare`. Une cible de 1 reste parfois hors d'atteinte : 25 naissances ont lieu.
- **Non figé** : colonnes flottantes (`theta`, nommée en tête de fichier), octets Parquet, `id` des tables où aucune colonne ne le référence, `paired/by_generation` (absent avec une seule réplication).
- **Régénérer** : `scripts/regen-golden.sh`. Il n'écrit rien si les deux backends diffèrent. Quand le faire : `.claude/rules/tests.md`.
- **Portée** : mêmes fichiers avec GCC 13.3 et Clang 19.1, et avec les variantes de `libm` sans FMA (glibc 2.39). Constat, pas garantie.

## Arrow

Arrow C++ 26.0.1 est construit **depuis les sources**, une seule fois par compilateur, dans `.deps-cache/` (variable `MICROSIM_DEPS_CACHE`), par `cmake/arrow.cmake` : construction minimale, statique, Release, dépendances embarquées (zstd, Thrift, Boost en en-têtes), sans jemalloc ni mimalloc ni SIMD à l'exécution. Arrow n'apparaît que dans `src/output/parquet.cpp`.
