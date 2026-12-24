# Textes de J3 : Agirc-Arrco, minimum contributif, ASPA

Produit par la tâche 2 de [plan-J3.md](plan-J3.md). Lecture faite le 23/12/2026. Ce document dit ce que prévoient les textes ; les écarts du modèle sont dans [ecarts-au-droit.md](ecarts-au-droit.md).

« Lu » : le texte lui-même a été lu, dans la version indiquée. « Exposé » : la règle est lue sur le site de la caisse, qui cite un texte non lu. « Non lu » : texte cité par une source, jamais ouvert.

## 1. Où lire les textes

Pour le code de la sécurité sociale (CSS) et les circulaires de la CNAV : [sources-J2.md](sources-J2.md), § 1. L'état lu de LEGI est le même : archive du 8/11/2026 et incréments jusqu'au 22/12/2026.

Les textes de l'Agirc-Arrco ne sont pas dans LEGI. Accès officiels :

| Source | Accès | Usage |
| :- | :- | :- |
| Base KALI (DILA, open data) : conventions et accords collectifs, avec versions par article | `https://echanges.dila.gouv.fr/OPENDATA/KALI/` : archive (184 Mo, 8/11/2026) et incréments jusqu'au 22/12/2026 | ANI du 17/11/2017 consolidé : `KALITEXT000036731682`, conteneur `KALICONT000046709421` ; ANI du 10/5/2019 : `KALICONT000047188846` |
| Circulaires de la fédération | `https://www.agirc-arrco.fr/nous-connaitre/nos-etudes-et-publications/documentation-institutionnelle/circulaires-agirc-arrco/?categorie=25&annee=<id>` (2026 = 552, 2025 = 532, 2024 = 512, 2023 = 490, 2022 = 285, 2021 = 24, 2020 = 23, 2019 = 22) | valeurs annuelles, précisions, exemples |
| Fiches et barèmes réglementaires | `https://reglementation.agirc-arrco.fr/home/` : `baremes/listes-area/baremes/<nom>.html` et `liste-fiche-reglementaires/listes-area/liste-de-fiches-reglementaires/<nom>.html` | pratique du régime, séries |

« ANI » désigne ci-dessous l'accord national interprofessionnel du 17 novembre 2017. L'identifiant `KALIARTI…` désigne une version précise d'un de ses articles. L'ANI du 5/10/2023 a été lu sur le site du régime, pas dans KALI.

## 2. Agirc-Arrco

### Acquisition des points

| Règle | Article de l'ANI ou source | Version (KALIARTI) | État |
| :- | :- | :- | :- |
| Tranche 1 : jusqu'au plafond de la sécurité sociale (PASS) ; tranche 2 : de 1 à 8 PASS | 32 | 000052361580 | lu |
| Taux de calcul des points : 6,20 % sur la tranche 1, 17 % sur la tranche 2 | 35 | 000052361578 | lu |
| Taux d'appel : 127 %. Les 27 % ne donnent pas de points | 36 | 000036731899 | lu |
| Points = assiette × taux de calcul / valeur d'achat de l'année | 51 ; 53 | 000036731816 ; 000036731902 | lu |
| Points de l'année arrondis au centième le plus proche (5 millièmes : au-dessus) | fiche « Alimentation des comptes de points » | — | lu |
| Chômage indemnisé : points sur le **salaire journalier de référence** de l'allocation, aux taux obligatoires et à la valeur d'achat de l'année | 60 | 000052359892 | lu |
| Incapacité de travail de plus de 60 jours : moyenne journalière des points de l'année précédente | 57 ; 58 | 000051451607 ; 000036731907 | lu |
| Activité partielle au-delà de 60 heures par an | 67 | 000036731919 | lu |
| Points d'avant 2019 : 1 point Arrco = 1 point ; 1 point Agirc = 0,347791548 point | circulaire 2020-02-DRJ, fiche 1, § I | — | lu |
| Contributions d'équilibre (CEG, CET) : financement du régime, sans points | 37 ; 51 | 000036731900 ; 000036731816 | lu |

Compléments lus pour la tâche 5 :

- **Plafond d'une année incomplète** : CSS, R. 242-2 (LEGIARTI000039222466) ; le plafond est réduit selon les jours d'emploi.
- **Arrondi et année de la liquidation** : fiche réglementaire Agirc-Arrco « [Alimentation des comptes de points](https://reglementation.agirc-arrco.fr/home/liste-fiche-reglementaires/listes-area/liste-de-fiches-reglementaires/alimentation-des-comptes-de-points.html) ». Points au centième, 5 millièmes au-dessus ; points de l'année du départ calculés avec la valeur d'achat connue.
- **Chômage** : Unédic, « [Trimestres et points de retraite](https://www.unedic.org/la-reglementation/fiches-thematiques/trimestres-et-points-de-retraite) ». Salaire journalier de référence, dans la limite de quatre plafonds ; seuls les jours indemnisés comptent.

Taux et tranches n'ont pas changé de 2019 à 2027. Ils vont dans Catala, pas dans un CSV ([legislation/README.md](../legislation/README.md)).

### Liquidation

| Règle | Article de l'ANI ou source | Version (KALIARTI) | État |
| :- | :- | :- | :- |
| Pension annuelle = points × valeur de service, puis majorations ; suit la valeur de service | 92 | 000036731850 | lu |
| Pas de minoration à 67 ans (âge du L. 351-8, 1°), ni avant si la pension du régime général est au taux plein | 84, § 1 et 3 | 000036731926 | lu |
| Coefficient selon l'**âge** : table ci-dessous, par trimestre avant 67 ans, jusqu'à 10 ans | 84, § 2 | idem | lu |
| Coefficient selon les **trimestres manquants** pour le taux plein, de 1 à 20, si la pension de base est liquidée | 85, § 3 | 000054087466 | lu |
| Le plus favorable des deux coefficients | 85, § 3 | idem | lu |
| Coefficients de solidarité et majorants de 2019 supprimés : pensions prenant effet à partir du 1/12/2023, arrérages dus à partir du 1/4/2024 pour les autres | 98 ; 100 | 000047198512 ; 000049290407 | lu |
| Majoration pour 3 enfants nés ou élevés, à la date d'effet : 10 % pour les points acquis depuis 2012 | 93 ; 94 | 000036731942 ; 000036731944 | lu |
| Points antérieurs : 5 % (Arrco 1999-2011) ; 8 à 24 % (Agirc avant 2012) ; 10 à 30 % (certains Arrco avant 1999) | 94 | 000036731944 | lu |
| Majoration calculée **sans** la minoration | circulaire 2020-02-DRJ, fiche 4, § II.2.1 | — | lu |
| Majoration plafonnée (§ 6), au plafond en vigueur à la date d'effet, séparément pour la pension propre et la réversion ; pas de plafond pour les natifs d'avant le 2/8/1951 | 94 ; fiche 4, § II.2.2 | 000036731944 | lu |
| Enfants à charge : 5 % par enfant, sans plafond ; pas de cumul avec la précédente, la plus élevée est versée | 95 ; 96 | 000036731945 ; 000036731946 | lu |
| Date d'effet : celle du régime général si la demande suit sa notification de moins de 3 mois | 103 | 000036731857 | lu |
| Pension d'au plus 100 points : versement unique, qui supprime la réversion ; entre 100 et 200 points : versement annuel | 107 | 000036731861 | lu |
| Versement unique = pension annuelle × coefficient selon l'âge | circulaires 2025-21-SG-DRJ (2026) et 2026-7-SG-DRJ (2027) | — | lu |

**Table des coefficients.** *n* est le nombre de trimestres manquants (jusqu'à 67 ans, ou pour le taux plein) :

| *n* | Coefficient | Repères |
| :- | :- | :- |
| 1 à 12 | 1 − 0,01 × *n* | 12 : 0,88 |
| 13 à 20 | 0,88 − 0,0125 × (*n* − 12) | 20 : 0,78 |
| 21 à 40 (âge seulement) | 0,78 − 0,0175 × (*n* − 20) | 40 : 0,43 |

Les deux tables sont identiques jusqu'à 20. Le régime général retient aussi le plus petit des deux nombres de trimestres. Le coefficient se lit donc avec le **nombre de trimestres de décote** du régime général, et non avec son taux. L'arrondi du nombre de trimestres d'âge n'est pas dans l'ANI.

**Pas de CSV pour le versement unique** : aucune tâche de J3 ne le calcule. Exemples pour 2027, droits directs : 28,5 à 62 ans, 26,5 à 64 ans, 23,6 à 67 ans. En 2026 : 29,5, 27,5 et 24,4.

### Réversion

| Règle | Article de l'ANI ou source | Version (KALIARTI) | État |
| :- | :- | :- | :- |
| 60 % des droits du défunt, à partir de 55 ans, sans condition de ressources (décès depuis le 1/1/2019) | 109 | 000049404094 | lu |
| Base : les droits **sans la minoration** du défunt ; mais jamais plus de points que ce défunt n'en avait **après** minoration | 109 | idem | lu |
| Majoration pour enfants du défunt réversible à **100 %**, avec son propre plafond | 109 ; circulaire 2020-02-DRJ, fiches 4 et 6 | idem | lu |
| Avant 55 ans : au moins deux enfants à charge au décès, ou invalidité | 110 | 000047136177 | lu |
| Pas de droit en cas de remariage ; suppression définitive le mois suivant un remariage postérieur, sauf avec le même conjoint | 109 ; 111 | 000049404094 ; 000036731964 | lu |
| **Ex-conjoint seul** : droit × durée du mariage / durée d'assurance du défunt (plafonnée), au plus 1 | 112, § 1 | 000049404092 | lu |
| Plusieurs ex-conjoints sans conjoint survivant : même rapport ; si la somme des mariages dépasse la durée d'assurance, prorata des durées de mariage | 112, § 2 | idem | lu |
| Conjoint survivant et ex-conjoints : prorata des durées de mariage | 113 | 000049404090 | lu |
| Ayants droit comptés : ceux qui sont non remariés à la première liquidation | 112 ; 113 | — | lu |
| La fin d'une réversion **n'augmente pas** les autres | 112 ; 113 | — | lu |
| Durée de mariage de date à date, en mois, arrondie à l'inférieur | fiche « Réversion des conjoints » | — | lu |
| Effet : 1er du mois suivant le décès, si la demande est faite dans les 12 mois | 116 | 000036731971 | lu |
| Décès antérieur à 2019 : règles d'alors | 109 | 000049404094 | lu, règles d'alors non lues en entier |
| Divorce avant le 1/7/1980 et remariage avant le 13/1/1998 | 113 | 000049404090 | lu |

**Base de la réversion d'un défunt parti avec une minoration.** Avec *P* points et un coefficient *c*, la réversion porte sur min(0,60 × *P* ; *c* × *P*) points. La limite ne joue que si *c* < 0,60, donc pour un départ au moins 31 trimestres avant 67 ans. Un départ avec la décote du régime général donne *c* ≥ 0,78 : la minoration est alors sans effet sur la réversion.

**Trois différences avec le régime général** : le remariage éteint le droit ; un ex-conjoint seul n'a pas toute la réversion ; aucun report de part au décès d'un autre ayant droit.

## 3. Minimum contributif

| Règle | Article ou circulaire | Version (LEGIARTI) | État |
| :- | :- | :- | :- |
| Pension **au taux plein** portée à un minimum, à la liquidation | L. 351-10 | 000048697787 | lu |
| Montant simple × durée au régime général / durée maximale | D. 351-2-1 | 000047961314 | lu |
| Durée tous régimes supérieure à la durée maximale : elle la remplace au dénominateur | L. 351-10 ; exposé « Calcul » | 000048697787 | lu |
| Supplément pour périodes cotisées, (majoré − simple) × durée cotisée / durée maximale | D. 351-2-1 ; exposé « Calcul » | 000047961314 | lu |
| Seuil du supplément : **120 trimestres cotisés**, tous régimes, 4 par an au plus | D. 351-2-2 | 000054589231 | lu |
| Trimestres de l'assurance vieillesse des parents au foyer et des aidants : comptés comme cotisés, 24 au plus | L. 351-10 ; D. 351-2-2 | idem | lu |
| Surcote : calculée sur la pension **avant** minimum, puis ajoutée | L. 351-10 ; D. 351-2-1, dernier alinéa ; circulaire CNAV 2018-04, § 3.4.2 | 000047961314 | lu |
| Majoration de 10 % : sur la pension **portée au minimum**, surcote comprise | circulaires CNAV 2018-04, § 3.5, et 2022-26, § 3.1 | — | lu |
| Toutes les pensions personnelles doivent être demandées | L. 351-10-1 | 000019959488 | lu |
| Total des pensions personnelles, de base et complémentaires, limité à un plafond mensuel ; le complément est réduit du dépassement | L. 173-2 | 000036391874 | lu |
| Plafond : 1 120 € au 1/2/2014, puis suit le SMIC, aux mêmes dates | D. 173-21-4 | 000034624407 | lu |
| Pensions comptées : majorations pour enfants comprises, **sans la surcote** ; montants du mois de la date d'effet | R. 173-7 | 000023719554 | lu |
| Révision si une pension personnelle change ; plafond de la date d'effet, revalorisé comme les pensions | R. 173-8 | 000023719547 | lu |
| La revalorisation annuelle des pensions n'entraîne pas de révision | exposé « Calcul » | — | lu |
| Montants revalorisés chaque 1er janvier, au moins comme le SMIC depuis le 1er janvier précédent | L. 351-10 | 000048697787 | lu |
| Le complément servi est revalorisé comme les pensions | exposé « Calcul » | — | lu |

**Calcul, dans l'ordre** :

1. *pension* = montant calculé, sans surcote ni majoration ; taux plein exigé ;
2. *minimum* = simple × durée / durée maximale, plus le supplément à partir de 120 trimestres cotisés ;
3. *complément* = max(0 ; *minimum* − *pension*) ;
4. *total* = (*pension* + *complément*) × 1,1 si trois enfants + pension Agirc-Arrco avec ses majorations. La surcote n'y entre pas ;
5. si *total* > plafond, *complément* baisse de (*total* − plafond), divisé par 1,1 avec trois enfants, sans passer sous zéro ;
6. pension servie = *pension* + *complément* + surcote, le tout × 1,1 avec trois enfants.

La division par 1,1 vient de l'exemple de la circulaire 2022-26, § 3.1 : 1 175 € de pensions, un plafond de 1 135,73 €, et une majoration du minimum ramenée de 150 à 134,70 € au régime général. Refait à la main : 39,27 / 1,1 × 150 / 350 = 15,30.

**Pensions comptées ou non dans le plafond** : l'Agirc-Arrco propre l'est. Les réversions, de base ou complémentaires, ne le sont pas : le texte vise les pensions *personnelles*.

## 4. ASPA

| Règle | Article ou circulaire | Version (LEGIARTI) | État |
| :- | :- | :- | :- |
| 65 ans ; âge d'ouverture pour les inaptes et assimilés | L. 815-1 ; R. 815-1 | 000054477905 ; 000047633276 | lu |
| Résidence stable et régulière, au moins 9 mois par an | L. 815-1 | 000054477905 | lu |
| Montant : personne seule, **ou un seul allocataire dans le couple** ; couple quand les deux sont allocataires, versé par moitié | L. 815-4 ; D. 815-1 | 000006744840 ; 000036760292 | lu |
| Plafond : personne seule ou couple, marié, pacsé ou en concubinage ; égal au montant correspondant | L. 815-9 ; D. 815-2 | 000006744880 ; 000029619577 | lu |
| Allocation et ressources du couple limitées au plafond ; l'excédent est retiré | L. 815-9 | 000006744880 | lu |
| Deux allocataires : l'excédent est retiré par moitié à chacun | R. 815-28 | 000006753729 | lu |
| Séparés de fait, avec résidences distinctes : traités comme des personnes seules | R. 815-27 | 000006753721 | lu |
| Ressources : toutes les pensions, **réversions comprises**, revenus d'activité et du patrimoine | R. 815-22 | 000047770487 | lu |
| Ressources exclues : résidence principale, prestations familiales, aide au logement, tierce personne, etc. | R. 815-22 | idem | lu |
| Biens : revenu fictif de 3 % de leur valeur | R. 815-25 | 000006753705 | lu |
| Ressources des 3 mois précédents ; au-delà du plafond, celles des 12 mois | R. 815-29 | 000029968931 | lu |
| Abattement sur les revenus d'activité, par trimestre : 0,9 SMIC mensuel (personne seule), 1,5 (couple), au SMIC du 1er janvier | R. 815-29 | idem | lu |
| Toutes les pensions, personnelles et **de réversion**, doivent être demandées avant | L. 815-5 ; R. 815-2-1 | 000006744848 ; 000020791845 | lu |
| Effet : date de la pension si elle suit les 65 ans ; sinon, mois suivant les 65 ans ; jamais avant le mois suivant la demande | R. 815-33 | 000047633269 | lu |
| Personnes sans aucune pension : même allocation, servie par la mutualité sociale agricole | L. 815-7 ; R. 815-15 | 000033715689 ; 000039308797 | lu |
| Révision quand les ressources varient ; au nouveau montant quand une pension change | L. 815-11 ; R. 815-42 | 000054477893 ; 000006753836 | lu |
| Montants et plafonds revalorisés le 1er janvier comme les prix | L. 816-2 | 000036393188 | lu |
| Récupération sur la succession | L. 815-13 ; D. 815-3 | 000048697753 ; 000020562598 | lu |

**Montant.** Avec *R* les ressources du foyer après abattement :

- personne seule : max(0 ; seul − *R*) ;
- couple, un seul allocataire : min(seul ; max(0 ; couple − *R*)) ;
- couple, deux allocataires : max(0 ; couple − *R*) / 2 chacun.

Le deuxième cas n'est donc pas la simple différence entre plafond et ressources. En 2026, un couple sans ressources dont un seul membre a 65 ans touche 12 523,14 €, et non 19 442,21 €.

**ASPA et réversion.** Les réversions entrent dans les ressources de l'ASPA (R. 815-22), et doivent être demandées avant elle (R. 815-2-1). Dans l'autre sens, aucun texte lu n'exclut expressément l'ASPA des ressources de la réversion : R. 353-1 renvoie aux articles R. 815-18 à R. 815-20 et R. 815-22 à R. 815-25, et saute R. 815-21, qui prévoit une telle exclusion pour d'autres régimes. **La question est sans effet** : pour qui touche l'ASPA, réversions et ASPA comprises, les ressources ne dépassent jamais le plafond de la réversion.

| 2026, par an | Ressources maximales avec l'ASPA : plafond + abattement | Plafond de la réversion |
| :- | :- | :- |
| Personne seule | 12 523,14 + 3,6 × 1 823,03 = 19 086,06 € | 25 001,60 € |
| Couple | 19 442,21 + 6 × 1 823,03 = 30 380,41 € | 40 002,56 € |

L'écart se creuse ensuite, car le plafond de la réversion suit le SMIC et l'ASPA les prix. Le modèle peut donc ignorer l'ASPA dans la réversion.

## 5. Ordre des calculs

L'ordre du plan est **confirmé**, avec une précision à l'étape 3 :

1. acquisition des droits dans les deux régimes ;
2. liquidation au régime général ;
3. liquidation Agirc-Arrco : lit le **nombre de trimestres** de décote, pas le taux (ANI, art. 85, § 3) ;
4. minimum contributif : lit la pension Agirc-Arrco et ses majorations (L. 173-2, R. 173-7). L'Agirc-Arrco ne lit jamais le minimum ;
5. réversion du régime général : lit les pensions propres, complément et Agirc-Arrco compris (R. 353-1, R. 815-22). Elle ignore les réversions complémentaires (R. 353-1, 2°) ;
6. réversion Agirc-Arrco : ne lit que les droits du défunt et les mariages. Les étapes 5 et 6 sont indépendantes ;
7. ASPA : lit tout ce qui précède. Rien ne la lit (§ 4).

Aucun texte ne donne cet ordre d'un seul tenant : il découle de ce que chaque règle lit.

## 6. Barèmes et projection

### Séries ajoutées

| Fichier (`legislation/baremes/`) | Contenu | Période |
| :- | :- | :- |
| `agirc_arrco_valeur_achat.csv` | valeur d'achat du point, en dix-millièmes d'euro | 2019-2026 |
| `agirc_arrco_valeur_service.csv` | valeur de service du point, en dix-millièmes d'euro | 2019 au 1/11/2026 |
| `agirc_arrco_plafond_majoration.csv` | plafond annuel de la majoration pour enfants | 2019 au 1/11/2026 |
| `minimum_contributif.csv` | montants annuels, simple et majoré | 2013-2026 |
| `minimum_contributif_plafond.csv` | plafond mensuel des pensions personnelles | 2013 au 1/12/2026 |
| `aspa.csv` | montants annuels, seul et couple | 2013-2026 |

Aucun code ne les charge encore : c'est le travail des tâches 5 à 9.

**Contrôles faits** :

- **Troncature au centime** : 40 enchaînements sur 40 du minimum contributif et de l'ASPA se retrouvent en multipliant la valeur précédente par le coefficient, puis en tronquant. Sont mis à part les relèvements fixés par décret (ASPA d'octobre 2014 et de 2018 à 2020, minimum de septembre 2023 : 300 et 1 200 € par an).
- **Deux valeurs calculées** : le plafond de la majoration pour enfants au 1/11/2019 et au 1/11/2021 n'a pas été trouvé publié. Il est calculé avec la valeur de service, et marqué « calculé » dans le fichier. Le même calcul redonne à un centime près les cinq valeurs publiées ensuite.

**Pas de fichier pour ce qui se calcule** : l'abattement de l'ASPA (0,9 ou 1,5 × SMIC horaire × 1 820 / 12, tronqué au centime ; 1 640,73 et 2 734,55 € en 2026 ; vérifié sur les 12 années publiées, 2015-2026). Sur douze mois, la circulaire CNAV n° 2015-59 donne 5 247,06 et 8 745,10 € pour 2015 : 3,6 et 6 SMIC mensuels, sans arrondi par trimestre (ajout de la tâche 9).

**Montant mensuel de l'ASPA** (ajout de la tâche 9) : le douzième du montant annuel, **tronqué** au centime. En 2026, 12 523,14 / 12 = 1 043,595 est publié à 1 043,59 €, et 19 442,21 / 12 = 1 620,184 à 1 620,18 €.

### Convention du COR pour le point

Rapport annuel de juin 2026, p. 62 (« Le pilotage de l'Agirc-Arrco »), confirmé jusqu'en 2037 par l'annexe 1 de l'ANI du 5/10/2023 :

| Période | Valeur de service (1er novembre) | Valeur d'achat (1er janvier) |
| :- | :- | :- |
| 2026 | prix hors tabac − 0,4 point | salaire moyen de l'année précédente |
| 2027-2037 | salaire moyen − 1,16 point | salaire moyen de l'année précédente |
| à partir de 2038 | salaire moyen − 0,86 point | salaire moyen − 0,86 point |

Ces hypothèses viennent de la fédération et n'engagent pas les partenaires sociaux. Avec 0,7 % de croissance réelle des salaires, la valeur de service **baisse** en termes réels : −0,44 % par an, soit −4,7 % de 2026 à 2037.

### Projection dans le modèle

Règle : partir de la valeur qui suit la dernière réforme, la ramener en euros de 2020 par l'indice du modèle, puis la faire évoluer comme le droit le prévoit. I_p est l'indice des prix, I_w celui du salaire moyen (EAD-015).

| Barème | Valeur de départ | Pourquoi | En euros de 2020 | Évolution au 1er janvier *t* |
| :- | :- | :- | :- | :- |
| Minimum simple | 8 796,38 € (1/1/2024) | relèvement du 1/9/2023 | 7 489,73 € | I_w(*t*) |
| Minimum majoré | 10 513,61 € (1/1/2024) | idem | 8 951,87 € | I_w(*t*) |
| Plafond mensuel | 1 367,51 € (1/1/2024) | même date, pour garder son rapport au minimum | 1 164,37 € | I_w(*t*) |
| ASPA, seul et couple | 10 838,40 et 16 826,64 € (1/1/2020) | dernier relèvement exceptionnel | inchangés | I_p(*t* − 1) |
| Valeur d'achat | 17,3982 € (1/1/2020) | la règle d'indexation n'a pas changé depuis 2019 | inchangée | I_w(*t* − 1) ; COR à partir de 2038 |
| Valeur de service | 1,4587 € (1/11/2026) | fin de l'accord de 2023 et des gels de 2020 et 2025 | 1,2422 € | I_p jusqu'en 2026, puis COR |
| Plafond de la majoration pour enfants | 1 645,68 points | suit la valeur de service (ANI, art. 94) | — | × valeur de service |

Le 1/1/2024 est préféré au 1/9/2023 parce que les barèmes du modèle sont annuels, et parce que les trois montants s'y rapportent au même SMIC.

Écart en 2026 entre cette projection et les valeurs publiées :

| Barème | Projeté | Publié | Écart |
| :- | :- | :- | :- |
| Minimum simple | 9 171,24 € | 9 075,50 € | +1,1 % |
| Minimum majoré | 10 961,66 € | 10 847,22 € | +1,1 % |
| Plafond mensuel | 1 425,79 € | 1 410,89 € | +1,1 % |
| ASPA, personne seule | 12 490,40 € | 12 523,14 € | −0,3 % |
| Valeur d'achat | 20,7617 € | 20,1877 € | +2,8 % |
| Valeur de service au 1/11 | 1,4587 € | 1,4587 € | 0 |

L'indice I_w va plus vite que le SMIC et le PASS réels de 2020 à 2026 : +22,5 %, contre +18,4 et +16,8 %. Le SMIC et le PASS du modèle sont donc trop hauts de 3,4 et 4,8 % en 2026. Partir de la valeur d'achat de 2026 ramenée par I_w ferait acquérir environ 5 % de points en trop : c'est la raison du départ en 2020.

## 7. Divergences entre sources

| Point | Divergence | Lecture proposée |
| :- | :- | :- |
| Durée d'assurance maximale pour un ex-conjoint seul (Agirc-Arrco) | ANI, art. 112 : 172 trimestres dès 2019 ; fiche du régime : 170 pour les effets à partir du 1/10/2025, 171 à partir du 1/4/2028, 172 à partir du 1/4/2029 ; circulaire 2020-02-DRJ : 167 en 2020, 168 en 2023, 169 en 2026 | suivre l'ANI ; écart de 1,2 % au plus avec la fiche |
| Effet d'une variation de pension sur le minimum contributif | R. 173-8 : révision quand le montant des pensions a varié ; exposé CNAV : pas de révision pour la seule revalorisation annuelle | suivre l'exposé : complément fixé à la liquidation, puis revalorisé |
| Valeur d'achat dans l'exercice 2025 du COR | p. 62 : elle suit le salaire moyen jusqu'en 2037 ; p. 105 : dans l'exercice 2025, elle suivait la valeur de service | suivre la p. 62 et l'ANI de 2023, qui concordent |
| Circulaires 2025-21 et 2026-7 (versement unique) | la première écrit « inférieur à 100 points », la seconde « inférieur ou égal » | suivre l'ANI, art. 107 : inférieur ou égal |

## 8. Valeurs et références citées dans le plan

| Donnée du plan | Résultat | Source lue |
| :- | :- | :- |
| Point à 1,4587 € au 1/11/2026 | confirmé | circulaire Agirc-Arrco 2026-3-DT du 21/10/2026 |
| Minimum à 756,29 et 903,93 € par mois au 1/1/2026 | confirmé | circulaire CNAV 2025-33, § 2.4 |
| Plafond à 1 410,89 €, puis 1 444,89 € au 1/6/2026 | confirmé, **incomplet** : 1 468,00 € au 1/12/2026 | circulaires CNAV 2025-33, 2026-16 et 2026-38 |
| ASPA à 12 523,14 et 19 442,21 € par an | confirmé | circulaire CNAV 2025-29, § 7 |
| Circulaires 2025-32 (ASPA) et 2025-34 (minimum) | **référence fausse** : elles ne visent que Mayotte | circulaires 2025-29 et 2025-33 |

## 9. Couverture des tâches 5 à 10

| Tâche | Règle | Texte | Écart à inscrire par la tâche |
| :- | :- | :- | :- |
| 5 | assiette, tranches, taux, arrondi des points | § 2, lu | taux supérieurs de certaines entreprises d'avant 1993 |
| 5 | points de chômage indemnisé | § 2, lu | salaire du dernier emploi au lieu du salaire journalier de référence |
| 5 | incapacité de travail, activité partielle | § 2, lu | états absents de la population |
| 5 | années antérieures à 2019 | § 2, lu | règles actuelles appliquées rétroactivement (EAD-001) |
| 6 | coefficient de minoration | § 2, lu | arrondi du nombre de trimestres d'âge : celui du régime général |
| 6 | majoration pour enfants et plafond | § 2, lu | taux de 10 % pour tous les points, y compris d'avant 2012 ; enfants à charge (5 %) absents |
| 6 | date d'effet et valeur de service | § 2, lu | revalorisation du 1er novembre appliquée au 1er janvier suivant |
| 6 | versement unique et versement annuel | § 2, lu | absents : une petite pension est servie comme les autres et garde sa réversion |
| 6 | coefficients de solidarité 2019-2023 | § 2, lu | non repris (EAD-001) |
| 7 | montants, seuil de 120 trimestres, prorata | § 3, lu | durée tous régimes (EAD-012) ; trimestres de parent au foyer et d'aidant |
| 7 | surcote, 10 %, plafond, réduction | § 3, lu | aucun |
| 7 | révision du complément | § 3 et 7, lu | aucune révision après la liquidation |
| 7 | ressources de la réversion | § 5, lu | EAD-024 réduite |
| 8 | taux, âge, base, limite de points | § 2, lu | ouverture avant 55 ans |
| 8 | remariage, partage, fin de droit | § 2, lu | divorces d'avant le 1/7/1980 ; durée d'assurance de 172 trimestres (§ 7) |
| 8 | majoration pour enfants à 100 % | § 2, lu | — |
| 8 | décès antérieurs à 2019 | § 2, en partie | règles actuelles appliquées à tous les décès |
| 9 | âge, plafonds, montant, partage, abattement | § 4, lu | inaptitude avant 65 ans ; patrimoine ; résidence ; récupération sur succession |
| 9 | ressources : pensions et réversions | § 4, lu | période de 3 ou 12 mois |
| 10 | date d'effet, révision | § 4, lu | réexamen au 1er janvier ; demande supposée immédiate |
| 10 | personnes sans pension | § 4, lu | — |
| 5 à 10 | projection des barèmes | § 6 | EAD-015, déjà complétée |

## 10. Textes cités mais non lus

- Règles de réversion de l'Arrco et de l'Agirc pour les décès d'avant 2019 (accord du 8/12/1961, convention du 14/3/1947).
- Circulaires CNAV 2023-16 (réforme du minimum contributif), 2005-30 et 2009-17 (calcul du minimum) : la règle est lue dans les articles en vigueur et dans l'exposé.
- Circulaires qui portent les montants d'avant 2025 : les séries viennent des barèmes de la CNAV, qui les citent.
- Accord Agirc-Arrco pour 2027-2030 : pas encore conclu au 23/12/2026. La valeur d'achat de 2027 n'est pas fixée ; celle de 2026 s'applique en attendant (circulaire 2026-4-SG-DRJ du 19/11/2026).
