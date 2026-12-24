# Plan du jalon J3 : Agirc-Arrco et minima

**Jalon clos le 24 décembre 2026** (bilan en fin de fichier). Suite : J4, fonction publique (SPEC.md § 13), plan à écrire.

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. Jalon précédent : [plan-J2.md](plan-J2.md), clos.

Une tâche n'est close que si quatre conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe, puis la CI ;
3. si elle change les sorties, la référence de non-régression est régénérée et le message de commit explique l'écart ;
4. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

**Critère de fin du jalon** : cas types Agirc-Arrco, minimum contributif et ASPA ; registre des écarts à jour ; contrefactuel apparié sur le minimum contributif.

## Décisions prises avant de commencer

- **Réversion Agirc-Arrco** : dans J3. SPEC.md § 1.3 prévoit la réversion « tous régimes du champ », et aucun jalon ne la portait.
- **Q5, cumul emploi-retraite et retraite progressive** : jalon dédié après J4 (J4 bis). La retraite reste donc un état absorbant pendant tout J3.
- **Tirages par (risque, k-ième occurrence)** : faits en tête du jalon. Toutes les trajectoires changent une seule fois, avant tout nouveau droit.
- **Contrefactuel** : montant majoré du minimum contributif relevé, pour les pensions prenant effet à compter du 1/1/2028.
- **Backend** : les nouvelles familles sont en Catala seul. Natif seulement si les critères de J1 sont remplis ([mesures-catala-J1.md](mesures-catala-J1.md), § 8).

## Retours de J2 et suite donnée

| Retour | Source | Suite |
| :- | :- | :- |
| Pensions complémentaires absentes des ressources de la réversion | bilan J2, EAD-024 | tâche 7 |
| Minimum contributif | bilan J2, EAD-003 | tâche 7 |
| ASPA | bilan J2 | tâches 9 et 10 |
| Indexation des tirages | bilan J2, SPEC.md § 9 | tâche 1 |
| Module choisi par le scénario alors que le registre est statique | SPEC.md § 11 **[Q]** | tâche 3 |
| 313 016 réexamens de réversion, 19 % du temps de simulation | [mesures-catala-J2.md](mesures-catala-J2.md), § 5 | tâche 12, premier levier |
| Simulation à 10,7 s, pour un garde-fou de 12 s | mesures J2, § 2 | garde-fou porté à 15 s (tâche 12) |
| Maximum de la pension non recomparé (EAD-014) | bilan J2 | inchangé, sans effet avec les barèmes actuels |
| Paramètres d'unions, de ménages et de fécondité arbitraires | bilan J2 | J5 |
| Fausse alerte TSan d'Arrow | CI du commit de clôture | réglée (`0fd32cd`) |

## Ce que J2 impose

- **Le lien entre personnes ne s'arrête plus au premier degré.** `ReformScope` (`output/paired.hpp`) suppose qu'aucune règle ne lit la réversion d'autrui. L'ASPA lira celle du partenaire. Le commentaire de `ReformScope` le prévoit : la relation est à refermer (tâche 11).
- **Un complément rangé dans le seul total serait perdu sans erreur.** `pension_retenue` (`src/legislation/reversion_rg.cpp`) prend min(total, base + surcote) pour écarter la majoration de 10 %. Le minimum contributif doit avoir sa colonne, et y être ajouté (tâche 7).
- **Des filtres lisent `PensionKind` sans `Regime`** et seront faux dès la première pension Agirc-Arrco : `module_rg.cpp:141`, `audit.cpp:242`, `validate.cpp:1021` et `1036`, `tables.cpp:149`, `paired.cpp:330` (tâche 5).
- **Projeter un barème depuis sa valeur de 2020 (EAD-015) efface les réformes postérieures**, dont le relèvement du minimum contributif en 2023 (tâche 2).
- **Double natif** : inchangé si le minimum contributif reste hors de `LiquidationRg`. C'est le choix de la tâche 7.
- **Appariement et ménages** : ils ne lisent toujours rien que la législation puisse changer.

## Ordre des calculs dans l'année

Étape e, dans `LegislationRg` (un seul module, pour les raisons données en tête de `module_rg.hpp`) :

1. acquisition au régime général et à l'Agirc-Arrco ;
2. liquidation au régime général ;
3. liquidation Agirc-Arrco : lit le nombre de trimestres de décote du régime général ;
4. minimum contributif : lit la pension Agirc-Arrco et ses majorations, comptées dans son plafond ;
5. réversion du régime général : lit les pensions propres, minimum et Agirc-Arrco compris ;
6. réversion Agirc-Arrco ;
7. service au 1er janvier suivant.

Puis l'ASPA, dans sa propre étape : elle lit tout ce qui précède, et rien ne la lit. Il n'y a donc pas de cycle. Ordre confirmé dans les textes par la tâche 2 ([sources-J3.md](sources-J3.md), § 5).

## Dépendances

```
1 (tirages) ──> 3 (variantes) ──> 4 (HasardCale) ──────────────────────────────┐
     └───────┐                                                                 │
2 (textes) ──┴> 5 (points) ──> 6 (pension AA) ─┬─> 7 (minimum) ──┐             │
                                               └─> 8 (réversion) ┴> 9 ──> 10 ──┴─> 11 ──> 12
```

La tâche 2 ne dépend de rien. Après la tâche 1, les branches 3-4 (moteur) et 5-10 (droit) sont indépendantes, comme les deux branches de J2. 7 et 8 modifient toutes deux `module_rg.cpp` : l'une après l'autre.

**Liste de contrôle d'une nouvelle table ou colonne** (tâches 5, 6, 7, 8 et 10) : schéma ; `validate` et son mutateur ; rejeu ; audit ; `tests/support/person_trajectory.hpp` ; panel et [scenarios.md](scenarios.md) ; référence figée ou écartée nommément dans `tests/support/golden.cpp`.

---

- [x] **1. Tirages par (risque, k-ième occurrence)**
  - Motif : `ctr[1]` est aujourd'hui le rang de l'événement dans l'année (`engine/draws.hpp`, `next_labour_event` dans `engine/transitions.cpp`). Un événement de plus décale tous les tirages suivants de la personne.
  - Une horloge exponentielle par (personne, année, risque). Quand un autre événement survient, le risque cumulé déjà consommé est **conservé**, et l'horloge continue. Un nouveau tirage (k + 1) n'a lieu qu'à la réalisation de ce risque.
  - Piège : reprendre le même tirage en repartant de zéro serait biaisé, car on sait déjà que l'événement n'a pas eu lieu.
  - Le salaire est indexé par la k-ième entrée en emploi de l'année. Décès, naissances, unions et ménages ne changent pas.
  - *Fin* :
    - lois inchangées : test de Kolmogorov-Smirnov sur les durées, parts par destination ;
    - défaut volontaire (horloge reprise sans le risque consommé) détecté ;
    - 1 et 4 threads identiques ;
    - réforme « chômage indemnisé × 0,5 » (`tests/output/test_paired.cpp`) : part des jours passés dans un état différent **après** la divergence, mesurée avant et après la tâche, et en baisse. Le nombre de personnes `other` (17 %) ne convient pas : il compte aussi les effets réels de la réforme ;
    - référence régénérée, SPEC.md § 9 à jour.
  - *Notes* :
    - **Horloges** (`LabourClocks`, `src/engine/transitions.cpp`) : par personne et par année, ce qui reste de l'exponentielle de chaque risque et le nombre k de ses réalisations. Le risque est l'état de destination, quel que soit l'état d'origine : l'horloge avance au risque de l'état occupé, et ne s'écoule pas là où il est nul. `hazard::cumulative_until` donne le risque consommé.
    - **Même jour** : le risque est consommé jusqu'au jour d'effet, pas jusqu'à l'instant tiré. Une horloge qui sonne plus tard le même jour qu'un autre événement compte comme réalisée, sans effet, et est retirée. La loi reste exacte, et une horloge interrompue sonne le même jour que sans interruption.
    - **Lois** : nouveau test sur les épisodes de rang 2 à 5 (trois états en cycle), les anciens tests ne regardant que le premier épisode. D de 0,008 à 0,010 pour un seuil de 0,027 ; χ² des destinations de 0,6 à 2,6 pour 10,8. À grande échelle (40 réplications de 10⁴ personnes, 2020-2070), aucun écart significatif avec l'ancien moteur sur les parts d'états, les départs, les trimestres et les salaires (|t| < 1,9).
    - **Défaut volontaire** (horloge reprise sans ôter le risque consommé) : détecté pour les trois états, D de 0,18 à 0,21. Défaut retiré.
    - **Nombres aléatoires communs** : test au jour près, « un événement de plus ne décale ni les autres horloges ni le salaire ». L'ancien moteur y échoue pour 2 782 personnes sur 4 000.
    - **Mesure** (chômage indemnisé × 0,5, 2020-2030, 8 réplications de 10⁴ personnes) : part des jours dans un état différent après la divergence, 21,9 % avant, 20,1 % après ; en baisse dans les 8 réplications (de 0,4 à 3,2 points). Sur la seule année de la divergence : 50,0 % avant, 49,1 % après (en baisse dans 7 sur 8). Gain modeste : le reste mêle les effets réels de la réforme et des horloges qui avancent à des risques différents parce que les états diffèrent.
    - **Non-régression** : personnes, unions, filiations, appariement et alignement identiques à l'octet. 104 trajectoires sur 255 changent, toutes à partir du deuxième événement d'une même année ; aucune avant T0. Droits, pensions et agrégats suivent.
    - **Coût** : 12,0 s au lieu de 11,4 s à 10⁵ personnes (natif, 1 thread, 2 mesures alternées), garde-fou 15 s. Machine plus lente que pour les mesures de J2 (10,7 s).

- [x] **2. Textes et barèmes**
  - Produire `docs/sources-J3.md`, sur le modèle de [sources-J2.md](sources-J2.md) : règle, article, source, version, date d'effet, « lu » ou « non lu ».
  - **Agirc-Arrco** : accord national interprofessionnel du 17 novembre 2017 et avenants, circulaires du régime. Taux de cotisation et d'appel, tranches, prix d'achat et valeur du point, coefficients d'anticipation, points de chômage, majorations pour enfants et leur plafond, versement unique des petits montants, réversion. Ce ne sont pas des articles du code : l'accès officiel est à trouver et à noter.
  - **Minimum contributif** : L. 351-10 et L. 173-2 CSS, décrets d'application ; circulaires CNAV n° 2025-33, 2026-16 et 2026-38.
  - **ASPA** : L. 815-1 et suivants, R. 815-1 et suivants CSS ; circulaire CNAV n° 2025-29, § 7.
  - **À établir** :
    - place de la surcote et de la majoration de 10 % par rapport au minimum contributif ;
    - pensions comptées dans le plafond tous régimes, et sort du complément quand elles changent après la liquidation ;
    - base de la réversion Agirc-Arrco quand la pension du défunt avait une minoration ;
    - ASPA et réversion : laquelle entre dans les ressources de l'autre ;
    - convention du COR pour projeter le prix d'achat et la valeur du point.
  - Barèmes en CSV datés au jour, une source par ligne (`legislation/baremes/`).
  - Valeurs relevées pendant la préparation du plan, dans des sources secondaires ou des extraits de circulaires, **toutes confirmées** : point à 1,4587 € au 1/11/2026 ; minimum contributif à 756,29 € par mois, majoré à 903,93 €, plafond à 1 410,89 € au 1/1/2026 puis 1 444,89 € au 1/6/2026 (et 1 468,00 € au 1/12/2026, ajouté par la tâche 2) ; ASPA à 12 523,14 € par an pour une personne seule et 19 442,21 € pour un couple au 1/1/2026.
  - **Projection** : partir de la valeur qui suit la dernière réforme, ramenée en euros de 2020 par l'indice du modèle, et non de la valeur de 2020. Compléter EAD-015.
  - *Fin* : chaque règle des tâches 5 à 10 a un texte lu ou une entrée prévue au registre ; l'ordre des calculs ci-dessus est confirmé ou corrigé.
  - *Notes* (détail et références dans [sources-J3.md](sources-J3.md)) :
    - six séries ajoutées, non chargées par le code. Les taux, tranches et coefficients Agirc-Arrco, constants depuis 2019, iront dans Catala ;
    - minimum contributif : la surcote se calcule sur la pension avant minimum, puis s'ajoute ; les 10 % portent sur le tout. Le plafond compte l'Agirc-Arrco et les majorations pour enfants, pas la surcote ni les réversions. Avec trois enfants, la réduction est le dépassement divisé par 1,1. Une fois liquidé, le complément suit les pensions, sans réexamen à chaque revalorisation ;
    - réversion Agirc-Arrco : calculée sans la minoration du défunt. La limite « pas plus de points que le défunt après minoration » ne joue pas dans le modèle, où le coefficient est d'au moins 0,78 ;
    - l'ASPA compte les réversions. L'inverse est sans effet : avec l'ASPA, on reste sous le plafond de la réversion ;
    - deux plafonds de la majoration pour enfants (1/11/2019 et 1/11/2021), non trouvés publiés, sont calculés et marqués comme tels ;
    - projection : COR pour le point, valeurs du 1/1/2024 pour le minimum contributif et son plafond, de 2020 pour l'ASPA et la valeur d'achat, du 1/11/2026 pour la valeur de service (EAD-015).
  - *À reprendre dans les tâches suivantes* :
    - tâche 5 : points de chômage sur le salaire journalier de référence (le salaire du dernier emploi est une approximation, au registre) ; points arrondis au centième ;
    - tâche 6 : coefficient lu avec le nombre de trimestres de décote, pas avec le taux ; majoration pour enfants calculée sans la minoration ;
    - tâche 8 : un ex-conjoint **seul** a une part réduite (durée du mariage / durée d'assurance du défunt) ; pas de report de part au décès d'un autre ayant droit ; majoration pour enfants du défunt réversible à 100 % ;
    - tâche 9 : dans un couple à **un seul** allocataire, l'allocation est limitée au montant d'une personne seule.

- [x] **3. Emplacement à variantes dans le registre**
  - `OneOf<TauxPlein, HasardCale>` dans un `Step` (`engine/schedule.hpp`) : chaque variante est vérifiée à la compilation comme si elle était seule dans le registre ; choix par `std::visit`, une fois par an, jamais par individu.
  - Le scénario choisit par `departure.module` (`DepartureModule` existe, avec une seule valeur). Le rejeu à T0, qui planifie les départs de 2020, suit le même choix.
  - Le mécanisme se teste avec des modules jouets (`tests/engine/toy_modules.hpp`) ; `HasardCale` arrive à la tâche 4.
  - *Fin* : sorties inchangées avec `TauxPlein` ; un registre dont une seule variante est fautive ne compile pas (`tests/compile_fail/`) ; temps de compilation comparé (`scripts/registry-compile-time.py`) ; question **[Q]** de SPEC.md § 11 tranchée ; skill `new-module` à jour.
  - *Notes* :
    - **Emplacement** (`OneOf`, `engine/schedule.hpp`) : le registre est déplié en registres ordinaires, un par combinaison de variantes, et chacun passe la vérification existante. Réunir les déclarations des variantes aurait accepté à tort une colonne produite par une seule d'entre elles ; ce cas est testé.
    - **Tests** (`tests/engine/test_registry.cpp`) : variante fautive au premier ou au second rang, conflit avec un voisin d'étape, deux emplacements dont une seule combinaison sur quatre est fautive. À l'exécution, chaque variante donne le même résultat que le registre où elle est écrite en dur.
    - **Échec de compilation** (`tests/compile_fail/faulty_variant.cpp`) : la première variante est correcte, la seconde non ; le message nomme la colonne, la variante fautive et le producteur.
    - **Choix du scénario** : `DepartureModule` passe de la section du scénario à `DepartureParams`, que le registre et le rejeu lisent déjà. `make_departure` est le seul endroit où le choix est lu. Clés, ordre et valeurs du TOML inchangés.
    - **À faire en tâche 4** : avec une seule variante, aucun test ne peut encore montrer que le rejeu suit le choix ; à tester avec `HasardCale`.
    - **Non-régression** : référence inchangée.
    - **Temps de compilation** (GCC 13, dev, meilleur de 3) : 15 modules et 100 colonnes, 2,93 s sans emplacement et 2,90 s avec ; 60 modules et 200 colonnes, 6,08 s et 6,32 s. Avant la tâche, sans emplacement : 2,94 et 6,04 s.

- [x] **4. Module `HasardCale`**
  - Risque mensuel de départ selon l'âge et l'écart au taux plein, en trimestres. Nul avant l'ouverture des droits, certain à un âge maximal. Paramètres arbitraires en phase 1, à caler en J5.
  - Une horloge par personne et par an, inversée sur les 12 mois (`engine/hazard.hpp`). Nouveau flux Philox `Depart`, valeur 9.
  - Reprend les essais de `engine/departure.cpp`, mais pas la propriété P : tout mois où le droit est ouvert compte, avec ou sans décote. Dans un trimestre civil, seuls l'âge et les enfants distinguent deux dates : à exploiter pour réduire les essais.
  - Premier usage courant de la décote : relire EAD-027 (défunt parti avec une décote) et la surcote (EAD-010).
  - *Fin* :
    - loi des départs conforme au risque (test statistique, seuil justifié) ;
    - un risque plus faible chaque mois ne fait jamais partir plus tôt (RapidCheck) ;
    - simulation 2020-2070 à 10⁴ personnes sans échec, 1 et 4 threads identiques ;
    - coût mesuré à 10⁵ personnes ; part des départs avec décote et avec surcote notée ici.
  - *Notes* :
    - **Code** (`engine/departure.cpp`) : la recherche des candidats et les liquidations d'essai sont mises en commun ; `TauxPlein` donne exactement les mêmes sorties. `HasardCale` essaie décembre pour tous, puis chaque mois pour qui a le droit ouvert en décembre (propriété O, plus faible que P). Horloge : `hazard::PeriodClock`.
    - **Paramètres** (`departure.hasard.*`, arbitraires) : risque mensuel de 0,35 au taux plein, 0,08 en surcote, 0,03 à 0,003 selon la décote ; multiplié par 1,2 dès 65 ans et 1,5 dès 67 ans ; départ certain à 70 ans.
    - **Rejeu** : `rejouer_droits` prend la graine et la réplication, sans valeur par défaut. Les départs de 2020 suivent le module, la graine et la réplication (testé).
    - **Loi des départs** : χ² sur trois cohortes, 2 000 tirages chacune, seuil 32,9 (α = 0,001, 12 degrés de liberté). Module égal à un balayage naïf des 12 mois sur 2020, 2026 et 2028 réformé. Défauts volontaires détectés : risque majoré de 15 %, horloge remise à zéro chaque mois, rejeu sans la graine.
    - **Départs, 2020-2070, 10⁴ personnes** (hypothèses du COR) : 4 536 départs, dont **28 % avec décote** (1 265) et **26 % avec surcote** (1 158). `TauxPlein` : 4 539 départs, 15 avec décote.
    - **Coût à 10⁵ personnes** (natif, 1 thread, deux mesures) : **14,8 s**, contre 11,7 à 11,9 s pour `TauxPlein`.
    - **Essais non réduits par trimestre civil** : la piste suppose que rien d'autre que l'âge et les enfants ne change dans un trimestre. C'est faux en 2026 (barème au 1er septembre). Le gain possible est borné par le surcoût total de 3 s : écarté tant que ce coût ne gêne pas.
    - **Réforme de l'âge** (`aod_plus_1an`, 10⁴ personnes) : 83 divergences « ailleurs » avec `HasardCale`, 0 avec `TauxPlein`. Ce sont des départs avancés : la surcote commence plus tard sous la réforme, et le risque est plus élevé au taux plein. À risques égaux, il n'en reste aucune (testé). À revoir au calage de J5. Le critère « `other` = 0 » de la tâche 11 suppose donc `TauxPlein`, module par défaut.
    - **Écarts** : EAD-010 et EAD-027 relus, biais désormais courants avec `HasardCale`.
    - **Non-régression** : seul `scenario-defaut.toml` change (nouvelles clés) ; `run` et `compare` identiques.
    - **Vérification** : dev 240/240, tsan 204/204, release 242/242, Catala dans les deux modes. Nouveaux tests rejoués avec Clang 19 et TSan, simulation complète comprise : aucune course.

- [x] **5. Points Agirc-Arrco : acquisition**
  - D'abord, dans un commit sans effet sur les sorties : ajouter le régime aux filtres listés dans « Ce que J2 impose ».
  - `Regime::AgircArrco` ; table `DroitsAgircArrco`, une ligne par personne et par année, points par tranche en `CentiPoints` (type existant).
  - Module Catala dans `legislation/agirc_arrco/`, famille d'acquisition du backend, `Catala` seul.
  - Assiette : emploi **privé** seulement, au salaire **non plafonné** du bilan (`salaire_de(Emploi::Prive)`), deuxième tranche jusqu'à 8 plafonds. L'emploi public ne donne pas de points, alors qu'il valide encore au régime général (EAD-016).
  - Points de chômage indemnisé : sur le salaire du dernier emploi, que le bilan ne donne pas encore.
  - Années antérieures à 2019 : règles actuelles appliquées rétroactivement (EAD-001).
  - *Fin* : cas types (sous le plafond, au-dessus, année incomplète, chômage, emploi public) en Catala et en C++ ; invariant « points = acquisition(épisodes) » ; rejeu à T0 et audit verts ; aucune colonne du régime général changée dans la référence.
  - *Notes* :
    - **Filtres** : le régime est ajouté partout où `PensionKind` était lu seul (réversion, audit, `validate`, agrégats, écarts appariés, couverture, banc). Sorties identiques.
    - **Règle** (`legislation/agirc_arrco/aa_acquisition.catala_fr`) : assiettes et points des deux tranches, arrondis au centième. Plafond réduit selon les jours d'emploi (R. 242-2 CSS), alors que le régime général garde le plafond entier (EAD-009). Taux et bornes en `contexte`, pour les leviers de la tâche 6.
    - **Chômage** (`chomage_apres_emploi`, `engine/bilan.hpp`) : le dernier emploi est cherché dans toute la carrière, car il peut précéder l'année de plusieurs années. Il doit être privé.
    - **Année du départ** : les points courent jusqu'à la date d'effet. L'arrêt au trimestre civil (R. 351-1) ne vaut que pour le régime général.
    - **Table** `DroitsAgircArrco` : une ligne si l'année a au moins un jour d'emploi privé, ou de chômage indemnisé après un emploi privé. Sept invariants, audit par recalcul, panel, écarts appariés.
    - **Valeur d'achat** : type `ValeurPoint`, en dix-millièmes d'euro ; projection d'EAD-015 en place, convention du COR à partir de 2038 comprise. Contrôle : 20,7617 € en 2026.
    - **Défauts volontaires** : compte arrêté au trimestre civil, détecté. Dernier emploi cherché dans la seule fenêtre : **non détecté au premier essai** ; cas ajouté et tirage aléatoire renforcé, détecté depuis.
    - **Coût à 10⁵ personnes** (natif, 1 thread, deux mesures) : **13,5 à 14,1 s**, contre 11,7 à 11,9 s, dont 1,9 s pour les points (1,3 million de lignes, Catala seul). Garde-fou : 15 s. La marge est de l'ordre d'une seconde avant les tâches 6 à 10 : le premier levier de la tâche 12 (réversion, 2,2 s) sera sans doute nécessaire plus tôt.
    - **Écarts** : EAD-031 ajouté ; EAD-001, 009, 015 et 016 complétés.
    - **Non-régression** : un fichier de plus (`droits_agirc_arrco.csv`, 5 600 lignes) et la nouvelle table dans la liste du panel de `scenario-defaut.toml`. Tout le reste est identique.
    - **Vérification** : dev 251/251, tsan 214/214, release 253/253, Catala 51/51 dans les deux modes. Nouveaux tests rejoués avec Clang 19 et TSan.

- [x] **6. Pension Agirc-Arrco : liquidation et service**
  - Même date d'effet que le régime général. Coefficient d'anticipation tiré de la décote ; majoration pour enfants plafonnée.
  - Points et coefficient sont conservés avec la pension : le montant est recalculé chaque année (points × valeur du point), pas revalorisé de proche en proche. La valeur change le 1er novembre ; le modèle l'applique au 1er janvier suivant : registre.
  - Le coefficient de solidarité de 2019-2023 n'est pas repris : registre (EAD-001).
  - Leviers `contexte` : taux, valeur et prix d'achat du point, sous-indexation, date d'effet.
  - Sorties : agrégats séparés par régime ; `departures` ne compte chaque départ qu'une fois.
  - *Fin* : cas types (taux plein, décote, trois enfants, plafond de la majoration) ; audit étendu ; pensions du régime général inchangées dans la référence.
  - *Notes* :
    - **Règle** (`legislation/agirc_arrco/aa_liquidation.catala_fr`) : coefficient d'anticipation lu avec le nombre de trimestres de décote, majoration pour enfants plafonnée **en points**, valeur du point, montant mensuel. Le plafond et la valeur évoluent ensemble (ANI, art. 94) : convertie en points à la liquidation, la majoration n'a plus besoin de plafond ensuite.
    - **Table** : trois colonnes de `Pensions` (points, coefficient, points de majoration), nulles au régime général. Une ligne Agirc-Arrco suit celle du régime général quand la personne a des points. Invariants 130 à 132.
    - **`liquider_droits_propres`** (`legislation/droits_propres.hpp`) : un seul enchaînement des liquidations, partagé par le module, l'audit et le recalcul de la réversion. Le minimum contributif s'y ajoute à la tâche 7.
    - **Double natif de `ServicePoints`** (`src/legislation/native_agirc_arrco.cpp`) : 1,4 million de lignes par simulation, pour trois produits par ligne ; en Catala, le garde-fou de 15 s n'aurait pas tenu. Test différentiel exact, repli sur Catala hors du domaine.
    - **Leviers** : section `[legislation.reforme_agirc_arrco]`, avec une seule date d'effet, un 1er janvier. `compare` l'accepte ; tout le monde est alors « concerné », car la valeur du point change aussi les pensions en cours. Écarts détaillés par régime : tâche 11.
    - **Projection** : les indices macro doivent couvrir 2026, dont part la valeur de service ; erreur explicite sinon.
    - **Coût à 10⁵ personnes** (natif, 1 thread, deux mesures) : **14,4 et 14,6 s**, dont 0,04 s pour la liquidation et 0,01 s pour le service. Garde-fou : 15 s.
    - **Écarts** : EAD-032 ajouté ; EAD-001 et 015 complétés.
    - **Non-régression** : lignes du régime général identiques (pensions, pensions annuelles, agrégats), aux identifiants de lignes près ; pensions Agirc-Arrco, trois colonnes et deux agrégats de plus ; nouvelle section dans `scenario-defaut.toml`. Rien d'autre ne change.
    - **Vérification** : dev 260/260, tsan 222/222, release 262/262, Catala 58/58 dans les deux modes. CI du 24/12/2026 (tâches 6 à 8 ensemble) : gcc 14 vert, clang 19 en échec de compilation sur un test de la tâche 6. Corrigé (`5c88237`) : CI verte sur `74e7b97`.

- [x] **7. Minimum contributif et ressources de la réversion**
  - Famille `minimum_rg` à part, appelée aux seuls départs réels. `LiquidationRg`, son double natif et les essais de départ ne changent pas ; `TauxPlein` ne lit aucun montant.
  - Règle : taux plein requis ; montant simple, ou majoré à partir de 120 trimestres cotisés ; prorata de la durée ; complément réduit quand le total des pensions personnelles dépasse le plafond.
  - Nouvelle colonne `pensions::MinimumAmount` (le complément), revalorisée avec les autres montants. La base de la réversion reste **avant** minimum : `BaseAmount` ne change pas.
  - Ressources de la réversion : `pension_retenue` ajoute le complément et la pension Agirc-Arrco, pour le bénéficiaire et pour le partenaire.
  - Leviers `contexte` : les deux montants, le seuil de trimestres, le plafond, la date d'effet de la réforme.
  - *Fin* :
    - au moins 8 cas types (skill `cas-type`), dont 119 et 120 trimestres cotisés, départ à 67 ans avec une carrière courte, départ avec décote, surcote, trois enfants, plafond dépassé par la complémentaire ;
    - pension identique au centime quand il n'y a pas de complément ;
    - cas type de réversion réduite par une pension Agirc-Arrco, et un autre par un minimum contributif ;
    - EAD-003 levée ; EAD-024 réduite au patrimoine, à la période retenue et à la répartition ; effet sur le nombre de réversions noté ici.
  - *Notes* :
    - **Règle** (`legislation/regime_general/rg_minimum.catala_fr`) : 17 cas types. Deux résultats : le complément, et ce qui s'ajoute à la pension servie (× 1,1 avec trois enfants). `LiquidationRg` et son double natif ne changent pas.
    - **Enchaînement** : troisième étape de `liquider_droits_propres`, donc module, audit et réversion ensemble. Les trimestres cotisés sont sommés sur la carrière.
    - **Colonne `pensions::MinimumAmount`** : complément sans majoration, revalorisé ; compris dans `MonthlyAmount` et `AmountAtStart`, absent de `BaseAmount`. Invariant 133.
    - **Barèmes** : projetés depuis 2024 par une seule multiplication ; 7 489,73, 8 951,87 et 1 164,37 € retrouvés pour 2020.
    - **Leviers** : des **coefficients** sur les deux montants et sur le plafond, plutôt que des euros : ils suivent la projection sans conversion. Pour la tâche 11, + 100 € par mois en euros de 2020 sur le montant majoré (745,99 €) s'écrit `coefficient_minimum_majore = 113405`. Le plafond n'est pas relevé d'office : une partie du gain sera écrêtée.
    - **Ressources de la réversion** : complément et pension Agirc-Arrco comptés pour le bénéficiaire et pour son partenaire, sans majoration pour enfants. La pension Agirc-Arrco compte aussi, avec ses majorations, dans le plafond de la majoration de 11,1 %.
    - **Effet mesuré** (8 000 foyers, 2020-2070, mêmes tirages) : réversions ouvertes **− 17,5 %** (5 497 → 4 534, reconstitution de T0 comprise) ; en service au 1/1/2071 − 14,4 % ; montant mensuel − 25,6 %. Le minimum concerne 6 % des départs simulés (790 sur 13 291), pour 167 € par mois en moyenne ; masse des pensions du régime général + 0,4 %. Population synthétique : ces parts ne sont pas des prévisions.
    - **Une complémentaire plus basse augmente le minimum et les réversions** : la réforme du point de la tâche 6 a donc maintenant des effets sur le régime général (testé). À reprendre dans le champ de la tâche 11.
    - **Défauts volontaires** : complément oublié dans les ressources, complément non revalorisé ; tous deux détectés.
    - **Coût à 10⁵ personnes** (natif, 1 thread, deux mesures) : **14,3 et 14,5 s**, contre 14,2 s à la tâche 6 dans les mêmes conditions ; 0,11 s pour le minimum. Garde-fou : 15 s.
    - **Écarts** : EAD-003 levée ; EAD-033 ajoutée ; EAD-024 réduite, EAD-015 complétée.
    - **Non-régression** : au régime général, une pension de droit propre ne change que de son complément ; réversions en baisse, retardées ou fermées. Une personne a des réversions plus fortes : ouvertes en 2026 au lieu de 2021, après la baisse de ses ressources. Agirc-Arrco, départs et droits : identiques.
    - **Vérification** : dev 270/270, tsan 232/232, release 272/272, Catala 60/60 dans les deux modes. CI du 24/12/2026 (tâches 6 à 8 ensemble) : gcc 14 vert, clang 19 en échec de compilation sur un test de la tâche 6. Corrigé (`5c88237`) : CI verte sur `74e7b97`.

- [x] **8. Réversion Agirc-Arrco**
  - Règle : 60 % des droits du défunt, à partir de 55 ans, sans condition de ressources, partage entre conjoint et ex-conjoints ; perte définitive en cas de **remariage**, pas de simple vie en couple.
  - Réutilise les faits datés de `legislation/reversion_rg.hpp` (`FaitsReversion`, mariages au format CSR), sans le cycle des réexamens.
  - Le remariage est un événement de la simulation (`MarcheMatrimonial`) : une pension servie peut donc s'éteindre. À représenter sans supprimer de ligne.
  - Hors champ, au registre : ouverture avant 55 ans (enfants à charge, invalidité).
  - *Fin* : cas types (54 et 55 ans, deux ex-conjoints, remariage avant et après l'ouverture, défunt sans pension, défunt avec minoration) ; audit par recalcul complet ; la réversion du régime général n'en dépend pas.
  - *Notes* :
    - **Règle** (`legislation/agirc_arrco/aa_reversion.catala_fr`) : 12 cas types. Résultat en points, servis ensuite comme une pension propre, avec un coefficient de 1. Elle refuse une date d'effet trop précoce, et un remariage antérieur à l'effet.
    - **Parts** : fixées à la première réversion liquidée pour le défunt, entre les conjoints vivants et non remariés à cette date, même s'ils n'ont pas 55 ans. Aucun report ensuite. Un ex-conjoint seul n'a qu'une fraction : mois de mariage / durée d'assurance du défunt.
    - **Ni table nouvelle, ni droit en attente** (`legislation/reversion_agirc_arrco.hpp`) : ouvertures et extinctions se déduisent chaque année des unions et des dates. Module et audit partagent ce calcul ; l'audit le refait sur toute l'histoire en une fois.
    - **Remariage** : la colonne `pensions::End` reçoit le premier jour du mois suivant, et les montants passent à zéro. La ligne reste, avec ses points. Un nouveau divorce ne rétablit rien. Épouser de nouveau le défunt n'est pas un remariage ; après un autre mariage, seul le dernier mariage avec lui compte. `End` reste vide quand la pension finit par un décès.
    - **Indépendance** : multiplier par cent les points d'une réversion Agirc-Arrco laisse le régime général inchangé cinq ans plus tard (testé). Les deux réversions ne se lisent pas.
    - **Invariants** 134 (date de fin) et 135 (réversion sans mariage, dans `validate_droits`).
    - **Agrégats** : `aa_reversions_opened`, `aa_reversions_in_service`, `aa_reversion_monthly_sum`. Les colonnes `aa_pension*` restent limitées au droit propre.
    - **Effet mesuré** (8 000 foyers, 2020-2070) : 5 715 réversions, dont 307 éteintes par un remariage ; 1 137 en service au 1/1/2071, pour 495 € par mois en moyenne et 12 % de la masse des pensions propres Agirc-Arrco. Population synthétique : ces parts ne sont pas des prévisions.
    - **Défauts volontaires** : extinction d'une pension servie oubliée, pension éteinte encore servie, ex-conjoint remarié compté dans le partage ; tous trois détectés.
    - **Défaut trouvé par les grands tests** : une vue sur `pensions` lue avant un ajout de ligne, puis relue après. La table peut alors changer de place en mémoire. Les extinctions sont désormais écrites avant tout ajout ; un test rapide reproduit le cas sous ASan.
    - **Coût à 10⁵ personnes** (natif, 1 thread, le même jour) : **14,6 à 15,1 s** en trois mesures, contre 14,7 et 14,9 s pour le binaire de la tâche 7. Le surcoût se perd dans le bruit de mesure, mais **le garde-fou de 15 s n'a plus de marge** : appliquer le premier levier de la tâche 12 avant la tâche 10.
    - **Écart** : EAD-034 ajoutée.
    - **Non-régression** : seulement des ajouts (lignes de réversion Agirc-Arrco, colonne `end`, trois agrégats). Toutes les autres valeurs sont identiques, dans la référence comme à 8 000 foyers.
    - **Vérification** : dev 282/282, tsan 244/244, release 284/284, Catala 72/72 dans les deux modes. CI du 24/12/2026 (tâches 6 à 8 ensemble) : gcc 14 vert, clang 19 en échec de compilation sur un test de la tâche 6. Corrigé (`5c88237`) : CI verte sur `74e7b97`.

- [x] **9. ASPA en Catala**
  - Module `legislation/commun/aspa.catala_fr` : 65 ans ; plafond pour une personne seule ou un couple, marié ou non ; allocation égale à la différence entre le plafond et les ressources ; partage entre deux allocataires ; abattement sur les revenus d'activité.
  - Au registre : patrimoine, condition de résidence, récupération sur succession, ouverture avant 65 ans pour inaptitude, demande supposée immédiate. Ce dernier biais est fort : le non-recours à l'ASPA est important.
  - Leviers `contexte` : montants, âge, date d'effet.
  - *Fin* : au moins 8 cas types, dont 64 et 65 ans, couple avec un seul membre de 65 ans, couple à deux allocataires, réversions des deux régimes dans les ressources, allocation nulle.
  - *Notes* :
    - **Règle** (`legislation/commun/aspa.catala_fr`) : dix cas types, 25 calculs à la main. Une ligne par **foyer**, avec deux résultats : l'allocation de chaque membre. L'ordre des deux membres est indifférent.
    - **Un seul allocataire dans le couple** : au plus le montant d'une personne seule, même si l'écart au plafond du couple est plus grand.
    - **Ressources du foyer** : pensions mensuelles × 12, revenus d'activité au-delà de l'abattement (3,6 ou 6 SMIC mensuels par an), autres ressources. Les revenus de remplacement n'ont pas d'abattement.
    - **Arrondi** : montant mensuel **tronqué** au centime ; c'est ce qui redonne les montants publiés de 2026.
    - **Barème** : `aspa.csv` chargé ; projection depuis 2020 sur les prix de l'année précédente. 12 490,40 € retrouvés pour 2026.
    - **Leviers** : coefficients sur les deux montants, qui déplacent aussi les plafonds, et âge ; abattements en `contexte` Catala seulement. Avec une date d'effet, ils visent **toutes** les allocations, même déjà servies : l'ASPA est révisée en permanence. `ReformeAspa` est accepté par les backends ; les clés de scénario viendront avec la tâche 10, car un levier sans effet serait trompeur.
    - **Pour la tâche 10** : l'appel est prêt dans les deux backends (`aspa`, délégué à Catala par le natif). Restent la table, le module, le journal des échecs et l'audit.
    - **Défauts volontaires** : montant non limité pour un seul allocataire, abattement d'une personne seule appliqué à un couple ; tous deux détectés.
    - **Écarts** : EAD-035 ajoutée ; EAD-015 complétée.
    - **Non-régression** : aucune sortie ne change, la règle n'est pas encore appelée.
    - **Vérification** : dev 290/290, tsan 252/252, release 292/292, Catala 82/82 dans les deux modes ; clang 19 : 272 tests rapides. CI verte (`74e7b97`), six jobs.

- [x] **10. ASPA dans la simulation**
  - Nouvelle étape entre `Stage::Legislation` et `Stage::Retirement`, avec un seul module ; table `Allocations`. Le module lit les pensions et n'y écrit rien.
  - Réexamen chaque 1er janvier : registre, comme EAD-029. Le couple se lit dans `Unions`, jamais dans les ménages. Les personnes sans aucune pension sont comprises.
  - Exécuté aussi au rejeu, pour les allocataires de 2020.
  - Sorties : ASPA à part dans les agrégats, jamais ajoutée aux pensions.
  - *Fin* : simulation 2020-2070 à 10⁵ personnes sans échec ; invariants et audit ; couverture (couples à deux allocataires, veuves, personnes sans carrière, allocation qui cesse puis reprend).
  - *Notes* :
    - **Module** `AllocationsAspa` (`legislation/module_aspa.hpp`), étape `Stage::Allocations`. Table `Allocations` : une ligne par personne et par période de service. Une allocation qui cesse garde sa ligne, close ; une reprise en ouvre une autre.
    - **Rejeu** : le module est exécuté une fois, pour les allocataires du 1/1/2020. Leur ancienneté n'est pas reconstituée.
    - **Leviers** : clés `legislation.reforme_aspa.*` (coefficients sur les deux montants, âge, date d'effet).
    - **Simulation 2020-2070 à 10⁵ personnes** : sans échec. Allocataires : 822 en 2020 (3,3 % des 65 ans et plus, 157 € par mois en moyenne), 748 en 2030 (4,0 %, 430 €), 223 en 2070 (1,3 %, 894 €), en euros courants. Population synthétique : ces parts ne sont pas des résultats.
    - **Couverture** (10⁴ personnes) : huit situations sur neuf présentes, dont 28 reprises. **Aucune personne sans carrière** : le générateur donne au moins un emploi à chacun. Ce cas n'est testé que sur des populations construites à la main.
    - **Tests** : `tests/legislation/test_aspa_simulation.cpp` ; natif comparé à Catala dans `test_aspa.cpp`. L'audit recalcule les allocations en cours.
    - **Coût à 10⁵ personnes** (natif, 1 thread, deux mesures alternées) : **14,4 et 14,5 s**, contre 13,8 et 13,9 s sans l'ASPA. Avec Catala pour tous les foyers, 16,3 s : le garde-fou de 15 s était dépassé. Le natif écarte donc lui-même les foyers sans droit évident (âge, plafond) et confie les autres à Catala. Marge restante : environ 0,5 s, à surveiller à la tâche 12.
    - **Défauts volontaires** : pension du partenaire oubliée dans les ressources, plafond d'une personne seule appliqué à un couple par le tri natif ; détectés. Le premier ne l'était pas d'abord par les tests rapides : cas ajouté.
    - **Laissé à la tâche 11 : la garantie de `compare`.** L'allocation d'une personne ni concernée ni liée peut changer, par la pension de son partenaire. Le test « non-concernés identiques » échouait donc ; il **met l'ASPA à part** (`records_hors_aspa` dans `tests/output/test_paired.cpp`), et `divergence_kind` l'ignore. À remettre dans la comparaison avec le lien du second degré. `compare` refuse encore `legislation.reforme_aspa.*`.
    - **Audit de la réversion Agirc-Arrco** : fausser une pension y ajoute désormais un écart d'ASPA. Le test le vérifie une fois, puis le met à part.
    - **Écarts** : EAD-035 complétée (réexamen annuel, salaires de l'année écoulée, chômage indemnisé, stock de 2020).
    - **Non-régression** : seules s'ajoutent les colonnes `aspa_in_service` et `aspa_monthly_sum` et la table `allocations.csv`. Pensions, droits, départs et trajectoires identiques, aussi à 10⁵ personnes.
    - **Vérification** : dev 300/300, tsan 262/262, release 302/302, Catala 82/82 dans les deux modes ; clang 19 : contrôle de syntaxe seulement, sans erreur sur les fichiers modifiés vérifiables. CI verte avec les tâches 11 et 12 (`12a7fb1`).

- [x] **11. Contrefactuel sur le minimum contributif**
  - `scenarios/mico_releve.toml` : montant majoré relevé de 100 € par mois (euros de 2020), pour les pensions prenant effet à compter du 1/1/2028.
  - `ReformScope` :
    - *concerné* : pension propre du régime général prenant effet à compter de cette date, ou pas encore liquidée ;
    - *lié* : réversion **ou ASPA** qui dépend d'une personne concernée. Pour l'ASPA, le lien va jusqu'au **second degré** : la réversion du partenaire dépend elle-même d'un défunt. À refaire aussi pour les réformes de J1 et de J2.
  - Écarts séparés : pension du régime général, Agirc-Arrco, réversions, ASPA. Le gain net compte la baisse de l'ASPA et des réversions.
  - *Fin* :
    - personnes ni concernées ni liées identiques au bit près, et `other` = 0, pour les trois réformes ; part de la population liée mesurée ;
    - cas type du second degré ; défaut volontaire (réversion du partenaire oubliée dans le lien) détecté ;
    - tableau des écarts par génération et par sexe (R = 16).
  - Commande : `./build/release/microsim compare scenarios/reference.toml scenarios/mico_releve.toml --set run.replications=16`.
  - *Notes* :
    - **Levier** : le relèvement est un coefficient sur le montant majoré (113,405 %). Les 100 € suivent donc les salaires, comme le montant lui-même.
    - **Personnes liées** (`ReformScope`, `Link`) : on distingue les liées par une réversion et les liées par la seule ASPA.
      - Le lien est **daté** : une réversion ne peut changer qu'après le décès de l'assuré, une allocation qu'au 1er janvier suivant. Sans dates, la réforme du plafond de la réversion liait 980 personnes, dont aucune ne changeait ; avec elles, 152.
      - Un défunt ne transmet pas une réforme du minimum : la base de la réversion ne compte pas le minimum (L. 353-1).
    - **`compare`** remet l'ASPA dans la comparaison et accepte `legislation.reforme_aspa.*`.
    - **Écarts séparés** : cumuls de l'Agirc-Arrco (pension et réversion), de l'ASPA et du total, par personne, dans les agrégats et par génération.
    - **Garantie, sur 10⁴ personnes, 2020-2070** : `other` = 0, et toutes les personnes ni concernées ni liées sont identiques au bit près.

      | Réforme | concernées | liées par une réversion (dont changées) | liées par l'ASPA seule (dont changées) | ni l'un ni l'autre |
      | :- | -: | -: | -: | -: |
      | âge + 1 an | 9 686 | 61 (12) | 89 (1) | 3 609 |
      | fin du plafond de la réversion | 1 362 | 0 | 152 (0) | 11 931 |
      | minimum relevé | 9 850 | 16 (1) | 122 (0) | 3 457 |

    - **Cas types** : ASPA au second degré (l'assuré concerné, sa veuve, le nouveau partenaire de celle-ci) ; gain sur le minimum repris par l'ASPA du couple.
    - **Défauts volontaires** : réversion du partenaire oubliée dans le lien, partenaire concerné oublié pour l'ASPA ; tous deux détectés. Le premier ne l'est **que par le cas type** : la situation est trop rare sur 10⁴ personnes.
    - **Résultat, R = 16** (217 247 personnes, 3 min 52 s à 12 threads, Catala) : 73,8 % de concernées ; 0,95 % de liées sans être concernées (2 066, dont 4 changent) ; les 54 955 autres sont identiques.

      | Écart moyen par personne, 2020-2070, euros constants | montant |
      | :- | -: |
      | pension du régime général | +590,7 € |
      | pension et réversion Agirc-Arrco | 0 |
      | réversion du régime général | −5,7 € |
      | ASPA | −18,3 € |
      | **gain net** | **+566,6 €** |

      La baisse de l'ASPA et des réversions reprend 4 % du gain. 4,67 % des personnes gagnent, 0,14 % perdent. À la liquidation, le gain médian est de 91 € par mois.
    - **Par génération et par sexe** (€ par personne, ± erreur type du gain net) :

      | Générations | Sexe | concernées | gagnantes | pension RG | réversion RG | ASPA | gain net |
      | :- | :- | -: | -: | -: | -: | -: | -: |
      | 1950-1959 | F | 0 % | 0 % | 0 | −1 | 0 | −1 ± 1 |
      | | H | 0 % | 0 % | 0 | −1 | 0 | −1 ± 0 |
      | 1960-1969 | F | 67,1 % | 6,5 % | +980 | −12 | −73 | +896 ± 50 |
      | | H | 66,3 % | 6,6 % | +835 | −22 | −54 | +759 ± 42 |
      | 1970-1979 | F | 99,8 % | 12,6 % | +2 200 | −28 | −71 | +2 102 ± 75 |
      | | H | 98,7 % | 12,0 % | +1 751 | −19 | −68 | +1 664 ± 62 |
      | 1980-1989 | F | 99,9 % | 14,9 % | +2 380 | −18 | −38 | +2 324 ± 47 |
      | | H | 99,9 % | 15,2 % | +2 177 | −22 | −54 | +2 101 ± 106 |
      | 1990-1999 | F | 100 % | 15,9 % | +1 695 | −9 | −25 | +1 661 ± 43 |
      | | H | 99,9 % | 15,3 % | +1 496 | −2 | −32 | +1 462 ± 42 |
      | 2000-2009 | F | 100 % | 9,8 % | +361 | 0 | −8 | +352 ± 23 |
      | | H | 100 % | 9,6 % | +339 | 0 | −9 | +330 ± 20 |
      | Toutes | F | 73,6 % | 4,7 % | +639 | −6 | −19 | +614 ± 10 |
      | | H | 73,9 % | 4,6 % | +543 | −6 | −18 | +520 ± 10 |

      Les autres générations ont un écart nul. L'horizon s'arrête en 2070 : à partir de 1980, l'écart ne porte que sur une partie de la retraite. Population synthétique : ce tableau valide la chaîne, il ne chiffre pas une réforme.
    - **Écarts au droit** : aucun nouveau.
    - **Non-régression** : seule la référence de `compare` change. Colonnes ajoutées ; `linked` passe de 0 à 1 pour 29 personnes sur 246, désormais liées par l'ASPA. Toutes les autres valeurs sont identiques.
    - **Vérification** : dev 305/305, tsan 264/264, release 307/307, Catala 82/82 dans les deux modes ; clang 19 : contrôle de syntaxe des fichiers modifiés. Un premier passage a échoué en dev : le nouveau test exigeait qu'une réversion baisse, ce qui n'arrive pas sur les 10³ personnes de la taille réduite sous sanitizers. La condition n'est plus exigée qu'à la taille de référence, 10⁴. CI de `b543135` : gcc 14 vert, clang 19 en échec de compilation sur un test de cette tâche (comparaison de `std::tuple` dans un `CHECK`, comme à la tâche 6). Corrigé ; les 104 fichiers C++ passent le contrôle de syntaxe de clang 19 avec les en-têtes de gcc 14, ceux de la CI. Le contrôle précédent utilisait ceux de gcc 13, qui acceptent cette écriture. CI verte sur `12a7fb1`.

- [x] **12. Mesures et clôture**
  - Garde-fou : simulation 2020-2070 à 10⁵ personnes, natif, 1 thread, `TauxPlein`, en **15 s** au plus (10,7 s à la fin de J2). Il laisse la place de `ValeurOption` sous l'objectif de 30 s (SPEC.md § 8.3). `HasardCale` est mesuré à part.
  - Premier levier si besoin : ne pas réexaminer une réversion dont aucune entrée n'a changé, à sorties identiques.
    - *Fait, avant la tâche 10* : **gain faible, 0,3 à 0,4 s** (simulation à 13,9 s, contre 14,1 à 14,5 s le même jour, trois mesures alternées ; réversion de 2,0 à 1,8 s ; 298 787 lignes ramenées à 270 858).
    - **L'idée de départ ne tient pas** : au 1er janvier, la pension du défunt est revalorisée et les barèmes changent. Aucune réversion servie ne garde donc les mêmes entrées d'une année à l'autre.
    - **Ce qui est sauté** : pour un bénéficiaire de plusieurs réversions, chaque date demandait trois calculs. Une ligne n'est plus recalculée si ses entrées n'ont pas changé depuis le calcul précédent, ni pour la réduction si elle est définitive (la règle n'y lit pas les autres réversions).
    - **Sorties identiques** : tous les fichiers Parquet, octet pour octet, à 10⁵ personnes, pour la référence et les deux réformes de J1 et J2.
    - **Où sont les lignes** (334 000 avec le rejeu, avant ce levier) : 150 000 revalorisations de réversions définitives, 62 500 demandes refusées pour ressources, 51 000 recalculs pour réversions multiples (30 000 sautés), 13 000 demandes faites trop tôt.
    - **Écarté** : ne pas refaire chaque année les demandes trop tôt. Environ 0,1 s à gagner, contre une colonne de plus dans `DroitsReversion`.
    - **Reste** : la marge sous 15 s est d'environ 1 s pour la tâche 10. La famille la plus coûteuse est désormais l'acquisition des points Agirc-Arrco (2,3 s, 1,3 million de lignes, 1,75 µs par ligne contre 0,29 µs pour l'acquisition du régime général) : prochain levier à étudier.
    - **Défauts volontaires** : réduction jamais refaite, majoration non refaite pour une réversion définitive ; tous deux détectés.
    - **Vérification** : dev 292/292, tsan 254/254, release 294/294, Catala 82/82 dans les deux modes ; fichiers modifiés compilés aussi avec clang 19. CI verte avec les tâches 10 à 12 (`12a7fb1`).
  - Critères de J1 appliqués à chaque nouvelle famille ; résultats dans `docs/mesures-catala-J3.md`.
  - Relire le registre des écarts, SPEC.md et README.md.
  - *Fin* : CI verte sur le dernier commit ; bilan de clôture inscrit ici.
  - *Notes* :
    - **Mesures** : `docs/mesures-catala-J3.md`, par `scripts/bench-catala.sh j3` (étape ajoutée). Simulation native à 1 thread : **13,9 s** (13,9 à 14,1), sous le garde-fou de 15 s ; 13,1 s à 6 threads ; Catala : 49,7 s. `HasardCale`, à part : 16,4 s.
    - **Pas de nouveau backend natif** : l'acquisition Agirc-Arrco fait 16 % de la simulation (G = 1,19 au mieux), le minimum et l'ASPA moins de 1 % chacun. **Les seuils se rapprochent** : p₁ = 49,6 % pour 50 %, G = 1,93 pour 2.
    - **Levier suivant**, non fait puisque le garde-fou est tenu : un arrondi de la valeur d'achat du point est refait à chaque ligne, alors qu'il ne dépend que de l'année.
    - **Profil `perf`** : `scripts/perf-buckets.py` ignorait les modules Catala de J3 ; il les compte et donne la part de l'adaptateur par famille (17 % au plus, pour un seuil de 1/3).
    - **Relecture** : SPEC.md § 7.3, 8.3 et 9 (personnes liées), README.md, EAD-015 (une phrase contredisait les barèmes de J3).
    - **CI** : verte sur `12a7fb1`, six jobs ; clang 19 échouait sur `b543135` (tâche 11).

## Clôture du jalon (24 décembre 2026)

**J3 est clos.** Critère de SPEC.md § 13 :

- **cas types** : Agirc-Arrco (acquisition 6, liquidation 6, réversion 12), minimum contributif (17), ASPA (10), verts en Catala (interprété et C) et en C++ ;
- **registre des écarts** à jour : EAD-031 à EAD-035 ajoutées, EAD-003 levée, EAD-024 réduite ;
- **contrefactuel apparié sur le minimum contributif** : tâche 11, gain net moyen de 567 € par personne, 4 % du gain repris par l'ASPA et les réversions, personnes ni concernées ni liées toutes identiques.

CI verte sur `12a7fb1` (run 51617903326) : GCC 14 et Clang 19 × dev, tsan et release. Le commit de clôture ne change que de la documentation.

Points laissés à la suite :

- **J4** : marge de 0,9 s sous le garde-fou et seuils du backend natif presque atteints, à traiter avant d'ajouter un régime ;
- **J5** : paramètres arbitraires (unions, `HasardCale`), non-recours à l'ASPA et patrimoine. Jusque-là, les chiffres du contrefactuel valident la chaîne, pas une réforme ;
- **personnes sans carrière** : absentes de la population synthétique, donc une partie des allocataires de l'ASPA manque (EAD-035).

## Hors de J3

- **J4** : fonction publique, polypensionnés ; durée tous régimes (EAD-012) et emploi public au régime général (EAD-016).
- **J4 bis** : cumul emploi-retraite, retraite progressive (EAD-007) ; carrières longues (EAD-005), proposées dans le même jalon.
- **J5** : calage des paramètres (unions, `HasardCale`), non-recours à l'ASPA, patrimoine.
