# Registre des écarts au droit

Toute différence entre le modèle et la législation est inscrite ici (SPEC.md § 6.1), dans le même commit que le code qui l'introduit.

Une mesure « à 10⁵ personnes » décrit la population de la tâche qui l'a faite. La tâche 7 de J5 a changé les carrières, les salaires, l'emploi public et les départs d'avant 2020 : les mesures d'EAD-036, 046, 050, 057, 071, 072, 073, 079, 080 et 081 sont postérieures ; **les autres décrivent l'ancienne population**, et ne valent que comme ordres de grandeur. La tâche 8 a refait la population de départ, les couples et les décès : EAD-035, 082 à 086 sont postérieures ; les mesures de la tâche 7 sont à leur tour des ordres de grandeur. La tâche 10 ajoute l'immigration : sauf dans EAD-087 et la condition de dix ans d'EAD-035, les mesures d'après 2020 sont faites sans elle.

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

Un écart levé est retiré. Son numéro n'est pas réutilisé :

- **EAD-017** (trimestres de l'année de la date d'effet), levée à la tâche 7 de J2 : le compte est arrêté au trimestre civil qui précède la date d'effet, comme le prévoit R. 351-1.
- **EAD-003** (minimum contributif absent), levée à la tâche 7 de J3 : le complément est calculé à la liquidation (`Rg_minimum`). Ce qui reste simplifié est dans EAD-033.
- **EAD-012** (durée tous régimes égale à la durée au régime général), levée à la tâche 6 de J4 : la durée tous régimes compte les services publics. Ce qui reste simplifié entre les deux régimes est dans EAD-040.
- **EAD-005** (retraite anticipée pour carrière longue absente), levée à la tâche 3 de J4 bis : les deux régimes appliquent la règle (`DepartAnticipe`), et les modules de départ la lisent. Ce qui reste simplifié est dans EAD-055 à EAD-057.
- **EAD-011** (générations anciennes ramenées au barème de 1958 ou de 1961), levée au régime général à la tâche 3 de J5, puis à la fonction publique à la tâche 4 : `fp_ages_durees.csv` porte toutes les générations, avant 2004, de 2004 à 2022 et depuis 2023. Ce qui reste simplifié est dans EAD-075.

## Entrées

### EAD-001 — Rétroactivité des règles simplifiées (population de phase 1)

- **Référence** : ensemble de la législation du champ.
- **Traitement** : simplification documentée.
- **Description** : pour rejouer les droits acquis avant 2020, le modèle applique à toutes les années passées la version simplifiée des règles en vigueur, au lieu de l'historique complet des règles. Les barèmes, eux, sont ceux de chaque année depuis la tâche 2 de J5 (EAD-015). **Levé pour les pensions de droit propre des régimes de base** aux tâches 3 et 4 de J5 : une pension du régime général prenant effet depuis avril 1983 reçoit les règles de sa date d'effet (restent EAD-067 à EAD-074), de même une pension de la fonction publique (restent EAD-075 à EAD-078) ; la RAFP a les valeurs publiées de chaque année depuis 2005. Le régime Agirc-Arrco reçoit à la tâche 5 les points de l'Arrco et de l'Agirc, leur conversion, leurs valeurs et les règles des pensions prises avant 2019 (restent EAD-031, EAD-032 et EAD-080). Restent les réversions (EAD-028, EAD-034).
- **Justification** : en phase 1, la population est purement synthétique et ne vise aucun réalisme statistique (SPEC.md § 4.3). L'historique législatif sera reconstitué au fil des jalons.
- **Biais attendu** (mesures antérieures à la tâche 6 de J5) : au régime général, l'historique des règles ajoute 9,6 % à la masse de 2020, 6,2 % à celle de 2026, et 1,3 % au cumul de 2020 à 2070 (10⁵ personnes). À la fonction publique, il change de -0,2 % (SRE) et -0,9 % (CNRACL) la masse de 2020, de 2,3 et 2,1 % celle de 2026, et de 0,5 et 0,4 % le cumul : un quart des pensions publiques de 2020 disparaît, faute de quinze ans de services, et les autres sont plus élevées. À l'Agirc-Arrco, il change de -0,3 % la masse de 2020, de +2,6 % celle de 2026 et de +2,6 % le cumul : l'ancien calcul donnait à toutes les années les taux de 2019, proches des taux moyens d'avant (EAD-080).
- **Tests** : invariant « droits = acquisition(épisodes) » ; cas types par période (`test_rg_historique.catala_fr`, `test_fp_historique.catala_fr`, `test_aa_avant_2019.catala_fr`).
- **Depuis** : J1, tâche 9 ; réduit aux tâches 3, 4 et 5 de J5.

### EAD-002 — Durée d'indemnisation du chômage

- **Référence** : code du travail, art. L. 5422-1 et suivants ; règlement d'assurance chômage (durée d'indemnisation selon l'âge et la durée d'affiliation).
- **Traitement** : simplification documentée.
- **Description** : le modèle ne calcule pas de droits à l'allocation d'aide au retour à l'emploi. Le passage du chômage indemnisé au chômage non indemnisé est un risque qui dépend de l'ancienneté dans l'épisode : par défaut, ce risque est multiplié par 20 au-delà de 730 jours (`LabourParams::duration_threshold`, `after_threshold`). En droit, la fin d'indemnisation est une date certaine, qui dépend de l'âge, de la durée d'affiliation et des règles en vigueur à la date d'ouverture des droits.
- **Justification** : l'assurance chômage est hors du champ législatif du modèle (SPEC.md § 1.3). Seule compte, pour la retraite, la qualification des périodes (assimilées si indemnisées).
- **Biais attendu** : la durée des périodes de chômage indemnisé, donc des trimestres assimilés (tâche 9), est dispersée autour d'une moyenne arbitraire en phase 1. Sens du biais indéterminé avant calage (J5).
- **Tests** : `tests/engine/test_transitions.cpp`, « risque par morceaux, survie simulée = survie analytique aux coupures » (seuil d'ancienneté).
- **Depuis** : J1, tâche 6.

### EAD-004 — Droits pour enfants non repris

- **Référence** : CSS, art. L. 351-4, III (adoption), L. 351-4-1 (enfant handicapé) et L. 351-5 (congé parental), non relus.
- **Traitement** : simplification documentée.
- **Description** : les trimestres d'adoption, ceux pour enfant handicapé et ceux du congé parental sont absents. Les autres droits pour enfants sont calculés depuis J2, avec leurs propres écarts : trimestres de maternité et d'éducation, salaire annuel moyen sur 24 ou 23 ans (EAD-021), surcote parentale (EAD-010), majoration de 10 % (EAD-022 et EAD-023).
- **Justification** : la population ne connaît ni l'adoption, ni le handicap, ni le congé parental.
- **Biais attendu** : durée d'assurance un peu sous-estimée pour les parents d'un enfant handicapé et après un congé parental.
- **Tests** : aucun (dispositifs absents).
- **Depuis** : J1, tâche 8 ; réécrite aux tâches 6 et 7 de J2.

### EAD-006 — Handicap, inaptitude, invalidité

- **Référence** : CSS, art. L. 351-8 (taux plein par catégorie), L. 351-1-5 et D. 351-1-14 (62 ans), L. 341-15 et L. 341-16 (remplacement de la pension d'invalidité), L. 351-1-3 (retraite anticipée des travailleurs handicapés), L. 351-1-4 (incapacité permanente) ; CPCMR, art. L. 4, 2° et L. 29 (agents radiés pour invalidité).
- **Traitement** : inaptitude au travail et suites d'une pension d'invalidité appliquées au régime général depuis la tâche 13 ter de J5 (`Rg_inaptitude`) ; le reste absent.
- **Description** : un inapte ou un ex-invalide (EAD-092) a le taux plein sans la durée requise, dès l'âge légal pour un effet jusqu'au 31 août 2023, dès 62 ans ensuite si cet âge vient avant. Restent absents :
  - **handicap** : retraite anticipée, et liquidation d'office des allocataires de l'AAH (L. 351-7-1 A) ;
  - **incapacité permanente**, anciens combattants, et autres catégories de L. 351-8 ;
  - **fonction publique** : ni retraite pour invalidité, ni taux plein d'office. La pension publique d'un inapte garde son âge et sa décote ordinaires, même quand le régime général lui donne le taux plein ;
  - **pension d'invalidité** : son montant n'est pas calculé, ni compté dans les ressources de l'ASPA ou de la réversion ;
  - **constat médical** : l'inaptitude est supposée reconnue dès que l'état a commencé. Quelqu'un qui part à l'âge légal ou après n'a rien à demander.
- **Justification** : les sources donnent l'effectif des inaptes et des ex-invalides du régime général ; pas celui des agents publics par âge.
- **Biais attendu** : décote publique surestimée pour les polypensionnés inaptes, départs publics trop tardifs. Handicap et incapacité permanente : quelques milliers de départs par an, avant l'âge légal, qui manquent.
- **Tests** : `legislation/regime_general/tests/test_rg_inaptitude.catala_fr` ; `test_rg_liquidation.catala_fr` (cas 15) ; `tests/legislation/test_regime_general.cpp`, `test_native_backend.cpp` (différentiel et grille autour de 62 ans), `test_ouverture.cpp`.
- **Depuis** : J1, tâche 8 ; réécrite à la tâche 13 ter de J5.

### EAD-007 — Cumul emploi-retraite, retraite progressive

- **Référence** : CSS, art. L. 161-22 (cumul), L. 161-22-1-5 (retraite progressive, L. 351-15 jusqu'en 2023).
- **Traitement** : simplification documentée.
- **Description** : la première liquidation complète est unique et définitive. Une retraite progressive peut la précéder depuis les tâches 8 et 9 de J4 bis : fraction de pensions provisoires, à côté d'un emploi à temps partiel (EAD-064 et EAD-065). Depuis la tâche 4 de J4 bis, le modèle admet un emploi privé après le départ (`persons::DateDepart`), et depuis la tâche 5 `Transitions` en tire (EAD-058). Un tel emploi ne donne rien à la première retraite : ni trimestre, ni report au compte, ni point, ni service (L. 161-22-1). En cumul intégral, il ouvre depuis la tâche 7 des droits à part et une seconde pension (EAD-062 et EAD-063). Depuis la tâche 6, la pension est réduite ou suspendue selon le droit (EAD-059 à EAD-061) ; la table `ReductionsCumul` porte ce qui n'est pas versé, et `Pensions` garde le montant dû. Avant l'effet au régime général d'un polypensionné, voir EAD-039.
- **Justification** : les règles sont appliquées depuis J4 bis (question Q5 de SPEC.md) ; restent les écarts nommés ci-dessus. Ne pas revenir sur la première pension est le droit (L. 161-22-1).
- **Biais attendu** : retraite progressive, voir EAD-065. Les sommes de pensions par régime restent des montants dus, donc surestiment le service, de 0,4 % à 10⁵ personnes de 2020 à 2070 (réductions et suspensions : 147 M€ avec `TauxPlein`, 153 M€ avec `HasardCale`, en euros courants). Depuis la tâche 10, `aggregates` donne aussi les montants dus et servis de l'année, tous régimes (`pension_due_sum`, `pension_servie_sum`), et ce qui les sépare. Dans `paired/`, les cumuls par régime sont dus ; les retenues ont leurs colonnes, et `total_servi_cumul` est ce qui est versé.
- **Tests** : `tests/engine/test_apres_depart.cpp` (emplois de retraités greffés sur la population de test : droits, pensions et réversions inchangés, invariants et audit) ; `tests/engine/test_cumul_emploi.cpp` (emplois tirés par le modèle) ; `tests/legislation/test_cumul_simulation.cpp` (réductions en simulation) ; `tests/legislation/test_nouvelle_pension_simulation.cpp` (seconde pension) ; `tests/legislation/test_progressive_simulation.cpp` (retraite progressive) ; `tests/output/test_agregats_cumul.cpp` (effectifs, montants dus et servis).
- **Depuis** : J1, tâche 8 ; revu aux tâches 4 à 12 de J4 bis.

### EAD-008 — Périodes assimilées autres que le chômage indemnisé

- **Référence** : CSS, art. L. 351-3 et R. 351-12 (maladie, maternité, invalidité, accident du travail, service national, chômage non indemnisé…).
- **Traitement** : simplification documentée.
- **Description** : seules les périodes d'emploi salarié (trimestres cotisés), d'affiliation comme parent au foyer (EAD-088), de chômage indemnisé (50 jours par trimestre, R. 351-12) et de pension d'invalidité (R. 351-12, 3° ; J5, tâche 13 ter) valident des trimestres au régime général. Pour une carrière longue, deux trimestres d'invalidité sont réputés cotisés, à part des quatre du chômage (D. 351-1-2, 5°) : ici, les deux périodes partagent la limite de quatre, ce qui peut en donner deux de trop ou deux de moins à un ex-invalide. L'Agirc-Arrco accorde aussi des points aux invalides : le modèle n'en donne pas. Les autres périodes manquent donc aussi aux trimestres réputés cotisés des carrières longues : service national, maladie et maternité, aidants (D. 351-1-2 ; circulaire CNAV n° 2026-29, § 1.2.3).
- **Justification** : la population ne distingue pas encore ces périodes (états d'épisode de la tâche 5).
- **Biais attendu** : durée d'assurance sous-estimée, surtout pour les carrières interrompues ; décote surestimée ; départs pour carrière longue trop rares ou trop tardifs.
- **Tests** : `legislation/regime_general/tests/test_rg_acquisition.catala_fr` (TestChomageIndemnise).
- **Depuis** : J1, tâche 8 ; parents au foyer retirés de cet écart à la tâche 10 bis de J5.

### EAD-009 — Plafond appliqué au salaire annuel

- **Référence** : CSS, art. R. 351-29 (salaires retenus dans la limite du plafond) ; D. 242-17 (plafond annuel). Proratisation du plafond selon les jours d'emploi : R. 242-2 (LEGIARTI000039222466), lu au J3, tâche 5.
- **Traitement** : simplification documentée.
- **Description** : le salaire porté au compte est le minimum du salaire de l'année et du plafond annuel de la sécurité sociale. En droit, le plafond s'apprécie par employeur et par période de paie : une personne employée six mois au-dessus du plafond mensuel voit son salaire écrêté à six plafonds mensuels, non à douze. L'Agirc-Arrco du modèle réduit déjà le plafond selon les jours d'emploi (EAD-031) ; le régime général garde le plafond entier. Une même année incomplète peut donc donner un salaire porté au compte supérieur à l'assiette de la tranche 1.
- **Justification** : le compte du modèle est annuel et ne connaît ni les employeurs ni les périodes de paie.
- **Biais attendu** : salaire porté au compte surestimé pour les hauts salaires à emploi partiel sur l'année.
- **Tests** : `test_rg_acquisition.catala_fr` (TestAuDessusDuPlafond) ; `tests/legislation/test_regime_general.cpp` (cas type 6).
- **Depuis** : J1, tâche 8.

### EAD-010 — Trimestres de surcote déduits des totaux annuels

- **Référence** : CSS, art. L. 351-1-2, L. 351-1-2-1 (surcote parentale, LEGIARTI000051289776) et D. 351-1-4 ; circulaire CNAV n° 2018-04 (période de référence, quatre trimestres par année au plus).
- **Traitement** : simplification documentée.
- **Description** : pour chaque année, le modèle compte les trimestres civils entièrement compris entre l'âge à partir duquel la surcote court (exclu) et la date d'effet, dans la limite des trimestres cotisés de l'année ; le total est borné par l'excédent de la durée d'assurance sur la durée requise. En droit, seuls comptent les trimestres cotisés au-delà de la durée requise, dans la période de référence qui débute au premier jour du trimestre civil suivant l'âge d'ouverture si la durée est alors réunie, et la date réelle des périodes cotisées dans l'année compte. Les trimestres cotisés dans un autre régime de base comptent comme ceux du régime général, dans la limite de quatre par an ([sources-J4.md](sources-J4.md), § 5). Les trimestres d'avant 2009 ont leur propre barème, selon l'âge et le rang (J5, tâche 3) : quand l'excédent de durée en limite le nombre, le modèle retient les derniers accomplis. La **surcote parentale** suit le même calcul : cet âge est l'âge d'ouverture, ou un an plus tôt pour qui a au moins un trimestre pour enfant et un âge d'ouverture d'au moins 63 ans.
- **Fonction publique** (J4, tâche 6) : même décompte pour la surcote de L. 14, III et IV du CPCMR et de l'article 20, IV et V du décret CNRACL, qui comptent les « trimestres entiers cotisés » au-delà de l'âge et de la durée requise. L'âge d'un actif est l'âge anticipé augmenté de cinq ans. Pensions prenant effet de 2004 à mars 2009 (J5, tâche 4) : le texte comptait des « trimestres de services » et arrondissait leur nombre « à l'entier supérieur » ; le modèle compte des trimestres civils entiers, comme ensuite, donc un de moins au plus, soit 0,75 % de la pension. Dans une surcote qui mêle les deux taux, il retient d'abord les trimestres accomplis depuis 2009.
- **Justification** : le compte du modèle ne connaît que des totaux annuels.
- **Biais attendu** : surcote surestimée quand la durée requise est atteinte après l'âge d'ouverture (le modèle ne recale pas le début de la période de référence), y compris pendant l'année de la surcote parentale ; sans biais pour une carrière continue qui a la durée à l'âge d'ouverture. Rare avec `TauxPlein`, où l'on part dès que la durée est atteinte ; plus fréquent avec `HasardCale` (J3, tâche 4), où l'on peut continuer après : un cinquième environ des pensions liquidées depuis 2020 ont alors une surcote, au régime général comme dans la fonction publique (10⁵ personnes, J4, tâche 12). Le même module lit la surcote pour fixer le risque de partir : une surcote ouverte trop tôt change donc aussi la date de départ.
- **Tests** : `test_rg_liquidation.catala_fr` (TestSurcote, TestSurcoteParentale) ; `tests/legislation/test_regime_general.cpp` (cas types 4 et 15) ; `test_fp_liquidation.catala_fr` (cas 4 et 5), `test_fp_historique.catala_fr` (cas 3) et `tests/legislation/test_liquidation_fp.cpp`.
- **Depuis** : J1, tâche 8.

### EAD-013 — Arrondis non fixés par les textes consultés

- **Référence** : CSS, art. R. 351-29 (salaire annuel moyen) et L. 351-1 (montant) ; circulaires CNAV n° 2017-27 et n° 2026-18.
- **Traitement** : simplification documentée.
- **Description** : aucun article du code de la sécurité sociale consulté ne fixe l'arrondi du montant de la pension (recherche dans la base LEGI, J2, tâche 2). La CNAV arrondit à l'euro les revenus qui entrent dans le salaire annuel moyen (exposé « Revenu annuel moyen », qui cite L. 133-10) : le modèle ne le fait pas. Le modèle calcule en décimal exact jusqu'au montant mensuel, arrondi une seule fois au centime le plus proche (égalité loin de zéro). Le résultat `sam` est le salaire annuel moyen arrondi au centime, pour information. Les autres arrondis intermédiaires de la CNAV n'ont pas été vérifiés. Les montants gardés pour la réversion (pension de base, surcote, pension au taux plein) sont arrondis à part, à la liquidation puis à chaque revalorisation : leur somme s'écarte de la pension servie d'un centime au départ, de quelques centimes après des décennies.
  La pension publique suit la même règle : aucun article lu du code des pensions ne fixe l'arrondi du montant. Une retraite progressive (J4 bis) est arrondie deux fois : le montant entier, conservé pour le plancher de la pension complète, puis sa fraction ([sources-J4bis.md](sources-J4bis.md), § 6 r).
- **Justification** : un seul arrondi, le moins éloigné du calcul exact. L'arrondi des salaires à l'euro porte sur un salaire annuel : effet d'au plus 2 centimes par mois sur une pension à 50 %.
- **Biais attendu** : quelques centimes par mois et par pension, de signe indéterminé.
- **Réversion** (J2, tâche 8) : calcul exact jusqu'au montant après ressources et maximum, arrondi une fois ; les deux majorations se calculent sur ce montant arrondi, et le total est leur somme. Le plafond de ressources mensuel n'est pas arrondi : l'exemple de la circulaire n° 2005-17, § 31, le tronque et trouve 169,06 € au lieu de 169,07 €.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 1, 2, 4, 5 : montants calculés à la main avec un arrondi final) ; `test_rg_reversion.catala_fr` (cas 4).
- **Depuis** : J1, tâche 8.

### EAD-014 — Maximum de la pension : pas de comparaison aux revalorisations

- **Référence** : arrêté du 9 octobre 1986, art. 2 (LEGIARTI000006784464, en vigueur) : la revalorisation ne peut porter une pension au-delà de 50 % du plafond de l'article L. 241-3 du CSS. Circulaires CNAV n° 2026-01 (24 030 € par an en 2026) et n° 2018-04, § 3.6 (la surcote s'ajoute au maximum).
- **Traitement** : simplification documentée.
- **Description** : à la liquidation, la pension avant surcote est ramenée à 50 % du plafond de l'année de la date d'effet, comme le veut le droit (J2, tâche 7 ; auparavant, aucun maximum). Reste un écart : la comparaison n'est pas refaite à chaque revalorisation. Le maximum n'est pas proratisé selon la durée d'assurance ; aucun texte lu ne le prévoit.
- **Justification** : après la liquidation, la pension suit les prix, et le plafond les salaires, qui augmentent plus vite. Avec les barèmes du modèle (EAD-015), le maximum n'est d'ailleurs jamais dépassé : une carrière entière au plafond, liquidée au taux de 50 %, donne de 91 % à 98 % du maximum après 2026, sur 25 comme sur 23 années.
- **Biais attendu** : nul sous les hypothèses du COR. Le maximum ne joue que sous d'autres hypothèses (salaires moins dynamiques que les prix) ou sous une réforme du taux plein ou du nombre d'années ; la pension peut alors le dépasser après une revalorisation.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 14, exemple de la circulaire n° 2018-04) et `tests/legislation/test_regime_general.cpp`.
- **Depuis** : J1, tâche 8 ; réduit à la revalorisation à la tâche 7 de J2.

### EAD-015 — Barèmes hors des séries publiées : projections, et rétroprojections avant leur première valeur

- **Référence** : CSS, art. L. 241-3 et D. 242-17 (plafond de la sécurité sociale) ; code du travail, art. L. 3231-2 et suivants (SMIC) ; CSS, art. L. 351-11 et L. 161-25 (revalorisation des salaires portés au compte et des pensions).
- **Traitement** : simplification documentée, réduite au J5 (tâche 2) : les barèmes publiés servent jusqu'en 2026 ; auparavant, tout était en euros de 2020 constants avant 2020, puis indexé.
- **Description** : la simulation lit les valeurs publiées (`legislation/baremes/`) à leurs dates, en euros courants. Avant la première et après la dernière, elles suivent les prix (I_p) ou le salaire moyen (I_w) (`baremes_depuis_hypotheses`, `baremes_projection.cpp`). Les salaires des épisodes restent au niveau de 2020 ; l'adaptation les convertit en euros courants de l'année (× I_w) avant tout appel au backend. Sources : [sources-J5.md](sources-J5.md), § 1 et 2.
  - **Indices** (`params/hypotheses_macro.csv`) : prix observés de 1901 à 2025, tabac compris avant 1990 (INSEE) ; salaire moyen observé de 1949 à 2025, corrigé de l'activité partielle (COR) ; ensuite, scénario de référence du COR (rapport de juin 2026), année par année jusqu'en 2039, puis inflation de 1,75 % et croissance réelle de 0,7 %. Avant 1949, le salaire moyen suit les prix, faute de série.
  - **PASS** publié depuis 1930, **SMIC** depuis 1951 (SMIG avant 1970), au centime d'euro : l'arrondi atteint 1 % du SMIC en 1972. Avant et après, ils suivent I_w.
  - **Salaire validant un trimestre** (R. 351-9) : publié de 1930 à 2013 (200 heures de SMIC depuis 1972, allocation aux vieux travailleurs salariés auparavant), au centime ; 150 heures de SMIC ensuite. Avant 1946, équivalent en salaire de 60 cotisations journalières ; avant 1930, montant de 1930. Le levier `heures_smic_par_trimestre` ne change pas les années d'avant 2014.
  - **Coefficients des salaires portés au compte** : tables de la CNAV pour les effets de 1949 à 1993, et de 2026. De 1994 à 2025, ils sont calculés : à chaque revalorisation, l'ancien coefficient multiplié par le taux est tronqué au millième. Les 33 tables publiées disponibles sont retrouvées exactement. Même règle après 2026. Les salaires antérieurs à la première année d'une table reçoivent son premier coefficient. Avant 1949, coefficients égaux à 1, sans effet : ces salaires n'entrent dans aucune pension. Ceux d'avant 1947 sont publiés pour des cotisations, et non des salaires.
  - **Revalorisation des pensions** : dates et taux publiés de 1949 à 2026 (fonction publique avant 2004 : EAD-078), puis le 1er janvier, sur les prix de l'année précédente, au millième. En 2020, le taux dépend de la pension totale (EAD-069).
  - **Revalorisations en cours d'année** : le modèle sert les pensions une fois par an. Une hausse d'avril, de juillet ou d'octobre est comptée au 1er janvier suivant, pour les seules pensions qui avaient pris effet avant elle. Le niveau au 1er janvier est donc juste, mais les montants versés dans l'année de la hausse sont trop bas.
- **Barèmes de la réversion** : minimum et plafond de la majoration de 11,1 % publiés jusqu'en 2026, puis revalorisés comme les pensions, tronqués au centime ; avant leur première valeur, ils suivent les prix. Les plafonds de ressources et le maximum se calculent sur le SMIC et le PASS.
- **Barèmes de J3** ([sources-J3.md](sources-J3.md), § 6) :
  - minimum contributif et plafond des pensions personnelles : publiés jusqu'en 2026, puis I_w. Le plafond publié pour décembre 2026 compte deux hausses du SMIC dans l'année, que le SMIC projeté n'a pas : le plafond projeté ne passe jamais dessous ;
  - ASPA : publiée jusqu'en 2026, puis I_p de l'année précédente ;
  - point Agirc-Arrco : valeurs publiées de 2019 à 2026. Avant, celles de chaque régime (COR) : valeur de service depuis 1961 à l'Arrco et 1957 à l'Agirc, salaires de référence depuis 1957. Jusqu'en 2013, la valeur de service est celle du 1er janvier : une hausse en cours d'année compte au 1er janvier suivant. Après 2026, valeur d'achat selon I_w de l'année précédente ; à partir de 2027, convention du COR (p. 62) : valeur de service = salaire moyen − 1,16 point jusqu'en 2037, et les deux valeurs = salaire moyen − 0,86 point depuis 2038 ;
  - avant leur première valeur : le minimum, l'ASPA et la valeur de service suivent les prix ; le plafond des pensions personnelles et la valeur d'achat suivent I_w de l'année, pour qu'un même salaire relatif donne autant de points. Sans indices observés, les valeurs de l'Agirc sont celles de l'Arrco × 0,347791548.
- **Barèmes de J4** ([sources-J4.md](sources-J4.md), § 7) :
  - minimum garanti : 227 points d'indice jusqu'au 1er janvier 2004 (11 975,57 €), puis cette valeur revalorisée comme les pensions jusqu'en 2012. Seule la valeur de 2026 est lue dans une source ; celles de 2013 à 2025 en sont déduites, et la série de 2004 les retrouve à 0,15 € par an près. Avant septembre 1951, il suit les prix ;
  - RAFP : valeurs publiées du point depuis 2005, puis I_p de l'année précédente ; âges, durées et coefficients constants après la dernière valeur ;
  - parts des versants et des primes : celles de 2024, constantes ;
  - traitement moyen de 25 ans : la valeur d'un traitement ancien suit le salaire moyen, et celle de la date de cessation à la date d'effet, le coefficient des salaires de l'année.
- **Barèmes de J4 bis** ([sources-J4bis.md](sources-J4bis.md), § 7) :
  - seuil de revenu du cumul : 7 000 € en 2027, puis × I_w(t) / I_w(2027), sans arrondis enchaînés ;
  - salaires d'activité comparés au plafond du cumul : revalorisés par le rapport des prix, et non par les coefficients publiés ;
  - âges de carrière longue, durées, quotités et taux : dernières valeurs publiées, constantes.
- **Valeurs de 2027 déjà publiées** (PASS de 48 900 €, salaire validant un trimestre de 1 876,50 €) : non reprises : les séries lues par le modèle s'arrêtent à 2026.
- **Justification** : le passé suit le droit, et le futur les conventions du COR (pensions sur les prix, salaires sur les prix et la productivité). Sans indices observés (`croissance_nulle()` et hypothèses des tests), l'ancienne règle reste : euros de 2020 constants, puis indices.
- **Biais attendu** : arrondi des tables projetées par troncature : au plus 0,001 par revalorisation. SMIC et salaire validant de 2027 trop bas d'environ 2 %. Pensions déjà servies en septembre 2023 : leur majoration est à part (EAD-070). Prix d'avant 1950 publiés au centième de point : sans effet sur les pensions servies depuis 2020.
- **Tests** : `tests/legislation/test_regime_general.cpp` : « Tables de coefficients calculées de 1994 à 2025 : celles que publie la CNAV », « Revalorisation des pensions : dates publiées, selon la date d'effet », « Barèmes de simulation : valeurs publiées jusqu'en 2026, projetées ensuite », « salaire validant un trimestre avant 2014 », « salaire annuel moyen d'une carrière de 1975 à 2015 », « barèmes construits à partir des hypothèses » (sans indices observés) ; `test_ressources_reversion.cpp`, « revalorisation en cours d'année, pension du défunt » ; `test_reversion_publique.cpp`, « décès après la revalorisation de juillet 2022 » ; `test_agirc_arrco.cpp`, `test_baremes_transitions.cpp`, `tests/engine/test_bilan.cpp` ; simulation 2020-2070 (`tests/engine/test_simulate_full.cpp`).
- **Depuis** : J1, tâche 9 ; réduit aux tâches 2 et 5 de J5.

### EAD-016 — Agents publics contractuels comptés dans le secteur privé

- **Référence** : CPCMR, art. L. 2 (non lu) ; CSS, art. L. 173-1 et suivants (coordination).
- **Traitement** : simplification documentée.
- **Description** : la population ne connaît pas le statut de l'agent. Depuis la tâche 7 de J5, l'emploi public du modèle est calé sur les seuls fonctionnaires civils : les contractuels sont comptés dans l'emploi privé. Ils relèvent donc du régime général, comme en droit, mais de l'Agirc-Arrco au lieu de l'Ircantec, absente du modèle. Avant, ils étaient comptés comme fonctionnaires. L'emploi public ne donne aucun point Agirc-Arrco, ni le chômage qui le suit ; les services rétablis au régime général (moins de deux ans) non plus.
- **Justification** : la population ne connaît pas le statut de l'agent.
- **Biais attendu** : complémentaire des contractuels surestimée au-dessus du plafond, où l'Ircantec cotise moins que l'Agirc-Arrco. Pension complémentaire nulle pour les services rétablis. À 40 ans, 11 % des hommes et 18 % des femmes en emploi sont fonctionnaires dans le modèle, contre 9 et 16 % observés, à tous les âges.
- **Tests** : `tests/legislation/test_pension_publique.cpp`, « chaque jour d'emploi compte dans un seul régime » ; `tests/engine/test_bilan.cpp`, « plusieurs épisodes dans l'année » (adaptation).
- **Depuis** : J1, tâche 9 ; réduit aux contractuels à la tâche 6 de J4.

### EAD-018 — Revalorisation des pensions : arrondi et plancher

- **Référence** : CSS, art. L. 161-23-1 (LEGIARTI000051289722 : revalorisation au 1er janvier), L. 161-25 (LEGIARTI000031781092 : évolution des prix hors tabac, au moins 1) et R. 161-21 (LEGIARTI000032348340 : coefficient arrondi à la troisième décimale). Textes lus à la tâche 2 de J2 ([sources-J2.md](sources-J2.md), § 4).
- **Traitement** : simplification documentée.
- **Description** : `rg_service` revalorise au 1er janvier t, par le produit des coefficients entrés en vigueur depuis le 1er janvier précédent et après sa date d'effet, toute pension en cours, au centime le plus proche. Le coefficient est une donnée (EAD-015). La date, l'arrondi du coefficient au millième et l'absence de prorata pour une pension récente sont conformes aux textes. Deux écarts restent. (1) Aucun texte lu ne fixe l'arrondi du montant ; la CNAV **tronque** au centime les barèmes qu'elle revalorise (22 enchaînements sur 22), et sa pratique sur les pensions elles-mêmes n'est pas vérifiée. (2) Le plancher de 1 du coefficient n'est pas appliqué : une inflation négative ferait baisser les pensions. Le titulaire décédé avant le 1er janvier n'est plus revalorisé (montant figé) ; celui qui décède ce jour-là l'est.
- **Justification** : le service est rangé dans le droit (SPEC.md § 7.1) ; la sous-indexation est un levier de réforme (`ReformeRg::sous_indexation`). L'arrondi au plus proche est gardé tant que la pratique n'est pas établie ; la réversion doit suivre la même règle que le droit propre. Le plancher est sans effet avec les hypothèses actuelles, où les prix ne baissent jamais.
- **Biais attendu** : montant surestimé d'un centime au plus par revalorisation si la CNAV tronque.
- **Tests** : cas types de `legislation/regime_general/tests/test_rg_service.catala_fr` et `tests/legislation/test_regime_general.cpp` ; audit des pensions (`tests/population/test_replay.cpp`).
- **Depuis** : J1, tâche 9.

### EAD-019 — Séparation d'un couple marié : divorce à la même date

- **Référence** : code civil, art. 227 et 260 (dissolution du mariage par le divorce, à la date où la convention ou la décision devient définitive ; articles non relus pour cette tâche). CSS, art. L. 353-3 (LEGIARTI000006742651 : conjoint divorcé assimilé au conjoint survivant, partage selon la durée de chaque mariage) et R. 353-4 (LEGIARTI000006749411 : durée du mariage de date à date).
- **Traitement** : simplification documentée.
- **Description** : le modèle ne connaît que la séparation. Pour un couple marié, elle vaut divorce le jour même : le mariage dure de `unions::MarriageDate` à `unions::End`. En droit, le mariage ne prend fin qu'au divorce définitif, souvent des mois ou des années après la séparation, et des époux séparés de fait peuvent ne jamais divorcer. La séparation de corps n'est pas représentée.
- **Justification** : la population ne suit pas la procédure de divorce. L'ouverture du droit à réversion n'en dépend pas, puisque le conjoint divorcé est assimilé au conjoint survivant.
- **Biais attendu** : durée des mariages rompus sous-estimée, donc part de réversion de l'ex-conjoint sous-estimée en cas de partage, au profit des autres ayants droit. Remariage possible plus tôt qu'en droit : la recherche d'un partenaire peut reprendre dès la séparation (`PartnerMatching`). Les parts de réversion en dépendent, à tous les régimes.
- **Tests** : `tests/engine/test_matrimonial.cpp` (dates de fin et de mariage) ; partage : cas types de `test_rg_reversion.catala_fr`, `test_aa_reversion.catala_fr` et `test_fp_reversion.catala_fr`.
- **Depuis** : J2, tâche 3.

### EAD-020 — Empêchements à mariage : parenté proche seulement

- **Référence** : code civil, art. 147 (pas de second mariage avant la dissolution du premier), 161 (ligne directe, alliés compris), 162 (frères et sœurs) et 163 (oncle ou tante et nièce ou neveu). Articles non relus pour cette tâche.
- **Traitement** : simplification documentée.
- **Description** : l'appariement (`engine/matching.hpp`) exclut les mineurs, les personnes déjà en union, parent et enfant, et les personnes qui ont un parent commun. Ne sont pas vérifiés : oncle ou tante et nièce ou neveu ; les alliés en ligne directe (l'enfant d'un ancien conjoint) ; les grands-parents, que seule la fenêtre d'écart d'âge (15 ans par défaut) écarte. Une fratrie dont aucun parent commun n'est dans la population n'est pas détectée. À l'inverse, deux anciens partenaires ne peuvent plus se remettre ensemble, ce que le droit permet. Les interdits s'appliquent à toute union, mariée ou non, alors que les empêchements du droit ne visent que le mariage.
- **Justification** : dans une population de la taille simulée, deux personnes prises au hasard dans la même tranche d'âge sont très rarement parentes. Une union naît non mariée ; la filtrer dès sa formation évite un second contrôle au mariage.
- **Biais attendu** : négligeable sur le nombre de mariages. L'interdit entre anciens partenaires supprime les remariages entre ex-époux, donc le cumul de leurs durées de mariage pour la réversion.
- **Tests** : `tests/engine/test_matching.cpp` (parenté, anciens partenaires, écart d'âge).
- **Depuis** : J2, tâche 4.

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
  8. **Pensions prenant effet d'avril 2010 à août 2026** : même règle que depuis septembre 2026, sans relecture de toutes les versions de l'article.
  9. **Pensions prenant effet avant avril 2010** : 8 trimestres par enfant à la mère qui l'a élevé (tâche 3 de J5). La condition d'avant 2002, neuf ans d'éducation avant les 16 ans de l'enfant, est remplacée par « élevé ». Entre deux femmes, seule celle inscrite comme mère en bénéficie.
- **Justification** : la population ne connaît ni les choix des parents, ni la résidence année par année. La condition de deux ans ne touche que des carrières de moins de 8 trimestres, dont la pension est très faible.
- **Biais attendu** : trimestres des mères surestimés et ceux des pères sous-estimés, pour les enfants nés à compter de 2010. Total du couple sous-estimé quand la mère n'a pas élevé l'enfant (4 trimestres).
- **Tests** : `legislation/regime_general/tests/test_rg_enfants.catala_fr` ; `tests/legislation/test_regime_general.cpp` (cas types) ; `tests/legislation/test_enfants_rg.cpp` (liens de parenté, départs, audit).
- **Depuis** : J2, tâche 6.

### EAD-022 — Majoration de 10 % : enfants du conjoint non suivis

- **Référence** : CSS, art. L. 351-12 (LEGIARTI000047453177), R. 351-30 (LEGIARTI000006750045), L. 342-4 et R. 342-2 ; circulaire CNAV n° 2022-26, § 2.
- **Traitement** : simplification documentée.
- **Description** : le modèle majore la pension de 10 % à partir de trois enfants eus (`filiations::Parent`), élevés ou non. Le droit compte aussi les enfants élevés par l'assuré pendant au moins neuf ans avant leur seizième anniversaire et à sa charge ou à celle de son conjoint, par exemple ceux du conjoint. Ils ne sont pas comptés.
- **Justification** : la population ne connaît que la filiation, pas la durée de vie commune avec l'enfant d'un conjoint.
- **Biais attendu** : majoration manquante pour des beaux-parents de familles recomposées ; pensions un peu sous-estimées. Depuis les tâches 4 et 5 de J2, la simulation forme de telles familles (1 540 en 2071 sur 10⁵ personnes à T0) : l'écart augmente avec l'horizon.
- **Tests** : `test_rg_liquidation.catala_fr` (cas 16) ; `tests/legislation/test_regime_general.cpp`.
- **Depuis** : J2, tâche 7.

### EAD-023 — Enfant né à la date d'effet de la pension ou après

- **Référence** : CSS, art. L. 351-12 ; circulaire CNAV n° 2022-26, § 4 (conditions remplies après la date d'effet).
- **Traitement** : simplification documentée.
- **Description** : seuls comptent les enfants nés avant la date d'effet. En droit, la majoration de 10 % est due à partir du premier jour du mois qui suit la naissance du troisième enfant, même après le départ. Le modèle ne révise jamais une pension.
- **Justification** : le montant ne dépend ainsi que de faits antérieurs à la date d'effet, et l'audit le recalcule à l'identique des années plus tard. Le cas ne touche que des pères de plus de 60 ans.
- **Biais attendu** : négligeable.
- **Tests** : `test_rg_enfants.catala_fr` (enfant né le jour de l'effet) ; `tests/legislation/test_enfants_rg.cpp`.
- **Depuis** : J2, tâche 7.

### EAD-024 — Réversion : ressources incomplètes

- **Référence** : CSS, art. L. 353-1, L. 353-6, R. 353-1 (LEGIARTI000038790257), R. 353-1-1 (LEGIARTI000053335692), R. 353-12 (LEGIARTI000020791843), R. 815-29 (LEGIARTI000029968931), R. 815-42 (LEGIARTI000006753836) et D. 353-1-1 ; circulaires CNAV n° 2005-17, § 14 et 31, n° 2006-6, § 12, 13 et 32, et n° 2010-58, § 1 et 2 (copies hébergées par un tiers et archive du web).
- **Traitement** : simplification documentée.
- **Description** :
  - les ressources ne comprennent pas les revenus du patrimoine. Le droit compte les revenus des biens, sauf ceux de la communauté avec le défunt (circulaire n° 2005-17, § 141 et 142) ;
  - la réversion est réduite selon les ressources moyennes de la période qui a ouvert le droit, trois ou douze mois. Pour ouvrir le droit, la règle est celle de R. 353-1 : trois mois civils, comparés au quart du plafond ; au-delà, les douze mois, comparés au plafond. Pour réduire la réversion, aucun texte lu ne dit laquelle retenir quand les trois mois dépassent le plafond et pas les douze : le modèle garde les douze ;
  - quand un bénéficiaire a plusieurs réversions du régime général **du même défunt** (première et seconde pension), le dépassement est réparti entre elles selon leur montant avant réduction (circulaire n° 2006-37, § 31 et 34, pour les réversions de plusieurs régimes). Celles de défunts différents sont exclues les unes des ressources des autres (§ 32) : chacune est comparée seule au plafond, depuis la tâche 0 de J5. Dans la majoration de 11,1 %, elles comptent toutes (circulaire n° 2010-15, § 3211) ;
  - **réversions de la fonction publique et de la RAFP** : leur principe est lu (circulaire n° 2006-6, § 32). **Ouvertes le même jour** que celle du régime général, ce qui est le cas le plus courant, ou avant elle, elles comptent à plein dès l'ouverture de celle-ci : interprétation provisoire (décision du 27/12/2026). Le modèle prend la mensualité due à la date du calcul pour toute la période, trois ou douze mois. Raisons : les ressources s'examinent sur les trois mois civils qui précèdent l'effet, ou sur douze si elles dépassent le quart du plafond (R. 353-1) ; la circulaire n° 2010-58 semble distinguer l'ouverture du droit (§ 1) de ses révisions ultérieures (§ 2), et ses règles sur les sommes « réellement perçues » d'un avantage nouveau ne visent que celles-ci. Aucun texte lu ne traite le cas du même jour. **Lecture écartée**, à la lettre de R. 353-1 et de R. 815-29, al. 2 : elles n'ont encore rien versé, donc compteraient pour zéro à l'ouverture, puis à partir du mois suivant, et jamais si la réversion du régime général est définitive ce jour-là (R. 353-1-1). **Exposé de la CNAV lu le 28/12/2026** (« Retraite de réversion », « Ressources ») : la réversion d'un régime spécial est retenue (circulaire n° 2006-6), et un avantage viager dû l'est même si l'intéressé n'en dispose pas (R. 815-22). Cela va dans le sens de la décision, mais le cas du même jour n'y est pas traité expressément : **à vérifier**. **Ouverte après celle du régime général**, une réversion publique ou de la RAFP compte **dès le mois qui suit son effet** (décision de l'utilisateur, 28/12/2026) : c'est la règle du § 22 de la circulaire n° 2010-58, qui révise la réversion le premier du mois qui suit l'effet d'un avantage viager et n'écarte que les réversions des régimes visés à R. 173-17, parmi lesquels la circulaire n° 2006-37, § 1, ne cite pas la fonction publique. Si la réversion du régime général devient définitive le jour même de cet effet, ou avant, elle n'est jamais comptée. Mesuré à la tâche 0 de J5 (10⁵ personnes, `TauxPlein`) : 638 réversions publiques s'ouvrent après celle du régime général, dont 592 quand celle-ci est déjà définitive ; la règle change 8 droits sur 15 197, d'un mois, et aucune masse de fin d'année (tâche 3 : agrégats identiques). Dans le plafond de la majoration de 11,1 % (R. 353-12), les réversions publiques suivent la même règle ; celles de l'Agirc-Arrco comptent dès leur effet ;
  - une réversion publique suspendue le jour du calcul compte pour zéro ;
  - **réversion de la RAFP** : comptée quand c'est une rente. L'exclusion de R. 353-1, 2° ne vise que les réversions complémentaires du régime général, des agricoles, des libéraux et des indépendants : lecture littérale, non confirmée non plus. Un capital de la RAFP, propre ou de réversion, ne compte pas.
- **Justification** : la population n'a pas de patrimoine. La répartition garde un total égal à celui du droit. Pour les réversions publiques, voir les raisons ci-dessus.
- **Biais attendu** : ressources sous-estimées pour qui a du patrimoine, donc trop de réversions ouvertes et des réductions trop faibles. Le coût d'une suppression du plafond est sous-estimé d'autant. Réversions du régime général **sous-estimées** pour les conjoints d'agents publics si les caisses s'en tiennent aux trois mois précédents : trois quarts des couples de réversions publique et du régime général du même défunt s'ouvrent le même jour (5 117 sur 6 764 à 10⁵ personnes, `TauxPlein`). L'enjeu est grand : de 2020 à 2070, la lecture écartée augmenterait la masse des réversions du régime général de 11,5 % avec `TauxPlein`, de 10,7 % avec `HasardCale`, et celle de toutes les réversions de 4 %.
- **Tests** : `test_rg_reversion.catala_fr` (cas 3 à 5, 13 et 15) ; `tests/legislation/test_reversion.cpp` ; `tests/legislation/test_reversion_simulation.cpp` (réversion réduite par une complémentaire, puis par un minimum contributif) ; `tests/legislation/test_ressources_reversion.cpp` (cas P10, chaque ressource publique, suspension, partenaire, dates, réversions ouvertes le même jour, douze mois).
- **Depuis** : J2, tâche 8 ; réduit à la tâche 7 de J3 (pension Agirc-Arrco et minimum contributif comptés dans les ressources), puis à la tâche 10 de J4 (pension publique, minimum garanti, RAFP, réversions publiques), puis à la tâche 10 de J4 bis (réversions Agirc-Arrco dans le plafond de la majoration de 11,1 % ; calendrier des réversions publiques revu, puis rétabli), puis à la tâche 0 de J5 (défunts différents), puis à sa tâche 3 (réversion publique ouverte après celle du régime général).

### EAD-025 — Réversion : enfant à charge, assuré disparu, veuve ou veuf invalide

- **Référence** : CSS, art. L. 353-5 (majoration forfaitaire par enfant à charge), L. 353-2 (assuré disparu depuis plus d'un an), L. 342-1 et suivants (pension d'invalidité de veuve ou de veuf ; articles non lus).
- **Traitement** : simplification documentée.
- **Description** : ces trois dispositifs sont absents. Un survivant de moins de 55 ans ne reçoit rien du régime général, même invalide.
- **Justification** : la population ne connaît ni l'invalidité ni les disparitions. La majoration pour enfant à charge est laissée hors du périmètre du J2.
- **Biais attendu** : réversions un peu sous-estimées pour les survivants jeunes.
- **Tests** : aucun (dispositifs absents).
- **Depuis** : J2, tâche 8.

### EAD-026 — Réversion : demande supposée immédiate

- **Référence** : CSS, art. R. 353-7 : la réversion prend effet au plus tôt le premier jour du mois qui suit le décès si la demande est faite dans l'année.
- **Traitement** : simplification documentée.
- **Description** : chaque ayant droit demande sa réversion dès qu'il remplit les conditions. La date d'effet est la première possible : premier jour du mois qui suit le décès, ou premier jour du mois à compter des 55 ans.
- **Justification** : ni le recours ni son délai ne sont observés dans la population synthétique.
- **Biais attendu** : non-recours ignoré, donc trop de réversions, surtout pour les ex-conjoints divorcés.
- **Tests** : `test_rg_reversion.catala_fr` (cas 1 et 2).
- **Depuis** : J2, tâche 8.

### EAD-027 — Réversion : lectures retenues quand les sources divergent

- **Référence** : CSS, art. R. 353-6 (LEGIARTI000024113077), L. 351-12, R. 353-2 (LEGIARTI000006749405) ; circulaires CNAV n° 2005-17, § 142, et n° 2022-26, § 3 ; lettre ministérielle du 22 mars 2005. Divergences : `docs/sources-J2.md`, § 6.
- **Traitement** : simplification documentée.
- **Description** :
  - défunt déjà pensionné, mort avant l'âge du taux plein automatique : sa pension est reprise à 50 %, comme l'écrit l'article R. 353-6. La CNAV part de la pension servie, décote comprise ;
  - la majoration de 10 % du survivant n'entre pas dans ses ressources, comme le veut la lettre ministérielle. L'article L. 351-12, alinéa 3, l'y inclut. La circulaire CNAV n° 2006-6, § 13, étend cette exclusion à toutes ses pensions de base, publique comprise, et la limite à elles : comptent la majoration de sa pension Agirc-Arrco, celle de sa réversion publique et toutes celles de son partenaire. Le modèle la suit depuis la tâche 12 de J4 ;
  - le plancher de la majoration de 10 % est un dixième du minimum **du bénéficiaire**, soixantièmes et partage compris. Une réversion ramenée à zéro par les ressources n'ouvre pas de majoration. Aucun texte lu ne tranche ces deux points.
- **Justification** : l'article prime la circulaire dans le premier cas ; dans le deuxième, l'instruction est explicite et favorable à l'assuré ; dans le troisième, un plancher entier pourrait dépasser la part elle-même quand le mariage a été court.
- **Biais attendu** : réversions un peu surestimées quand le défunt était parti avec une décote. Rien d'autre si le défunt était parti à taux plein. Négligeable avec `TauxPlein` (150 pensions du régime général avec décote sur 45 970 liquidées de 2020 à 2070) ; courant avec `HasardCale` : 11 %, avec les paramètres arbitraires de la phase 1. Les polypensionnés, qui attendent le taux plein au régime général (EAD-039), n'en ont pas.
- **Tests** : `test_rg_reversion.catala_fr` (cas 7 et 10) ; `tests/legislation/test_reversion.cpp`.
- **Depuis** : J2, tâche 8.

### EAD-028 — Réversion : droits antérieurs à 2014 et ressources reconstituées

- **Référence** : CSS, art. L. 353-1 et R. 353-1 (LEGIARTI000038790257) ; circulaire CNAV n° 2005-17, § 14, 146 et 31 ; CPCMR, art. L. 90 et décret CNRACL, art. 59 pour les réversions publiques. Barèmes : `legislation/baremes/reversion_minimum.csv` et `reversion_plafond_majoration.csv`, qui commencent en avril 2013.
- **Traitement** : simplification documentée.
- **Description** :
  - au rejeu, aucune réversion ne s'ouvre avant le 1er janvier 2014 (`kPremiereReversion`). Un droit né plus tôt s'ouvre ce jour-là, avec les règles en vigueur et la pension du défunt revalorisée jusque-là. Les règles d'avant le 1er juillet 2004 (deux ans de mariage, cumul limité) ne sont pas reconstituées. Les réversions de la fonction publique et de la RAFP ont le même plancher : les ayants droit et la vie en couple sont alors appréciés au 1er janvier 2014, et non au décès ;
  - les pensions comptées dans les ressources des 3 ou 12 mois précédents le sont au montant de l'année du calcul, y compris pour les mois de l'année précédente. Au réexamen du 1er janvier, « l'année du calcul » est celle qui se termine : ni les pensions, ni les réversions publiques n'ont encore leur revalorisation de ce jour ;
  - la majoration de 10 % des pensions de base du bénéficiaire est retirée des ressources par min(pension servie, pension de base + surcote + complément du minimum). Quand le maximum de la pension s'applique, une part de la majoration peut y rester ;
  - **retraite progressive** : la fraction servie compte (circulaire CNAV n° 2018-31, § 7.1), et la pension complète qui la remplace compte pour toute la période dès le mois suivant (R. 815-42, al. 2 CSS). La majoration pour enfants d'une pension de base y reste, car la fraction n'en garde pas le détail. Une demande faite le jour même où la fraction de l'année précédente s'éteint retient déjà la pension complète ;
  - les réversions que perçoit le partenaire du bénéficiaire ne comptent pas dans les ressources du ménage. Celles de la fonction publique et de la RAFP sont de toute façon suspendues par la vie en couple (EAD-053) ;
  - quand la situation familiale change pendant la période, la circulaire n° 2005-17, § 146, ne retient que les ressources postérieures au changement et les ramène à trois ou douze mois. Le modèle prend les ressources de toute la période, avec le ménage du jour du calcul ;
  - une union qui commence le jour même du calcul ne compte pas encore.
- **Justification** : les barèmes lus ne remontent pas plus haut, et la population de phase 1 est synthétique (EAD-001). Le reste évite de garder l'historique mensuel des pensions, et de faire dépendre l'une de l'autre les réversions de deux partenaires.
- **Biais attendu** : date d'effet fausse, et ressources examinées trop tard, pour les veuvages antérieurs à 2014. Ressources surestimées d'un quart à une revalorisation annuelle sur la fenêtre, donc réversions un peu sous-estimées. Ressources sous-estimées quand le partenaire est lui-même veuf.
- **Tests** : `tests/legislation/test_reversion_simulation.cpp` ; `tests/legislation/test_ressources_reversion.cpp` (niveau des montants au 1er janvier) ; audit par recalcul complet.
- **Depuis** : J2, tâche 9 ; revu à la tâche 10 de J4.

### EAD-029 — Réversion : dates de réexamen, nouvelle demande, extinction

- **Référence** : CSS, art. R. 353-1-1 (révision, date définitive) et R. 353-7 (date d'effet) ; circulaire CNAV n° 2005-17, § 32 (§ 321 : rétablissement ; § 322 : après la dernière révision, aucun événement ne modifie plus le montant) ; circulaire n° 2010-58, § 22 et 24 ; circulaire n° 105/90, § 22.
- **Traitement** : simplification documentée. En droit, la révision prend effet le premier jour du mois qui suit la variation des ressources, appréciées sur trois mois.
- **Description** :
  - une réversion révisable est réexaminée chaque 1er janvier, le premier du mois qui suit l'effet de chaque pension propre du bénéficiaire (pensions personnelles, nouvelles pensions, fraction de retraite progressive et sa fin) et de chacune de ses réversions de la fonction publique ou de la RAFP (circulaire n° 2010-58, § 22 et 24, exemples compris ; EAD-024), à la date définitive, et le mois qui suit le décès d'un autre ayant droit. Un changement de salaire ou de ménage en cours d'année attend le 1er janvier ; de même la suspension ou la reprise d'une pension ou d'une réversion publique, et une pension du partenaire. Entre le mois qui suit l'effet, où une pension propre compte pour une mensualité sur trois, et la date définitive ou le 1er janvier, aucun autre réexamen, comme dans l'exemple de la circulaire (§ 24) ;
  - la date définitive suit la **dernière** pension personnelle, tous régimes (R. 353-1-1). Une prestation de la RAFP versée en capital compte pour cette date, sans être une ressource. Tant qu'un droit à pension publique ou des points de la RAFP attendent leur prestation, la réversion reste révisable ;
  - après un rejet pour ressources, une nouvelle demande est déposée chaque 1er janvier, sans limite de durée ;
  - une réversion suspendue garde sa ligne avec un montant nul. Elle est rétablie d'elle-même au réexamen suivant si les ressources le permettent, alors que le droit demande une requête. Seules les ressources des trois derniers mois sont examinées, comme pour toute révision ; pour un rétablissement, la circulaire n° 2005-17, § 321, admet aussi les douze mois ;
  - une réversion suspendue à la date définitive est éteinte pour toujours (`Eteinte`) ;
  - quand un ayant droit meurt après que la réversion d'un autre a été réduite à titre définitif, sa part s'ajoute au montant réduit, sans nouvel examen des ressources. L'accroissement est l'écart entre les deux montants entiers, sans et avec le report ;
  - la majoration de 11,1 % est recalculée aux mêmes dates : elle peut commencer jusqu'à un an après les 67 ans.
- **Justification** : le pas annuel du modèle. La nouvelle demande évite qu'un rejet pendant l'activité prive du droit à la retraite, ce qu'aucun texte ne prévoit.
- **Biais attendu** : retard de six mois en moyenne sur les variations de ressources, dans les deux sens. Trop de réversions rétablies ou redemandées. Majoration de 11,1 % versée six mois trop tard en moyenne.
- **Tests** : `tests/legislation/test_reversion_simulation.cpp` (rejets puis ouverture, report de part) ; `tests/engine/test_simulate_full.cpp` (situations présentes sur 10⁴ personnes) ; `tests/legislation/test_ressources_reversion.cpp` (révisions et date définitive d'un polypensionné).
- **Depuis** : J2, tâche 9 ; étendu à la tâche 10 de J4 ; dates de réexamen de la circulaire n° 2010-58 à la tâche 10 de J4 bis, puis pour les réversions publiques à la tâche 3 de J5.

### EAD-030 — Enfants élevés après une séparation ou un décès

- **Référence** : CSS, art. L. 351-4, II, VI et VII ([sources-J2.md](sources-J2.md), § 2 : résidence avec l'enfant, parent ayant élevé seul l'enfant, survivant qui l'a élevé) ; art. R. 351-30 (enfant élevé neuf ans avant ses 16 ans).
- **Traitement** : imputation stochastique.
- **Description** : un enfant est « élevé » par ses parents tant qu'ils vivent ensemble. À la séparation, un parent garde les enfants communs ; pour chaque enfant mineur, l'autre parent l'élève aussi avec la probabilité `p_raised_by_ex` (0,5), tirée une fois pour toutes. Un mineur dont le parent gardien meurt rejoint l'autre parent vivant, qui est réputé l'élever. Le droit compte des années de résidence ou d'éducation effective ; le modèle garde un oui ou un non, sans durée. À partir des 55 ans d'un parent (`min_liquidation_age`), une séparation ou un décès ne change plus l'éducation qu'il donne : elle entre dans le calcul de sa pension, qui ne doit pas dépendre d'un événement postérieur. Pas de résidence alternée, ni de garde changée après coup. Un beau-parent n'est jamais réputé élever l'enfant de son conjoint. Un mineur sans parent vivant reste dans son ménage, seul parfois : ni tuteur, ni placement.
- **Justification** : la colonne `filiations::Upbringing` suffit aux règles prévues en J2 ; aucune donnée de phase 1 ne porte de durée de résidence.
- **Source** : aucune ; paramètres arbitraires de phase 1 (`engine.households`), à caler en J5.
- **Biais attendu** : sens indéterminé sur les trimestres d'éducation d'un parent séparé. La majoration de 10 % n'en dépend pas pour ses propres enfants.
- **Tests** : `tests/engine/test_households.cpp` (séparation, orphelins, éducation figée à 55 ans, ordre des dates).
- **Depuis** : J2, tâche 5.

### EAD-031 — Agirc-Arrco : acquisition des points

- **Référence** : accord national interprofessionnel du 17/11/2017, art. 32, 35, 36, 51, 53, 60 et 67 ([sources-J3.md](sources-J3.md), § 2) ; CSS, art. R. 242-2.
- **Traitement** : simplification documentée ; imputation déterministe du salaire de référence du chômage.
- **Description** :
  - **taux** : 6,20 % et 17 % pour tous depuis 2019 ; avant, le taux moyen des entreprises de chaque année (EAD-080). Des entreprises d'avant 1993 ont gardé après 2019 un taux supérieur à 6,20 % : il est absent. Le taux moyen de la première tranche passe donc de 6,61 % en 2018 à 6,20 % en 2019, une baisse sans doute trop forte ;
  - **plafond** : celui de l'année, réduit selon les jours d'emploi privé. Le droit le compte par employeur et par période de paie ; ici, tous les emplois privés de l'année partagent un seul plafond ;
  - **chômage indemnisé** : le droit retient le salaire journalier de référence, limité à quatre plafonds. Le modèle prend le salaire du dernier emploi, avec la même limite. Le dernier emploi doit être privé. Tous les jours de l'épisode comptent, délais d'attente compris ; le chômage non indemnisé ne donne rien ;
  - **année du départ** : jours jusqu'à la veille de la date d'effet, à la valeur d'achat du 1er janvier ;
  - **incapacité de travail et activité partielle** : aucun point, car la population n'a pas ces états.
- **Justification** : le bilan du modèle est annuel et ne connaît ni les employeurs, ni les périodes de paie, ni les indemnités versées.
- **Biais attendu** : points acquis depuis 2019 sous-estimés dans les entreprises à taux supérieur ; points sous-estimés après un arrêt de travail, et pour qui enchaîne dans l'année un emploi au-dessus du plafond et un autre au-dessous. Points de chômage surestimés par les délais d'attente ; effet du salaire de référence de sens indéterminé.
- **Tests** : `legislation/agirc_arrco/tests/test_aa_acquisition.catala_fr` (six cas types) ; `tests/legislation/test_agirc_arrco.cpp` ; `tests/engine/test_bilan.cpp` (chômage selon le dernier emploi) ; invariants `DroitsAgircArrco*`.
- **Depuis** : J3, tâche 5.

### EAD-032 — Agirc-Arrco : liquidation et service de la pension

- **Référence** : accord national interprofessionnel du 17/11/2017, art. 84, 85, 92 à 96, 103 et 107 ([sources-J3.md](sources-J3.md), § 2 et 3).
- **Traitement** : simplification documentée.
- **Description** :
  - **date de la valeur du point** : elle change le 1er novembre, et le modèle l'applique au 1er janvier suivant. Une pension liquidée dans l'année est servie jusqu'au 31 décembre à la valeur en vigueur le 1er janvier ;
  - **date d'effet** : la même que celle du régime général, demande supposée simultanée, y compris quand elle suit le départ (EAD-039). Pas de liquidation partielle, sauf la fraction d'une retraite progressive (EAD-064 et EAD-065) ;
  - **minoration** : le nombre de trimestres manquants est celui de la décote du régime général, pour l'âge comme pour la durée ;
  - **majoration pour enfants nés ou élevés** : taux de chaque période d'acquisition (article 94). Pour les points Arrco d'avant 1999, le droit donne 10 à 30 % selon le nombre d'enfants si l'ancien règlement de l'institution prévoyait une majoration, et rien sinon : le modèle donne 10 % à tous (décision de l'utilisateur du 30/12/2026). La majoration de 5 % par enfant à charge, qui remplace l'autre quand elle est plus favorable, est absente ;
  - **petits montants** : le versement unique (au plus 100 points) et le paiement annuel (de 100 à 200 points) sont remplacés par un paiement mensuel ;
  - **points Agirc** : une pension prise avant 2019 a, l'année de son effet, la valeur du point de chaque régime. Ensuite, le modèle ne garde que des points convertis, à la valeur de l'Arrco : jusqu'en 2018, elle s'écarte de celle de l'Agirc d'au plus 0,002 % depuis 2013, d'environ 0,3 % en 2012, et davantage avant. Le droit convertit d'ailleurs un montant, pas des points, pour les pensions en cours au 1er janvier 2019 : même résultat au centime près ;
  - **plafonds de la majoration avant 2019** : 1 000 € au 1er janvier 2012 dans chaque régime, qui suivent la valeur du point ; la fiche GERESO C140 donne 1 031 € et 1 028 € dès le 1er avril 2012 ;
  - **arrondis** : points de majoration au centième, montants mensuels au centime le plus proche.
- **Justification** : le moteur sert les pensions par année civile, avec un seul changement de montant au 1er janvier, comme au régime général. Les enfants à charge et les demandes ne sont pas suivis.
- **Biais attendu** : quand la valeur du point augmente, pension sous-estimée pendant deux mois par an (de l'ordre de 0,2 % du montant annuel pour une hausse de 1,4 %). Avec trois enfants et des points Arrco d'avant 1999 : pension surestimée si l'institution n'avait pas de majoration, sous-estimée pour quatre enfants ou plus si elle en avait une (10⁵ personnes : sans aucune majoration, -1,1 % des pensions Agirc-Arrco de 2020 et -0,29 % du cumul de 2020 à 2070 ; avec 10 à 30 % pour tous, +0,4 et +0,10 %). Pension sous-estimée tant que des enfants sont à charge. Petites pensions : le cumul sur la vie dépend de la durée de vie, alors que le versement unique n'en dépend pas ; sens indéterminé.
- **Tests** : `legislation/agirc_arrco/tests/test_aa_liquidation.catala_fr` (six cas types) ; `tests/legislation/test_agirc_arrco.cpp` (mêmes cas dans les deux backends, leviers, projection, simulation) ; audit par recalcul (`tests/population/test_replay.cpp`) ; invariants `PensionPointsInconsistent` et `PensionAgircArrco*`.
- **Depuis** : J3, tâche 6.

### EAD-079 — Agirc-Arrco : coefficients de solidarité et majorants

- **Référence** : accord national interprofessionnel du 17/11/2017, art. 98, 99 et 100 ; circulaire Agirc-Arrco 2020-02-DRJ, fiche 4, § III ; CSS, art. L. 136-8 (seuils de la CSG).
- **Traitement** : simplification documentée ; imputation déterministe du revenu fiscal.
- **Description** :
  - **revenu fiscal de référence** : absent de la population. Estimé à 73 % des revenus bruts du foyer : salaires, 57 % du salaire perdu pendant le chômage indemnisé et, après un départ, 60 % des revenus de la dernière année entière. Le foyer est la personne et son conjoint marié à la date d'effet, deux parts à deux et une seul : ni enfants à charge, ni concubins, ni PACS, ni autres revenus. Ces trois parts sont des ordres de grandeur du modèle, sans source ;
  - **autres exonérations** : handicap, inaptitude, invalidité, incapacité permanente, allocation de solidarité spécifique et aide à un proche sont absents. Le modèle connaît les inaptes et les ex-invalides depuis la tâche 13 ter de J5, mais leur exonération n'est pas codée : elle ne change rien après 2024 ;
  - **date du taux plein** : cherchée au régime général seulement, par essais de liquidation un, deux, trois et quatre ans avant l'effet, avec le droit en vigueur à ces dates ;
  - **année où le coefficient cesse** : le modèle sert un seul montant par an, la moyenne de ses mois. Le total de l'année est juste ;
  - **plafond du minimum contributif** : il compte la pension complémentaire sans ce coefficient. Aucun texte lu ne le dit.
- **Justification** : la population ne connaît ni les revenus du foyer, ni l'état de santé ; le moteur sert les pensions par année civile.
- **Biais attendu** : part des exonérés incertaine ; pensions de 2019 à 2024 un peu sous-estimées pour les personnes invalides ou handicapées, qui n'auraient pas été minorées. Effet nul après 2024 pour la solidarité, et après 2030 environ pour les majorants. À 10⁵ personnes, les deux coefficients changent la masse Agirc-Arrco de -0,38 % fin 2020, de -0,95 % au plus (fin 2023) et de -0,05 % en cumul de 2020 à 2070 (`TauxPlein`, tâche 7 de J5) ; l'enjeu de l'estimation du revenu est donc faible. Parmi les pensions prises de 2019 à 2023 au taux plein par des personnes nées depuis 1957, 87 % ont 0,90, 5 % ont 0,95 et 8 % rien. Il n'y a plus de majorant : personne n'ajourne d'un an son départ.
- **Tests** : `test_aa_coefficients_temporaires.catala_fr` (cinq cas) ; `tests/legislation/test_coefficient_temporaire.cpp` (mêmes cas, tirages, population, audit).
- **Depuis** : J5, tâche 5.

### EAD-080 — Arrco et Agirc avant 2019 : cadres, taux, garantie minimale de points

- **Référence** : convention collective nationale du 14 mars 1947 (Agirc) et accord du 8 décembre 1961 (Arrco), **pas lus en entier** ([sources-J5.md](sources-J5.md), § 5) ; circulaire Agirc-Arrco 2020-02-DRJ, fiche 1.
- **Traitement** : imputation déterministe du statut de cadre ; simplification documentée.
- **Description** :
  - **statut de cadre** : la population n'en a pas. Décision du 29/12/2026 : est cadre, une année donnée, qui a un salaire au-dessus du plafond de la sécurité sociale. Il cotise à l'Agirc au-delà du plafond, et à l'Arrco en dessous, comme tout le monde ;
  - **première erreur connue** : un non-cadre au-dessus du plafond reçoit des points Agirc au lieu de points de tranche 2 de l'Arrco, au taux bien plus faible avant 2005 (en moyenne 9 % en 1999, 16 % en 2005) ;
  - **seconde erreur connue** : un cadre sous le plafond, ou juste au-dessus, perd la garantie minimale de points de l'Agirc (120 points par an de 1997 à 2018, 144 avant) ;
  - **taux** : le droit imposait un taux minimal et laissait chaque entreprise en choisir un plus élevé, que la population ne connaît pas. Décision de l'utilisateur du 30/12/2026 : chacun reçoit le taux moyen de l'année, selon le COR, de 1957 à 2018. À l'Arrco, 5,416 % jusqu'en 1993, puis 5,58 à 6,61 % (obligatoire : 4 à 6,2 %) ; à l'Agirc, 13,5 à 14,4 % avant 1994, puis jusqu'à 16 % en 1999 (obligatoire : 8 %, puis 10 à 16 %), et le taux obligatoire ensuite. Le COR donne une seule valeur à l'Arrco de 1957 à 1993 : sans doute une estimation. Taux arrondis au cent-millième, soit 0,008 % des points au plus ;
  - **Arrco avant 1967** : le taux obligatoire est de 4 % selon le COR, de 2,5 % selon l'IPP. Taux moyen, salaire de référence et valeur du point viennent tous du COR ;
  - **tranche C de l'Agirc** : quatre à huit plafonds à partir de 1991, au taux de la tranche B ;
  - **points gratuits** : aucun pour les périodes d'avant la création d'un régime ou l'adhésion d'une entreprise.
- **Justification** : le salaire suffit à placer la plupart des carrières. Le taux moyen donne à chaque génération la masse de points qu'elle a acquise ; le taux obligatoire la sous-estimait nettement. Règle des cadres gardée malgré l'écart mesuré (décision de l'utilisateur du 30/12/2026), puis gardée « pour l'instant » le même jour, après la mesure refaite avec les salaires de la tâche 7 de J5. Exiger aussi un diplôme du supérieur : mesuré à la tâche 13 bis, dans le tableau ; la règle ne change pas.
- **Biais attendu** : mesuré à 10⁵ personnes, sur les pensions Agirc-Arrco de droit propre, en refaisant tout le calcul avec chaque hypothèse :

  | Hypothèse, à la place de celle du modèle | 2020 | 2026 | 2040 | Cumul 2020-2070 |
  | :- | -: | -: | -: | -: |
  | Personne n'est cadre : tranche 2 de l'Arrco à son taux moyen, jusqu'à trois plafonds | -9,8 % | -8,6 % | -5,2 % | -3,7 % |
  | *La même, avec les salaires de la tâche 7 de J5* | -28,3 % | -25,6 % | -17,0 % | -11,9 % |
  | *La même, à la tâche 13 bis de J5* | -11,6 % | -10,2 % | -6,0 % | -3,7 % |
  | **Cadre : salaire au-dessus du plafond et diplôme du supérieur** (tâche 13 bis) | -4,5 % | -3,5 % | -1,4 % | -1,0 % |
  | Garantie minimale de points, au-dessus du plafond | +1,6 % | +1,5 % | +0,9 % | +0,8 % |
  | La même, dès 80 % du plafond | +6,7 % | +6,2 % | +4,2 % | +3,4 % |
  | Taux obligatoires (IPP) au lieu des taux moyens | -27,9 % | -21,4 % | -10,5 % | -8,7 % |

  Les nouveaux salaires, plus dispersés, placent plus de gens au-dessus du plafond : l'enjeu du statut de cadre a triplé. La pension complémentaire vaut 70 % de celle du régime général en 2020 avec la règle retenue, 50 % si personne n'est cadre. À la tâche 13 bis, la même hypothèse ne vaut plus que -11,6 % en 2020 (62 % de la pension du régime général avec la règle retenue, 55 % si personne n'est cadre) ; la différence n'est pas expliquée. Les trois dernières lignes n'ont pas été refaites.

  La première ligne majore l'erreur sur les non-cadres : une partie des salariés au-dessus du plafond sont bien cadres. Elle va de -10,8 % pour les personnes nées dans les années 1930 à -5,0 % pour celles des années 1960, et s'annule à partir de 1980. La troisième donne un ordre de grandeur pour les cadres sous le plafond, que la population n'identifie pas ; 80 % est un seuil de mesure, sans source. Les deux erreurs sont de sens contraire. **Réserve sur les taux** : la moyenne est juste en masse, pas par personne. Qui travaillait dans une entreprise au taux obligatoire a ici trop de points, qui était dans une entreprise au taux maximal n'en a pas assez : la dispersion des pensions complémentaires est sous-estimée.
- **Tests** : `test_aa_avant_2019.catala_fr` (cas 1 à 6) ; `tests/legislation/test_agirc_arrco.cpp` (cas types et tirages de 1960 à 2050).
- **Depuis** : J5, tâche 5.

### EAD-033 — Minimum contributif : périodes cotisées, révision, plafond

- **Référence** : CSS, art. L. 351-10, L. 351-10-1, L. 173-2, D. 351-2-1, D. 351-2-2, D. 173-21-4, R. 173-7 et R. 173-8 ([sources-J3.md](sources-J3.md), § 3 ; [sources-J4.md](sources-J4.md), § 4).
- **Traitement** : simplification documentée.
- **Description** :
  - **durées** : depuis la tâche 8 de J4, la durée tous régimes remplace la durée requise au dénominateur quand elle la dépasse et que la durée au régime général ne l'atteint pas. Les textes ne donnent le dénominateur que du montant simple : le modèle le garde pour le supplément des périodes cotisées, et limite la durée cotisée à ce dénominateur ;
  - **périodes cotisées** : le seuil de 120 trimestres se lit dans tous les régimes de base. Tous les trimestres de services publics comptent comme cotisés. Ceux de parent au foyer comptent depuis septembre 2023, dans la limite de 24 (D. 351-2-2) ; ceux d'aidant sont absents. Les pensions prises avant cette date ne sont pas révisées ;
  - **révision** : le complément est fixé à la date d'effet de la pension du régime général, puis revalorisé avec elle. Le droit le révise si une autre pension personnelle change (R. 173-8). Dans le modèle, seule la RAFP peut prendre effet plus tard : elle attend l'âge légal, alors qu'une carrière longue ouvre le régime général avant (J4 bis, tâche 3). Sa rente ne compte pas dans le plafond et ne réduit pas le complément ensuite. La pension publique, elle, commence au départ. Pour le reste, seules leurs revalorisations diffèrent, comme celle de l'Agirc-Arrco, et elles ne donnent lieu à aucune révision ;
  - **pension publique dans le plafond** : elle compte sans sa surcote, au prorata de la base et de la surcote quand il y a une majoration pour enfants. Portée au minimum garanti, elle compte en entier. Quand la surcote seule la place au-dessus de ce minimum, elle compte pour sa base, qui peut être un peu plus basse que lui ;
  - **RAFP** : la rente compte, le capital non. Aucun texte lu ne le dit en ces termes : la rente est la pension mensuelle d'un régime obligatoire, le capital n'en est pas une ;
  - **plafond** : celui du 1er janvier de l'année, alors que le droit le relève aussi en cours d'année avec le SMIC (EAD-015) ;
  - **pensions prises avant 2004** : le minimum d'un polypensionné n'est pas réduit au plus élevé de ses régimes (ancien article L. 173-2, LEGIARTI000006740908). Le modèle n'a qu'un régime qui relève de ce minimum ;
  - **avant avril 1983**, date de création du minimum : montants d'avril 1983 ramenés par les prix (EAD-067). Le minimum est servi d'office : toutes les pensions sont supposées demandées.
- **Justification** : la population ne connaît pas les aidants. Le moteur change les barèmes une fois par an.
- **Biais attendu** : complément un peu sous-estimé après une hausse du plafond en cours d'année, et pour les aidants proches de 120 trimestres ; surestimé, de la rente RAFP au plus, après un départ pour carrière longue. Polypensionnés : le minimum garanti trop fréquent (EAD-050) remplit leur plafond, donc réduit leur complément.
- **Tests** : `legislation/regime_general/tests/test_rg_minimum.catala_fr` (cas 1 à 19, dont un polypensionné écrêté par sa pension publique, les règles de 1983 à 2012 et la majoration de 2023) ; `tests/legislation/test_minimum_rg.cpp`, dont deux carrières simulées ; audit par recalcul ; invariant `PensionMinimumInconsistent`.
- **Depuis** : J3, tâche 7.

### EAD-034 — Agirc-Arrco : réversion

- **Référence** : accord national interprofessionnel du 17/11/2017, articles sur les droits des conjoints et ex-conjoints survivants ([sources-J3.md](sources-J3.md), § 2).
- **Traitement** : simplification documentée.
- **Description** :
  - **ouverture avant 55 ans** : le droit l'admet avec deux enfants à charge au décès, ou en cas d'invalidité. Le modèle ne suit ni les enfants à charge ni l'invalidité : 55 ans pour tous. La majoration pour enfant à charge est absente aussi ;
  - **demande** : supposée immédiate, donc un effet au premier jour du mois qui suit le décès ou les 55 ans ;
  - **anciennes règles** : les règles actuelles s'appliquent à tous les décès (EAD-001). Le droit garde d'autres âges et d'autres parts pour les décès d'avant 2019, les divorces d'avant le 1/7/1980 et les remariages d'avant le 13/1/1998 ;
  - **part d'un ex-conjoint seul** : rapportée à la durée d'assurance du défunt, limitée à 172 trimestres, sans la montée progressive (170, puis 171) des premières années ;
  - **durée d'assurance** : celle du régime général, trimestres pour enfants compris ;
  - **première réversion** : elle fixe les parts pour toujours, comme dans le droit. Les ayants droit retenus sont les conjoints vivants et non remariés à cette date, même s'ils n'ont pas encore 55 ans ;
  - **défunt sans pension** : ses enfants et le plafond de sa majoration sont appréciés à la date de la première réversion ;
  - **majoration pour enfants** : reversée en entier, au prorata de la part, à partir des points de majoration du défunt déjà plafonnés ;
  - **petits montants** : servis chaque mois, au lieu d'un versement unique (EAD-032) ; ils restent réversibles.
- **Justification** : la population ne connaît ni les enfants à charge, ni l'invalidité, ni les demandes ; le moteur ne garde pas l'historique des règles.
- **Biais attendu** : réversions ouvertes trop tard pour les veuves et veufs de moins de 55 ans avec enfants, et trop tôt pour ceux qui tardent à demander ; masse surestimée par l'absence de non-recours. Effet des anciennes règles sur le stock de 2020 : sens indéterminé.
- **Tests** : `legislation/agirc_arrco/tests/test_aa_reversion.catala_fr` (12 cas types) ; `tests/legislation/test_reversion_agirc_arrco.cpp` (mêmes cas, simulation, audit, invariants `PensionEndInconsistent` et `ReversionAgircArrcoWithoutMarriage`).
- **Depuis** : J3, tâche 8 ; réduit à la tâche 10 de J4 bis (majoration de 11,1 % du régime général).

### EAD-035 — ASPA : ressources, ouverture, demande

- **Référence** : CSS, art. L. 815-1 à L. 815-13, L. 816-2, R. 815-1, R. 815-22 à R. 815-29, R. 815-33, R. 815-42, D. 815-1 et D. 815-2 ([sources-J3.md](sources-J3.md), § 4).
- **Traitement** : simplification documentée.
- **Description** :
  - **pensions** (J4, tâche 10) : toutes les mensualités dues au 1er janvier comptent, tous régimes, réversions, secondes pensions, fractions de retraite progressive et majorations comprises, avant la réduction d'un cumul (R. 815-22 ; L. 161-22). Une pension publique suspendue en décembre pendant un cumul compte pour zéro (R. 815-42, al. 2). Une réversion suspendue ou éteinte compte pour zéro, un capital de la RAFP n'est pas une ressource ;
  - **patrimoine** : le droit ajoute aux ressources 3 % de la valeur des biens, hors résidence principale. Le modèle n'a pas de patrimoine. Un capital de la RAFP placé en ferait partie ;
  - **résidence** : la condition de résidence stable en France, au moins neuf mois par an, est supposée remplie par tous ;
  - **étrangers** (J5, tâche 10) : l'article L. 816-1 demande à un étranger dix ans de titre de séjour autorisant à travailler, sauf aux réfugiés, aux ressortissants de l'Union européenne et à d'autres cas. Le modèle ne connaît ni la nationalité, ni le titre : la condition n'est pas appliquée, et une personne arrivée après T0 peut recevoir l'ASPA dès le 1er janvier qui suit son arrivée (EAD-087) ;
  - **ouverture avant 65 ans** : appliquée aux inaptes et aux ex-invalides depuis la tâche 13 ter de J5, dès l'effet de leur pension du régime général (R. 815-1). Un inapte qui n'a pas de pension de ce régime attend 65 ans, comme celui qui a pris la sienne plus tôt pour carrière longue, et qui a l'âge de cette voie. L'ouverture à 62 ans des titulaires d'une retraite anticipée d'assuré handicapé reste absente ;
  - **retraité pour carrière longue** : 62 ans, si la retraite anticipée a pris effet à compter du 1er septembre 2023 (R. 815-1 ; circulaires CNAV n° 2023-14, § 6.1.2, et n° 2026-29, § 6.2). Appliqué depuis la tâche 0 de J5. Est titulaire d'une telle retraite qui est parti à une date que seule cette voie ouvrait (`persons::DepartAnticipe`), dans l'un ou l'autre régime ; les circulaires ne parlent que du régime général ;
  - **retraite progressive** : elle « n'ouvre pas droit » à l'ASPA (circulaires CNAV n° 2011-14 et n° 2018-31, § 2). Le modèle l'accorde dès 65 ans à qui en perçoit une fraction : 16 périodes d'allocation sur 8 548 à 10⁵ personnes (`TauxPlein`). Constaté à la tâche 0 de J5, non corrigé ;
  - **réexamen** (J3, tâche 10) : au 1er janvier seulement. Le droit ouvre l'allocation le mois qui suit la demande, et la révise dès que les ressources, le plafond ou la situation familiale changent. Ici, les 65 ans, un départ en retraite, un veuvage, une mise en couple ou la hausse du barème du 1er juillet 2022 attendent le 1er janvier suivant. Une réversion ouverte au 1er janvier après un décès de décembre n'est comptée qu'un an plus tard, comme une réversion publique qui reprend ce jour-là (EAD-053) ;
  - **demande** : faite dès l'ouverture du droit, ou jamais tant que le montant dû reste dans la même tranche. Qui ne la fait pas est imputé depuis la tâche 12 de J5 (EAD-091) ;
  - **période des ressources** : le droit compare au plafond les ressources des trois derniers mois, puis celles des douze derniers. Le modèle compte douze mois : la pension mensuelle de la date de calcul × 12, et les salaires de l'année civile écoulée. L'année qui suit un départ en retraite, l'ancien salaire compte donc encore en plus de la pension ;
  - **chômage** : l'indemnité de chômage n'est pas comptée, comme pour la réversion ; le modèle n'en calcule pas le montant ;
  - **stock de 2020** : les allocataires du 1/1/2020 sont recalculés avec la règle de cette date ; leur ancienneté n'est pas connue ;
  - **personnes sans carrière** : la règle les couvre. Depuis la tâche 7 de J5, 0,1 à 2 % des gens n'ont jamais cotisé, et 14 % n'ont aucune carrière avant une arrivée tardive (EAD-081) ;
  - **ressources exclues** (prestations familiales, aide au logement, etc.) : absentes du modèle ;
  - **succession** : la récupération sur l'actif net du défunt n'est pas calculée ;
  - **arrondi** : le montant mensuel est tronqué au centime, une seule fois, après le partage entre deux allocataires.
- **Justification** : le modèle ne connaît pas le patrimoine ; son bilan des revenus est annuel.
- **Biais attendu** : avant la tâche 12 de J5, allocataires surestimés faute de non-recours. Depuis, ils sont **sous-estimés** : 3,1 % des 65 ans et plus fin 2020, contre 4,2 % publiés. Le droit du modèle est donc trop rare, et non trop fréquent : ni inaptes (jusqu'à la tâche 13 ter de J5), ni allocation supplémentaire d'avant 2007 (comprise dans le chiffre publié), ni, sans doute, assez de très petites pensions. L'absence de patrimoine et de condition de séjour joue en sens inverse. Les **pensions étrangères** des personnes arrivées après T0 ne sont pas comptées : elles sont les trois quarts des ayants droit et des allocataires en 2070, et leur nombre est surestimé. Après une baisse récente de revenus, droit ouvert trop tard ; ouverture à 65 ans et révisions retardées de six mois en moyenne, dans les deux sens. Un chômeur indemnisé peut recevoir l'ASPA à tort. Sans la condition de dix ans, 5 % des allocataires et 11 à 15 % de la masse de l'ASPA, de 2030 à 2070, vont à des personnes arrivées depuis moins de dix ans : c'est un maximum, à cause des exceptions. À 10⁵ personnes, `TauxPlein`, 7,7 % des 65 ans et plus sont allocataires fin 2020 (19,7 % avant la tâche 8 de J5, quand 77 % d'entre eux vivaient seuls), contre 4 à 5 % en réalité. Ces chiffres sont d'avant le non-recours ; les effectifs depuis la tâche 12 sont à EAD-091.
- **Tests** : `legislation/commun/tests/test_aspa.catala_fr` (quatorze cas types) ; `tests/legislation/test_aspa.cpp` (mêmes cas dans les deux backends, leviers, erreurs, balayage du plafond, barème projeté, tri natif) ; `tests/legislation/test_aspa_simulation.cpp` (foyers examinés, allocation qui cesse et reprend, veuvage, décès, échec, réforme, carrière longue, audit) ; `tests/engine/test_simulate_full.cpp` (situations présentes sur 10⁴ personnes) ; `tests/legislation/test_ressources_reversion.cpp` (veuve polypensionnée, réversion ou pension suspendue et capitaux écartés, seconde pension, fraction).
- **Depuis** : J3, tâche 9 ; appelée par la simulation depuis la tâche 10 ; ressources vérifiées à la tâche 10 de J4 ; carrières longues à la tâche 0 de J5 ; étrangers à la tâche 10.

### EAD-036 — Fonction publique : versant imputé selon le diplôme et la génération, sans mobilité

- **Référence** : CPCMR, art. L. 2 (non lu) ; décret n° 2003-1306 du 26 décembre 2003 (CNRACL), champ d'application (non lu).
- **Traitement** : imputation stochastique.
- **Description** : le modèle connaît l'emploi public et sa catégorie (sédentaire, active), pas l'employeur. Chaque personne reçoit, avec sa première année de services, un versant : l'État (SRE), ou la territoriale et l'hospitalière réunies (CNRACL). Tirage unique, sur un flux de nombres aléatoires dédié (`StreamId::VersantFp`), fonction de la graine, de la réplication et de la personne seulement : il est le même dans la référence et dans une réforme. Le versant ne change plus ensuite. En droit, chaque emploi relève de son régime, et un agent peut en changer. La probabilité dépend du diplôme (63 % à l'État avec un diplôme du supérieur, 17 % sans) et de la génération : la cote est multipliée par 7 avant la génération 1945, par 1 à partir de 1965. Ni le sexe, ni la catégorie active n'y entrent. La catégorie active est, elle, un état d'épisode : le générateur, puis les transitions du marché du travail la tirent avec des probabilités en partie arbitraires ([sources-J5.md](sources-J5.md), § 10) : un cinquième des entrées, sans passage direct d'une catégorie à l'autre. Un agent passe donc d'une catégorie à l'autre sans changer de corps ni d'emploi au sens du droit.
- **Justification** : les deux régimes ont les mêmes règles de pension ; leur différence ne passe, dans le modèle, que par la part des primes (EAD-037).
- **Source** : effectifs de fonctionnaires civils par catégorie (DGAFP, *Rapport annuel*, édition 2026 ; `params/fonction_publique.csv`). La catégorie B est partagée par moitié entre diplômés et non-diplômés du supérieur : hypothèse. Générations : part du SRE dans les retraités de droit direct, par âge, au 31 décembre 2019 (DREES, EACR).
- **Biais attendu** : part du SRE parmi les retraités de la fonction publique au 31 décembre 2019, modèle puis DREES : 67 et 66 % pour les générations d'avant 1945, 56 et 57 % autour de 1950, 42 et 45 % pour 1955-1957. La part des femmes et celle des hommes sont justes aussi, sans être réglées. Les retraités de la fonction publique restent trop peu nombreux dans les générations anciennes : 13 à 15 % de ceux du régime général, contre 17 à 20 %.
- **Tests** : `tests/legislation/test_fonction_publique.cpp`, « tirage du versant » (fréquence, réplications), « le versant suit la graine et la réplication, et ne change plus », « versants communs à deux scénarios » ; invariant `VersantMismatch`.
- **Depuis** : J4, tâche 3.

### EAD-037 — Fonction publique : part des primes selon le versant, le diplôme et le salaire

- **Référence** : CPCMR, art. L. 15 (traitement soumis à retenue) ; décret CNRACL, art. 17 ([sources-J4.md](sources-J4.md), § 2).
- **Traitement** : simplification documentée.
- **Description** : le salaire du modèle est un brut total. Le traitement, seule base de la pension, en est une part qui dépend du versant, du diplôme et du rang de la personne dans l'échelle des salaires : 64 à 80 % à l'État, 73 à 78 % à la CNRACL. Une personne garde la même part toute sa vie. En réalité, elle varie selon le corps, le grade et l'ancienneté. La nouvelle bonification indiciaire (NBI) est comptée dans les primes, alors qu'elle ouvre droit à pension.
- **Justification** : la source ne donne que des moyennes par versant et par catégorie. Le rang vient de l'écart permanent de salaire (`persons::EffetSalaire`) : aucun tirage de plus.
- **Biais attendu** : traitement sous-estimé des bénéficiaires de la NBI ; dispersion des taux de remplacement sous-estimée. Parts de 2024 appliquées au passé, où les primes pesaient sans doute moins : traitements anciens sous-estimés (sens supposé, non mesuré). Des traitements trop bas portent aussi trop de pensions au minimum garanti (EAD-050).
- **Tests** : `tests/legislation/test_fonction_publique.cpp`, « traitement compris dans le salaire » et « rejeu de carrières construites à la main » ; `tests/legislation/test_baremes_fp.cpp` (parts chargées).
- **Depuis** : J4, tâche 3.

### EAD-038 — Fonction publique : services en jours calendaires, à temps plein hors retraite progressive

- **Référence** : CPCMR, art. L. 5, L. 9, L. 11, R. 26 et R. 26 bis ; décret CNRACL, art. 8, 11, 13, 16 et 20 ([sources-J4.md](sources-J4.md), § 2).
- **Traitement** : simplification documentée.
- **Description** : tout jour d'un épisode d'emploi public est un jour de services effectifs.
  - **temps partiel** : seulement celui d'une retraite progressive. Comme en droit, ses jours comptent en entier dans la durée d'assurance et dans les durées minimales de services, et au prorata de la quotité dans les services liquidés (`droits_fp::JoursLiquidables`) ; le traitement de la pension est ramené au temps complet (`droits_fp::TraitementTempsPlein`, L. 15). Tout autre agent est à temps plein. Personne ne surcotise pour que ses services comptent en entier (règles non lues) ;
  - **congés et interruptions** : les périodes sans services admises par la loi (congé parental, par exemple) sont absentes ; une maladie ou un chômage est un épisode à part, sans service ;
  - **services validés, services militaires et années d'études rachetées** : absents ;
  - **contractuels** : non distingués, ils comptent comme fonctionnaires (EAD-016) ;
  - **décompte** de la durée d'assurance : jours calendaires de l'année civile, 365 ou 366, convertis à raison de 90 jours par trimestre, un reste de 45 jours comptant pour un trimestre. Le décompte final des trimestres liquidables, sur toute la carrière, est dans EAD-041. Les services de l'année du départ s'arrêtent à la veille de la date d'effet.
- **Justification** : le moteur ne connaît ni motif d'interruption, ni statut, et ne tire de quotité que pour une retraite progressive ou un emploi de retraité.
- **Biais attendu** : services liquidés surestimés pour les agents à temps partiel hors retraite progressive, surtout des femmes ; sous-estimés pour ceux qui ont des services validés ou des congés assimilés. Une maladie sort un fonctionnaire de ses services, alors qu'il reste en position d'activité : durée publique sous-estimée.
- **Tests** : `legislation/fonction_publique/tests/test_fp_acquisition.catala_fr` (trois cas types) ; `tests/legislation/test_fonction_publique.cpp` (mêmes cas dans les deux backends, lot, rejeu à la main) ; invariants `DroitsFp*` et audit (`tests/population/test_validate_droits.cpp`, `test_replay.cpp`) ; temps partiel : `tests/engine/test_bilan.cpp`, et cas R4 dans `tests/legislation/test_pension_publique.cpp`.
- **Depuis** : J4, tâche 3 ; revu à la tâche 9 de J4 bis.

### EAD-039 — Dates d'effet : demande immédiate, régime général attendu jusqu'au taux plein

- **Référence** : CPCMR, art. L. 90 : pension due le premier jour du mois qui suit la cessation d'activité ([sources-J4.md](sources-J4.md), § 2). CSS, art. L. 815-5 : l'ASPA suppose que toutes les pensions aient été demandées ([sources-J3.md](sources-J3.md), § 4).
- **Traitement** : hypothèse de comportement.
- **Description** : le droit fixe la date d'effet d'une pension d'après la demande. Le modèle n'a pas de demandes ; il suppose :
  - **au départ** : la pension d'un régime public de base est demandée aussitôt, et prend effet ce jour-là ;
  - **régime général et Agirc-Arrco, `ValeurOption`** (J5, tâche 11) : effet au départ dès que le droit y est ouvert, même avec une décote. La personne a comparé toutes ses pensions à cette date, décote comprise ; les lui faire attendre contredirait son choix, et suspendrait sa pension publique en cas de cumul. Si le droit n'est pas ouvert au départ (catégorie active), même règle que ci-dessous ;
  - **régime général et Agirc-Arrco, autres modules** : sans pension publique, effet au départ. Avec une pension publique, premier jour du mois où la personne a le taux plein au régime général, au départ ou après, par carrière longue s'il le faut (EAD-056), au plus tard à 67 ans. Personne ne choisit de liquider plus tôt avec une décote, ni plus tard. L'année du départ, la date est planifiée sur une carrière en partie projetée : si les faits la démentent, la liquidation applique la décote exacte ;
  - **aucun droit après le départ** : un emploi repris entre le départ et cet effet ne compte ni au régime général ni ailleurs, et ne déplace pas l'effet (J4 bis, tâche 4). C'est la règle : la première pension de base arrête les droits dans tous les régimes (L. 161-22-1), sauf cumul intégral, que cette personne n'a pas tant qu'il lui reste une pension à demander ;
  - **cumul** : après l'âge légal, les nouvelles règles suspendent la pension de base d'un retraité qui travaille tant qu'il lui reste une pension à demander (L. 161-22, II, 3°). Le modèle le fait, y compris le mois où cette pension prend effet (D. 161-2-7) ; mais en droit, la personne la demanderait sans doute plutôt que de perdre sa pension publique (J4 bis, tâche 6) ;
  - **ASPA** : entre les deux dates, une personne de 65 ans ou plus peut recevoir l'allocation sans avoir demandé sa pension du régime général. En droit, elle devrait la demander, avec sa décote ;
  - **horizon** : une pension dont l'effet dépasse la dernière année simulée n'apparaît dans aucune sortie ;
  - **décès entre les deux dates** : aucune pension propre au régime général. Les réversions se calculent sur les droits acquis au décès, comme pour un assuré mort sans pension (EAD-028, EAD-034).
- **Justification** : un polypensionné parti tôt (catégorie active) n'a pas intérêt, en général, à une décote définitive au régime général. Le modèle n'a pas de comportement de demande, et `HasardCale` ne porte que sur le départ.
- **Biais attendu** : pensions du régime général des polypensionnés un peu surestimées, et servies trop tard, pour ceux qui les demandent en réalité avant le taux plein. ASPA surestimée entre 65 et 67 ans, et pas pour peu de personnes : à 10⁵ personnes, de 2021 à 2070, 10 % des années d'allocation (2 203 sur 22 786, 1 184 personnes) tombent entre le départ et l'effet au régime général avec `TauxPlein`, 21 % avec `HasardCale` (mesure de la tâche 10 de J4). Depuis la tâche 6 de J4, un dixième des polypensionnés attend ainsi sa pension du régime général (3 133 sur 29 818 départs simulés avec `TauxPlein`, 4,5 ans en moyenne, 10 au plus). **Suspensions** (J4 bis, tâche 6 ; 10⁵ personnes, 2020-2070, départs dès 2027) : 471 anciens agents publics voient leur pension suspendue avec `TauxPlein`, soit 13 % de ceux qui attendent le régime général (3 557), pendant 19 mois en moyenne ; 1 258 sur 11 327 avec `HasardCale` (11 %, 15 mois). C'est 21,5 et 33,5 M€ de pensions non versées en euros courants, de 15 à 22 % de tout ce que le cumul retient : ces suspensions sont surestimées.
- **Tests** : `tests/engine/test_effet_rg.cpp` (rejeu, horizon, projection, décès, balayage des douze mois, audit) ; `tests/legislation/test_reversion_simulation.cpp` (décès entre le départ et l'effet, bénéficiaire en attente) ; `tests/output/test_paired.cpp` et `test_regimes.cpp` (sorties) ; `tests/legislation/test_cumul_simulation.cpp` (pension publique suspendue pendant l'attente) ; invariants `PlannedEffetRgInvalid`, `RetirementWithoutPension` et `PensionWithoutRetirement`.
- **Depuis** : J4, tâche 4 ; avec effet depuis la tâche 6 ; suspension depuis la tâche 6 de J4 bis ; effet au départ avec `ValeurOption` depuis la tâche 11 de J5.

### EAD-040 — Coordination du régime général et de la fonction publique

- **Référence** : CPCMR, art. L. 4, R. 4-1, L. 12, L. 12 bis, R. 13 et L. 65 ; décret CNRACL, art. 15, 21 et 64 ; CSS, art. D. 173-15, D. 173-16 et R. 173-15 ([sources-J4.md](sources-J4.md), § 2, 5 et 6).
- **Traitement** : simplifications documentées.
- **Description** :
  - **interruption d'activité** : pour un enfant né avant 2004, la bonification publique suppose au moins deux mois d'interruption ou de réduction d'activité. Le modèle la tient pour acquise à la mère, et ne l'accorde jamais au père. Entre deux mères, c'est la première inscrite (EAD-021) ;
  - **deux ans de services** : 730 jours calendaires. Deux années qui contiennent un 29 février en font 731 : le droit est ouvert à tort à qui il manque un seul jour. Pour qui a quitté la fonction publique avant 2011, **quinze ans** : 5 478 jours, soit quinze années qui contiennent trois 29 février ; certaines en contiennent quatre, avec le même jour d'écart. La date qui sépare les deux règles, celle de la radiation des cadres, est dans EAD-076 ;
  - **rétablissement au régime général** : le traitement de chaque année est porté au compte de cette année. Le droit calcule les cotisations sur les derniers émoluments, pour toute la période. Les règles de l'Ircantec, qui reçoit la part complémentaire, sont absentes ;
  - **enfant que le régime public ne prend pas** (père, enfant né dès 2004 avant le recrutement) : le régime général applique ses propres règles. C'est une lecture de R. 173-15, qui donne une priorité et non une exclusivité ; la CNAV ne l'a pas confirmée ;
  - **mère sans affiliation au régime général** : une personne qui n'a que des services publics ne reçoit aucune pension du régime général, même quand celui-ci aurait pu lui attribuer des trimestres pour enfant ;
  - **fin du compte** : les services publics comptent jusqu'à la veille du départ, alors que le compte du régime général s'arrête au trimestre civil qui précède l'effet (R. 351-1 CSS). Chaque régime garde sa règle, donc un trimestre de l'année du départ peut compter au public et pas au privé.
- **Justification** : la population ne connaît pas les interruptions d'activité. Reporter le dernier traitement demanderait de le ramener au niveau de chaque année, pour moins de deux ans de carrière, quinze pour qui a quitté la fonction publique avant 2011.
- **Biais attendu** : droits publics des mères un peu surestimés, ceux des pères sous-estimés. Rétablissement : effet négligeable pour qui a quitté la fonction publique depuis 2011 ; pour les autres, jusqu'à quinze ans de carrière, pension du régime général sous-estimée quand le traitement a progressé plus vite que les salaires portés au compte, et retraite complémentaire de l'Ircantec absente pour ces années ; non mesuré.
- **Tests** : `legislation/fonction_publique/tests/test_fp_coordination.catala_fr` ; `tests/legislation/test_carriere_effective.cpp` ; `tests/legislation/test_pension_publique.cpp` (rétablissement, réversion d'un défunt polypensionné, conservation des jours).
- **Depuis** : J4, tâche 5 ; avec effet depuis la tâche 6.

### EAD-041 — Pension publique : trimestres liquidables et services actifs, en jours calendaires

- **Référence** : CPCMR, art. L. 13, L. 24, I, 1° et R. 26 ; décret CNRACL, art. 16, II et 25 ([sources-J4.md](sources-J4.md), § 2).
- **Traitement** : simplification documentée.
- **Description** :
  - **décompte final** : le droit néglige une fraction de trimestre inférieure à 45 jours et compte les autres pour un trimestre, sans dire comment se convertissent les jours. Le modèle additionne les jours calendaires de toute la carrière, les convertit au rythme de 16 trimestres pour 1 461 jours et arrondit au plus proche. Le reste qui compte est donc de 46 jours calendaires, la moitié d'un trimestre moyen, et non de 45 jours sur 90. Diviser les jours calendaires par 90 donnerait deux trimestres de trop en 32 ans ;
  - **dix-sept ans de services actifs** : 6 209 jours calendaires, soit dix-sept années qui contiennent quatre 29 février. Celles qui en contiennent cinq font 6 210 jours : le droit est ouvert à tort à qui il manque un seul jour ;
  - **de quinze à dix-sept ans** (décret n° 2011-2103, art. 6, et son équivalent à la CNRACL) : 5 478 jours si les quinze ans sont atteints avant le 1er juillet 2011, puis 5 598, 5 751, 5 903, 6 056 et 6 209. Les mois ajoutés sont convertis au même rythme. La date des quinze ans est lue dans les épisodes de carrière ; pour une population sans épisode de catégorie active, elle est inconnue et les dix-sept ans s'appliquent ;
  - **deux décomptes** : une carrière commencée ou finie en cours d'année peut avoir un trimestre de plus ou de moins dans les trimestres liquidables que dans la durée d'assurance, comptée par année civile (EAD-038).
- **Justification** : des années entières de services donnent quatre trimestres chacune, et le résultat ne dépend pas de la place des années bissextiles.
- **Biais attendu** : au plus un trimestre, dans les deux sens, soit 0,4 % d'une pension pleine.
- **Tests** : `test_fp_liquidation.catala_fr` (cas 1, 2 et 6) ; `tests/legislation/test_liquidation_fp.cpp`.
- **Depuis** : J4, tâche 6.

### EAD-042 — Pension publique : traitement de la dernière année

- **Référence** : CPCMR, art. L. 15 et L. 25 ; décret CNRACL, art. 17 ([sources-J4.md](sources-J4.md), § 2).
- **Traitement** : simplification documentée.
- **Description** : le droit retient le traitement de l'indice détenu depuis six mois au moins à la cessation des services. Le modèle retient le traitement perçu dans la dernière année civile de services, ramené à une année pleine au prorata des jours. Un changement de salaire au cours de cette année, ou un réemploi de quelques semaines, entre donc dans la pension. Après une cessation anticipée, le traitement suit la revalorisation des pensions publiques (L. 25 et L. 16), au millième : point d'indice avant 2004, taux publiés jusqu'en 2019 ; depuis 2020, coefficients des salaires du régime général, aux mêmes taux et aux mêmes dates. Une revalorisation du jour même de la cessation est comptée, sauf si la pension prend effet dans le mois.
- **Justification** : le modèle n'a ni indice, ni grade ; un salaire du modèle suit l'évolution du salaire moyen et un profil par âge, le même que dans le privé, plat après 55 ans. La part des primes est dans EAD-037.
- **Biais attendu** : faible pour une fin de carrière stable ; de signe indéterminé après une reprise d'emploi récente. Pour le contrefactuel `scenarios/fp_traitement_reference.toml` (moyenne des 25 meilleures années), il a baissé avec le profil par âge de la tâche 7 de J5 : le dernier traitement dépasse maintenant la moyenne des 25 meilleures années. Il en reste : l'avancement des fonctionnaires continue après 55 ans.
- **Tests** : `test_fp_liquidation.catala_fr` (cas 1 et 7) ; `tests/legislation/test_liquidation_fp.cpp`, « traitement revalorisé après une radiation anticipée ».
- **Depuis** : J4, tâche 6.

### EAD-043 — Pension publique : majoration pour enfants

- **Référence** : CPCMR, art. L. 18 ; décret CNRACL, art. 24 ([sources-J4.md](sources-J4.md), § 2).
- **Traitement** : simplification documentée.
- **Description** : le droit demande d'avoir élevé les enfants neuf ans avant leur seizième anniversaire, et ne verse la majoration qu'à partir de cet âge. Le modèle compte les enfants élevés par la personne (`filiations::Upbringing`) et nés avant la date d'effet, quel que soit leur âge, et verse la majoration dès cette date, sans la réviser ensuite. Les enfants du conjoint, que le droit retient aussi, ne comptent pas (comme EAD-022).
- **Justification** : la population ne date pas l'éducation d'un enfant. La pension reste recalculable à partir de faits antérieurs à sa date d'effet (comme EAD-023).
- **Biais attendu** : majoration versée trop tôt aux actifs partis avant les seize ans de leur troisième enfant ; sous-estimée pour les familles recomposées.
- **Tests** : `test_fp_liquidation.catala_fr` (cas 7) ; `tests/legislation/test_liquidation_fp.cpp`.
- **Depuis** : J4, tâche 6.

### EAD-044 — Départ d'un polypensionné : la pension publique décide

- **Référence** : CPCMR, art. L. 4, L. 24 et L. 25 ; décret CNRACL, art. 25 ([sources-J4.md](sources-J4.md), § 2). Aucun texte n'oblige à demander une pension dès l'ouverture du droit.
- **Traitement** : hypothèse de comportement.
- **Description** : dès deux ans de services publics à la date essayée (quinze pour qui a quitté la fonction publique avant 2011, EAD-076), les modules de départ lisent l'âge d'ouverture et le taux de la pension publique seule. Le régime général suit, à sa propre date (EAD-039). Conséquences :
  - **ancien actif passé au privé** (J4 bis, tâche 3) : avec dix-sept ans de services actifs, le droit public s'ouvre avant l'âge légal, quel que soit l'emploi occupé ensuite. Tant que la situation en cours, à la fin de l'année précédente, est un emploi privé, il ne demande rien avant l'âge légal de droit commun, sauf s'il peut partir pour carrière longue. En droit, il peut toucher sa pension publique et garder son emploi privé ; à partir de 2027, elle serait réduite de tout son salaire avant l'âge légal. Un départ déjà planifié n'est pas remis en cause par un emploi privé trouvé entre-temps ;
  - **projection de l'année du départ** : les jours de services projetés comptent comme sédentaires pour les dix-sept ans. Un actif qui les atteint en cours d'année part donc au plus tôt en janvier de l'année suivante.
- **Justification** : une seule règle pour tous les modules, sans arbitrage entre régimes. Le report est une hypothèse de comportement du plan de J4 bis ; il ne porte pas sur les agents sans emploi, qui n'ont pas de salaire à perdre.
- **Mesure** (10⁵ personnes, 2020-2070, droit en vigueur, avant l'ouverture des carrières longues) : avec `TauxPlein`, 3 928 départs sur 45 814 ont dix-sept ans de services actifs. Parmi eux, 907 partent d'un emploi privé, à 63,5 ans en moyenne, dont 52 avant l'âge légal (emploi privé pris l'année du départ). Avant ce report : 1 069, à 61,5 ans, dont 1 068 avant l'âge légal. `HasardCale` : 897, à 63,8 ans, dont 65 avant l'âge légal. Population synthétique, non calée.
- **Biais attendu** : pension publique anticipée perdue pour les anciens actifs en emploi privé, 2 % des départs ; en droit, certains la cumuleraient. Pour les autres polypensionnés, sens indéterminé.
- **Tests** : `tests/legislation/test_pension_publique.cpp`, « la catégorie active attend les dix-sept ans révolus au 31 décembre », « l'ancien agent actif en emploi privé attend l'âge légal » et cas de départ ; `tests/engine/test_departure.cpp` ; `tests/engine/test_hasard_cale.cpp`.
- **Depuis** : J4, tâche 6.

### EAD-045 — RAFP : pas d'ouverture anticipée

- **Référence** : décret n° 2004-569, art. 6 ; projet de loi de finances pour 2027, art. 72 ([sources-J4.md](sources-J4.md), § 6, g).
- **Traitement** : règle non modélisée, non promulguée au 28/12/2026.
- **Description** : la retraite additionnelle s'ouvre à l'âge légal de droit commun, au plus tôt. L'article 72 du projet de loi de finances pour 2027 permettrait à l'agent parti plus tôt de la demander dès son départ, sur option et avec une décote, à partir du 1/7/2027. Adopté le 18/12/2026, il est contesté devant le Conseil constitutionnel, dont la décision (n° 2026-919 DC) n'est pas publiée au 28/12/2026.
- **Justification** : le modèle applique le droit promulgué. L'option demanderait aussi une hypothèse de comportement et un barème de décote, qui n'est pas publié.
- **Biais attendu** : nul en droit constant. Si l'article est promulgué, prestations servies plus tard et plus élevées que la loi ne le permet, pour les seuls agents partis avant l'âge légal.
- **Tests** : `test_fp_rafp.catala_fr` (cas P2) ; `tests/legislation/test_rafp.cpp`, « date d'effet ».
- **Depuis** : J4, tâche 7.

### EAD-046 — RAFP : assiette toujours au plafond

- **Référence** : décret n° 2004-569, art. 2 et 3 ([sources-J4.md](sources-J4.md), § 3 et 7).
- **Traitement** : conséquence d'une imputation (EAD-037).
- **Description** : l'assiette est faite des primes, dans la limite de 20 % du traitement. La plus faible part de primes du modèle, celle des enseignants, est de 19,6 % du salaire, soit 24,4 % du traitement : elle dépasse la limite. Tous les agents cotisent donc sur 20 % de leur traitement. Le plafond s'apprécie sur l'année civile, comme dans le droit.
- **Justification** : confirmée à la tâche 7 de J5 pour la moyenne de chaque catégorie, dans les trois versants (DGAFP, 2024). La dispersion autour de ces moyennes n'est pas publiée.
- **Biais attendu** : points un peu surestimés pour les agents qui ont peu de primes. Part des rentes parmi les prestations de 2025, à 10⁵ personnes : 87 % (sur 106), contre 66,7 % observés et 34 % avant la tâche 7 de J5. Les carrières publiques, trop courtes avant, sont maintenant plutôt trop longues, ou trop peu d'agents quittent la fonction publique tôt.
- **Tests** : `test_fp_rafp.catala_fr` (cas P4, au plafond et en dessous) ; `tests/legislation/test_rafp.cpp` ; `tests/legislation/test_fonction_publique.cpp`, « lot d'acquisition ».
- **Depuis** : J4, tâche 7.

### EAD-047 — RAFP : arrondi des points

- **Référence** : décret n° 2004-569, art. 5 ([sources-J4.md](sources-J4.md), § 3).
- **Traitement** : point de droit non établi.
- **Description** : aucun texte lu ne fixe l'arrondi des points. Le modèle arrondit ceux de chaque année au centième le plus proche, comme les points Agirc-Arrco. L'assiette et la cotisation sont arrondies au centime.
- **Justification** : même unité que l'autre régime en points.
- **Biais attendu** : au plus 0,005 point par an, soit moins d'un centime de rente par mois sur une carrière. Une personne à quelques centièmes du seuil de 5 125 points peut changer de forme de prestation.
- **Tests** : `test_fp_rafp.catala_fr` (cas P4 et seuil).
- **Depuis** : J4, tâche 7.

### EAD-048 — RAFP : capital versé en une fois

- **Référence** : décret n° 2004-569, art. 9 ; délibération n° 7 du 8/2/2024 ([sources-J4.md](sources-J4.md), § 3).
- **Traitement** : simplification documentée.
- **Description** : de 4 900 à 5 124 points, le droit verse le capital par fractions : quatre mois de rente à la date d'effet, le solde le cinquième mois, au plus tard le seizième. Le modèle verse tout à la date d'effet, dans `pensions::Capital`.
- **Justification** : le total est le même ; seule change l'année d'une partie du versement.
- **Biais attendu** : nul sur le total ; versement avancé de quelques mois, pour 2 % des prestations simulées.
- **Tests** : `test_fp_rafp.catala_fr` (cas du seuil) ; `tests/legislation/test_rafp.cpp`.
- **Depuis** : J4, tâche 7.

### EAD-049 — RAFP : demandée dès l'ouverture du droit, liquidée une seule fois

- **Référence** : décret n° 2004-569, art. 6 à 8 ; arrêté du 26/11/2004, art. 2 ([sources-J4.md](sources-J4.md), § 3).
- **Traitement** : hypothèses de comportement et simplifications.
- **Description** :
  - **demande** : la prestation prend effet le premier 1er du mois où l'agent, déjà parti, a l'âge légal. En droit, elle suppose une demande, et attendre augmente la majoration (4 % à 63 ans, 22 % à 67 ans) ;
  - **majoration** : interpolée au mois entre deux âges publiés, comme dans les exemples de l'ERAFP. L'arrondi au centième est supposé : il est établi pour la conversion en capital, pas pour la majoration ;
  - **liquidation provisoire** : la valeur du point et les points de la dernière année sont tenus pour connus à la date d'effet. Le droit liquide d'abord provisoirement, puis régularise ;
  - **agent rétabli au régime général** (moins de deux ans de services, ou de quinze s'il est parti avant 2011) : il garde ses points et les liquide avec la pension de ce régime (art. 6). Le modèle suppose que la caisse l'applique ;
  - **décès avant la date d'effet** : aucune prestation ; les points restent dans `DroitsFp`, pour la réversion, qui passe par une liquidation fictive (`Fp_reversion`).
- **Justification** : comme pour l'Agirc-Arrco, aucun arbitrage sur la date de demande. Un agent sédentaire parti à l'âge légal n'a rien à attendre.
- **Biais attendu** : montants sous-estimés et prestations avancées, si une partie des agents diffère sa demande. L'arrondi de la majoration joue sur 0,5 % du montant au plus.
- **Tests** : `test_fp_rafp.catala_fr` (cas P2 et P5) ; `tests/legislation/test_rafp.cpp`, « date d'effet », « rejeu » et « simulation ».
- **Depuis** : J4, tâche 7.

### EAD-050 — Fonction publique : minimum garanti sans écrêtement

- **Référence** : CPCMR, art. L. 17 (LEGIARTI000048697797) et L. 18 ; décret CNRACL, art. 22 (LEGIARTI000050941662) ([sources-J4.md](sources-J4.md), § 4).
- **Traitement** : simplification documentée.
- **Description** :
  - **écrêtement** : la loi réduit le minimum garanti quand le total des pensions personnelles dépasse un montant fixé par décret, et ne le donne qu'à l'agent qui a demandé toutes ses pensions. Ce décret n'est pas paru : le modèle n'applique ni l'un, ni l'autre, comme les régimes ;
  - **services effectifs** : le nombre de trimestres du décompte final (EAD-041), sans aucune bonification depuis 2009 ; avant, celles pour enfants comptent dans la limite de l'année (loi n° 2003-775, art. 66, V). Le droit y ajoute les bénéfices de campagne, absents du modèle ;
  - **lecture au trimestre** : le texte donne des points par année. Le modèle les divise par quatre, ce que confirme la table publiée par le service des retraites de l'État ;
  - **invalidité** : barème particulier du c, hors champ (EAD-006) ;
  - **majoration pour enfants** : L. 18 limite la pension majorée au traitement, L. 17 garantit un minimum, et aucun texte lu ne règle leur conflit. Quand le minimum dépasse le traitement, le modèle sert le minimum, sans majoration. Quand la limite réduit une pension avec surcote jusqu'à ce minimum, la colonne du complément reste nulle ;
  - **valeurs** : voir EAD-015 ; indice de 2003 : EAD-077.
- **Justification** : l'écrêtement n'a pas de montant à appliquer. Les autres cas sont rares ou hors du champ.
- **Biais attendu** : mesuré à 10⁵ personnes, `TauxPlein`, pensions prises de 2021 à 2023 : 20 % au minimum à l'État (observé : 4 %) et 21 % à la CNRACL (observé : 25 %), contre 55 et 58 % avant la tâche 7 de J5. À l'État, l'excès vient des carrières de moins de 25 ans et des agents sans diplôme du supérieur, un tiers des nouveaux retraités du modèle.
- **Tests** : `test_fp_liquidation.catala_fr` (cas 8) ; `tests/legislation/test_liquidation_fp.cpp`, « minimum garanti » ; `tests/legislation/test_native_liquidation_fp.cpp`, « pensions proches du minimum » ; `tests/legislation/test_pension_publique.cpp` ; invariant `PensionMinimumInconsistent`.
- **Depuis** : J4, tâche 8.

### EAD-051 — Réversion publique : fonctionnaire mort sans pension

- **Référence** : CPCMR, art. L. 38 (LEGIARTI000053549564), L. 39 (LEGIARTI000006362768), L. 14, I et L. 17 ; décret CNRACL, art. 20, III, 40 et 41 ([sources-J4.md](sources-J4.md), § 5).
- **Traitement** : simplification documentée.
- **Description** : la réversion est la moitié de la pension que le défunt « aurait pu obtenir au jour de son décès ».
  - **date** : cette pension est liquidée le premier jour du mois qui suit le décès, comme la réversion, sur les services et la durée d'assurance acquis au décès. Ni condition d'âge, ni décote ;
  - **minimum garanti** : la condition de L. 17, depuis 2011, est appliquée à la lettre. Le minimum n'est donné que si le défunt avait la durée requise ou l'âge d'annulation de la décote, bien que la décote soit écartée. Aucun texte lu ne traite ce cas ;
  - **durée requise d'un agent mort avant 60 ans** : celle de sa génération. À la lettre, quand la pension peut être liquidée avant 60 ans, la durée est celle des fonctionnaires qui ont 60 ans l'année où elle peut l'être (loi n° 2003-775, art. 5, VI ; loi n° 2023-270, art. 10, XXIV, C). Pour une mort en service, ce serait l'année du décès, donc une durée souvent plus courte. Lecture non confirmée, repérée à la tâche 3 de J4 bis ;
  - **mort en activité** : elle relève du b de L. 39, qui demande seulement un mariage antérieur au décès. Le droit la traite par l'invalidité, dont le reste (rente, taux garanti) est hors champ (EAD-006) ;
  - **moins de deux ans de services**, ou de quinze pour qui est mort ou parti avant 2011 (EAD-076) : pas de pension possible, donc pas de réversion publique. Les services sont rétablis au régime général, dont la réversion les compte (EAD-040). Le droit ouvre pourtant la pension sans condition de durée à l'agent radié pour invalidité (L. 4, 2°), régime dont relève la mort en activité : avant 2011, l'écart porte sur toutes les morts en activité avant quinze ans de services ;
  - **divorcé d'un agent encore en poste** : les services depuis le mariage sont comptés jusqu'à la fin de l'activité, même après le divorce, comme l'écrit L. 39 ;
  - **enfant posthume** : né après la date d'effet, il ne remplit pas la condition de L. 39, que le droit lui reconnaîtrait.
- **Justification** : lecture littérale, faute de doctrine lue.
- **Biais attendu** : réversion publique sous-estimée pour les décès précoces, surtout avant 2011, en partie compensée par celle du régime général ; non mesuré.
- **Tests** : `test_fp_liquidation.catala_fr` (cas 9), `test_fp_reversion.catala_fr` (cas 3) ; `tests/legislation/test_liquidation_fp.cpp`, « fonctionnaire mort sans pension » ; `tests/legislation/test_reversion_publique.cpp`, « mort en activité », « moins de deux ans ».
- **Depuis** : J4, tâche 9.

### EAD-052 — Réversion publique et RAFP : orphelins non calculés

- **Référence** : CPCMR, art. L. 40 (LEGIARTI000025076827), L. 43 et L. 88 ; décret CNRACL, art. 42 et 44 ; décret RAFP, art. 10 (LEGIARTI000036070850).
- **Traitement** : simplification documentée.
- **Description** : le droit donne à chaque orphelin de moins de 21 ans 10 % de la pension, et 10 % de la prestation RAFP. À la pension publique, les orphelins d'une union dont l'autre parent n'a pas droit à réversion comptent aussi pour un « lit » dans le partage (L. 43). Le modèle ne calcule aucune pension d'orphelin : les conjoints se partagent toute la réversion, et la limite de la CNRACL (50 % du traitement pour tous les ayants cause) ne tient compte que d'eux.
- **Justification** : pensions temporaires, de personnes hors du champ du modèle.
- **Biais attendu** : masse des pensions d'ayants cause un peu sous-estimée ; réversion des conjoints surestimée quand un autre lit n'est représenté que par des orphelins, ou quand la limite de la CNRACL joue avec des orphelins.
- **Tests** : aucun, faute de calcul.
- **Depuis** : J4, tâche 9.

### EAD-053 — Réversion publique et RAFP : vie en couple et calendrier

- **Référence** : CPCMR, art. L. 44 (LEGIARTI000006362774), L. 46 (LEGIARTI000025076807) et L. 90 ; décret CNRACL, art. 45, 47 (LEGIARTI000030188528) et 59 ; arrêté RAFP, art. 4 (LEGIARTI000019412507).
- **Traitement** : simplification documentée.
- **Description** :
  - **unions** : le droit suspend la réversion pour un nouveau mariage ou un « concubinage notoire ». Toute union du modèle compte, mariée ou non, dès son premier mois ;
  - **mois entiers** : la situation est lue le premier de chaque mois. Une union commencée dans le mois suspend le mois suivant ; une union rompue rétablit la pension le mois suivant, alors que le décret CNRACL la rétablit à la date du divorce. Une union qui commence et finit dans le même mois ne compte pas. Une union qui commence le jour même du calcul ne compte pas encore (comme EAD-028) ;
  - **ayants droit** : le partage est figé à la date d'effet, le premier jour du mois qui suit le décès, et non au décès. Un ex-conjoint en couple ce jour-là, ou mort entre-temps, n'a pas de part. Il peut faire valoir son droit à la fin de son union, si aucun autre ne l'a (L. 44) ; plusieurs ex-conjoints dans ce cas : le premier qui cesse de vivre en couple prend tout ;
  - **demande** : immédiate, à l'ouverture comme au rétablissement ;
  - **1er janvier** : la suspension du 1er janvier est décidée à la fin de l'année précédente, l'ouverture et la reprise de ce jour au calcul de l'année suivante. Les tables écrites au 1er janvier peuvent donc montrer suspendue une réversion que le calcul suivant rétablit à cette même date ; aucune mensualité n'est perdue.
- **Justification** : les unions sont datées, pas leur notoriété. Le mois est l'unité de service d'une pension.
- **Biais attendu** : suspensions un peu trop fréquentes, donc masse des réversions sous-estimée : le concubinage n'est pas toujours déclaré ni connu du régime.
- **Tests** : `tests/legislation/test_reversion_publique.cpp`, « suspension puis rétablissement », « rejouer ou simuler donne la même réversion », « une seule servie, et droit ouvert plus tard » ; invariant `ReversionPubliqueNonSuspendue`.
- **Depuis** : J4, tâche 9.

### EAD-054 — Réversion publique et RAFP : cumul, complément et montants

- **Référence** : CPCMR, art. L. 38 et L. 88 (LEGIARTI000027432082) ; décret CNRACL, art. 40, IV à XI (LEGIARTI000029135000) ; arrêté RAFP, art. 6 (LEGIARTI000025127705).
- **Traitement** : simplification documentée.
- **Description** :
  - **cumul interdit** : L. 88 interdit à un conjoint de cumuler les réversions publiques de plusieurs agents. Le modèle garde celle qui est déjà servie ; à la reprise après une vie en couple, il sert la dernière ouverte. Les autres restent suspendues, ou en attente si elles sont nées pendant qu'une autre était servie. Il ne choisit pas la plus forte. La RAFP n'est pas visée ;
  - **complément au niveau de l'ASPA** (L. 38, dernier alinéa) : non distingué de l'ASPA elle-même, qui joue le même rôle dans l'étape ASPA. Pour une personne seule, le total est le même (cas P10) ; pour un couple, la réversion est suspendue ;
  - **enfants** : la moitié de la majoration revient au conjoint qui a élevé avec le défunt au moins trois de leurs enfants communs. Le droit admet aussi les enfants du seul défunt que le conjoint a élevés, que la population ne relie pas à lui ;
  - **traitement de la CNRACL** : la limite est celle du traitement retenu pour la pension du défunt, qui suit ensuite la revalorisation de cette pension jusqu'à l'ouverture de la réversion ;
  - **partage** : égal entre les mariages si aucun n'atteint un mois ;
  - **RAFP** : points reversés arrondis au centième (EAD-047), capital versé en une fois (EAD-048), barème des conjoints interpolé au mois comme celui des titulaires.
- **Justification** : les textes ne règlent pas ces détails, ou demandent des faits absents de la population.
- **Biais attendu** : réversion sous-estimée pour qui est veuf deux fois d'agents publics, quand la première était la plus forte ; majorations pour enfants de familles recomposées manquantes.
- **Tests** : `test_fp_reversion.catala_fr` (cas 1, 2 et 4) ; `tests/legislation/test_reversion_publique.cpp`.
- **Depuis** : J4, tâche 9.

### EAD-055 — Carrière longue : trimestres pour enfants et clause de sauvegarde

- **Référence** : CSS, art. D. 351-1-2-1 (LEGIARTI000054589209) ; CPCMR, art. D. 16-2, I, 4° et II, 7° ; circulaire CNAV n° 2026-29 du 4/9/2026, § 1.2.3.8, 1.2.4 et annexe 4 ; [sources-J4bis.md](sources-J4bis.md), § 6 b et c.
- **Traitement** : lectures documentées, l'une confirmée, les autres non.
- **Description** : pour un effet dès le 1er septembre 2026, les trimestres pour enfants comptent dans la durée cotisée « dans la limite de deux trimestres » :
  - **deux en tout, tous régimes** : lecture **confirmée** à la tâche 12 par la circulaire n° 2026-29 (« 2 trimestres sur l'ensemble de la carrière », « dans l'ensemble des régimes ») ;
  - **enfant né dès 2004 d'une fonctionnaire** : la circulaire retient la majoration de L. 12 bis et exclut la bonification de L. 12, b ter. Or l'un des deux trimestres de L. 12 bis est donné au titre de cette bonification. Le modèle compte les deux ; le droit n'en compte peut-être qu'un ;
  - **enfant né avant 2004 et avant le recrutement** : la circulaire ne cite que les enfants nés « postérieurement au recrutement ». Le modèle compte la bonification dans les deux cas ;
  - **quatre trimestres par année civile** : la circulaire et D. 16-2 rangent ces trimestres parmi les périodes soumises à ce plafond. Le modèle les ajoute hors de toute année ;
  - **clause de sauvegarde de 2023** (né du 1/9/1961 au 31/12/1963, durée cotisée de l'ancienne règle atteinte avant le 1/9/2023) : durée arrêtée au 30/6/2023, pension proratisée sur la durée en vigueur à l'effet, 169 ou 170 trimestres. Deux lectures non confirmées ; la circulaire n° 2026-29 ne traite pas ce cas.
- **Justification** : confrontation faite à la tâche 12 ; les trois premiers points non confirmés demandent de lire comment les caisses appliquent la liste de l'annexe 4. Non corrigés : effet faible.
- **Biais attendu** : départ d'un ou deux trimestres trop précoce pour quelques fonctionnaires mères d'un seul enfant, ou d'enfants nés avant leur recrutement. Clause de sauvegarde : au plus un ou deux trimestres sur le dénominateur, pour des effets de septembre 2023 à 2026.
- **Tests** : `test_rg_carriere_longue.catala_fr` et `tests/legislation/test_carriere_longue.cpp` (cas C3 ; clause de sauvegarde).
- **Depuis** : J4 bis, tâche 2 ; circulaire n° 2026-29 confrontée à la tâche 12.

### EAD-056 — Départ pour carrière longue : date fixée un an d'avance

- **Référence** : CSS, art. L. 351-1-1, D. 351-1-1 à D. 351-1-3 ; CPCMR, art. L. 25 bis et D. 16-1 à D. 16-3 ([sources-J4bis.md](sources-J4bis.md), § 2).
- **Traitement** : simplification documentée.
- **Description** : en droit, l'assuré demande sa pension quand il remplit les conditions. Le modèle fixe la date à la fin de l'année précédente, sur une carrière projetée. Il en découle deux règles, qu'aucun texte ne prévoit :
  - **départ annulé** : tout changement de situation avant la date prévue (perte ou changement d'emploi, maladie) annule un départ que seule la carrière longue ouvre, même si la durée cotisée est déjà atteinte. La personne est réexaminée à la fin de l'année, et part au plus tôt en janvier. Un départ à l'âge légal, lui, n'est pas remis en cause ;
  - **régime général d'un agent** : parti dans l'année avec une pension publique que la catégorie active ou l'âge légal a ouverte, il attend le 1er janvier suivant pour un effet au régime général par carrière longue.
- **Justification** : la durée cotisée de l'année est une projection. Un départ maintenu après un changement de situation pourrait se voir refuser sa pension, alors que la retraite est définitive dans le modèle.
- **Biais attendu** : départs un peu retardés. À 10⁵ personnes, de 2020 à 2070, 526 départs planifiés sont ainsi annulés avec `TauxPlein`, pour 9 689 départs pour carrière longue (5 %), et 555 avec `HasardCale`, pour 8 953. Régime général d'un agent déjà parti : 254 effets par carrière longue avec `TauxPlein`, dont 127 le 1er janvier qui suit le départ. Population synthétique, non calée.
- **Tests** : `tests/engine/test_carriere_longue.cpp`, « tout changement de situation avant la date annule le départ » et « effet au régime général après un départ à l'âge de la catégorie active » ; `tests/engine/test_effet_rg.cpp`, balayage des douze mois.
- **Depuis** : J4 bis, tâche 3.

### EAD-057 — Départs d'avant 2020 : risques réglés sur les taux de retraités

- **Référence** : âges et conditions d'ouverture de chaque époque (EAD-067 à EAD-078) ; CSS, art. L. 351-1-1, et CPCMR, art. L. 25 bis, pour les carrières longues.
- **Traitement** : imputation stochastique.
- **Description** : la population synthétique est générée sans départ. Le rejeu les tire, année par année, comme le module `HasardCale` : chaque mois où la législation ouvre le droit (âge légal, carrière longue, catégorie active), la personne part selon un risque qui dépend de son sexe et de sa situation. Aucun âge n'est recopié, et la liquidation ne peut pas refuser un départ tiré. Ces risques (`departure.passes`) sont propres au passé, et les mêmes quel que soit le module de la simulation.

  | Risque mensuel | Hommes | Femmes |
  | :- | -: | -: |
  | Avec décote | 2,3 % | 2,3 % |
  | Au taux plein (95 % partent le mois même) | 3 | 3 |
  | Avec surcote | 20 % | 20 % |

  Le modèle simplifie :
  - **mêmes risques pour toutes les générations**, de 1950 à 2019 : seules la loi et les carrières distinguent les époques. Le taux de décote n'entre pas dans la décision, alors qu'il a été divisé par deux de 2004 à 2013 ;
  - **ancien agent public, passé au privé, en carrière longue** : il attend que les deux régimes l'admettent, parce qu'un départ n'a qu'une date. De 2004 à 2008, la fonction publique l'admettait plus tard que le régime général.
- **Source** : part des retraités par sexe, de 60 à 69 ans, de 2000 à 2019 (COR, rapport de juin 2026 ; `params/cibles/taux_retraites_2000_2019.csv` ; [sources-J5.md](sources-J5.md), D16). Aucune année du protocole de calage n'est lue. Moindres carrés à 10⁵ personnes, refaits à la tâche 7 de J5 avec les nouvelles carrières : 2,0 % pour les hommes et 2,8 % pour les femmes. **Une seule valeur, 2,3 %, est retenue pour les deux** : elle coûte 0,1 et 0,3 point d'écart.
- **Arbitraire** : la forme de la loi ; les multiplicateurs après 65 et 67 ans (1,2 et 1,5) et le départ certain à 70 ans, repris de `HasardCale` ; l'absence de cible sous 60 ans. Le risque au taux plein est à la borne du réglage, et peu déterminé : à 1, l'écart ne monte que de 0,2 point.
- **Justification** : la différence entre femmes et hommes vient maintenant de leurs carrières, plus des risques de départ (5 et 0,75 % avant la tâche 7 de J5).
- **Biais attendu** : écart quadratique de 4,2 points pour les hommes et 7,1 pour les femmes depuis la tâche 13 ter, qui ajoute les départs d'office des inaptes et des ex-invalides sans régler à nouveau ces risques (4,0 et 5,9 à la tâche 10 bis ; 4,0 et 8,7 à la tâche 7 ; 8,9 et 7,5 avant ; sans aucun départ avec décote : 8,5 et 22,8). Le tableau date de la tâche 7. À 10⁵ personnes, moyenne des années, modèle puis COR, avec les risques propres à chaque sexe :

  | | 2000-2003 | 2009-2010 | 2017-2019 |
  | :- | :-: | :-: | :-: |
  | Hommes, 60 ans | 64 / 70 % | 56 / 67 % | 32 / 30 % |
  | Hommes, 62 ans | 88 / 85 % | 86 / 82 % | 59 / 70 % |
  | Hommes, 65 ans | 99 / 99 % | 99 / 95 % | 90 / 88 % |
  | Femmes, 60 ans | 40 / 57 % | 38 / 61 % | 11 / 17 % |
  | Femmes, 62 ans | 69 / 67 % | 76 / 76 % | 40 / 62 % |
  | Femmes, 65 ans | 99 / 97 % | 99 / 96 % | 89 / 83 % |

  Trop peu de femmes partent à 60 ans : le modèle n'a ni inaptitude, ni invalidité. De 55 à 59 ans, ni militaires, ni régimes spéciaux.
- **Flux autour de 2020** : avec `TauxPlein`, 582 départs en 2020, 617 en 2021, 720 en 2022.
- **Départs pour carrière longue** : 3 014 avant 2020 (1 500 avant la tâche 7), 192 à 314 par an de 2012 à 2019. Avec `TauxPlein`, 23,8 % des départs de 2024 et 19,7 % de ceux de 2020 à 2070. La DREES compte 25 % de départs pour carrière longue parmi les retraités nés en 1957.
- **Tests** : `tests/population/test_replay.cpp` (âges de départ ; ancien agent public de 2004 à 2008 ; départs rejoués comme des épisodes, mêmes droits ; écart au COR à 10⁵ personnes) ; `tests/engine/test_simulate_full.cpp` (aucun refus et audit, quatre graines).
- **Depuis** : J4 bis, tâche 3 ; réécrit à la tâche 6 de J5 ; réglage refait à la tâche 7.

### EAD-058 — Emploi après le départ : comportement exogène

- **Référence** : CSS, art. L. 161-22 (LEGIARTI000053279730 ; avant 2027 : LEGIARTI000047453712) et D. 161-2-6 (LEGIARTI000055052854).
- **Traitement** : hypothèse de comportement, et imputation stochastique de la quotité.
- **Description** : un retraité reprend un emploi, puis le quitte, selon deux risques annuels (`engine.cumul_emploi` ; module `Transitions`, flux `CumulEmploi`). Le premier dépend de l'âge, de l'ancienneté du départ et du diplôme ; le second, de l'âge. Le modèle simplifie :
  - **sans réaction aux règles** : ni la pension, ni sa réduction, ni la perspective d'une seconde pension n'entrent dans la décision. Une réforme du cumul n'a donc qu'un effet mécanique (contrefactuel `scenarios/cumul_anciennes_regles.toml`, résultats dans [plan-J4-bis.md](plan-J4-bis.md), tâche 11) ;
  - **secteur privé seulement**, même pour un ancien agent public ;
  - **salaire** : celui du dernier emploi à temps complet avant le départ, multiplié par la quotité tirée. L'emploi à temps partiel d'une retraite progressive ne compte pas : le salaire repris est celui d'avant elle. Qui n'a jamais eu d'emploi n'en reprend pas ;
  - **quotité** : temps complet, ou temps partiel uniforme entre 20 et 80 % ; fixe pendant tout l'emploi ;
  - **même employeur** : la population n'a pas d'employeurs. La rupture du lien de travail au départ et le délai de reprise chez le même employeur sont ignorés : l'emploi peut commencer dès le lendemain du départ ;
  - **revenus de remplacement** : ni chômage ni maladie après le départ. La fin de l'emploi ramène en retraite ;
  - **avant 2020** : le rejeu tire ces emplois avec les mêmes risques, à partir de 2009 seulement (`departure.passes.emploi_de_retraite_depuis`). C'est l'année où la loi a ouvert le cumul intégral, de mémoire et sans texte lu ; avant, aucun retraité ne travaille.
- **Justification** : aucune donnée individuelle pour estimer ces risques avant J5. Des risques propres aux retraités, dans leur propre flux aléatoire, laissent identique tout ce qui précède le départ.
- **Source** : aucune estimation ; toutes les valeurs sont arbitraires. Les risques sont réglés à la main pour approcher la part de cumulants que publie la DREES pour 2024 (*Les retraités et les retraites*, édition 2026 ; repères repris dans [plan-J4-bis.md](plan-J4-bis.md)). Le total et la part de chaque âge ne peuvent pas être atteints ensemble : trois quarts des retraités du modèle ont 70 ans ou plus. Le réglage est un compromis : de 2030 à 2070, chaque repère est manqué de 7 à 26 % (en valeur relative). À 10⁵ personnes, au 31 décembre, `TauxPlein` :

  | Âge | DREES 2024 | Modèle, 2020 | Modèle, 2024 | Modèle, 2030-2070 |
  | :- | -: | -: | -: | -: |
  | 60 à 64 ans | 10,1 % | 11,9 % | 10,9 % | 10,7 % |
  | 65 à 69 ans | 6,6 % | 8,4 % | 8,1 % | 8,0 % |
  | 70 ans ou plus | 1,6 % | 1,3 % | 1,5 % | 2,0 % |
  | 55 ans ou plus | 4,2 % | 3,4 % | 3,5 % | 3,6 % |

  Avec `HasardCale`, de 2030 à 2070 : 10,4 %, 8,1 %, 2,0 % et 3,6 %. Temps partiel : 70 % des emplois (DREES : 70,5 % des cumulants). Le modèle ne part plus de zéro en 2020 : 871 cumulants à 10⁵ personnes fin 2020, 280 sans les emplois d'avant 2020.
- **Biais attendu** : salaires de retraités sans doute surestimés, la reprise se faisant souvent dans un emploi moins payé. Ils entrent dans les ressources de la réversion du régime général et de l'ASPA, donc les réduisent : à 10⁵ personnes, de 2020 à 2070, 2,3 % de moins pour la masse des réversions du régime général et 0,4 % pour l'ASPA avec `TauxPlein` (2,5 % et 1,5 % avec `HasardCale`). Les seuls emplois commencés avant 2020 comptent pour 0,1 % des deux.
- **Tests** : `tests/engine/test_cumul_emploi.cpp` (lois des deux risques, quotité, salaire, threads, absence d'effet sur les départs, les droits et les pensions propres) ; `tests/population/test_replay.cpp` (aucun emploi avant 2009).
- **Depuis** : J4 bis, tâche 5 ; emplois d'avant 2020 à la tâche 6 de J5.

### EAD-059 — Cumul dès 2027 : lectures non confirmées

- **Référence** : CSS, art. L. 161-22, III (LEGIARTI000053279730), D. 161-2-8 (LEGIARTI000055052831), D. 161-2-10 (LEGIARTI000055052805), D. 161-2-11 (LEGIARTI000055052784) et D. 161-2-19 ; [sources-J4bis.md](sources-J4bis.md), § 6 f, k et l.
- **Traitement** : lecture d'un texte ambigu, retenue faute de circulaire ou d'exemple publié.
- **Description** : pour les assurés dont la première pension de base prend effet à compter du 1er janvier 2027 :
  - **année de revenus incomplète** : D. 161-2-19 multiplie les revenus « pris en compte » par le nombre de mois sur douze. À la lettre, un retraité de moins de l'âge légal qui gagne 6 000 € en six mois verrait sa pension réduite de **3 000 €** ; le modèle la réduit de **6 000 €** (cas N1), parce que la loi dit « à due concurrence » des revenus. Le prorata est lu comme la conversion d'un revenu annuel en revenu de la période, sans objet pour des salaires mensuels ;
  - **seuil** : 7 000 € par année civile, jamais proratisé, même si l'emploi ou la pension ne couvre qu'une partie de l'année ;
  - **deux tranches d'âge la même année** : deux calculs, chacun sur les revenus et les pensions de sa période, le second avec le seuil entier ;
  - **rente de la RAFP** : elle est réduite avec les complémentaires, comme servie par un régime obligatoire. Elle n'est pas attendue pour juger que toutes les pensions sont prises.
- **Lu à la tâche 0 de J5** : la circulaire CNAV n° 2026-40, § 9, réduit « à hauteur des revenus […] perçus sur la période de référence », sans prorata : cela va dans le sens de la lecture retenue. Les instructions sur 2027 ne sont pas parues ; enjeu : −19,7 % sur les réductions.
- **Justification** : la loi prime sur le décret (n° 2026-1017). Aucune circulaire au 28/12/2026 : le site de la CNAV annonce la mise à jour de son exposé à la publication des instructions.
- **Biais attendu** : si la lecture littérale l'emportait, la réduction avant l'âge légal serait multipliée par le nombre de mois travaillés sur douze, donc divisée par deux pour six mois, et le dépassement du seuil calculé sur un revenu plus faible. Seules les années incomplètes changeraient : à la tâche 12, sur les 16 réplications de la tâche 11 (10⁴ personnes, 2020-2070), 554 des 952 réductions annuelles, et un total réduit de 6,95 à 5,58 M€ de 2020 par réplication, soit **19,7 % de moins**.
- **Tests** : `test_cumul.catala_fr` et `tests/legislation/test_cumul.cpp`, cas N1, N3, N4 et N5, qui écartent chacun l'autre lecture.
- **Depuis** : J4 bis, tâche 6.

### EAD-060 — Cumul : recouvrement immédiat, salaires seuls

- **Référence** : CSS, art. L. 161-22, D. 161-2-7, D. 161-2-10, R. 161-18 à R. 161-19-1 ; [sources-J4bis.md](sources-J4bis.md), § 3 et 4.
- **Traitement** : simplifications documentées.
- **Description** :
  - **recouvrement** : la réduction porte sur l'année des revenus. En droit, elle se retient sur les douze mois qui suivent le calcul, un tiers des arrérages au plus par mois, et le reliquat se reporte. Le décès n'efface donc rien ici, alors qu'il peut éteindre une créance ;
  - **revenus** : salaires des emplois commencés après le départ. Ni revenus de remplacement, ni activité indépendante, ni activité exemptée (R. 161-18). La part du salaire soumise à la CSG vaut 98,25 % du brut, y compris au-dessus de quatre plafonds ;
  - **employeur** : la population n'en a pas. La rupture du lien de travail et le délai de six mois chez le dernier employeur (L. 161-22, al. 2 ancien) sont ignorés ;
  - **mois** : le salaire d'un emploi est réparti selon les jours calendaires. Un revenu compte dans le mois où il est gagné ;
  - **suspension** : elle cesse le mois qui suit la fin de l'emploi. Une fin d'emploi le premier jour d'un mois vaut une fin la veille.
  - **ressources** de la réversion et de l'ASPA : la pension compte avant réduction. Suspendue, elle compte pour zéro, comme tout avantage dont le montant change (R. 815-42, al. 2 ; [sources-J4bis.md](sources-J4bis.md), § 6 g) : c'est le dernier mois de la période qui décide pour toute la période.
- **Justification** : le modèle est annuel, et ses retraités n'ont que des emplois privés (EAD-058).
- **Biais attendu** : réductions servies un an trop tôt, sans étalement ; total sur la vie proche. Au-dessus de quatre plafonds, revenu comparé au plafond un peu sous-estimé, pour très peu de retraités.
- **Tests** : `tests/legislation/test_cumul.cpp` ; `test_cumul.catala_fr`, décès et suspension ; `tests/legislation/test_cumul_simulation.cpp` (revenus mensuels, jamais plus que les pensions propres de l'année) ; `tests/legislation/test_ressources_reversion.cpp` (ressources : cas D1, suspension).
- **Depuis** : J4 bis, tâche 6 ; ressources à la tâche 10.

### EAD-061 — Cumul avant 2027 : plafonds et date du cumul intégral

- **Référence** : CSS, art. L. 161-22 (LEGIARTI000047453712), D. 161-2-7 à D. 161-2-16-1 ; CPCMR, art. L. 84 et L. 85 ; accord national interprofessionnel du 17 novembre 2017, art. 89 et 90 ; [sources-J4bis.md](sources-J4bis.md), § 4 et § 6 f, m, n et o.
- **Traitement** : simplifications et lectures documentées.
- **Description** : pour les assurés dont la première pension de base a pris effet avant 2027 :
  - **Agirc-Arrco** : l'accord compare le total à trois limites et retient la plus haute. Le modèle en lit deux ; la troisième, le salaire moyen des dix dernières années, est omise ;
  - **dernier salaire** : celui du dernier emploi d'avant le départ, public ou privé, ramené à un temps complet, au lieu de la moyenne des trois derniers mois ;
  - **toutes les pensions prises** : examiné à chaque mois d'après les dates d'effet. Le cumul intégral commence le jour où la dernière pension prend effet, sans attendre le mois suivant ;
  - **pension publique** : L. 85, par année civile. L'année où commence la pension ou le cumul intégral, revenus et pension ne comptent que pour les mois concernés, avec l'abattement entier. Aucun texte ne règle ce cas ;
  - **RAFP** : ni comptée, ni réduite ;
  - **retraite progressive commencée avant 2027**, pension complète après : anciennes règles, la liquidation provisoire étant une « entrée en jouissance » (R. 161-19-7 et -8). Lecture (§ 6 o) ;
  - **emplois de 2009 à 2019** (EAD-058) : le rejeu ne calcule aucune réduction pour ces années, qui ne sont pas simulées. À partir de 2020, ces retraités suivent les mêmes règles que les autres ;
  - **durée requise atteinte** : elle est constatée à l'effet de chaque pension de base (`pensions::TrimestresManquants`). Avec une pension publique et une du régime général, il suffit que l'une des deux durées requises soit atteinte ; celle des services actifs est plus courte.
- **Lu à la tâche 0 de J5** : la circulaire CNAV n° 2018-31, § 8.5, applique les règles de cumul en vigueur à l'effet de la pension **définitive**. Elle va contre la lecture retenue pour une retraite progressive commencée avant 2027 ; écrite avant la réforme, qui vise la « première pension », elle ne tranche pas.
- **Justification** : l'accord ne dit pas comment revaloriser sa troisième limite, qui ne dépasse les deux autres qu'après une baisse de salaire en fin de carrière.
- **Biais attendu** : suspension de l'Agirc-Arrco un peu surestimée après une telle baisse. L'effet s'éteint quand ces assurés atteignent tous 67 ans.
- **Tests** : `test_cumul.catala_fr` et `tests/legislation/test_cumul.cpp`, cas A1 à A5 ; `tests/legislation/test_cumul_simulation.cpp` (dernier salaire, trimestres manquants).
- **Depuis** : J4 bis, tâche 6.

### EAD-062 — Trimestres de l'année de l'effet ; seconde pension : salaire de base

- **Référence** : CSS, art. L. 161-22-1-1 (LEGIARTI000053279747), R. 351-1 (LEGIARTI000006749339), R. 351-9 (LEGIARTI000053335598) et R. 351-29, III (LEGIARTI000053335651) ; circulaire CNAV n° 2018-04, § 3.2 ; [sources-J4bis.md](sources-J4bis.md), § 4, § 6 j et § 12.
- **Traitement** : lectures et simplifications documentées.
- **Description** :
  - **trimestres de l'année de l'effet**, première et seconde pension : au plus le nombre de trimestres civils entiers qui précèdent l'arrêt du compte, cotisés et assimilés ensemble (`Rg_acquisition`, `trimestres_avant_arret`). La règle est lue dans l'exposé de la CNAV « Durée d'assurance au régime général » et dans les exemples de la circulaire n° 2018-04, pas dans un texte réglementaire. Appliquée à la première pension depuis la tâche 0 de J5. Même limite l'année du décès d'un assuré sans pension ;
  - **plusieurs régimes la même année** : la limite porte sur le compte du régime général. Les trimestres publics s'y ajoutent, et leur somme n'est ramenée qu'à quatre : l'année de l'effet, un polypensionné peut encore compter un trimestre tous régimes de plus que de trimestres civils écoulés. Aucun texte lu ne traite ce cas ;

  Pension du régime général acquise en cumul intégral (`Rg_nouvelle_pension`) :
  - **deux pensions la même année** : quatre trimestres au plus pour les deux. Ceux de la première pension se déduisent, dans la limite des trimestres civils entiers d'avant son effet. Aucun texte ne le dit ;
  - **mois d'assurance** : comptés en trentièmes de mois, un mois entier valant trente. Le texte ne dit pas comment compter un mois incomplet ;
  - **plafond du salaire** : réduit à la durée de la période (R. 242-2), alors que le compte d'une première pension porte le plafond annuel entier ;
  - **plafond de 5 % du PASS** : abrogé pour tous les effets dès 2027, anciens assurés compris. Leur rédaction de la loi le prévoit encore, mais le décret ne le fixe plus (lecture, § 6 j).
- **Justification** : aucune instruction de la CNAV sur la seconde pension des assurés de 2027 au 28/12/2026. Celles sur les règles antérieures, inaccessibles à la tâche 7, restent à lire.
- **Biais attendu** : faible. Mois incomplet : au plus quelques jours sur la durée d'un emploi.
- **Tests** : `test_rg_acquisition.catala_fr` (`TestArretDuCompte`), `tests/legislation/test_regime_general.cpp` et `tests/engine/test_bilan.cpp` (limite de l'année de l'effet), `tests/engine/test_carriere_longue.cpp` (date de départ, trimestre par trimestre) ; `test_rg_nouvelle_pension.catala_fr` et `tests/legislation/test_nouvelle_pension.cpp`, cas S1, S2 bis, S3 et limites ; `test_nouvelle_pension_simulation.cpp` (quatre trimestres au plus l'année de la première pension).
- **Depuis** : J4 bis, tâche 7 ; première pension à la tâche 0 de J5.

### EAD-063 — Seconde pension : demande immédiate, ressources et effectifs

- **Référence** : CSS, art. L. 161-22-1-1 (LEGIARTI000053279747) et L. 161-22-1-2 (LEGIARTI000053279758) ; accord national interprofessionnel du 17 novembre 2017, art. 91 ; [sources-J4bis.md](sources-J4bis.md), § 4 et § 6 d, g, h et i.
- **Traitement** : hypothèse de comportement et simplifications documentées.
- **Description** :
  - **demande** : les deux secondes pensions, régime général et Agirc-Arrco, sont demandées dès la fin du premier emploi en cumul intégral. Effet le premier jour du mois qui suit, ou le lendemain d'un emploi qui finit avec le mois ; pas avant le 1er septembre 2023 au régime général, ni avant le 1er janvier 2024 à l'Agirc-Arrco. En droit, l'assuré peut attendre, et cumuler les droits de plusieurs emplois : il choisirait souvent de le faire ;
  - **premier emploi** : deux emplois qui se suivent sans un jour d'arrêt n'en font qu'un. Un emploi trop court pour valider un trimestre compte quand même comme le premier : il ne donne aucune pension du régime général, et le suivant n'ouvre plus aucun droit ;
  - **petits montants** : servis chaque mois, au lieu d'un versement unique (EAD-032) ;
  - **décès avant l'effet** : la pension est liquidée fictivement au premier jour du mois qui suit le décès, pour la seule réversion ; aucun droit à réversion avant les dates d'ouverture ci-dessus. Aucun texte ne règle ce cas (§ 6 h) ;
  - **points Agirc-Arrco d'une première pension dès 2027** : acquis à partir de 67 ans, comme le cumul intégral. L'accord renvoie à une numérotation de L. 161-22 qui n'existe plus (lecture, § 6 d) ;
  - **réversion de la seconde pension** : sans minimum de réversion, que la loi ne nomme pas ; un seul examen des ressources pour les deux réversions (lectures, § 6 i) ;
  - **ressources** de la réversion et de l'ASPA : la seconde pension compte comme la première (R. 815-22, R. 353-1), sans rouvrir la révision (R. 353-1-1, a). La seconde réversion Agirc-Arrco compte pour l'ASPA, pas pour la réversion du régime général (R. 353-1, 2°) ;
  - **sorties** : dans `aggregates` et `paired/`, elle s'ajoute aux montants de son régime et aux totaux, pas aux effectifs (pensions ouvertes et en service, polypensionnés). Sa réversion, de même. `aggregates` a pour elles des mesures à part depuis la tâche 10.
- **Justification** : ni le comportement de demande ni les effectifs de secondes pensions ne sont publiés à ce jour ; un choix demanderait un modèle de décision (EAD-058).
- **Biais attendu** : secondes pensions trop nombreuses, trop précoces et trop petites. Sans effet sur la première pension ni sur sa réversion.
- **Tests** : `tests/legislation/test_nouvelle_pension_simulation.cpp` (S1 et S3 des épisodes aux pensions, emplois successifs, cumul intégral en cours d'emploi, décès, remariage, audit) ; `tests/app/test_compare.cpp` (sommes et effectifs) ; `tests/legislation/test_ressources_reversion.cpp` (ressources).
- **Depuis** : J4 bis, tâche 7 ; ressources à la tâche 10.

### EAD-064 — Retraite progressive : conditions communes et liquidation provisoire

- **Référence** : CSS, art. L. 161-22-1-5 (LEGIARTI000052437156), D. 161-2-24 (LEGIARTI000051944356), R. 161-19-5, R. 161-19-6 (LEGIARTI000047961034) et R. 161-19-9 (LEGIARTI000053335391), D. 161-2-24-3 et D. 161-2-24-7 ; CPCMR, art. L. 89 bis (LEGIARTI000048834938), D. 37-1 et D. 37-2 ; décret CNRACL, art. 49 bis et 49 quinquies ; accord national interprofessionnel du 17 novembre 2017, art. 85, § 2 et 88 ; [sources-J4bis.md](sources-J4bis.md), § 5 et § 6 p, r et s.
- **Traitement** : simplifications documentées, et lectures de textes muets.
- **Description** :
  - **quotité d'un fonctionnaire** : les limites de 40 % et 80 % de R. 161-19-6 lui sont appliquées. L'article D. 37-1, III l'écarte de cet article. À l'État, la fraction servie descend à 10 %, donc le temps partiel va jusqu'à **90 %** (fiche « Retraite progressive » de l'Agirc-Arrco, qui cite D. 37-1) : contredit, non corrigé. Le régime privé d'un polypensionné et son régime public ont ainsi les mêmes conditions, comme la fraction, que la loi veut unique ;
  - **personnes** : un seul emploi à temps partiel. Ni salariés au forfait en jours, ni non-salariés, ni assurés de plusieurs employeurs ;
  - **avant le 1er septembre 2025** : aucune ouverture. L'âge était alors l'âge légal moins deux ans ;
  - **coefficient de l'Agirc-Arrco** : celui de l'article 85 de l'accord, et 0,78 au-delà de 20 trimestres manquants. **Contredit** : la circulaire Agirc-Arrco n° 2023-8 donne une table propre à la retraite progressive, par génération, âge et durée validée. Né en 1962, 62 ans, 150 trimestres sur 169 : 0,734 au lieu de 0,7925. Non corrigé ;
  - **minimum contributif provisoire** : son plafond compare les pensions entières, puis la fraction s'applique au total. Le texte dit que le minimum est attribué « si les conditions en sont remplies », pas quels montants le plafond compte (lecture) ;
  - **surcote provisoire** : due à qui demande sa retraite progressive après l'âge légal. Confirmé, avec le taux de 37,5 % au moins (exposé « Montant de la retraite progressive » ; circulaire CNAV n° 2018-31, § 2). La pension complète la recalcule ;
  - **plancher de la pension complète** : régime général seulement, sur la pension principale, surcote comprise, sans minimum contributif ni majoration (lecture, § 6 p). **Contredit** : la circulaire CNAV n° 2018-31, § 8.2, compare les montants entiers avec minimum ou maximum, majoration de 10 % et surcote. Non corrigé ;
  - **carrière longue** : aucun texte ne règle la concurrence des deux droits. L'assuré choisit ; à qui demande une retraite progressive s'appliquent les seules conditions de celle-ci (lecture).
- **Justification** : circulaires et fiches lues à la tâche 0 de J5 ([sources-J4bis.md](sources-J4bis.md), § 12). Les trois points contredits restent au registre : ils ne touchent que la fraction provisoire et son plancher, pour 846 retraites progressives à 10⁵ personnes, dont le nombre est lui-même arbitraire (EAD-065).
- **Biais attendu** : dispositif un peu trop large ou trop étroit pour les fonctionnaires, selon leurs quotités ; fraction Agirc-Arrco surestimée (de 8 % dans l'exemple ci-dessus) ; plancher sous-estimé pour qui a le minimum ou la majoration ; assurés de plusieurs employeurs et non-salariés oubliés.
- **Tests** : `legislation/commun/tests/test_retraite_progressive.catala_fr` (cas types) ; `tests/legislation/test_retraite_progressive.cpp` (deux backends, toutes les pensions d'une personne, différentiel) ; `tests/legislation/test_progressive_filtres.cpp` (jamais prise pour une première pension définitive) ; `tests/legislation/test_progressive_simulation.cpp` (en simulation).
- **Depuis** : J4 bis, tâche 8.

### EAD-065 — Retraite progressive : comportement exogène

- **Référence** : CSS, art. L. 161-22-1-5 (LEGIARTI000052437156), L. 161-22-1-8, R. 161-19-6 (LEGIARTI000047961034), R. 161-19-11 (LEGIARTI000053335393) et L. 241-3-1 ; [sources-J4bis.md](sources-J4bis.md), § 5 et § 6.
- **Traitement** : hypothèse de comportement, imputation stochastique de la quotité, simplifications documentées.
- **Description** : chacun est disposé ou non à demander une retraite progressive, une fois pour toutes, selon une probabilité par sexe (`departure.progressive` ; flux `Progressive`). Qui l'est la demande au premier mois où la loi l'accorde, s'il occupe un emploi à temps complet et n'a pas de départ prévu à cette date ou avant. Le modèle simplifie :
  - **sans réaction aux règles** : ni la pension ni le salaire perdu n'entrent dans la décision ;
  - **pas d'effet avant 2026** : le droit ouvre à 60 ans depuis le 1er septembre 2025, et l'ouvrait plus tard auparavant. Les retraites progressives en cours à la date de départ de la simulation sont inconnues ;
  - **quotité** : uniforme entre deux bornes, fixe jusqu'à la fin de l'emploi. En droit, elle peut changer, et la fraction la suit ;
  - **accord de l'employeur** : supposé acquis. Il peut refuser une durée incompatible avec l'activité ;
  - **même emploi** : le salaire est réduit à proportion de la quotité. L'épisode d'emploi est coupé à la date d'effet, sans que la population connaisse d'employeur ;
  - **une seule période** : la fraction prend fin avec l'emploi, sans nouvelle demande possible. Le droit la suspend seulement (R. 161-19-11), et l'assuré qui retrouve un temps partiel la recouvre. Un changement d'emploi y met fin aussi ;
  - **droits de l'année de l'effet** : la liquidation provisoire les arrête comme pour un départ, au trimestre civil pour le régime général et la veille de l'effet pour les points et les services publics (EAD-040) ;
  - **décès** : la réversion est celle d'un assuré mort sans pension, liquidée au décès sur tous ses droits. La fraction, figée ce jour-là, n'y entre pas ;
  - **surcotisation** : ni salarié ni employeur ne cotise sur le salaire à temps complet (L. 241-3-1).
- **Justification** : aucune donnée individuelle avant J5 ; ni les refus, ni les changements de quotité, ni les reprises ne sont publiés. Des tirages dans leur propre flux laissent les autres inchangés.
- **Source** : aucune estimation ; toutes les valeurs sont arbitraires. La propension, 2 % pour les hommes et 3,5 % pour les femmes, est réglée à la main pour approcher l'effectif et la part de femmes que publie la DREES pour fin 2024 (*Les retraités et les retraites*, édition 2026 ; repères repris dans [plan-J4-bis.md](plan-J4-bis.md)). La quotité est uniforme de 40 à 80 %, l'intervalle légal. À 10⁵ personnes, au 31 décembre, ramené à 68,4 millions d'habitants :

  | | DREES, fin 2024 | `TauxPlein`, 2026 | `TauxPlein`, 2030-2070 | `HasardCale`, 2030-2070 |
  | :- | -: | -: | -: | -: |
  | Personnes | 42 440 | 39 100 | 44 000 | 43 000 |
  | Part de femmes | 68 % | 56 % | 70 % | 71 % |
  | Âge moyen | 62,3 ans | 62,5 ans | 63,1 ans | 62,9 ans |

  Ces valeurs reposent sur une cinquantaine de personnes présentes à la fois : 7 points d'incertitude sur la part de femmes d'une seule année. L'âge n'est pas réglé.
- **Biais attendu** : le repère date d'avant l'ouverture à 60 ans, qui devrait accroître l'effectif : le modèle le sous-estime sans doute à partir de 2026. L'âge moyen dépasse le repère de 0,6 à 0,8 an ; la cause n'est pas établie (le droit de 2024 et le modèle n'ont ni le même âge d'ouverture, ni le même âge légal de départ). Un tiers des retraites progressives finissent avec l'emploi, avant le départ, sans reprise possible : durée sous-estimée. À date de départ égale, la pension complète est inférieure de 2,6 % en moyenne à celle d'une carrière sans temps partiel ; l'absence de surcotisation accentue cette baisse. Sur les agrégats, l'effet est négligeable : 0,04 % de la masse des pensions de droit propre de 2026 à 2070.
- **Tests** : `tests/engine/test_progressive.cpp` (tirages, emploi à temps partiel, planification contre un balayage naïf des douze mois, départs inchangés) ; `tests/legislation/test_progressive_simulation.cpp` (droits arrêtés à l'effet, service, fin, plancher, décès, carrière longue, polypensionné, simulation auditée chaque année).
- **Depuis** : J4 bis, tâche 9.

### EAD-066 — Départ anticipé des fonctionnaires parents de trois enfants

- **Référence** : CPCMR, art. L. 24, I, 3° ; loi n° 2010-1330 du 9/11/2010, art. 44, III et IV (LEGIARTI000023023951, lu à la tâche 1 de J5) ; décret n° 2003-1306 pour la CNRACL.
- **Traitement** : simplification documentée.
- **Description** : les fonctionnaires parents de trois enfants qui ont quinze ans de services effectifs partaient sans condition d'âge. Le dispositif est fermé à qui ne remplissait pas ces deux conditions avant le 1er janvier 2012, mais ceux qui les remplissaient gardent ce droit, avec la durée et la décote de l'année où ils atteignent eux-mêmes 60 ans ou leur âge d'ouverture (sauf demande d'avant 2011, ou agent à moins de cinq ans de cet âge au 1er janvier 2011 : règles antérieures). Le modèle n'ouvre cette voie ni avant ni après 2020.
- **Justification** : dispositif en extinction. Les enfants et les carrières d'avant 2012 sont imputés : la condition du 1er janvier 2012 porterait sur des données que le modèle a lui-même tirées. Décision D1 de [sources-J5.md](sources-J5.md), § 8.
- **Biais attendu** : départs trop tardifs. À l'État, 1 694, 1 822, 2 003 et 1 275 départs pour motif familial de 2021 à 2024, soit 3 à 4 % des liquidations civiles, presque tous de femmes (DREES, EACR 2024). Part plus élevée avant 2012, non chiffrée ; effectifs de la CNRACL non publiés.
- **Tests** : aucun ; la part manquante est à lire à côté des moments de la fonction publique ([sources-J5.md](sources-J5.md), § 7).
- **Depuis** : J5, tâche 1.

### EAD-067 — Pensions du régime général antérieures au 1er avril 1983

- **Référence** : ordonnance n° 82-270 du 26 mars 1982 ; décret n° 82-628 ; CSS, art. L. 351-1 (dernier alinéa des rédactions de 1985 à 2010).
- **Traitement** : simplification documentée.
- **Description** : une pension prenant effet avant le 1er avril 1983 est calculée avec les règles de cette date : taux plein de 50 % à 150 trimestres ou 65 ans, minoration de 2,5 % par trimestre, dix meilleures années. Les règles antérieures ne sont pas reprises. La garantie de 1983 non plus : une pension prise ensuite ne peut être inférieure à celle qui aurait été liquidée avant le 1er avril 1983, « compte tenu de l'âge atteint à cette date ».
- **Justification** : dans les deux cas, l'assuré avait déjà 60 ans au 1er avril 1983 : il en a au moins 96 en 2020.
- **Biais attendu** : négligeable, sens non mesuré. Seules des pensions de personnes de plus de 96 ans, et les réversions qui en viennent, sont concernées.
- **Tests** : `test_rg_parametres.catala_fr` (TestDureesAvant2009).
- **Depuis** : J5, tâche 3.

### EAD-068 — Taux plein à 65 ans des parents de trois enfants

- **Référence** : loi n° 2010-1330 du 9 novembre 2010, art. 20, IV.
- **Traitement** : simplification documentée.
- **Description** : les assurés nés entre le 1er juillet 1951 et le 31 décembre 1955 qui ont eu ou élevé au moins trois enfants, interrompu ou réduit leur activité pour l'un d'eux, et validé une durée minimale avant cette interruption, gardent le taux plein à 65 ans. Le modèle leur applique l'âge de leur génération, de 65 ans et 4 mois à 67 ans.
- **Justification** : la population ne connaît pas l'interruption d'activité liée à un enfant.
- **Biais attendu** : décote de un à huit trimestres au plus pour des mères de trois enfants parties entre 65 et 67 ans, de 2016 à 2022, sans la durée requise.
- **Tests** : aucun.
- **Depuis** : J5, tâche 3.

### EAD-069 — Revalorisation de janvier 2020 selon la pension totale

- **Référence** : loi n° 2019-1446 du 24 décembre 2019, art. 81 ; instruction n° DSS/SD3A/2019/266 du 27 décembre 2019 ; circulaire CNAV n° 2020-9 du 4 février 2020, § 11.
- **Traitement** : règle appliquée au régime général et à la fonction publique, droits propres et réversions, avec des simplifications documentées.
- **Description** : le coefficient va de 1,010 (jusqu'à 2 000 € par mois) à 1,003 (au-delà de 2 014 €), selon le total des pensions de décembre 2019, de base et complémentaires, propres et dérivées. Ce total est gardé avec la pension (`pensions::TotalEn2019`). Deux écarts :
  - **réversion publique ouverte en 2020** d'un mort de décembre 2019 : la pension du défunt est menée à 2020 au taux de 1,010, son total de décembre n'étant pas gardé après sa mort ;
  - **minimum contributif** : son complément est revalorisé comme la pension, alors que l'instruction lui donne toujours 1,010. Il faut plus de 2 000 € de pensions, donc une réversion, pour que cela compte.
- **Justification** : cas rares.
- **Biais attendu** : négligeable. À la fonction publique, la règle retire 0,2 % à la masse de 2020 et 0,04 % au cumul de 2020 à 2070. Au régime général, la règle retire 0,2 % à la masse de 2020 et 0,04 % au cumul de 2020 à 2070.
- **Tests** : `tests/legislation/test_regime_general.cpp`, « Revalorisation de janvier 2020 : selon la pension totale » ; `tests/legislation/test_reversion_publique.cpp`, « revalorisation de janvier 2020 » ; audit complet, qui recalcule chaque total.
- **Depuis** : J5, tâche 3.

### EAD-070 — Majoration exceptionnelle de septembre 2023

- **Référence** : loi n° 2023-270 du 14 avril 2023, art. 18, V ; décret n° 2023-754 du 10 août 2023, art. 3 ; circulaire CNAV n° 2023-21 du 2 novembre 2023.
- **Traitement** : règle appliquée, avec des simplifications documentées.
- **Description** : les pensions au taux plein prises avant le 1er septembre 2023, avec 120 trimestres cotisés, reçoivent jusqu'à 100 € par mois (`MajorationExceptionnelle`, colonne `pensions::MajorationExceptionnelle`). Écarts :
  - **date** : le modèle sert les pensions une fois par an. La majoration s'ajoute au 1er janvier 2024 ; les quatre mensualités de septembre à décembre 2023 ne sont pas versées ;
  - **autres pensions** : celles de l'année 2023, prises en compte au 31 décembre et non en septembre ;
  - **révision** : aucune ensuite. Le droit la recalcule si une autre pension change ;
  - **colonne** : elle rejoint le complément du minimum contributif (`MinimumAmount`), qui n'est pas transmis à la réversion. C'est aussi la règle de la majoration (§ 5.1.3) ;
  - **textes** : la circulaire est lue en entier ; la loi et le décret, seulement à travers elle.
- **Justification** : un seul service par an, comme pour les revalorisations en cours d'année (EAD-015).
- **Biais attendu** : quatre mois de majoration en moins en 2023, soit 0,2 % de la masse annuelle du régime général. À 10⁵ personnes, la règle ajoute 0,7 % à cette masse au 1er janvier 2024 et 0,12 % au cumul de 2020 à 2070 ; elle réduit l'ASPA de 3,3 % à la même date, et la réversion du régime général de 0,10 % en cumul.
- **Tests** : `test_rg_minimum.catala_fr` (cas 19, dont les trois exemples de la circulaire) ; `tests/legislation/test_minimum_rg.cpp` ; audit de l'année 2023 et audit complet, qui recalculent chaque majoration.
- **Depuis** : J5, tâche 3.

### EAD-071 — Carrières longues avant novembre 2012

- **Référence** : CPCMR, art. L. 25 bis (LEGIARTI000006362733, LEGIARTI000019959540) ; CSS, art. D. 351-1-1 (LEGIARTI000006736521, LEGIARTI000023397567, LEGIARTI000026139949), D. 351-1-2 et D. 351-1-3 ; R. 351-27 ; loi n° 2003-775 du 21 août 2003, art. 5, V ; [sources-J5.md](sources-J5.md), § 3.
- **Traitement** : règles appliquées au régime général et à la fonction publique, avec des simplifications et une lecture documentées.
- **Description** :
  - **durée requise avant 2009**, régime général : 160 trimestres pour tous, comme pour les autres pensions de ces années-là. L'article 5, V de la loi de 2003 retient la durée en vigueur aux 60 ans de l'assuré, soit 161 à 164 pour les nés de 1949 à 1952 partis avant 60 ans. L'article R. 351-27 ne le précise pas : lecture non confirmée ;
  - **né au quatrième trimestre**, avant novembre 2012 : les quatre trimestres devaient être validés « au titre de l'année » des 16, 17 ou 18 ans. Le modèle les compte « à la fin » de cette année, comme ensuite ;
  - **périodes réputées cotisées** : service national, maladie et maternité n'existent pas dans le modèle (EAD-008) ;
  - **génération 1957**, rédaction de novembre 2012 : à 59 ans et 8 mois, le texte ne demande aucun trimestre en plus, contre quatre aux générations voisines. Il est appliqué tel quel ;
  - **fonction publique, durée requise de la pension** : selon le II de L. 25 bis, qui demande la pension avant 60 ans relève, pour la durée et la décote de l'article 66 de la loi de 2003, de l'année où il réunit les conditions du départ anticipé. Le modèle garde celle qu'il applique aux autres pensions ;
- **Justification** : aucune circulaire de cette période n'a été lue sur le premier point ; la population ne connaît pas les autres faits.
- **Biais attendu** : départs de 2004 à 2008 ouverts un à quatre trimestres trop tôt, au régime général, pour les nés de 1949 à 1952. À 10⁵ personnes, avec les carrières de la tâche 7 de J5, où l'on débute dès 14 ans : au plus 253 carrières longues, qui portent 1,0 % de la masse du régime général en 2020. L'effet sur la masse est bien plus faible : ces personnes seraient déjà parties en 2020, et leur montant dépend peu de quelques trimestres.
- **Tests** : `test_rg_carriere_longue.catala_fr` (C12) ; `test_fp_historique.catala_fr` (cas 6) ; `tests/legislation/test_carriere_longue.cpp` (cas types d'avant novembre 2012, 20 000 tirages) ; `test_baremes_transitions.cpp`.
- **Depuis** : J5, tâche 3.

### EAD-072 — Versement forfaitaire unique

- **Référence** : CSS, art. L. 351-9 (LEGIARTI000006742677, abrogé au 1er janvier 2016 par la loi n° 2014-40, art. 44) et R. 351-26 (LEGIARTI000006749367, LEGIARTI000025749165) ; barème CNAV « Versement forfaitaire unique ».
- **Traitement** : absent, documenté.
- **Description** : jusqu'en 2015, une pension annuelle inférieure à un seuil (175 F au 1er juillet 1974, 134,69 € en 2004, 156,24 € en octobre 2015) était remplacée par un capital de quinze fois son montant. Le modèle sert la pension.
- **Justification** : enjeu négligeable.
- **Biais attendu** : à 10⁵ personnes, 250 des 10 847 pensions prises d'avril 1983 à 2015 et encore servies fin 2025 sont sous le seuil : 0,001 % de la masse du régime général.
- **Tests** : aucun.
- **Depuis** : J5, tâche 3.

### EAD-073 — Majoration de durée après l'âge du taux plein

- **Référence** : CSS, art. L. 351-6 (LEGIARTI000006742630, LEGIARTI000006742631) et R. 351-7 (LEGIARTI000006749350 et suivants, en vigueur).
- **Traitement** : absent, documenté.
- **Description** : l'assuré qui n'a pas la durée requise et part après l'âge du taux plein (65, puis 67 ans) voit sa durée au régime général majorée de 2,5 % par trimestre d'ajournement, dans la limite de la durée requise. Le modèle ne le fait pour aucune pension, passée ou à venir.
- **Justification** : la règle vaut encore aujourd'hui. L'ajouter changerait des pensions prenant effet à compter du 1er septembre 2023, que la tâche 3 de J5 devait laisser inchangées.
- **Biais attendu** : l'enjeu est passé des pensions en cours aux pensions à venir. Part de la masse du régime général qu'ajouterait la majoration, à 10⁵ personnes, sans compter la baisse du minimum contributif (donc au plus) :

  | | Fin 2020 | Fin 2025 | Fin 2030 | Fin 2040 | Cumul 2020-2070 |
  | :- | -: | -: | -: | -: | -: |
  | Avant la tâche 6 de J5, `TauxPlein` | 0,72 % | 0,57 % | 0,36 % | 0,08 % | 0,12 % |
  | `TauxPlein` | 0 | 0 | 0 | 0 | 0 |
  | `HasardCale` | 0,00 % | 0,01 % | 0,03 % | 0,08 % | 0,10 % |
  | `TauxPlein`, tâche 7 de J5 | 0 | 0 | 0 | 0 | 0 |
  | `HasardCale`, tâche 7 de J5 | 0,001 % | 0,018 % | 0,047 % | 0,095 % | 0,098 % |

  Le générateur retardait des départs jusqu'à huit trimestres après l'âge du taux plein. Le rejeu fait partir presque tout le monde à cet âge : aucune pension en cours en 2020 n'est plus concernée avec `TauxPlein`, et une seule ensuite. Avec `HasardCale`, 1 913 des pensions prises depuis septembre 2023 le sont, d'un trimestre en général, pour un gain moyen de 3 %. Le résultat dépend du risque de départ au taux plein, mal connu (EAD-057) : à 0,35 par mois au lieu de 3, 0,06 % en 2020.
- **Décision** (30 décembre 2026) : ne pas coder la règle maintenant. L'enjeu est à remesurer à la fin de la tâche 7 de J5 ; au-delà de 0,1 % de la masse, la règle est codée avant la tâche 14. **Remesuré** à la tâche 7 : 0,098 % au plus, sous le seuil, de justesse. Règle non codée.
- **Tests** : aucun (mesure ci-dessus).
- **Depuis** : J5, tâche 3 ; écart antérieur, non inscrit jusque-là.

### EAD-074 — Régime général avant 2004 : années du salaire moyen, anciens combattants

- **Référence** : CSS, art. R. 351-29 (LEGIARTI000006750038 à LEGIARTI000006750042) et R. 351-6 ; [sources-J5.md](sources-J5.md), § 3.
- **Traitement** : simplifications documentées.
- **Description** :
  - **années retenues** : pour tous les effets, le salaire annuel moyen ne retient que les années qui valident au moins un trimestre cotisé, depuis 1948. La condition du trimestre date du 15 février 2004 ; auparavant, une année plus courte comptait aussi, et les années d'avant 1948 complétaient une carrière trop brève ;
  - **anciens combattants** et prisonniers de guerre, taux plein avant 65 ans : non repris, la population ne connaît pas ces périodes ;
  - **seconde pension** du cumul (depuis septembre 2023) d'un assuré né avant 1948 : proratisée sur la durée requise, 160 trimestres, et non sur celle de sa génération (150 à 158).
- **Justification** : une année sans trimestre validé ne compte que si l'assuré a moins d'années que le nombre requis, de 10 à 24.
- **Biais attendu** : salaire moyen un peu surestimé pour des carrières de moins de 24 années prises avant 2004, dont la pension est déjà faible ; non mesuré. Seconde pension : assurés de plus de 75 ans en emploi, négligeable.
- **Tests** : aucun.
- **Depuis** : J5, tâche 3.

### EAD-075 — Fonction publique : année d'ouverture du droit

- **Référence** : loi n° 2003-775, art. 5, VI et 66, II et III (LEGIARTI000006758610, LEGIARTI000020627929, LEGIARTI000023030932) ; décret CNRACL, art. 65 ; [sources-J5.md](sources-J5.md), § 4.
- **Traitement** : simplification documentée.
- **Description** : la durée requise, la minoration et l'âge d'annulation montent selon l'année où l'agent « remplit les conditions de liquidation ». Le barème (`fp_ages_durees.csv`) prend l'année où il atteint l'âge d'ouverture de sa catégorie, donc une ligne par génération. En droit, cette année est plus tardive pour qui n'a pas encore, à cet âge, les années de services exigées. Un actif qui atteint les services actifs après cet âge a ainsi jusqu'à deux trimestres de durée requise et 0,125 point de minoration de moins que son droit pour chaque année d'écart.
- **Justification** : l'âge est une donnée de la génération ; la date des services exigés, un fait de carrière. Avec des recrutements avant 40 ans, les services exigés sont atteints avant l'âge.
- **Biais attendu** : pensions de carrières publiques tardives, ouvertes de 2004 à 2015, un peu surestimées ; non mesuré.
- **Tests** : `tests/legislation/test_baremes_fp.cpp`, « montée en charge de 2003 et relèvement des âges de 2010, recalculés » ; `test_fp_historique.catala_fr` (cas 1 et 2) ; `tests/legislation/test_liquidation_fp.cpp`, « durée et décote selon la période ».
- **Depuis** : J5, tâche 4.

### EAD-076 — Fonction publique : fin du dernier emploi public prise pour la radiation des cadres

- **Référence** : loi n° 2010-1330, art. 53, VI ; CPCMR, art. L. 4, R. 4-1 et L. 65 ; décret CNRACL, art. 7 et 64 ; [sources-J5.md](sources-J5.md), § 4.
- **Traitement** : simplification documentée, décidée par l'utilisateur le 29 décembre 2026.
- **Description** : les deux ans de services remplacent les quinze ans pour les agents « radiés des cadres à compter du 1er janvier 2011 ». Le modèle applique cette lettre, avec la **fin du dernier emploi public** pour date de radiation, et la date d'effet de la pension pour qui est encore en service. Un agent parti avant 2011 avec moins de quinze ans de services n'a donc pas de pension publique, quelle que soit la date de sa retraite : ses services sont rétablis au régime général (EAD-040), et il garde ses points RAFP (EAD-049). Deux précisions :
  - qui a servi jusqu'au 31 décembre 2010 est radié le 1er janvier 2011 : deux ans lui suffisent ;
  - qui revient dans la fonction publique et la quitte après 2010 est jugé sur ce dernier départ, tous ses services comptés, y compris ceux d'avant 2011. Le sort d'un premier rétablissement déjà prononcé n'a pas été cherché dans les textes.
- **Justification** : la population ne connaît que des épisodes d'emploi. Elle **ne distingue pas une radiation des cadres d'une disponibilité, d'un détachement ou d'une interruption**.
- **Biais attendu** : un agent en disponibilité ou détaché en 2010, puis parti en retraite sans avoir repris de services, n'était pas radié : il a droit à sa pension publique dès deux ans de services. Le modèle le rétablit **à tort** au régime général. Les pensions publiques, en nombre et en masse, sont donc **sous-estimées**, et celles du régime général surestimées. Part de ces agents inconnue. Borne : l'effet de la règle elle-même, mesuré à 10⁵ personnes par rapport à la date d'effet ; pensions du SRE −5,2 % en 2020, −6,7 % en 2026, −5,4 % en 2040 et −3,08 % en cumul 2020-2070 ; CNRACL −5,5, −7,1, −5,4 et −3,05 % ; régime général +2,6, +2,5, +2,6 et +1,47 % ; toutes pensions 0,0, −0,9, −0,5 et −0,28 %.
- **Tests** : `test_fp_coordination.catala_fr` (cas 1) ; `tests/legislation/test_carriere_effective.cpp`, « radié avant 2011 » ; `tests/legislation/test_pension_publique.cpp`, « radié avant 2011 avec moins de quinze ans » et « quinze ans de services exigés avant 2011 » ; `tests/legislation/test_reversion_publique.cpp`, « défunt radié avant 2011 » ; `tests/legislation/test_ressources_reversion.cpp`, « pension publique encore à demander » ; `tests/engine/test_departure.cpp`, balayage des 12 mois.
- **Depuis** : J5, tâche 4.

### EAD-077 — Minimum garanti d'avant 2004 : indice brut 100

- **Référence** : CPCMR, art. L. 17 (LEGIARTI000006362711) ; décret n° 65-773, art. 17 ; loi n° 2003-775, art. 66, V ; [sources-J5.md](sources-J5.md), § 4.
- **Traitement** : lecture documentée.
- **Description** : avant 2004, le minimum est « le traitement brut afférent à l'indice 100 prévu par l'article 1er du décret n° 48-1108 du 10 juillet 1948 ». Le modèle le tient pour l'indice majoré 216, celui que la loi de 2003 donne à l'année 2003, pour toutes les années antérieures. La correspondance entre cet indice et l'indice majoré n'a été lue pour aucune autre année.
- **Justification** : 216 est la seule valeur lue.
- **Biais attendu** : pensions portées au minimum avant 2003, de signe indéterminé ; non mesuré.
- **Tests** : `test_fp_historique.catala_fr` (cas 5) ; `tests/legislation/test_liquidation_fp.cpp`, « minimum garanti selon la période » ; `tests/legislation/test_baremes_fp.cpp`.
- **Depuis** : J5, tâche 4.

### EAD-078 — Pensions publiques d'avant 2004 : péréquation par le point d'indice seul

- **Référence** : CPCMR, art. L. 16, rédactions d'avant et d'après la loi n° 2003-775, et art. L. 25 ; barèmes de l'IPP (`point_indice.yaml`, `revalorisation_pension_servie.yaml`) ; [sources-J5.md](sources-J5.md), § 4.
- **Traitement** : simplification documentée.
- **Description** : jusqu'en 2003, une pension publique suit la valeur du point d'indice, à la date de chaque hausse ; au 1er janvier 2004, 1,5 % ; ensuite, les mêmes dates et taux qu'au régime général (`revalorisations_fp.csv`). Les réformes statutaires, qui relevaient l'indice de certains retraités, ne sont pas reprises. Rien avant 1955. Les hausses en cours d'année sont comptées au 1er janvier suivant (EAD-015).
- **Justification** : l'effet d'une réforme statutaire dépend du corps et du grade, que la population ne connaît pas.
- **Biais attendu** : de 1985 à 2003, la série de l'IPP, qui comprend ces réformes, monte de 1,2 % de plus que le point. De 1980 à 1985, elle monte de 13 % de moins, sans explication lue : pensions prises avant 1985 surestimées d'autant si l'IPP a raison, soit celles d'agents de 95 ans et plus en 2020, partis à 60 ans.
- **Tests** : `scripts/series-fonction-publique.py` (recoupements) ; `tests/legislation/test_regime_general.cpp`, « Revalorisation des pensions : dates publiées » ; `tests/legislation/test_liquidation_fp.cpp`, « traitement revalorisé comme les pensions » ; `tests/legislation/test_reversion_publique.cpp`, « point d'indice avant 2004 » ; `tests/legislation/test_native_backend.cpp`.
- **Depuis** : J5, tâche 4.

### EAD-081 — Carrières passées : même loi que la simulation, arrivées tardives

- **Référence** : aucune règle de droit ; les carrières commandent les durées d'assurance (CSS, art. L. 351-1).
- **Traitement** : imputation stochastique.
- **Description** : le générateur tire les carrières d'avant 2020 avec la loi de la simulation (`LabourParams`), où l'accès à l'emploi est réglé, par sexe et par âge, sur les taux d'emploi de 1975 à 2019. Le modèle simplifie :
  - **arrivées tardives** : 14 % des gens n'ont aucun épisode avant une date tirée entre 23 et 55 ans ; pour la plupart, une carrière commencée à l'étranger, qui ne donne ici aucun droit. Les conventions internationales sont ignorées. Ces 14 % ne valent que pour les arrivées d'avant T0 : les suivantes viennent du module d'immigration (EAD-087), sans double compte ;
  - **service national** : compté comme les autres mois de la même époque, en emploi pour la plupart, au lieu d'une période assimilée ;
  - **après 2019** : accès à l'emploi constant, à la moyenne de 2015 à 2019 ;
  - **mères** (J5, tâche 10 bis) : l'accès à l'emploi et le retrait dépendent du nombre d'enfants et de l'âge du plus jeune, avec des coefficients de 1976 à 2007, constants ensuite. Ils ne dépendent ni du diplôme, ni du conjoint, ni du congé parental. Rien pour les pères ;
  - **année partielle** : quelques mois d'emploi valident quatre trimestres, car aucun salaire n'est très bas. Le modèle n'a ni petits contrats, ni jobs d'étudiants.
- **Source** : Insee, enquête Emploi, T207 ; DREES, EIC 2017 ([sources-J5.md](sources-J5.md), § 10) ; Dares, enquêtes Emploi, activité des mères (même document, § 14).
- **Réglé à la main** : les exposants et les facteurs d'âge de l'effet des enfants, sur les taux d'activité publiés par la Dares ; se comparer à ces taux ne valide donc rien.
- **Arbitraire** : l'intervalle d'âge des arrivées ; les risques de sortie et les multiplicateurs par diplôme ; la mobilité entre public et privé.
- **Biais attendu** : trimestres cotisés à 50 ans de la génération 1958, modèle puis EIC : 108 et 98 pour les hommes, 88 et 79 pour les femmes, trop hauts ; validés : 110 et 106, 90 et 98 (tâche 7 ; avec les parents au foyer, 102 pour les femmes, et 96 dans la population calée, § 14). Les durées cotisées du modèle sont trop longues d'environ 10 %. L'effet des enfants les allonge encore de 1,5 à 2 trimestres pour les femmes, à taux d'emploi inchangés : l'emploi passe des mères aux femmes sans enfant, qui le gardent. Causes mesurées de l'excès, sans correction établie par une source : [sources-J5.md](sources-J5.md), § 14.
- **Tests** : `tests/population/test_carriere.cpp` (taux d'emploi retrouvés, pas de rupture à T0, fin des études, arrivées tardives, activité des mères, erreurs du fichier).
- **Depuis** : J5, tâche 7 ; activité des mères à la tâche 10 bis.

### EAD-082 — Salaires : loi, profil par âge, correction de structure

- **Référence** : aucune règle de droit ; les salaires commandent le salaire annuel moyen (CSS, art. R. 351-29), les points et le traitement.
- **Traitement** : imputation stochastique.
- **Description** : le salaire d'un emploi est tiré selon le sexe et le diplôme, avec un écart permanent de la personne et un écart propre à l'emploi, corrélé au précédent. Le bilan de chaque année lui applique un profil par âge, le même pour tous, et une correction qui garde le salaire moyen du modèle au niveau du SMPT. Les fonctionnaires ont leur loi, moins dispersée. Un temps partiel de femme est compté en salaire (8 % de moins), pas en quotité : un fonctionnaire à temps partiel valide ici des services entiers sur un traitement réduit.
- **Source** : Insee, DGAFP ([sources-J5.md](sources-J5.md), § 10).
- **Arbitraire** : la corrélation de 0,5 entre deux emplois successifs ; le partage de la catégorie B entre diplômes ; des écarts entre femmes et hommes constants sur toute la période, alors qu'ils étaient plus forts autrefois.
- **Biais attendu** : pension moyenne de droit direct des retraités de 2020, modèle puis DREES : 1 248 et 1 177 € pour les femmes, 1 892 et 1 957 € pour les hommes (tâche 8). Nouveaux retraités de 2021 à 2023, `TauxPlein` : 1 654 et 1 313 €, 2 085 et 1 848 €, trop hauts. Pensions du SRE trop basses de 20 à 29 %. Sans la correction de structure, la masse de 2020 baisserait de 7 % au régime général et de 17 % à l'Agirc-Arrco. Dans une population calée (`scenarios/base-calee.toml`), le stock de 2020 est à 1 176 et 1 961 € ; la correction de structure y est refaite, et les nouveaux retraités restent trop hauts (1 564 et 2 007 €). Tâche 10 bis : 1 226 et 1 833 € en stock ; correction de structure contrôlée et inchangée.
- **Tests** : `tests/population/test_carriere.cpp` (niveaux, persistance, profil, écarts types, salaire moyen au niveau du SMPT) ; `tests/engine/test_bilan.cpp`, « profil des salaires par âge » ; invariant `EffetSalaireOutOfRange`.
- **Depuis** : J5, tâche 7 ; correction de structure propre à la population calée à la tâche 9.

### EAD-083 — Mortalité : tables de l'Insee, écart selon le diplôme

- **Référence** : aucune règle de droit ; quotients de l'Insee ([sources-J5.md](sources-J5.md), § 11).
- **Traitement** : imputation stochastique.
- **Description** : le risque de décès dépend du sexe, de l'année, de l'âge atteint dans l'année et du diplôme. Il est constant du 1er janvier au 31 décembre. Les nés de l'année ne courent aucun risque avant le 1er janvier suivant : leurs décès sont retranchés des naissances. Avant 1962, le quotient de 1962 vaut. À partir de 96 ans, les quotients prolongent la courbe des âges 85 à 95, sans dépasser 0,7. Personne ne vit au-delà de 120 ans.
- **Diplôme** : trois classes, moyennes simples des cinq de l'Insee. Les rapports entre classes sont ceux de 2020 à 2022, constants jusqu'en 2070 et dans le passé, les mêmes pour toutes les générations. Ils ne changent pas la moyenne de chaque sexe et de chaque âge : la part de chaque diplôme parmi les survivants avance d'année en année à partir de 2020. L'alignement, lui, multiplie toutes les classes par le même facteur.
- **Justification** : l'Insee ne publie ni projection par diplôme, ni quotients fiables après 100 ans.
- **Source** : Insee, projections de population de juin 2026, scénario central ; Insee, tables de mortalité par diplôme, 2020-2022.
- **Biais attendu** : aucun effet du revenu ni de la vie en couple à diplôme donné, alors que les plus riches et les personnes en couple vivent plus longtemps : durée des grosses pensions sous-estimée. Le conjoint survivant d'une personne peu diplômée est lui-même souvent peu diplômé, ce que le modèle ne rend qu'à travers l'appariement.
- **Tests** : `tests/population/test_demographie.cpp` (quotients, moyenne conservée, sens de l'écart, année civile) ; `tests/engine/test_transitions.cpp`, `tests/engine/test_alignment.cpp`.
- **Depuis** : J5, tâche 8.

### EAD-084 — Population de départ : couples observés, passé imputé

- **Référence** : CSS, art. L. 353-1 à L. 353-3 (réversion : mariage, durée, conjoints divorcés).
- **Traitement** : imputation stochastique.
- **Description** : le sexe, l'âge et la situation conjugale au 1er janvier 2020 sont ceux de l'Insee : mariés ou pacsés, en union libre, veufs, divorcés, célibataires. Le passé est tiré ensuite, compatible avec cette situation :
  - **couples** : écart d'âge normal, de 2,5 ans en moyenne, écart type 4,3, borné à 15 ans ; 1 % de couples de même sexe ; mise en couple vers 22 ans (femmes nées en 1955 ou avant) à 24,5 ans (nées en 1980 ou après), avec 5 à 10 % de mises en couple tardives ; mariage immédiat jusqu'en 1970, puis dans un délai qui atteint dix ans au plus à partir de 1990 ;
  - **veuves et veufs** : le conjoint est mort selon la mortalité de l'époque. Un veuf n'a pas eu d'autre conjoint ;
  - **divorcés** : durée de l'union de 14 ans en moyenne, ruptures 70 % plus rares avant la loi de 1975. L'ex-conjoint est dans la population ; il est divorcé lui aussi, mort depuis, ou remarié ;
  - **célibataires** : 27 % des hommes nés en 1955 ou avant et 50 % de ceux nés en 1980 ou après ont déjà vécu en couple.
- **Justification** : l'Insee publie la situation à une date, pas les biographies. Partir de l'état observé garantit les effectifs dont dépendent réversion et ASPA.
- **Source** : Insee, tableau MAR5. Tous les paramètres du passé sont **arbitraires**, sauf l'écart d'âge moyen, dont l'ordre de grandeur vient de l'Insee ([sources-J5.md](sources-J5.md), § 11).
- **Biais attendu** : le mariage est tiré selon l'âge de la femme : parmi les hommes de 20 à 29 ans, 2 points de mariés en trop et autant d'unions libres en moins. Personne n'a connu deux mariages successifs, sauf l'ex-conjoint remarié : partage des réversions trop rare. Ancienneté des mariages incertaine. Les situations au 1er janvier sont celles de la population des ménages et des communautés, sans distinguer les séparés non divorcés.
- **Tests** : `tests/population/test_demographie.cpp` (pyramide, parts par âge, veuvages) ; `tests/population/test_synthetic.cpp`, `test_coverage.cpp` (invariants, cas limites).
- **Depuis** : J5, tâche 8.

### EAD-085 — Enfants : fécondité selon le couple et le rang, enfants adultes hors du foyer

- **Référence** : CSS, art. L. 351-4 (trimestres d'enfant) et L. 351-12 (majoration de 10 % pour trois enfants).
- **Traitement** : imputation stochastique ; simplification documentée.
- **Description** :
  - **taux** : ceux de l'Insee par année et par âge atteint, répartis selon la vie en couple (1,6 en couple, 0,3 hors couple) et le nombre d'enfants déjà nés (1,6 sans enfant, 1,8 avec un, 0,6 avec deux, 0,45 au-delà), sans changer le taux moyen de l'âge ;
  - **passé** : mêmes taux, multipliés par 0,95 à 1,13 selon la génération de la mère, parce que les vies en couple tirées au passé ne sont pas celles que supposent les taux ;
  - **enfants adultes** : un enfant majeur à T0 est une autre personne de la population, sans lien connu avec ses parents. Dans la famille de ses parents, il reste une ligne sans carrière, qui **sort du modèle le jour de ses 18 ans** (`persons::DeathDate`). Les parents gardent ainsi leurs droits d'enfant.
- **Justification** : garder les enfants adultes compterait deux fois les actifs. Les droits d'enfant ne dépendent que des naissances et des années d'éducation, antérieures.
- **Source** : Insee, projections de 2026 (taux) ; Insee, enquête Famille et logements 2011 (répartition des femmes selon le nombre d'enfants).
- **Réglé à la main** : les multiplicateurs de rang et de génération, sur la descendance donnée par les taux de l'Insee et sur l'enquête de 2011. Se comparer à ces données ne valide donc rien.
- **Biais attendu** : les hommes ont trop peu d'enfants (environ 1,6 contre 1,8 à 1,95, et 26 % sans enfant contre 16 à 20 %), surtout les divorcés : majoration de 10 % des hommes sous-estimée, comme l'affiliation des pères au titre de l'AVPF (EAD-088). Aucune transmission, aide familiale ni parenté entre générations adultes à T0.
- **Tests** : `tests/population/test_demographie.cpp` (taux conservés, descendance, enfants sortis à 18 ans) ; `tests/engine/test_households.cpp` (couple, rang).
- **Depuis** : J5, tâche 8.

### EAD-086 — Unions après 2020 : taux par ancienneté, pacs compté comme un mariage

- **Référence** : CSS, art. L. 353-1 : la réversion suppose un mariage ; un partenaire de pacs n'y a pas droit. Pour l'ASPA, le partenaire de pacs et le concubin comptent comme un conjoint (art. L. 815-9 ; déjà appliqué, EAD-035).
- **Traitement** : simplification documentée ; imputation stochastique.
- **Description** : `unions::MarriageDate` couvre le mariage et le pacs. Un survivant pacsé reçoit donc une réversion à laquelle il n'a pas droit, dans les régimes qui exigent un mariage. Risque annuel de rupture de 12, 7, 4,5 et 1 % selon l'ancienneté, multiplié par 0,3 pour un couple marié ou pacsé. Risque annuel de mariage ou de pacs de 16, 9, 5 et 3 %. Ces taux sont constants jusqu'en 2070.
- **Justification** : la table `Unions` n'a qu'une forme d'union légale, et les générations actuelles de veufs sont presque toutes mariées : l'Insee compte moins de 1 % de pacsés après 70 ans en 2020.
- **Source** : Insee, ruptures de couples (Costemalle, 2017) et situation conjugale en 2020. Valeurs **réglées à la main** sur les flux publiés de ruptures et de mariages, jamais sur une ligne `validation`.
- **Biais attendu** : réversions trop fortes à long terme, quand les générations pacsées seront veuves. À 10⁵ personnes, les unions légales conclues après 2019 portent 4 % de la masse des réversions du régime général en 2040 et 22 % en 2070 : 0,8 % de la masse de tous les régimes en cumul de 2020 à 2070, 1,5 % en 2070. L'erreur est une fraction de ces chiffres, la part des pacs jamais transformés en mariage. La part des 65 ans et plus sans union passe de 40 % en 2020 à 50 % en 2060.
- **Tests** : `tests/engine/test_matrimonial.cpp` (ruptures et mariages par ancienneté).
- **Depuis** : J5, tâche 8.

### EAD-087 — Immigration : solde net, carrière commencée à l'arrivée

- **Référence** : CSS, art. L. 351-1 et R. 351-1 (durée d'assurance ; périodes à l'étranger, selon les règlements européens et les conventions bilatérales) ; art. L. 816-1 (ASPA des étrangers). Le reste ne relève pas du droit.
- **Traitement** : simplification documentée ; imputation stochastique.
- **Description** : `NetImmigration` ajoute chaque année le solde migratoire de l'Insee, par sexe et par âge. Le modèle simplifie :
  - **émigration** : non simulée. Personne ne part ; seul le solde entre. Un départ réel avec des droits acquis, puis une pension versée à l'étranger, n'existe pas ;
  - **soldes négatifs** (nouveau-nés, 18 à 24 ans) : retirés des arrivées voisines de la même génération et du même sexe ([sources-J5.md](sources-J5.md), § 13) ;
  - **carrière étrangère** : ignorée. Ni trimestres, ni pension d'un autre pays, donc ni durée tous pays pour le taux plein, ni ressource pour l'ASPA et la réversion ;
  - **aucun trimestre** : à 67 ans, une personne sans carrière en France « part » avec une pension nulle, comme les habitants dans le même cas. Elle compte parmi les retraités : 1 % d'entre eux en 2070 ;
  - **ASPA** : condition de dix ans non appliquée (EAD-035). Une personne arrivée le 1er janvier est examinée au 1er janvier suivant ;
  - **date** : arrivée le 1er janvier qui suit l'année du solde ; ni droit, ni décès avant ;
  - **emploi** : 41 % des hommes et 26 % des femmes de 23 à 59 ans sont en emploi privé à temps plein le jour de l'arrivée ; ensuite, l'accès à l'emploi, les salaires et la mortalité sont ceux des habitants de même sexe, âge et diplôme ;
  - **familles** : on n'arrive en couple qu'avec un partenaire du même jour, avec la probabilité des habitants. Un mineur est rattaché à une arrivante de l'année, à défaut à un arrivant ; sinon il est hébergé chez un habitant, sans filiation. En réalité, 43 % des enfants rejoignent un parent déjà installé ;
  - **fécondité** : celle de l'Insee par âge, sans écart entre arrivantes et habitantes.
- **Justification** : l'Insee ne projette que le solde. Ni les flux bruts futurs, ni les carrières à l'étranger ne sont publiés par âge.
- **Source** : Insee, projections de population 2026 ; Insee Première n° 2051 et 2107 ([sources-J5.md](sources-J5.md), § 13).
- **Arbitraire** : la vie en couple, le rattachement des enfants, l'accès à l'emploi après l'arrivée et l'absence d'écart de salaire.
- **Biais attendu** :
  - **ASPA** surestimée, de plus en plus : les arrivants sont 63 % des allocataires et 76 % de la masse en 2070, faute de pension étrangère, de condition de dix ans et de non-recours ;
  - **pensions** : sens incertain. Les pensions étrangères manquent, mais un accès à l'emploi et des salaires sans pénalité donnent trop de droits. En 2030, 66 % des hommes et 52 % des femmes arrivés après T0 sont en emploi de 25 à 54 ans, contre 85 et 78 % des autres ; en 2060, 77 et 67 % ;
  - **couples** : 68 % des hommes arrivent en couple, contre 50 % selon l'enquête (femmes : 63 %, comme l'enquête) ;
  - **effectifs** : 3 % d'arrivées de plus que le solde de l'Insee sur 50 ans, et trop d'enfants de moins de 5 ans (+4 à +8 %).
- **Tests** : `tests/population/test_immigration.cpp` (volumes, soldes négatifs, années sans détail) ; `tests/engine/test_immigration.cpp` (espérance de l'arrondi, échelle, qui arrive, mineurs, tables de sortie, invariants et audit de chaque année, réforme) ; invariant `ArriveeInconsistent`.
- **Depuis** : J5, tâche 10.

### EAD-088 — Assurance vieillesse des parents au foyer : affiliation imputée

- **Référence** : CSS, art. L. 381-1, D. 381-1, D. 381-2, R. 381-2 à R. 381-3-1 ; effets : R. 351-9, R. 351-29, L. 351-10 et D. 351-2-2, D. 351-1-2, L. 351-1-2 ([sources-J5.md](sources-J5.md), § 14).
- **Traitement** : imputation stochastique ; simplification documentée.
- **Description** : la population ne connaît ni les prestations familiales, ni les ressources du ménage. Une personne est affiliée un mois donné si, le premier jour :
  - elle a un enfant de moins de trois ans, ou trois enfants à charge (quatre avant 1978) ;
  - elle est sans emploi, ou en emploi privé mais sans emploi deux ans plus tôt, parce que les ressources se jugent sur l'avant-dernière année ;
  - son rang, tiré une fois pour toutes (`persons::RangAvpf`, flux `Avpf`), est inférieur à la part des familles affiliées : 75 % des mères avant 1978 ; ensuite 87,7 % avec un enfant de moins de trois ans, toutes les familles nombreuses ; 22 % des pères depuis 1985, aucun avant.

  Les effets, eux, sont le droit, en Catala et dans le backend natif. Le modèle simplifie encore :
  - **absents** : parent ou aidant d'une personne handicapée ou malade (L. 381-1, dernier alinéa, et L. 381-2), hommes concernés à ce titre depuis 1979, congé parental à temps partiel, fonctionnaires affiliés ;
  - **assiette entière** : celle de l'allocation parentale d'éducation à taux réduit (50 ou 20 %, R. 381-3-1) est ignorée ;
  - **2001 et 2002** : 169 heures gardées, alors que la durée légale était tombée à 35 heures avant que le décret d'octobre 2002 n'écrive 169 ;
  - **garde** : tous les enfants comptent, même élevés par l'autre parent après une séparation. `filiations::Upbringing` change sans garder de date : le lire rendrait les années passées impossibles à recalculer. Effet sur les affiliés : +1,5 % chez les mères, +8 % chez les pères, repris dans le réglage de leur part ;
  - **couple** : le père et la mère peuvent être affiliés le même mois, alors que le droit n'en admet qu'un ;
  - **trimestres comptés par différence** : ce que l'assiette ajoute aux trimestres du salaire. La Cnav compte ceux que l'assiette valide seule : au plus un trimestre d'écart dans les limites de 4 et de 24, par année où emploi et affiliation se mêlent ;
  - **montée en charge** : le droit au complément familial vaut dès janvier 1978, alors que les effectifs de la Cnaf ne montent qu'en 1980.
- **Justification** : simuler les prestations et leurs plafonds demanderait les revenus des ménages depuis 1972.
- **Source** : Cnaf, *L'e-ssentiel* n° 89, 2009 (couverture des allocataires, effectifs en équivalents temps plein).
- **Réglé à la main** : la part des mères avant 1978 et celle des pères, sur ces effectifs. Les autres comparaisons (Cnav, EIC) n'ont servi à aucun réglage.
- **Biais attendu** : trop de femmes concernées, d'environ 10 points, pour une durée par bénéficiaire juste ; affiliés en trop de 1972 à 1979, soit environ un demi-trimestre pour les mères de cette époque ; hommes un peu trop rares (8 % des nouveaux retraités au lieu de 9 %). Le rang ne change pas de toute la vie : une mère non affiliée ne l'est jamais, ce qui concentre l'AVPF sur les autres.
- **Levier** : `legislation.avpf.affiliation = "aucune"` redonne les droits d'avant la tâche 10 bis.
- **Tests** : `legislation/regime_general/tests/test_rg_acquisition.catala_fr` (une année par époque), `test_rg_carriere_longue.catala_fr` (C13), `test_rg_liquidation.catala_fr` (cas 26) ; `tests/legislation/test_avpf.cpp` (affiliation, incidence) ; différentiels entre Catala et natif ; audit et invariants (`RangAvpfOutOfRange`, `TrimestresOutOfRange`).
- **Depuis** : J5, tâche 10 bis.

### EAD-089 — `ValeurOption` : ce que la personne compte dans la valeur d'un départ

- **Référence** : aucune ; règle de comportement (SPEC.md § 5.3).
- **Traitement** : hypothèses de comportement et simplifications de calcul.
- **Description** : à la fin de chaque année, la personne compare ses dates de départ possibles sur ses droits réels, que la législation liquide à chaque date. Elle ignore ou simplifie :
  - **après le départ** : aucun emploi, donc ni cumul, ni seconde pension ; pas de retraite progressive ni de plancher ;
  - **ressources** : ni réversion, ni ASPA, ni revenus du conjoint, ni impôt selon le foyer. Montants nets par trois parts fixes, mon choix et non une source : 78 % du salaire brut, 90,9 % de la pension brute (taux plein de CSG, CRDS et Casa), 57 % du salaire de référence pour l'allocation de chômage ;
  - **avenir** : la situation de fin d'année se prolonge sans transition, allocation de chômage comprise, sans limite de durée. Salaires et prix futurs supposés connus ; pensions revalorisées comme les prix une fois servies ;
  - **droit** : droit en vigueur et barèmes projetés connus d'avance, réforme de 2023 comprise. Une réforme de scénario l'est aussi, sauf si `legislation.date_annonce` est donnée ;
  - **mortalité** : risques de décès du modèle par sexe, âge et diplôme, sans le facteur d'alignement d'une année ;
  - **dates** : au-delà de l'année qui vient, seulement les 1ers janvier, jusqu'à 70 ans. Une personne sans droit ouvert à cet âge part dès qu'il s'ouvre ;
  - **agent public dont le régime général n'est pas ouvert au départ** : sa pension du régime général est datée, pour ce calcul, du premier 1er janvier au taux plein, carrière longue comprise, ou du dernier avant 70 ans ;
  - **RAFP** : comptée si l'âge légal est atteint au départ, ignorée sinon. Un capital compte pour la rente qu'il remplace ;
  - **catégorie active** : les jours projetés de l'année comptent comme actifs pour la pension, mais l'essai d'ouverture, commun aux trois modules, les compte comme sédentaires : il peut refuser un mois que la liquidation admettrait.
- **Calcul** : la recherche écarte des dates d'après des majorants de la pension mesurés, non démontrés (`RechercheDepart`, `src/engine/departure.cpp`). Aucun écart trouvé avec l'examen de toutes les dates : 10 000 personnes de 2020 à 2070, et le test ci-dessous.
- **Biais attendu** : sans la réversion, l'ASPA et le conjoint, les femmes et les bas revenus croient leur retraite plus pauvre qu'elle n'est, donc partent un peu trop tard. L'allocation de chômage sans fin retarde aussi les chômeurs.
- **Tests** : `tests/engine/test_valeur_option.cpp` (calculs à la main, balayage naïf, examen complet, date d'annonce).
- **Depuis** : J5, tâche 11.

### EAD-090 — `ValeurOption` : valeurs des paramètres, avant calibration

- **Référence** : Bachelet, Beffy et Blanchet, « Projeter l'impact des réformes des retraites sur l'activité des 55 ans et plus », *Économie et Statistique* n° 441-442, 2011, p. 128 et 132 ; COR, séance du 25 janvier 2012, document n° 4, p. 18.
- **Traitement** : points de départ de la littérature ; la tâche 14 les calera.
- **Description** : lu dans ces deux textes : préférence pour le loisir à 60 ans, médiane 1,5 (hommes) et 1,8 (femmes), premier centile 1, en hausse de 1 % par an ; aversion au risque 0,5 ; taux de dépréciation, médiane 20 %, premier centile 2,5 %. Ce qui s'en écarte :
  - **taux de dépréciation** : le même pour tous, à sa médiane. L'article en tire un par personne ; le modèle n'a qu'un tirage, la préférence ;
  - **loi de la préférence** : log-normale, d'après sa médiane et son premier centile. Les textes ne donnent pas la forme de la loi ;
  - **nature des valeurs** : les auteurs les ont calibrées, non estimées, sur un autre modèle (Destinie), un droit et des carrières antérieurs à 2011. Article de Mahieu et Blanchet, dont elles dérivent, non lu.
- **Biais attendu** : inconnu avant la tâche 14. Un taux de 20 % rend les personnes impatientes : elles comptent peu la hausse future de la pension.
- **Tests** : `tests/engine/test_valeur_option.cpp` (loi du tirage, bornes des paramètres).
- **Depuis** : J5, tâche 11.

### EAD-091 — ASPA : non-recours imputé

- **Référence** : CSS, art. L. 815-4 et R. 815-33 (l'allocation suit une demande, et se partage entre deux allocataires) ; DREES, Pauline Meinzel, « Estimer le non-recours au minimum vieillesse », colloque du COR, 20 octobre 2022 ([sources-J5.md](sources-J5.md), § 15).
- **Traitement** : imputation de comportement. La règle de droit (nombre d'allocataires du foyer) reste en Catala ; qui demande est tiré hors de la loi.
- **Description** : la probabilité de ne pas demander dépend du montant mensuel dû, par tranche de 100 € de 2016 : 77, 55, 45, 37, 28, 22, 33 puis 43 %. Le taux d'ensemble publié, 49,6 %, n'est pas imposé : il se retrouve.
  - **par personne**, et non par foyer : chaque membre d'un couple demande pour lui. Un seul demandeur reçoit la différence au plafond du couple, au plus le montant d'une personne seule ;
  - **un rang permanent** (flux `NonRecoursAspa`), sans mémoire : la personne renonce tant que son rang est sous le taux de sa tranche. Si son montant change de tranche, par un veuvage par exemple, elle peut demander, ou cesser de percevoir. En réalité, une allocation obtenue continue ;
  - **couples** : aucun taux publié. Les taux des personnes seules leur sont appliqués, au montant de chacun, avec deux tirages indépendants ;
  - **autres personnes hors du champ publié** : personnes sans aucune pension, servies par le Saspa (la DREES étend elle-même ses montants à elles), et retraités pour carrière longue de 62 à 64 ans : mêmes taux ;
  - **date** : taux de fin 2016, supposés constants de 2020 à 2070, tranches indexées sur les prix ;
  - **ce que le taux ne suit pas** : les propriétaires renoncent deux fois plus souvent que les locataires (72 et 36 %), les nouveaux ayants droit plus que les anciens (63 %), les inaptes moins. Le modèle ne connaît pas le logement, et applique aux inaptes, qu'il connaît depuis la tâche 13 ter, les taux communs.
- **Justification** : les taux par tranche, plutôt que le taux unique, parce que ceux qui renoncent ont droit à moins (205 € par mois en moyenne, contre 337 €). À 10⁵ personnes, la masse non demandée vaut 52 % de la masse servie fin 2020 (59 % publié, personnes seules) ; avec un taux unique, elle en vaudrait 78 %.
- **Biais attendu** : sens inconnu pour les couples. Leurs choix sont sans doute liés : les tirages indépendants font trop de couples à un seul allocataire, qui reçoit plus qu'une moitié, donc une économie sous-estimée. L'étude de la DREES ignore une partie du patrimoine : une partie de ses non-recourants n'a sans doute pas droit à l'allocation.
- **Effet**, `reference.toml`, `TauxPlein`, trois réplications de 10⁵ personnes vivantes, au 1er janvier suivant :

  | | 2020 | 2030 | 2050 | 2070 |
  | :- | -: | -: | -: | -: |
  | Allocataires sans non-recours, milliers | 874 ± 6 | 868 ± 4 | 794 ± 13 | 753 ± 13 |
  | **Allocataires avec** | **443 ± 9** | **431 ± 6** | **432 ± 12** | **408 ± 3** |
  | Masse annuelle sans, Md€ de 2020 | 3,13 | 3,71 | 4,27 | 4,28 |
  | **Masse annuelle avec** | **2,06** | **2,28** | **2,72** | **2,73** |

  Publié : 635 000 allocataires du minimum vieillesse et 3,5 Md€ en 2020, allocation supplémentaire, inaptes et Saspa compris.
- **Tests** : `legislation/commun/tests/test_aspa.catala_fr` (cas 13) ; `tests/legislation/test_aspa.cpp` (même cas dans les deux backends, tri natif) ; `tests/legislation/test_aspa_simulation.cpp` (tranches, prix, fréquence des rangs, couples, audit, pensions inchangées) ; `tests/output/test_paired.cpp` (aucun écart hors du champ avec le non-recours).
- **Depuis** : J5, tâche 12.

### EAD-092 — Inaptes et ex-invalides : population imputée

- **Référence** : CSS, art. L. 341-1 et suivants (pension d'invalidité), L. 351-7 (reconnaissance de l'inaptitude). Aucun des deux constats médicaux n'est modélisé : l'état est tiré.
- **Traitement** : imputation (`engine.labour.inaptitude`).
- **Description** :
  - **état** : une fois par personne, `aucune`, `inapte` ou `ex_invalide`, avec un début au 1er janvier d'une année. Les parts par sexe (5,8 et 6,9 % d'inaptes, 6,4 et 7,3 % d'ex-invalides) sont celles des départs de la CNAV, appliquées à toutes les générations et à toute la population. Le diplôme les module (1,80, 0,88 et 0,34) ;
  - **pension d'invalidité** : elle commence entre 32 et 61 ans et ne finit qu'à la retraite. Le modèle n'en calcule ni le montant ni la catégorie. Un invalide cesse son emploi privé au risque de 45 % par an et en reprend un au risque de 4 % ;
  - **carrière** : dès 25 ans, avant même le début, un inapte accède quatre à trois fois moins à l'emploi et le perd deux fois à deux fois et demie plus. L'accès des autres est recalculé : les taux d'emploi par sexe, âge et année ne changent pas ;
  - **emploi public** : ses risques et ses droits restent ordinaires ; la retraite pour invalidité des fonctionnaires est absente (EAD-006) ;
  - **départ**, le même sous les trois modules et avant T0. Un invalide sans emploi au 1er janvier part au premier mois où l'âge ouvre le droit (L. 341-15 : sa pension est remplacée d'office). Un inapte part ce même mois, ou après un délai tiré une fois (`departure.delai_inaptes` : 68,9 % la première année, tous au premier mois, puis 16,9, 5,7, 5,4 et 3,1 %, à un mois uniforme) ;
  - **départ laissé au module** : invalide qui travaille au 1er janvier (L. 341-16 : il demande quand il le veut), inapte en emploi public. Un invalide qui perd son emploi dans l'année attend donc janvier ;
  - **avec une pension publique**, le départ attend qu'elle s'ouvre, avec sa décote ordinaire, ou pour carrière longue ; et aucun de ceux dont le départ est fixé ne part plus tôt pour carrière longue.
- **Justification** : les sources ne donnent que des résultats (parts, durées validées et cotisées, taux d'emploi à quelques âges). Les multiplicateurs sont réglés sur ces durées ([sources-J5.md](sources-J5.md), § 17).
- **Biais attendu** : la part des inaptes recule dans les sources quand l'âge légal monte et que l'invalidité progresse ; elle est ici constante. La mortalité des deux groupes est celle de leur sexe et de leur diplôme, alors qu'elle est plus forte en réalité : ils touchent leur pension trop longtemps.
- **Tests** : `tests/population/test_inaptitude.cpp` ; `tests/engine/test_depart_inaptes.cpp` ; balayages complets de chaque module (`test_departure.cpp`, `test_hasard_cale.cpp`, `test_valeur_option.cpp`) ; invariant `InaptitudeInconsistent`.
- **Depuis** : J5, tâche 13 ter.
