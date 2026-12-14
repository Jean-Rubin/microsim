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

### EAD-017 — Salaires de l'année de la date d'effet

- **Référence** : CSS, art. R. 351-29 (salaire annuel moyen) ; circulaire CNAV en vigueur sur les coefficients de revalorisation.
- **Traitement** : simplification documentée.
- **Description** : la ligne de carrière de l'année de la date d'effet (salaire de [1er janvier, date d'effet)) compte pour la durée d'assurance, mais est exclue du salaire annuel moyen (`rg_liquidation`, filtre « année < année de la date d'effet ») ; aucun coefficient de revalorisation n'existe pour elle. La règle exacte de prise en compte de ces salaires n'a pas été relue.
- **Justification** : les tableaux de coefficients ne couvrent que les années antérieures à celle de l'effet ; sans texte relu, la règle la plus prudente est retenue, sans rien deviner.
- **Biais attendu** : SAM légèrement sous-estimé quand l'année du départ serait parmi les meilleures (rare : année incomplète).
- **Tests** : cas type « Cas 1 bis » (`legislation/regime_general/tests/test_rg_liquidation.catala_fr`) et `tests/legislation/test_regime_general.cpp`.
- **Depuis** : J1, tâche 9.

### EAD-018 — Revalorisation des pensions : textes non relus

- **Référence** : CSS, art. L. 161-23-1 (revalorisation au 1er janvier) et L. 161-25 (coefficient égal à l'évolution des prix).
- **Traitement** : simplification documentée.
- **Description** : `rg_service` revalorise au 1er janvier t, par le coefficient de l'année, toute pension dont la date d'effet précède cette date, au centime le plus proche. Le coefficient est une donnée (EAD-015). Le texte des articles, la règle de la première revalorisation (pension liquidée dans l'année écoulée) et la règle d'arrondi n'ont pas été relus. Le titulaire décédé avant le 1er janvier n'est plus revalorisé (montant figé) ; celui qui décède ce jour-là l'est.
- **Justification** : le service est rangé dans le droit (SPEC.md § 7.1) ; la sous-indexation est un levier de réforme (`ReformeRg::sous_indexation`). Les textes seront relus avant J2 (réversion).
- **Biais attendu** : écart d'au plus un centime par revalorisation ; première revalorisation peut-être trop forte si le droit la proratise.
- **Tests** : cas types de `legislation/regime_general/tests/test_rg_service.catala_fr` et `tests/legislation/test_regime_general.cpp` ; audit des pensions (`tests/population/test_replay.cpp`).
- **Depuis** : J1, tâche 9.
