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
- **Description** : les textes consultés ne fixent d'arrondi ni pour les salaires revalorisés, ni pour le salaire annuel moyen, ni pour le montant de la pension. Le modèle calcule en décimal exact jusqu'au montant mensuel, arrondi une seule fois au centime le plus proche (égalité loin de zéro). Le résultat `sam` est le salaire annuel moyen arrondi au centime, pour information. La pratique de la CNAV (arrondi intermédiaire éventuel) n'a pas été vérifiée.
- **Justification** : aucun arrondi n'est inventé ; un seul arrondi minimise l'écart possible à la pratique.
- **Biais attendu** : au plus quelques centimes par mois et par pension, de signe indéterminé.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 1, 2, 4, 5 : montants calculés à la main avec un arrondi final).
- **Depuis** : J1, tâche 8.

### EAD-014 — Montant maximum de la pension

- **Référence** : arrêté du 9 octobre 1986, cité par la circulaire CNAV n° 2026-01 (pension personnelle maximale de 24 030 € par an en 2026, soit 50 % du PASS).
- **Traitement** : simplification documentée.
- **Description** : la pension (avant surcote) n'est pas limitée au maximum de 50 % du plafond de la sécurité sociale. Le SAM étant écrêté au PASS de chaque année puis revalorisé, il peut dépasser le PASS de l'année de liquidation.
- **Justification** : le fondement réglementaire exact du plafonnement n'a pas pu être relu sur Légifrance pendant la tâche 8 ; il n'est pas codé sans texte.
- **Biais attendu** : pensions surestimées pour les carrières au plafond dont les salaires revalorisés dépassent le PASS courant.
- **Tests** : aucun (dispositif absent).
- **Depuis** : J1, tâche 8.
