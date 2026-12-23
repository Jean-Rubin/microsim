# Textes de J2 : enfants, réversion, revalorisation

Produit par la tâche 2 de [plan-J2.md](plan-J2.md). Lecture faite le 23/12/2026. Ce document dit ce que prévoient les textes ; les écarts du modèle sont dans [ecarts-au-droit.md](ecarts-au-droit.md).

« Lu » : le texte lui-même a été lu, dans la version indiquée. « Exposé » : la règle est lue sur le site de la CNAV, qui cite un texte non lu. « Non lu » : texte cité par une source, jamais ouvert.

## 1. Où lire les textes

| Source | Accès | Usage |
| :- | :- | :- |
| Base LEGI (DILA, open data) : textes consolidés officiels, avec versions et dates d'effet | `https://echanges.dila.gouv.fr/OPENDATA/LEGI/` : archive complète (1,2 Go) et incréments quotidiens | articles du code, décrets, arrêtés |
| Exposés et barèmes de la CNAV | `https://legislation.lassuranceretraite.fr/api/v1`, routes `/expose/exposesByMenuId/{id}` et `/baremes/baremesByMenuId/{id}` | pratique de la caisse, séries |
| Circulaires de la CNAV | récentes : `…/Pdf/circulaire_cnav_AAAA_NN_JJMMAAAA.pdf` ; anciennes : `…/api/v1/reference/referencesByFileLeafRef/{nom}.aspx`. Le nom exact est dans les liens de l'exposé brut (`CR_CN_2005017_11042005`, `CR_CN_10590_15111990`, `LE_MIN_22032005`) | précisions et exemples |

Légifrance refuse les accès automatisés (403), mais LEGI contient les mêmes textes. État lu : archive du 8/11/2026 et ses 48 incréments jusqu'au 22/12/2026. L'identifiant `LEGIARTI…` désigne une version précise d'un article.

**Piège** : la date d'entrée en vigueur affichée par LEGI n'est pas toujours la date d'effet des pensions concernées. Celle-ci est dans la note de l'article ou dans l'article d'application du décret (exemple : R. 173-3-2, § 2).

## 2. Enfants

Articles du code de la sécurité sociale (CSS).

| Règle | Article | Version (LEGIARTI) | S'applique | État |
| :- | :- | :- | :- | :- |
| Maternité : 4 trimestres à la mère, par enfant | L. 351-4, I | 000053280393 | pensions à compter du 1/9/2026 | lu |
| Éducation : 4 trimestres par enfant ; au choix des parents, 2 au moins à la mère ; sans choix, à la mère ; couple de même sexe : moitié chacun | L. 351-4, II | idem | idem | lu |
| Éducation : un trimestre au plus par année de résidence avec l'enfant pendant ses 4 premières années ; 4 trimestres si l'enfant meurt avant | L. 351-4, VI | idem | idem | lu |
| Éducation : chaque parent doit avoir deux ans d'assurance, sauf parent ayant élevé seul l'enfant | L. 351-4, VII | idem | idem | lu |
| Décès d'un parent avant la majorité de l'enfant : trimestres d'éducation au survivant qui l'a élevé | L. 351-4, II | idem | idem | lu |
| Enfants nés avant 2010 : éducation à la mère, sauf père ayant prouvé, dans un délai aujourd'hui expiré, avoir élevé seul l'enfant (un trimestre par année) | loi n° 2009-1646, art. 65, IX | 000021530945 | pensions à compter du 1/4/2010 | lu |
| Majoration de 10 % : au moins 3 enfants eus, ou élevés 9 ans avant 16 ans et à charge | L. 351-12 ; R. 351-30 ; L. 342-4 ; R. 342-2 | 000047453177 ; 000006750045 ; 000006742617 ; 000006749334 | en vigueur | lu |
| La majoration de 10 % se calcule surcote comprise | D. 351-1-4, dernier alinéa ; circulaire 2022-26, § 3.2 | 000053356001 | depuis le 1/1/2026 (texte) | lu |
| La majoration de 10 % s'ajoute après le maximum de la pension | circulaire 2022-26, § 3.4 et 3.5 | — | — | lu |
| Surcote parentale : l'âge à partir duquel la surcote court est abaissé d'un an, s'il est d'au moins 63 ans, pour qui a au moins un trimestre au titre des enfants | L. 351-1-2-1 | 000051289776 | en vigueur | lu |
| Surcote : 1,25 % par trimestre cotisé au-delà de l'âge et de la durée requise, 4 trimestres par an au plus | L. 351-1-2 ; D. 351-1-4 | 000025014540 ; 000053356001 | en vigueur | lu |
| Salaire annuel moyen : 25 années ; **24** pour qui a une majoration de durée au titre d'un seul enfant, **23** au titre de deux ou plus | R. 173-3-2, I | 000054589934 | pensions à compter du **1/9/2026** (décret n° 2026-699, art. 6) | lu |
| Majorations d'autres régimes ouvrant le même droit | R. 351-2-1 | 000054589948 | en vigueur depuis le 1/8/2026 | lu |

Conséquences :

- **Le nombre d'années n'est plus dans R. 351-29**, qui renvoie à R. 173-3-2 depuis le 1/1/2026 ; R. 351-29-1 est abrogé.
- **24 ou 23 ans : il faut bénéficier d'une majoration.** Le nombre d'enfants ne suffit pas. Un père sans trimestre au titre de ses enfants reste à 25 ans. Idem pour la surcote parentale.
- **Surcote parentale : natifs à compter du 1/4/1965**, premiers à avoir un âge d'ouverture de 63 ans (L. 161-17-2, 000053280889, pensions à compter du 1/9/2026). La condition porte sur l'âge, pas sur la génération : une réforme de l'âge d'ouverture change la population concernée. Le plafond de 5 % n'est écrit nulle part ; il découle des 4 trimestres par an.
- **Décret n° 2026-700** (lu) : départ anticipé pour carrière longue et code des pensions civiles et militaires. Hors du jalon (EAD-005).

## 3. Réversion

| Règle | Article ou circulaire | Version (LEGIARTI) | État |
| :- | :- | :- | :- |
| Droit du conjoint survivant, sous condition d'âge et de ressources | L. 353-1 | 000047453693 | lu |
| Âge : 55 ans | D. 353-3 | 000020090020 | lu |
| Conjoint divorcé assimilé ; partage au prorata de la durée de chaque mariage ; la part d'un bénéficiaire décédé accroît les autres | L. 353-3 | 000006742651 | lu |
| Durée de mariage de date à date, en mois, arrondie à l'inférieur ; parts fixées à la première liquidation ; report le 1er du mois suivant le décès | R. 353-4 | 000006749411 | lu |
| Report aussi au décès d'un ayant droit qui n'avait encore rien demandé | circulaire 120/82, § 6 | — | lu |
| Remariage du survivant : sans effet sur le droit, depuis le 1/7/2004 | circulaire 2005-17, § 13 | — | lu |
| Date d'effet : 1er d'un mois ; au plus tôt le mois suivant le décès si la demande est faite dans l'année ; pas avant l'âge | R. 353-7 | 000020082988 | lu |
| Montant : 54 % de la pension principale dont l'assuré « bénéficiait ou eût bénéficié » | D. 353-1 | 000053356066 | lu |
| Assuré mort avant l'âge du taux plein automatique : pension qui lui aurait été allouée au titre de l'inaptitude, donc à 50 % | R. 353-6 ; circulaire 2005-17, § 211 | 000024113077 | lu |
| Assuré mort sans pension : conditions non fixées par ailleurs = celles des personnes de 57 ans l'année du décès | R. 353-3 | 000024113043 | lu |
| Base : avant minimum et maximum, hors majoration de 10 %, surcote comprise, revalorisée jusqu'à l'effet de la réversion | exposés « Montant » et « Retraite de l'assuré décédé » ; circulaire 2018-04, § 5 | — | lu |
| Durée de l'assuré décédé arrêtée au dernier trimestre civil précédant le décès | circulaire 2018-04, § 5 (exemple) ; exposé | — | lu |
| Minimum, réduit à autant de soixantièmes que de trimestres sous 60 | L. 353-1 ; D. 353-1 | 000047453693 ; 000053356066 | lu |
| En cas de partage : chaque part comparée au minimum et au maximum, réduits comme la durée du mariage | circulaire 105/90, § 3 | — | lu |
| Revalorisation : le montant **non plafonné** est revalorisé, puis comparé au maximum ; s'il a été réduit, c'est le montant réduit qui est revalorisé | circulaire 105/90, § 22 | — | lu |
| Comparaison au minimum à chaque revalorisation si la réversion n'est pas réduite ; aucune si elle l'est | circulaire 105/90, § 21 | — | lu |
| Maximum : 54 % du maximum opposable au défunt ; 54 % de la surcote s'ajoutent au-delà | circulaires 120/82, § 4 (taux d'alors : 52 %) et 2018-04, § 5 | — | lu |
| Plafond de ressources : 2 080 SMIC horaires au 1er janvier ; 1,6 fois ce montant pour un ménage | D. 353-1-1 | 000006736552 | lu |
| Ménage : époux, partenaires de PACS et concubins ; seuls s'ils sont séparés de fait | R. 815-27 | 000006753721 | lu |
| Ressources des 3 mois civils précédant l'effet, comparées au quart du plafond ; au-delà, celles des 12 mois | R. 353-1 | 000038790257 | lu |
| Revenus d'activité du survivant de 55 ans ou plus : abattement de 30 % ; pas sur les revenus de remplacement, ni sur ceux du nouveau conjoint | R. 353-1 ; circulaire 2005-17, § 1442 | 000038790257 | lu |
| Ressources exclues : revenus du défunt ; réversions complémentaires ; biens venus du défunt | R. 353-1 | 000038790257 | lu |
| Réversions de base du régime général et des régimes alignés : exclues pour ouvrir le droit, comptées pour réduire le montant | circulaire 2005-17, § 142 ; R. 173-17 | 000053335508 | lu |
| Réduction du dépassement | L. 353-1, dernier alinéa ; circulaire 2005-17, § 31 | 000047453693 | lu |
| Révision le 1er du mois suivant la variation des ressources, appréciées sur 3 mois | R. 353-1-1 ; R. 815-42 ; circulaire 2010-58, § 2 | 000053335692 ; 000006753836 | lu |
| Dernière révision : 3 mois après la dernière pension personnelle, de base ou complémentaire ; sans droit personnel, à l'âge d'ouverture | R. 353-1-1 | 000053335692 | lu |
| Majoration de 10 % pour trois enfants, au moins un dixième du minimum de réversion | L. 353-1 ; R. 353-2 | 000006749405 | lu |
| Majoration de 11,1 % : âge du taux plein automatique, toutes les pensions demandées, total sous un plafond trimestriel ; réduite du dépassement | L. 353-6 ; R. 353-12 ; R. 353-13 ; D. 353-4 | 000019959401 ; 000020791843 ; 000053335717 ; 000020791861 | lu |
| Majoration forfaitaire par enfant à charge | L. 353-5 ; R. 353-9 à R. 353-11 | 000031688429 ; 000031828755 ; 000006749416 ; 000053335708 | lu |
| Assuré disparu depuis plus d'un an | L. 353-2 ; R. 353-8 | 000006742683 ; 000006749414 | lu |
| Avance sur l'action sociale | L. 353-4 | 000006742684 | lu |

### Ordre de calcul

Aucun texte ne donne l'ordre complet. Il est **reconstitué** à partir des textes ci-dessus :

1. base = pension principale du défunt, à 50 % s'il est mort avant l'âge du taux plein automatique, revalorisée ;
2. ouverture : ressources **sans** la réversion ≤ plafond, sinon rejet ;
3. part = 54 % de la base × mois de mariage / total des mois de mariage des ayants droit ;
4. part portée au minimum, réduit en soixantièmes puis comme la durée du mariage ;
5. réduction : dépassement de (part + ressources) sur le plafond, sans descendre sous zéro ;
6. ramenée au maximum, réduit comme la durée du mariage ; 54 % de la surcote restent dus au-delà ;
7. majoration de 10 % sur le montant obtenu, plancher de R. 353-2 ;
8. majoration de 11,1 % sur le même montant, hors majoration de 10 %, réduite du dépassement de son plafond.

Étape 5 avant étape 6 : circulaire 105/90, § 22, et exposé « Montant », qui comparent au maximum le montant déjà réduit. Cette circulaire visait les anciennes règles de cumul ; l'exposé l'applique à la condition de ressources. Étapes 7 et 8 : circulaire 2022-26, § 3.6 ; D. 353-4.

**À ne pas recopier** : l'exemple de la circulaire 2022-26, § 3.6, donne 250 € × 11,1 % = 27,25 €. Le produit vaut 27,75 €. La suite de l'exemple n'en dépend pas, car la majoration y est écrêtée à 20 €.

## 4. Revalorisation, plafonnement et arrondis

| Règle | Article | Version (LEGIARTI) | État |
| :- | :- | :- | :- |
| Pensions revalorisées au 1er janvier par le coefficient de L. 161-25 ; ni exception ni prorata pour les pensions récentes | L. 161-23-1 | 000051289722 | lu |
| Coefficient : évolution de la moyenne sur douze mois des prix hors tabac, au moins 1 | L. 161-25 | 000031781092 | lu |
| Coefficient arrondi à la troisième décimale | R. 161-21 | 000032348340 | lu |
| Salaires portés au compte revalorisés comme les pensions | L. 351-11 | 000031688444 | lu |
| Pension limitée à 50 % du plafond de la sécurité sociale | arrêté du 9 octobre 1986, art. 2 | 000006784464 | lu |
| Pension ramenée au maximum avant la surcote | exposé « Surcote » ; circulaire 2018-04 | — | lu |
| Année d'entrée en jouissance exclue du salaire annuel moyen | R. 351-29, I, C, 2° | 000053335651 | lu |
| Cotisations arrêtées au dernier trimestre civil précédant l'entrée en jouissance | R. 351-1 | 000006749339 | lu |
| Cotisations et assiettes arrondies à l'euro ; revenus du salaire annuel moyen arrondis à l'euro | L. 133-10 ; exposé « Revenu annuel moyen » | 000029956107 | lu |

Aucun article en vigueur parmi les L., R. et D. 351 à 359, 161, 173, 130 et 133 du CSS ne fixe l'arrondi du montant d'une pension.

## 5. Barèmes

Deux séries sont ajoutées, 2013-2026, car elles ne se déduisent d'aucune autre :

- `legislation/baremes/reversion_minimum.csv` : minimum annuel, en centimes ;
- `legislation/baremes/reversion_plafond_majoration.csv` : plafond trimestriel de la majoration de 11,1 %.

Elles sont datées au jour, car certaines revalorisations ont eu lieu en cours d'année (1/10/2015, 1/10/2017, 1/7/2022). Les valeurs de 2026 sont aussi lues dans la circulaire 2025-29. `charger_baremes_rg` les charge, et `montant_en_vigueur` donne la valeur à une date.

**Pas de fichier pour les deux autres barèmes : ils se calculent**, et une copie pourrait diverger. Vérifié sur les 13 années de `pass_smic.csv` (2014-2026), au centime près, et comparé aux barèmes publiés par la CNAV dans `tests/legislation/test_reversion.cpp` :

| Barème | Formule | 2026 |
| :- | :- | :- |
| Plafond de ressources, personne seule | 2 080 × SMIC horaire au 1er janvier | 25 001,60 € |
| Plafond de ressources, ménage | 1,6 × le précédent | 40 002,56 € |
| Maximum de la pension | 50 % × PASS | 24 030,00 € |
| Maximum de la réversion | 54 % × 50 % × PASS | 12 976,20 € |

**Troncature** : dans les deux séries, chaque valeur est la précédente multipliée par le coefficient, **tronquée** au centime (22 enchaînements sur 22). Un arrondi au plus proche donnerait 4 019,14 € au lieu de 4 019,13 € en 2026. La CNAV a appliqué en 2020 à ces barèmes le coefficient de 1,010, celui des petites pensions.

Projection au-delà de 2020 : EAD-015. Les deux séries suivent les prix, les trois autres barèmes le SMIC ou le PASS.

## 6. Divergences entre sources

| Point | Divergence | Lecture proposée |
| :- | :- | :- |
| Défunt déjà pensionné, mort avant l'âge du taux plein automatique | R. 353-6 vise « le pensionné ou le titulaire de droits » ; l'exposé et la circulaire 2005-17 n'appliquent les 50 % qu'à l'assuré sans pension et partent sinon de la pension servie | suivre l'article ; ne change rien si le défunt était parti à taux plein |
| Majoration de 10 % du survivant dans ses ressources | L. 351-12, al. 3, l'inclut ; la circulaire 2005-17, § 142, et la lettre ministérielle du 22/3/2005 (lue) l'excluent en citant cet article | suivre la lettre, instruction explicite et favorable à l'assuré |
| Majoration de 10 % et plafond des 11,1 % | aucune : elle est comptée (circulaire 2010-15 ; exposé) | la compter |
| Année du SAM et durée maximale d'un défunt sans pension | circulaire 2005-17 : année du décès ; exposé actuel : génération du défunt | suivre l'exposé, plus récent, et R. 353-3 |

Les deux premières lectures sont des choix du modèle, inscrits au registre (EAD-027).

## 7. Couverture des tâches 6 à 8

| Tâche | Règle | Texte | Écart à inscrire par la tâche |
| :- | :- | :- | :- |
| 6 | trimestres de maternité et d'éducation | § 2, lu | aucun choix des parents ; résidence et condition de deux ans simplifiées |
| 6 | trimestres d'éducation avant 2010 | § 2, lu | père ayant élevé seul l'enfant |
| 6 | salaire annuel moyen sur 24 ou 23 ans | § 2, lu | — |
| 7 | surcote parentale | § 2, lu | trimestres déduits de totaux annuels (EAD-010) |
| 7 | majoration de 10 % | § 2, lu | enfants du conjoint non suivis (EAD-022) ; enfant né après l'effet (EAD-023) |
| 7 | maximum de la pension | § 4, lu | non recomparé à la revalorisation (EAD-014) |
| 7 | durée arrêtée au trimestre civil précédent | § 4, lu | aucun (EAD-017 levée) |
| 8 | ouverture, âge, date d'effet | § 3, lu | demande supposée immédiate (EAD-026) |
| 8 | base, défunt mort avant l'âge du taux plein | § 3 et 6, lu | lecture de R. 353-6 (EAD-027) |
| 8 | minimum, partage, maximum | § 3, lu | ordre reconstitué ; durée tous régimes (EAD-012) |
| 8 | ressources, réduction, dernière révision | § 3, lu | complémentaires (J3), patrimoine, plusieurs réversions (EAD-024) ; majoration de 10 % (EAD-027) |
| 8 | majorations de 10 % et de 11,1 % | § 3, lu | plancher des 10 % (EAD-027) |
| 8 | enfant à charge, assuré disparu, pension de veuve ou de veuf invalide | § 3, lu, sauf la dernière | hors champ (EAD-025) |

## 8. Textes cités mais non lus

- Articles du CSS sur la pension d'invalidité de veuve ou de veuf (L. 342-1 et suivants, sauf L. 342-4, R. 342-1 et R. 342-2).
- Circulaire de revalorisation au 1er janvier 2027 : pas encore parue au 22/12/2026. Le PASS de 2027 l'est (circulaire 2026-40), mais `pass_smic.csv` n'est pas prolongé : la simulation n'utilise pas les valeurs publiées après 2020 (EAD-015).
