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

### EAD-004 — Droits pour enfants non repris

- **Référence** : CSS, art. L. 351-12 (majoration de 10 % pour trois enfants) et L. 351-1-2-1 (surcote parentale), textes lus ([sources-J2.md](sources-J2.md), § 2) ; L. 351-4, III (adoption), L. 351-4-1 (enfant handicapé) et L. 351-5 (congé parental), non relus.
- **Traitement** : simplification documentée.
- **Description** : les trimestres de maternité et d'éducation (L. 351-4, I et II) et le salaire annuel moyen sur 24 ou 23 ans (R. 173-3-2) sont calculés depuis la tâche 6 de J2, avec les simplifications d'EAD-021. Restent absents :
  - la majoration de pension de 10 % à partir de trois enfants, et la surcote parentale : tâche 7 de J2 ;
  - les trimestres d'adoption, ceux pour enfant handicapé et ceux du congé parental.
- **Justification** : la tâche 7 traite les deux premiers. Pour les autres, la population ne connaît ni l'adoption, ni le handicap, ni le congé parental.
- **Biais attendu** : pensions sous-estimées, de 10 % pour les parents de trois enfants ou plus jusqu'à la tâche 7. Durée d'assurance un peu sous-estimée pour les parents d'un enfant handicapé et après un congé parental.
- **Tests** : aucun pour les dispositifs absents. Trimestres pour enfants : voir EAD-021.
- **Depuis** : J1, tâche 8 ; réécrite à la tâche 6 de J2.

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

### EAD-014 — Maximum de la pension : pas de comparaison aux revalorisations

- **Référence** : arrêté du 9 octobre 1986, art. 2 (LEGIARTI000006784464, en vigueur) : la revalorisation ne peut porter une pension au-delà de 50 % du plafond de l'article L. 241-3 du CSS. Circulaires CNAV n° 2026-01 (24 030 € par an en 2026) et n° 2018-04, § 3.6 (la surcote s'ajoute au maximum).
- **Traitement** : simplification documentée.
- **Description** : à la liquidation, la pension avant surcote est ramenée à 50 % du plafond de l'année de la date d'effet, comme le veut le droit (J2, tâche 7 ; auparavant, aucun maximum). Reste un écart : la comparaison n'est pas refaite à chaque revalorisation. Le maximum n'est pas proratisé selon la durée d'assurance ; aucun texte lu ne le prévoit.
- **Justification** : après la liquidation, la pension suit les prix, et le plafond les salaires, qui augmentent plus vite. Avec les barèmes du modèle (EAD-015), le maximum n'est d'ailleurs jamais dépassé : une carrière entière au plafond, liquidée au taux de 50 %, donne exactement le maximum pour un effet avant 2021 (euros constants), et de 91 % à 98 % du maximum ensuite, sur 25 comme sur 23 années.
- **Biais attendu** : nul sous les hypothèses du COR. Le maximum ne joue que sous d'autres hypothèses (salaires moins dynamiques que les prix) ou sous une réforme du taux plein ou du nombre d'années ; la pension peut alors le dépasser après une revalorisation.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 14, exemple de la circulaire n° 2018-04) et `tests/legislation/test_regime_general.cpp`.
- **Depuis** : J1, tâche 8 ; réduit à la revalorisation à la tâche 7 de J2.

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
- **Biais attendu** : durée des mariages rompus sous-estimée, donc part de réversion de l'ex-conjoint sous-estimée en cas de partage, au profit des autres ayants droit. Remariage possible plus tôt qu'en droit (à partir de la tâche 4 de J2). Sans effet sur les pensions tant que la réversion n'est pas codée (tâches 8 et 9).
- **Tests** : `tests/engine/test_matrimonial.cpp` (dates de fin et de mariage) ; partage à couvrir par les cas types de la tâche 8.
- **Depuis** : J2, tâche 3.

### EAD-021 — Trimestres pour enfants : attribution entre les parents et conditions

- **Référence** : CSS, art. L. 351-4 (LEGIARTI000053280393, pensions à compter du 1er septembre 2026) ; loi n° 2009-1646 du 24 décembre 2009, art. 65, IX (LEGIARTI000021530945, enfants nés avant 2010).
- **Traitement** : simplification documentée.
- **Description** : `Rg_enfants` donne par enfant 4 trimestres de maternité à la mère et 4 trimestres d'éducation. Écarts :
  1. **Choix des parents** : aucun couple ne choisit, tout va donc à la mère. En droit, pour un enfant né à compter de 2010, les parents peuvent donner au père jusqu'à 2 des 4 trimestres d'éducation.
  2. **Résidence** : le droit donne un trimestre par année de résidence avec l'enfant pendant ses quatre premières années. Le modèle ne connaît que `filiations::Upbringing`, « élevé » ou « non élevé », pour toute l'enfance : 4 trimestres ou aucun. Un enfant de moins de quatre ans à la date d'effet compte en entier.
  3. **Mère qui n'a pas élevé l'enfant** : ses trimestres d'éducation sont perdus. En droit, ils peuvent aller au père.
  4. **Père ayant élevé seul l'enfant**, sans décès de la mère, ou père seul parent inscrit : aucun trimestre. Avant 2010, le droit exigeait une preuve dans un délai aujourd'hui expiré ; les pères qui l'ont apportée ne sont pas représentés.
  5. **Deux ans d'assurance** (L. 351-4, VII) : condition non vérifiée.
  6. **Décès d'un parent avant la majorité de l'enfant** : les trimestres d'éducation vont au père survivant qui a élevé l'enfant (enfants nés à compter de 2010), même si la mère, déjà retraitée, en avait bénéficié.
  7. **Parents de même sexe** : 2 trimestres d'éducation chacun, quelle que soit l'année de naissance de l'enfant. Entre deux femmes, la population ne dit pas qui a accouché : c'est la première inscrite dans `Filiations` (`FamillesRg::entree`). Un décès ne change rien au partage.
  8. **Pensions antérieures au 1er septembre 2026** : même règle, sans relecture des versions précédentes de l'article (EAD-001).
- **Justification** : la population ne connaît ni les choix des parents, ni la résidence année par année. La condition de deux ans ne touche que des carrières de moins de 8 trimestres, dont la pension est très faible.
- **Biais attendu** : trimestres des mères surestimés et ceux des pères sous-estimés, pour les enfants nés à compter de 2010. Total du couple sous-estimé quand la mère n'a pas élevé l'enfant (4 trimestres).
- **Tests** : `legislation/regime_general/tests/test_rg_enfants.catala_fr` ; `tests/legislation/test_regime_general.cpp` (cas types) ; `tests/legislation/test_enfants_rg.cpp` (liens de parenté, départs, audit).
- **Depuis** : J2, tâche 6.
