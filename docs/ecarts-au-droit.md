# Registre des écarts au droit

Toute différence entre le modèle et la législation est inscrite ici (SPEC.md § 6.1), dans le même commit que le code qui l'introduit.

## Modèle d'entrée

```markdown
### EAD-NNN — <dispositif>

- **Référence** : <code, article, version>
- **Traitement** : simplification documentée | imputation stochastique
- **Description** : <ce que fait le modèle, ce que prévoit le droit>
- **Justification** : <pourquoi>
- **Source** (imputation seulement) : <distribution publiée utilisée>
- **Biais attendu** : <sens et indicateurs concernés>
- **Tests** : <cas types ou tests qui couvrent l'écart>
- **Depuis** : <jalon / tâche>
```

---

## Entrées

### EAD-001 — Rétroactivité des règles simplifiées (population de phase 1)

- **Référence** : ensemble de la législation du champ.
- **Traitement** : simplification documentée.
- **Description** : pour rejouer les droits acquis avant 2020, le modèle applique à toutes les années passées la version simplifiée des règles en vigueur, au lieu de l'historique complet des barèmes et des règles.
- **Justification** : en phase 1, la population est purement synthétique et ne vise aucun réalisme statistique (SPEC.md § 4.3). L'historique législatif sera reconstitué au fil des jalons.
- **Biais attendu** : sans objet tant que la population est synthétique ; à réévaluer avant J5.
- **Tests** : invariant « droits = acquisition(épisodes) ».
- **Depuis** : J1, tâche 9.

### EAD-002 — Durée d'indemnisation du chômage

- **Référence** : code du travail, art. L. 5422-1 et suivants ; règlement d'assurance chômage (durée d'indemnisation selon l'âge et la durée d'affiliation).
- **Traitement** : simplification documentée.
- **Description** : le modèle ne calcule pas de droits à l'allocation d'aide au retour à l'emploi. Le passage du chômage indemnisé au chômage non indemnisé est un risque qui dépend de l'ancienneté dans l'épisode : par défaut, ce risque est multiplié par 20 au-delà de 730 jours (`LabourParams::duration_threshold`, `after_threshold`). En droit, la fin d'indemnisation est une date certaine, qui dépend de l'âge, de la durée d'affiliation et des règles en vigueur à la date d'ouverture des droits.
- **Justification** : l'assurance chômage est hors du champ législatif du modèle (SPEC.md § 1.3). Seule compte, pour la retraite, la qualification des périodes (assimilées si indemnisées).
- **Biais attendu** : la durée des périodes de chômage indemnisé, donc des trimestres assimilés (tâche 9), est dispersée autour d'une moyenne arbitraire en phase 1. Sens du biais indéterminé avant calage (J5).
- **Tests** : `tests/engine/test_transitions.cpp`, « risque par morceaux, survie simulée = survie analytique aux coupures » (seuil d'ancienneté).
- **Depuis** : J1, tâche 6.

### EAD-003 — Minimum contributif

- **Référence** : CSS, art. L. 351-10.
- **Traitement** : simplification documentée.
- **Description** : la pension liquidée au taux plein n'est pas portée au minimum contributif ; elle est servie à son montant calculé.
- **Justification** : hors du périmètre de la tâche 8 ; prévu au jalon J3, avec la condition de ressources tous régimes.
- **Biais attendu** : pensions des petites carrières au taux plein sous-estimées.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-004 — Majorations de durée et de pension pour enfants

- **Référence** : CSS, art. L. 351-4 à L. 351-5 (trimestres pour enfants) et L. 351-12 (majoration pour trois enfants).
- **Traitement** : simplification documentée.
- **Description** : aucun trimestre n'est attribué au titre des enfants, et la pension n'est pas majorée pour trois enfants ou plus.
- **Justification** : hors du périmètre de la tâche 8 ; prévu au jalon J2 (liens de filiation déjà présents dans la population).
- **Biais attendu** : durée d'assurance des mères sous-estimée de 8 trimestres par enfant au plus ; décote surestimée et pensions sous-estimées, surtout pour les femmes.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-005 — Retraite anticipée pour carrière longue

- **Référence** : CSS, art. L. 351-1-1.
- **Traitement** : simplification documentée.
- **Description** : aucun départ n'est possible avant l'âge d'ouverture des droits de la génération.
- **Justification** : hors du périmètre de la tâche 8 ; demande les trimestres cotisés par âge, que le compte annuel permettra de reconstituer.
- **Biais attendu** : âges de départ surestimés pour les carrières commencées tôt.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-006 — Handicap, inaptitude, invalidité

- **Référence** : CSS, art. L. 351-1-3 (retraite anticipée des travailleurs handicapés), L. 351-8 (taux plein par catégorie : inaptitude, invalidité, ancien combattant…).
- **Traitement** : simplification documentée.
- **Description** : le taux plein n'est atteint que par la durée ou par l'âge d'annulation de la décote ; aucune catégorie ne le donne d'office, et aucun départ anticipé pour handicap n'est possible.
- **Justification** : la population n'a pas encore d'état de santé ni d'invalidité.
- **Biais attendu** : décote surestimée pour les personnes concernées.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-007 — Cumul emploi-retraite, retraite progressive

- **Référence** : CSS, art. L. 161-22 (cumul), L. 351-15 (retraite progressive).
- **Traitement** : simplification documentée.
- **Description** : la liquidation est unique et définitive ; aucun droit n'est acquis après la liquidation, et la retraite progressive n'existe pas.
- **Justification** : hors du périmètre de la tâche 8 ; question Q5 de SPEC.md, prévue au jalon J3.
- **Biais attendu** : sans effet sur la pension liquidée ; activité des retraités absente.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-008 — Périodes assimilées autres que le chômage indemnisé

- **Référence** : CSS, art. L. 351-3 et R. 351-12 (maladie, maternité, invalidité, accident du travail, service national, chômage non indemnisé…) ; L. 381-1 (assurance vieillesse des parents au foyer).
- **Traitement** : simplification documentée.
- **Description** : seules les périodes d'emploi salarié (trimestres cotisés) et de chômage indemnisé (50 jours par trimestre, R. 351-12) valident des trimestres au régime général.
- **Justification** : la population ne distingue pas encore ces périodes (états d'épisode de la tâche 5).
- **Biais attendu** : durée d'assurance sous-estimée, surtout pour les carrières interrompues ; décote surestimée.
- **Tests** : `legislation/regime_general/tests/test_rg_acquisition.catala_fr` (TestChomageIndemnise).
- **Depuis** : J1, tâche 8.

### EAD-009 — Plafond appliqué au salaire annuel

- **Référence** : CSS, art. R. 351-29 (salaires retenus dans la limite du plafond) ; D. 242-17 (plafond annuel). Les règles de proratisation du plafond par période d'emploi n'ont pas été relues pendant la tâche 8.
- **Traitement** : simplification documentée.
- **Description** : le salaire porté au compte est le minimum du salaire de l'année et du plafond annuel de la sécurité sociale. En droit, le plafond s'apprécie par employeur et par période de paie : une personne employée six mois au-dessus du plafond mensuel voit son salaire écrêté à six plafonds mensuels, non à douze.
- **Justification** : le compte du modèle est annuel et ne connaît ni les employeurs ni les périodes de paie.
- **Biais attendu** : salaire porté au compte surestimé pour les hauts salaires à emploi partiel sur l'année.
- **Tests** : `test_rg_acquisition.catala_fr` (TestAuDessusDuPlafond) ; `tests/legislation/test_regime_general.cpp` (cas type 6).
- **Depuis** : J1, tâche 8.

### EAD-010 — Trimestres de surcote déduits des totaux annuels

- **Référence** : CSS, art. L. 351-1-2 et D. 351-1-4 ; circulaire CNAV n° 2018-04 (période de référence, quatre trimestres par année au plus).
- **Traitement** : simplification documentée.
- **Description** : pour chaque année, le modèle compte les trimestres civils entièrement compris entre l'âge d'ouverture des droits (exclu) et la date d'effet, dans la limite des trimestres cotisés de l'année ; le total est borné par l'excédent de la durée d'assurance sur la durée requise. En droit, seuls comptent les trimestres cotisés au-delà de la durée requise, dans la période de référence qui débute au premier jour du trimestre civil suivant l'âge d'ouverture si la durée est alors réunie, et la date réelle des périodes cotisées dans l'année compte.
- **Justification** : le compte du modèle ne connaît que des totaux annuels.
- **Biais attendu** : surcote surestimée quand la durée requise est atteinte après l'âge d'ouverture (le modèle ne recale pas le début de la période de référence) ; sans biais pour une carrière continue qui a la durée à l'âge d'ouverture.
- **Tests** : `test_rg_liquidation.catala_fr` (TestSurcote) ; `tests/legislation/test_regime_general.cpp` (cas type 4).
- **Depuis** : J1, tâche 8.

### EAD-011 — Générations nées avant 1958

- **Référence** : CSS, art. L. 161-17-2 et L. 161-17-3.
- **Traitement** : simplification documentée (complète EAD-001).
- **Description** : les assurés nés avant le 1er janvier 1958 reçoivent le barème de la génération 1958 (âge d'ouverture 62 ans, 167 trimestres). Le droit prévoit pour eux des durées requises plus courtes et, pour les plus anciennes générations, un âge d'ouverture plus bas ; ces barèmes n'ont pas été relus pendant la tâche 8.
- **Justification** : ces générations sont parties en retraite avant 2020, début de la simulation ; leurs droits ne servent qu'au rejeu (EAD-001).
- **Biais attendu** : sans effet sur les liquidations simulées ; pensions rejouées de ces générations légèrement sous-estimées.
- **Tests** : `test_rg_parametres.catala_fr` (TestBornesGenerations2023).
- **Depuis** : J1, tâche 8.

### EAD-012 — Durée tous régimes égale à la durée au régime général

- **Référence** : CSS, art. L. 351-1 (le taux plein s'apprécie sur la durée d'assurance tous régimes de base) et R. 351-27.
- **Traitement** : simplification documentée.
- **Description** : la durée tous régimes, qui détermine la décote et la surcote, est la durée au régime général. La durée au régime général reste celle de la proratisation.
- **Justification** : au J1, la population ne relève que du régime général (monopensionnés) ; les autres régimes arrivent au jalon J4.
- **Biais attendu** : nul pour les monopensionnés du régime général ; décote surestimée pour les polypensionnés, qui n'existent pas encore.
- **Tests** : cas types de `test_rg_liquidation.catala_fr`.
- **Depuis** : J1, tâche 8.

### EAD-013 — Arrondis non fixés par les textes consultés

- **Référence** : CSS, art. R. 351-29 (salaire annuel moyen) et L. 351-1 (montant) ; circulaires CNAV n° 2017-27 et n° 2026-18.
- **Traitement** : simplification documentée.
- **Description** : aucun article du code de la sécurité sociale consulté ne fixe l'arrondi du montant de la pension (recherche dans la base LEGI, J2, tâche 2). La CNAV arrondit à l'euro les revenus qui entrent dans le salaire annuel moyen (exposé « Revenu annuel moyen », qui cite L. 133-10) : le modèle ne le fait pas. Le modèle calcule en décimal exact jusqu'au montant mensuel, arrondi une seule fois au centime le plus proche (égalité loin de zéro). Le résultat `sam` est le salaire annuel moyen arrondi au centime, pour information. Les autres arrondis intermédiaires de la CNAV n'ont pas été vérifiés.
- **Justification** : un seul arrondi, le moins éloigné du calcul exact. L'arrondi des salaires à l'euro porte sur un salaire annuel : effet d'au plus 2 centimes par mois sur une pension à 50 %.
- **Biais attendu** : quelques centimes par mois et par pension, de signe indéterminé.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 1, 2, 4, 5 : montants calculés à la main avec un arrondi final).
- **Depuis** : J1, tâche 8.

### EAD-014 — Montant maximum de la pension

- **Référence** : arrêté du 9 octobre 1986, art. 2 (LEGIARTI000006784464, en vigueur) : la revalorisation ne peut porter une pension au-delà de 50 % du plafond de l'article L. 241-3 du CSS. Circulaire CNAV n° 2026-01 : 24 030 € par an en 2026. La surcote s'ajoute au maximum (circulaire n° 2018-04).
- **Traitement** : simplification documentée.
- **Description** : la pension (avant surcote) n'est pas limitée au maximum de 50 % du plafond de la sécurité sociale. Le SAM étant écrêté au PASS de chaque année puis revalorisé, il peut dépasser le PASS de l'année de liquidation.
- **Justification** : le texte n'avait pas pu être lu au J1 ; il l'a été à la tâche 2 de J2 ([sources-J2.md](sources-J2.md), § 4). À coder à la tâche 7 de J2, avant la réversion, dont le maximum en dépend.
- **Biais attendu** : pensions surestimées pour les carrières au plafond dont les salaires revalorisés dépassent le PASS courant.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.

### EAD-015 — Barèmes hors des séries publiées : euros de 2020 constants, puis hypothèses macroéconomiques

- **Référence** : CSS, art. L. 241-3 et D. 242-17 (plafond de la sécurité sociale) ; code du travail, art. L. 3231-2 et suivants (SMIC) ; CSS, art. L. 351-11 et L. 161-25 (revalorisation des salaires portés au compte et des pensions sur l'évolution des prix).
- **Traitement** : simplification documentée.
- **Description** : les séries publiées (`legislation/baremes/`) ne couvrent que 2014-2026 pour le PASS et le SMIC, et un seul tableau de coefficients de revalorisation des salaires. Le modèle exprime les salaires (`episodes::Wage`, bilan annuel) en euros de 2020 et construit les barèmes de toutes les autres années à partir de deux indices, égaux à 1 jusqu'en 2020 (`baremes_depuis_hypotheses`, `macro/hypotheses.hpp`) :
  - indice des prix I_p et indice du salaire moyen I_w, tirés des hypothèses macroéconomiques par paliers ;
  - PASS(y) = PASS(2020) × I_w(y) et SMIC(y) = SMIC(2020) × I_w(y), arrondis au centime ;
  - coefficient des salaires de l'année y pour une pension prenant effet l'année E : I_p(E − 1) / I_p(y − 1), arrondi au millième (même convention que le tableau publié, où le coefficient de 2025 pour un effet en 2026 égale la revalorisation des pensions au 1er janvier 2026) ;
  - revalorisation des pensions au 1er janvier t : I_p(t − 1) / I_p(t − 2), au millième ;
  - le salaire du bilan est converti en euros courants de l'année (× I_w) par la couche d'adaptation, avant l'appel au backend.
  Avant 2020, tout est donc en euros de 2020 constants (coefficients égaux à 1) ; le droit prévoit les barèmes historiques de chaque année. Les valeurs publiées de 2021 à 2026 ne servent pas à la simulation : l'indice est la seule source.
  Hypothèses (`params/hypotheses_macro.csv`, une source par ligne) : inflation 2021-2024 calculée sur l'indice INSEE hors tabac (série 001763852), puis scénario de référence du COR (rapport annuel de juin 2026) : 0,9 % en 2025, 1,9 % en 2026, 1,6 % en 2027, 1,75 % à partir de 2028. Croissance réelle du salaire moyen : 0,7 % par an, valeur de long terme du COR (productivité horaire à compter de 2040), appliquée dès 2021 ; la trajectoire de convergence 2026-2039 n'est publiée qu'en graphique. Le salaire moyen suit la productivité horaire (partage de la valeur ajoutée et durée du travail stables, hypothèse du COR).
- **Barèmes de la réversion** (J2, tâche 2 ; code à la tâche 8) : même règle. Le minimum et le plafond de la majoration de 11,1 % (`reversion_minimum.csv`, `reversion_plafond_majoration.csv`) partent de leur valeur de 2020 et suivent les prix (I_p), tronqués au centime comme dans la série publiée. Les plafonds de ressources et le maximum se calculent sur le SMIC et le PASS du modèle, et suivent donc I_w.
- **Justification** : en phase 1, la population est synthétique (SPEC.md § 4.3) et le passé n'est pas calé ; un historique de barèmes sans historique de salaires n'apporterait rien. Le futur suit la convention des projections du COR : pensions indexées sur les prix, salaires sur les prix et la productivité.
- **Biais attendu** : sans objet pour le passé tant que la population est synthétique (à reconstituer au J5). Arrondi des coefficients au millième : écart relatif au plus 5 × 10⁻⁴ par coefficient. Croissance réelle de 0,7 % dès 2021 : salaires réels de 2021-2039 différents de la trajectoire du COR (sens non mesuré, faute de valeurs lisibles) ; écart de pension relative sur les générations parties avant 2040.
- **Tests** : `tests/legislation/test_regime_general.cpp`, « barèmes construits à partir des hypothèses » (valeurs à la main pour quelques années ; croissance nulle = euros constants) et « fichier du scénario de référence du COR » ; `tests/engine/test_bilan.cpp` (conversion par I_w) ; simulation 2020-2070 sous les hypothèses du COR (`tests/engine/test_simulate_full.cpp`).
- **Depuis** : J1, tâche 9.

### EAD-016 — Emploi public validé au régime général

- **Référence** : code des pensions civiles et militaires de retraite ; CSS, art. L. 173-1 et suivants (coordination).
- **Traitement** : simplification documentée.
- **Description** : la couche d'adaptation additionne les salaires de l'emploi privé et de la fonction publique (sédentaire et active) dans le salaire annuel du régime général. En droit, les fonctionnaires relèvent du régime de la fonction publique (traitement indiciaire, six derniers mois, catégorie active).
- **Justification** : le régime de la fonction publique est prévu au J4. D'ici là, cohérent avec EAD-012 (durée tous régimes égale à la durée au régime général).
- **Biais attendu** : pensions des fonctionnaires calculées sur le SAM des 25 meilleures années au lieu du dernier traitement ; âges de départ des catégories actives surestimés.
- **Tests** : `tests/engine/test_bilan.cpp`, « plusieurs épisodes dans l'année » (adaptation).
- **Depuis** : J1, tâche 9.

### EAD-017 — Trimestres de l'année de la date d'effet

- **Référence** : CSS, art. R. 351-1, 1° (LEGIARTI000006749339) : cotisations arrêtées au dernier jour du trimestre civil précédant l'entrée en jouissance ; art. R. 351-29, I, C, 2° (LEGIARTI000053335651) : année d'entrée en jouissance exclue du salaire annuel moyen.
- **Traitement** : simplification documentée.
- **Description** : la ligne de carrière de l'année de la date d'effet (salaire de [1er janvier, date d'effet)) compte pour la durée d'assurance et est exclue du salaire annuel moyen (`rg_liquidation`, filtre « année < année de la date d'effet »). L'exclusion est **conforme au droit** (textes lus à la tâche 2 de J2). L'écart porte sur la durée : le modèle retient les salaires jusqu'à la date d'effet, le droit jusqu'à la fin du trimestre civil précédent.
- **Justification** : texte lu après l'écriture du module. La correction change les dates de départ, donc les sorties : elle n'est pas faite à la tâche 2, qui ne touche pas au calcul.
- **Biais attendu** : durée surestimée d'un trimestre au plus dans la plupart des cas, quand la date d'effet n'est pas le premier jour d'un trimestre civil et que les un ou deux derniers mois de salaire font franchir un seuil de 150 SMIC horaires. Nul pour un effet au 1er janvier, avril, juillet ou octobre.
- **Tests** : cas type « Cas 1 bis » (`legislation/regime_general/tests/test_rg_liquidation.catala_fr`) et `tests/legislation/test_regime_general.cpp`.
- **Depuis** : J1, tâche 9.

### EAD-018 — Revalorisation des pensions : arrondi et plancher

- **Référence** : CSS, art. L. 161-23-1 (LEGIARTI000051289722 : revalorisation au 1er janvier), L. 161-25 (LEGIARTI000031781092 : évolution des prix hors tabac, au moins 1) et R. 161-21 (LEGIARTI000032348340 : coefficient arrondi à la troisième décimale). Textes lus à la tâche 2 de J2 ([sources-J2.md](sources-J2.md), § 4).
- **Traitement** : simplification documentée.
- **Description** : `rg_service` revalorise au 1er janvier t, par le coefficient de l'année, toute pension dont la date d'effet précède cette date, au centime le plus proche. Le coefficient est une donnée (EAD-015). La date, l'arrondi du coefficient au millième et l'absence de prorata pour une pension récente sont conformes aux textes. Deux écarts restent. (1) Aucun texte lu ne fixe l'arrondi du montant ; la CNAV **tronque** au centime les barèmes qu'elle revalorise (22 enchaînements sur 22), et sa pratique sur les pensions elles-mêmes n'est pas vérifiée. (2) Le plancher de 1 du coefficient n'est pas appliqué : une inflation négative ferait baisser les pensions. Le titulaire décédé avant le 1er janvier n'est plus revalorisé (montant figé) ; celui qui décède ce jour-là l'est.
- **Justification** : le service est rangé dans le droit (SPEC.md § 7.1) ; la sous-indexation est un levier de réforme (`ReformeRg::sous_indexation`). L'arrondi au plus proche est gardé tant que la pratique n'est pas établie ; la réversion doit suivre la même règle que le droit propre. Le plancher est sans effet avec les hypothèses actuelles, où les prix ne baissent jamais.
- **Biais attendu** : montant surestimé d'un centime au plus par revalorisation si la CNAV tronque.
- **Tests** : cas types de `legislation/regime_general/tests/test_rg_service.catala_fr` et `tests/legislation/test_regime_general.cpp` ; audit des pensions (`tests/population/test_replay.cpp`).
- **Depuis** : J1, tâche 9.

### EAD-019 — Séparation d'un couple marié : divorce à la même date

- **Référence** : code civil, art. 227 et 260 (dissolution du mariage par le divorce, à la date où la convention ou la décision devient définitive ; articles non relus pour cette tâche). CSS, art. L. 353-3 (LEGIARTI000006742651 : conjoint divorcé assimilé au conjoint survivant, partage selon la durée de chaque mariage) et R. 353-4 (LEGIARTI000006749411 : durée du mariage de date à date).
- **Traitement** : simplification documentée.
- **Description** : le modèle ne connaît que la séparation. Pour un couple marié, elle vaut divorce le jour même : le mariage dure de `unions::MarriageDate` à `unions::End`. En droit, le mariage ne prend fin qu'au divorce définitif, souvent des mois ou des années après la séparation, et des époux séparés de fait peuvent ne jamais divorcer. La séparation de corps n'est pas représentée.
- **Justification** : la population ne suit pas la procédure de divorce. L'ouverture du droit à réversion n'en dépend pas, puisque le conjoint divorcé est assimilé au conjoint survivant.
- **Biais attendu** : durée des mariages rompus sous-estimée, donc part de réversion de l'ex-conjoint sous-estimée en cas de partage, au profit des autres ayants droit. Remariage possible plus tôt qu'en droit : la recherche d'un partenaire peut reprendre dès la séparation (`PartnerMatching`). Sans effet sur les pensions tant que la réversion n'est pas codée (tâches 8 et 9).
- **Tests** : `tests/engine/test_matrimonial.cpp` (dates de fin et de mariage) ; partage à couvrir par les cas types de la tâche 8.
- **Depuis** : J2, tâche 3.

### EAD-020 — Empêchements à mariage : parenté proche seulement

- **Référence** : code civil, art. 147 (pas de second mariage avant la dissolution du premier), 161 (ligne directe, alliés compris), 162 (frères et sœurs) et 163 (oncle ou tante et nièce ou neveu). Articles non relus pour cette tâche.
- **Traitement** : simplification documentée.
- **Description** : l'appariement (`engine/matching.hpp`) exclut les mineurs, les personnes déjà en union, parent et enfant, et les personnes qui ont un parent commun. Ne sont pas vérifiés : oncle ou tante et nièce ou neveu ; les alliés en ligne directe (l'enfant d'un ancien conjoint) ; les grands-parents, que seule la fenêtre d'écart d'âge (15 ans par défaut) écarte. Une fratrie dont aucun parent commun n'est dans la population n'est pas détectée. À l'inverse, deux anciens partenaires ne peuvent plus se remettre ensemble, ce que le droit permet. Les interdits s'appliquent à toute union, mariée ou non, alors que les empêchements du droit ne visent que le mariage.
- **Justification** : dans une population de la taille simulée, deux personnes prises au hasard dans la même tranche d'âge sont très rarement parentes. Une union naît non mariée ; la filtrer dès sa formation évite un second contrôle au mariage.
- **Biais attendu** : négligeable sur le nombre de mariages. L'interdit entre anciens partenaires supprime les remariages entre ex-époux, donc le cumul de leurs durées de mariage pour la réversion.
- **Tests** : `tests/engine/test_matching.cpp` (parenté, anciens partenaires, écart d'âge).
- **Depuis** : J2, tâche 4.

### EAD-030 — Enfants élevés après une séparation ou un décès

- **Référence** : CSS, art. L. 351-4, II, VI et VII ([sources-J2.md](sources-J2.md), § 2 : résidence avec l'enfant, parent ayant élevé seul l'enfant, survivant qui l'a élevé) ; art. R. 351-30 (enfant élevé neuf ans avant ses 16 ans).
- **Traitement** : imputation stochastique.
- **Description** : un enfant est « élevé » par ses parents tant qu'ils vivent ensemble. À la séparation, un parent garde les enfants communs ; pour chaque enfant mineur, l'autre parent l'élève aussi avec la probabilité `p_raised_by_ex` (0,5), tirée une fois pour toutes. Un mineur dont le parent gardien meurt rejoint l'autre parent vivant, qui est réputé l'élever. Le droit compte des années de résidence ou d'éducation effective ; le modèle garde un oui ou un non, sans durée. À partir des 55 ans d'un parent (`min_liquidation_age`), une séparation ou un décès ne change plus l'éducation qu'il donne : elle entre dans le calcul de sa pension, qui ne doit pas dépendre d'un événement postérieur. Pas de résidence alternée, ni de garde changée après coup. Un beau-parent n'est jamais réputé élever l'enfant de son conjoint. Un mineur sans parent vivant reste dans son ménage, seul parfois : ni tuteur, ni placement.
- **Justification** : la colonne `filiations::Upbringing` suffit aux règles prévues en J2 ; aucune donnée de phase 1 ne porte de durée de résidence.
- **Source** : aucune ; paramètres arbitraires de phase 1 (`engine.households`), à caler en J5.
- **Biais attendu** : sens indéterminé sur les trimestres d'éducation d'un parent séparé. La majoration de 10 % n'en dépend pas pour ses propres enfants.
- **Tests** : `tests/engine/test_households.cpp` (séparation, orphelins, éducation figée à 55 ans, ordre des dates).
- **Depuis** : J2, tâche 5.
