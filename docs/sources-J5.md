# Sources de J5 : règles historiques, cibles et protocole

Produit par la tâche 1 de [plan-J5.md](plan-J5.md). Lectures faites le 28/12/2026. Ce document donne :

- les séries et les règles d'avant 2020 que les tâches 2 à 5 codent (§ 2 à 5) ;
- les cibles (§ 6) et le **protocole figé** (§ 7) des tâches 6 à 15 ;
- les points tranchés (§ 8) et ce qui manque (§ 9) ;
- les sources des carrières et des salaires (§ 10, tâche 7) ;
- l'immigration (§ 13, tâche 10).

Les écarts du modèle sont dans [ecarts-au-droit.md](ecarts-au-droit.md).

« Lu » : le texte ou le fichier lui-même a été lu, dans la version indiquée. « Exposé » : lu dans un document officiel qui cite un texte non lu. « Barème » : valeur lue dans une base de barèmes, sans son texte d'origine. « Non lu » : cité, jamais ouvert.

## 1. Où lire

`000006749434` abrège `LEGIARTI000006749434`. CSS, CPCMR, décret CNRACL et lois : identifiants dans [sources-J4.md](sources-J4.md), § 1. Le code d'avant 2004 de la CNRACL est le décret n° 65-773 du 9/9/1965. LEGI ne remonte pas au-delà de la codification de 1985 pour le CSS : la rédaction du 21/12/1985 est retenue dès le 1/4/1983 (ordonnance n° 82-270 et décret n° 82-628, qui l'ont créée, sont dans LEGI mais n'ont pas été confrontés article par article).

| Source | Accès | Licence, usage |
| :- | :- | :- |
| Base LEGI (DILA) | `https://echanges.dila.gouv.fr/OPENDATA/LEGI/`, archive du 8/11/2026 | licence ouverte ; tous les textes « lus » |
| **Barèmes de l'IPP**, format YAML | `https://gitlab.com/ipp/partage-public-ipp/baremes-ipp/baremes-ipp-yaml`, commit `9f720b09aa3566bbddf9c2291f15c6a35919d776` (28/10/2026) | **licence ouverte (Etalab), vérifiée** : reprise permise avec mention de la source. « IPP » ci-dessous, chemins relatifs à `parameters/` |
| **Barèmes de la CNAV** | `https://legislation.lassuranceretraite.fr/api/v1/baremes` (JSON, tous les barèmes) | revalorisations, minimum contributif, plafonds, coefficients de 2013 à 2026 |
| CNAV, coefficients de 1949 à 2012 | même site, `/_layouts/CAMPUS/Campus-baremes/js/declare/decREVCOEFSALCOT.js` (86 tables) | coefficients applicables aux salaires |
| Insee, base BDM | `https://bdm.insee.fr/series/sdmx/data/SERIES_BDM/<série>` | prix, salaires |
| Insee, projections de juin 2026 | `https://www.insee.fr/fr/statistiques/8990858` (scénarios), `…/8990899` (mortalité) | cibles démographiques |
| Insee, population | `…/8999013` (âge), `…/8999021` (situation conjugale), `…/8721189` (mortalité observée) | cibles démographiques |
| DREES, données ouvertes | `https://data.drees.solidarites-sante.gouv.fr/`, jeux `1393_les-effectifs-et-montants-de-pension-des-retraites` et `donnes_eacr` (EACR), `3013_donnees-statistiques-sur-les-caracteristiques-des-retraites` et `4178_distribution-des-pensions-mensuelles` (EIR 2020), `2596_les-droits-valides-au-cours-de-la-carriere` (EIC 2017), `1377_le-minimum-vieillesse` | cibles |
| DREES, *Les retraités et les retraites*, édition 2026 | `https://www.vie-publique.fr/files/rapport/pdf/305111.pdf` | définitions, fiches 11, 22, 23 et 26 à 28 |
| COR, rapport de juin 2026 et classeurs de données | `https://www.cor-retraites.fr/rapports-du-cor/rapport-annuel-cor-juin-2026-evolutions-perspectives-retraites-france` | cibles, séries, contrôles |
| DGAFP, *Chiffres clés 2026* | `https://www.fonction-publique.gouv.fr/files/files/publications/publications-dgafp/cc-2026-web.pdf` | structure par versant |

**Barèmes de l'IPP : à recouper avec les textes, jamais repris seuls.** Quatre erreurs trouvées :

| Fichier IPP | Valeur IPP | Valeur retenue |
| :- | :- | :- |
| `retraites/secteur_public/pension_civile/decote.yaml`, 2010 | 0,65 % | **0,625 %** (loi 2003-775, art. 66, III, lu) |
| `…/pension_civile/trimtp.yaml`, générations 1944 à 1948, valeurs de « 2014 » | 151 à 155 | **152 à 160** (même loi, art. 66, II, lu) |
| `…/regime_general_cnav/reval_s*`, coefficient du salaire de 1957 au 1/1/1994 | 11,875 | **22,875** (table de la CNAV) |
| `…/unirs/` avant 1999 | s'écarte de plus de 0,5 % du COR 31 années sur 42 | série Arrco du **COR** (§ 5) |

## 2. Séries (tâche 2)

| Série | Source retenue | Période | Recoupement |
| :- | :- | :- | :- |
| **Prix** | Insee BDM `010605954` (tabac compris) ; `001763852` (hors tabac) | 1901-2025 ; hors tabac : depuis 1990 | feuille « Prix » du COR (`hypo_Salaires_Prix_PIB_2026.xlsx`), même série |
| **Salaire moyen** | COR, même classeur, feuille `SMPT_AP` : (salaires bruts + revenu mixte) / emploi, corrigé de l'activité partielle en 2020 et 2021 | 1949-2025, projeté **année par année** jusqu'en 2070 | Insee D11 `011785411` / emploi salarié en équivalent temps plein `011793487` |
| Plafond de la sécurité sociale | IPP `prelevements_sociaux/pss` | 1930-2026 | COR : 76 années, aucun écart en moyenne annuelle |
| SMIC horaire, salaire validant un trimestre | IPP ; barèmes CNAV « salaire validant un trimestre » | 1950-2026 ; 1930-2026 | COR : 76 années, aucun écart sur le second ; SMIC annuel différent de 2000 à 2005 (garanties mensuelles), sans usage ici |
| Coefficients applicables aux **salaires** | tables CNAV | effets de 1949 à 2026 | règle de reconstitution ci-dessous |
| Coefficients applicables aux **pensions** | barème CNAV « Coefficients de revalorisation des retraites » | 1949-2026 | IPP `revalorisation_pension.yaml` |
| Point d'indice | IPP ; `legislation/baremes/point_indice.csv` pour la fin | 9/1951-2026 | `scripts/series-fonction-publique.py` |

Quatre points de contrôle du salaire moyen du COR, en euros : 1949, 413,71 ; 2019, 36 605 ; 2020, 36 231 (35 343 sans la correction) ; 2025, 42 110.

**Conversion** : 1 € = 6,55957 F ; 1 F = 100 anciens francs. Les fichiers de l'IPP gardent la monnaie d'origine dans les champs « nominal ».

**EAD-015 à corriger à la tâche 2** : la trajectoire de 2026 à 2039 du salaire moyen n'existe pas seulement en graphique, elle est dans ce classeur (croissance réelle : −0,2 % en 2026, 0,48 % en 2027, 0,53 % en 2028, 0,6 % en 2029, 0,79 % en 2030, 0,7 % à partir de 2040).

### Coefficients applicables aux salaires

- **Depuis 1994** : la table d'une date d'effet est la précédente multipliée par le coefficient de revalorisation, **tronquée au millième à chaque étape**. Un salaire de l'année *y* a le coefficient 1 jusqu'à la première revalorisation postérieure au 1/1/*y* ; une revalorisation en cours d'année *y* s'applique donc aux salaires de *y*. Cette règle redonne exactement les 12 tables publiées de 2013 à 2026 pour les salaires depuis 1947, sauf une coquille de la CNAV (salaire de 1955, table de 2024 : 40,887 au lieu de 43,054), ainsi que la table de 2026 du dépôt.
- **Avant 1994** : arrondis irréguliers, et les salaires de l'année qui précède l'effet ont le coefficient 1 au 1er janvier. Prendre les tables de la CNAV telles quelles, sans les reconstituer.
- Les taux sont ceux des pensions, sauf le 1/1/2019 (salaires **1,015**, pensions 1,003) et le 1/1/2020 (salaires 1,010).
- Les hausses du 1/7/1983 et du 1/1/1989 valent aussi pour les salaires : elles manquent dans la série de l'IPP.

### Coefficients applicables aux pensions du régime général

Barème de la CNAV, lu en entier, depuis 1983 :

| Année | Coefficient (date d'effet) |
| :- | :- |
| 1983 à 1986 | 1,04 (1/1/83) ; 1,04 (1/7/83) ; 1,018 (1/1/84) ; 1,022 (1/7/84) ; 1,034 (1/1/85) ; 1,028 (1/7/85) ; 1,013 (1/1/86) ; 1,005 (1/10/86) |
| 1987 à 1990 | 1,018 (1/1/87) ; 1,01 (1/7/87) ; 1,026 (1/1/88) ; 1,013 (1/7/88) ; 1,013 (1/1/89) ; 1,012 (1/7/89) ; 1,0215 (1/1/90) ; 1,013 (1/7/90) |
| 1991 à 1995 | 1,017 (1/1/91) ; 1,008 (1/7/91) ; 1,01 (1/1/92) ; 1,018 (1/7/92) ; 1,013 (1/1/93) ; 1,02 (1/1/94) ; 1,012 (1/1/95) ; 1,005 (1/7/95) |
| 1996 à 2008, au 1er janvier | 1,02 ; 1,012 ; 1,011 ; 1,012 ; 1,005 ; 1,022 ; 1,022 ; 1,015 ; 1,017 ; 1,02 ; 1,018 ; 1,018 ; 1,011 ; puis 1,008 (1/9/08) |
| 2009 à 2019 | 1,01 (1/4/09) ; 1,009 (1/4/10) ; 1,021 (1/4/11) ; 1,021 (1/4/12) ; 1,013 (1/4/13) ; 1,001 (1/10/15) ; 1,008 (1/10/17) ; 1,003 (1/1/19) |
| 2020, selon la **pension totale** | 1,01 jusqu'à 2 000 € ; 1,008 jusqu'à 2 008 € ; 1,006 jusqu'à 2 012 € ; 1,004 jusqu'à 2 014 € ; 1,003 au-delà |
| 2021 à 2026 | 1,004 (1/1/21) ; 1,011 (1/1/22) ; 1,04 (1/7/22) ; 1,008 (1/1/23) ; 1,053 (1/1/24) ; 1,022 (1/1/25) ; 1,009 (1/1/26) |

## 3. Régime général depuis le 1er avril 1983 (tâche 3)

### Durée, taux, salaire annuel moyen

| Règle | Texte | État |
| :- | :- | :- |
| Pension depuis 60 ans, effet au 1er d'un mois | L. 351-1 ; R. 351-37 | lu |
| **Effets jusqu'au 31/12/1993** : taux plein de 50 % à 150 trimestres ou 65 ans ; minoration de **2,5 % du taux plein par trimestre, soit 1,25 point** ; plus petit nombre entre trimestres jusqu'à 65 ans et trimestres manquants, arrondi supérieur | R. 351-27 `000006749434` | lu |
| **Durée du taux plein** : 150 (nés avant 1934), puis 151 (1934) … 159 (1942) ; 160 à partir de 1943, ou pour tout effet après le 31/12/2002 ; né en décembre 1942, effet du 1/1/2003 : 159 | R. 351-45 `000006749449`, `000006749450` ; R. 351-27 `000006749435` | lu |
| **Durée depuis 2009** : 160 (nés avant 1949), 161 (1949), 162 (1950), 163 (1951), 164 (1952), 165 (1953 et 1954), 166 (1955 à 1957) ; ensuite loi de 2014, déjà dans `params/duree_requise_avant_2023.csv` | R. 351-27 `000020082993` ; loi 2003-775, art. 5 `000006758542`, `000020627929`, `000023030932` ; décrets 2010-1734, art. 9 `000023383430` (1953 et 1954), 2011-916, art. 1 `000024424403` (1955), 2012-1487 `000026882922` (1956), 2013-1155 `000028324794` (1957) | lu |
| **Décote depuis 2004** : même calcul, coefficient de 2,5 % (nés avant 1944), puis 0,125 de moins par génération, jusqu'à **1,25 % (nés après 1952)**, soit 0,625 point par trimestre comme aujourd'hui | R. 351-27 `000006749436` | lu |
| **Salaire annuel moyen** : 10 meilleures années (nés avant 1934), 11 (1934) … 24 (1947), 25 (nés après 1947). La borne « ou effet après le 31/12/2007 » a disparu avec la rédaction du 27/4/2007 : 24 pour tous les nés de 1947, quel que soit l'effet | R. 351-29 `000006750038`, `000006750040` ; R. 351-29-1 | lu |
| Années retenues : depuis le 15/2/2004, seulement celles qui valident au moins un trimestre | R. 351-29 `000006750041`, `000006750042` | lu |
| **Proratisation** : 150 jusqu'aux effets de 2003 ; ensuite 150 (nés avant 1944), 152 (1944), 154 (1945), 156 (1946), 158 (1947), puis la durée du taux plein. La rédaction de 2004 limitait ce barème aux effets d'avant 2008 ; celle du 27/4/2007 a levé la limite avant qu'elle serve | R. 351-6 | lu |
| Trimestre validé : 200 heures de SMIC au 1er janvier depuis 1972 ; montant trimestriel de l'AVTS de 1949 à 1971 ; 18 F de 1946 à 1948 ; 150 heures depuis 2014 | R. 351-9 | lu |
| Année de l'effet : un trimestre validé au plus par trimestre civil écoulé, **aussi pour les départs passés** | R. 351-1 ; circulaire CNAV n° 2018-04, § 3.2 ([sources-J4bis.md](sources-J4bis.md)) | lu |
| Garantie de 1983 : jamais moins que la pension calculée avec les règles d'avant le 1/4/1983 | L. 351-1 | lu ; non reprise (EAD-067) |
| Versement forfaitaire unique, égal à quinze fois la pension annuelle, quand elle est sous un seuil (175 F, puis revalorisé) ; supprimé pour les effets à compter du 1/1/2016 (loi 2014-40, art. 44) | R. 351-26 `000006749367`, `000025749165` ; barème CNAV « Versement forfaitaire unique » (1974-2016 : 134,69 € par an en 2004, 156,24 € en 2015) | lu ; non repris (EAD-072) |

Repère : à 20 trimestres manquants, le taux vaut 25 % avec la règle de 1983 (50 % × (1 − 20 × 2,5 %)), 37,5 % avec celle d'aujourd'hui.

### Enfants, surcote, minimum

| Règle | Texte | État |
| :- | :- | :- |
| **Majoration de durée pour enfants**, femmes, enfant élevé neuf ans avant ses 16 ans : 8 trimestres par enfant depuis 1972 | principe : L. 351-4 `000006742625`, `000006742626` ; quantité : DREES, *Les retraités et les retraites* 2026, note sur les majorations ; R. 351-14 `000006749355` (mères d'enfants nés avant 2004 : 8 trimestres) | lu |
| Du 22/8/2003 au 31/3/2010 : un trimestre par année d'éducation, 8 au plus par enfant | L. 351-4 `000006742627` | lu |
| Depuis le 1/4/2010 : 4 trimestres pour la maternité et 4 pour l'éducation | L. 351-4 `000022267455` | lu ; déjà codé |
| Pension majorée de 10 % à trois enfants | L. 351-12 ; R. 351-30 | déjà codé |
| **Surcote** : 0,75 % par trimestre cotisé à partir du 1/1/2004 après 60 ans et la durée requise | D. 351-1-4 `000006736524` | lu |
| Rédaction du 17/12/2006, pour **chaque trimestre accompli depuis le 1/1/2004** : 0,75 % (4 premiers), 1 % ensuite, 1,25 % après 65 ans | `000006736525` ; décret 2006-1611, art. 3 `000006257782` : effets à compter du 1/1/2007 | lu |
| Trimestres accomplis depuis le 1/1/2009 : 1,25 % (les précédents gardent leur barème) ; après l'âge légal depuis le 1/7/2011 | `000020090083`, `000023397575` | lu |
| **Minimum contributif, 1/4/1983** : 26 400 F par an, proratisé en 150e, au taux plein ; revalorisé comme les pensions dès 1984 | L. 351-10 `000006742925` ; R. 351-25 `000006749365` | lu |
| Depuis 2004 : minimum simple et **minimum majoré** (périodes cotisées). 6 511,06 € et 6 706,39 € au 1/1/2004 ; 6 760,82 € et 7 172,54 € au 1/1/2006 ; 6 958,21 € et 7 603,41 € au 1/1/2008 | L. 351-10 `000006742926` ; D. 351-2-1 ; barème CNAV « Minimum contributif » (2004-2027) | lu |
| Majoré réservé à 120 trimestres cotisés : effets depuis le **1/4/2009** ; aucun seuil avant ; depuis cette date, la surcote s'ajoute au minimum | L. 351-10 `000019959492` ; D. 351-2-2 `000020090096` | lu |
| Plafond tous régimes, effets depuis 2012 | barème CNAV « plafond du minimum contributif » (2012-2027) | barème |
| **Revalorisation de janvier 2020** selon le total des pensions de décembre 2019 : 1,0 % jusqu'à 2 000 € par mois, 0,8 % jusqu'à 2 008 €, 0,6 % jusqu'à 2 012 €, 0,4 % jusqu'à 2 014 €, 0,3 % au-delà | loi 2019-1446, art. 81 ; instruction DSS/SD3A/2019/266 ; circulaire CNAV n° 2020-9, § 11 | lu |
| **Majoration exceptionnelle de septembre 2023** des pensions déjà servies : 100 € par mois au plus, au prorata des trimestres cotisés, sous le minimum majoré et le plafond tous régimes | loi 2023-270, art. 18, V ; décret 2023-754, art. 3 ; circulaire CNAV n° 2023-21 | circulaire lue |

### Carrières longues avant le 1er novembre 2012

La suite est dans [sources-J4bis.md](sources-J4bis.md), § 2.

| Effets | Règle | Texte |
| :- | :- | :- |
| du 1/1/2004 au 30/6/2011 | durée **validée** ≥ durée requise + 8 pour tous ; **56 ans** : cotisée ≥ requise + 8, début avant 16 ans ; **58 ans** : cotisée ≥ requise + 4, avant 16 ans ; **59 ans** : cotisée ≥ requise, avant 17 ans | D. 351-1-1 `000006736521`, lu |
| du 1/7/2011 au 31/10/2012 | mêmes conditions de durée ; âges par génération ci-dessous ; nouvelle voie à 60 ans pour un début avant 18 ans (nés depuis le 1/7/1951) | D. 351-1-1 `000023397567`, lu |

| Né en | début avant 16 ans, cotisée ≥ requise + 8 | avant 16 ans, requise + 4 | avant 17 ans, requise | avant 18 ans, requise |
| :- | :- | :- | :- | :- |
| avant 7/1951 | 56 ans | 58 ans | 59 ans | — |
| 7 à 12/1951 | 56 ans | 58 ans | 59 ans | 60 ans |
| 1952 | 56 ans | 58 ans | 59 ans 4 mois | 60 ans |
| 1953 | 56 ans | 58 ans 4 mois | 59 ans 8 mois | 60 ans |
| 1954 | 56 ans | 58 ans 8 mois | — | 60 ans |
| 1955 | 56 ans 4 mois | 59 ans | — | 60 ans |
| 1956 | 56 ans 8 mois | 59 ans 4 mois | — | 60 ans |
| 1957 | 57 ans | 59 ans 8 mois | — | 60 ans |
| 1958 | 57 ans 4 mois | 60 ans | — | 60 ans |
| 1959 | 57 ans 8 mois | 60 ans | — | 60 ans |

- **Du 1/11/2012 au 31/8/2023** (D. 351-1-1 `000026139949`, lu) : plus de condition de durée validée ; 60 ans pour un début avant 20 ans, toutes générations. Les voies « 16 ans » et « 17 ans » gardent les âges du tableau (1952 : la seule voie « 17 ans » ; 1953 à 1957 : aussi « 16 ans »). Génération 1957, 59 ans 8 mois : le texte ne demande aucun trimestre en plus, contre quatre aux générations voisines ; il est appliqué tel quel.
- Chômage indemnisé réputé cotisé : aucun trimestre avant le 1/11/2012, deux jusqu'au 31/3/2014 (D. 351-1-2 `000026139944`), quatre ensuite (`000028751938`).
- Début avant 16, 17 ou 18 ans : 5 trimestres validés à la fin de l'année de cet anniversaire, 4 pour un assuré né au quatrième trimestre (D. 351-1-3 `000006736523`, `000023397562`, lu).
- Réputés cotisés : 4 trimestres de service national, 4 de maladie, maternité et accidents du travail (D. 351-1-2 `000006736522`, lu).
- **Âge d'ouverture** : 60 ans jusqu'aux nés de juin 1951 ; 60 ans 4 mois (7 à 12/1951), puis 60 ans 9 mois (1952), 61 ans 2 mois (1953), 61 ans 7 mois (1954), 62 ans (1955). Avant la loi du 21/12/2011 : 4 mois par génération, 62 ans en 1956 (L. 161-17-2 `000023030935`, `000025014605` ; mêmes âges que le décret n° 2011-2103, § 4). Les nés en 1952 n'ont 60 ans qu'en 2012 : la première version ne concerne donc que les nés du second semestre de 1951, dont l'âge n'a pas changé. **Un seul barème suffit.**

## 4. Fonction publique (tâche 4)

Mêmes règles à l'État et à la CNRACL : le décret n° 65-773 (art. 12 à 22), puis le décret n° 2003-1306 (art. 7, 15 à 22, 25, 65 et 65-1), les reprennent. Tous lus.

### Avant 2004

| Règle | Texte | État |
| :- | :- | :- |
| 2 % du traitement par annuité, **sans décote**, 37,5 annuités au plus, 40 avec les bonifications ; fraction de semestre de trois mois ou plus comptée pour six mois | L. 13 `000006362701` ; L. 14 `000006362703` ; 65-773, art. 12 à 14 `000006368204`, `…205`, `…207` | lu |
| Traitement détenu six mois | L. 15 ; art. 15 | lu |
| Ouverture à 60 ans, 55 ans après **15 ans de services actifs** | L. 24 `000006362725` ; art. 21 `000006368234` | lu |
| Femmes ayant trois enfants et 15 ans de services : sans condition d'âge | L. 24 | lu ; non repris, § 8, D1 |
| Bonification d'un an par enfant (femmes) | L. 12, b ; art. 11 | lu |
| **Minimum garanti** : traitement de l'indice 100 à 25 ans de services ; en dessous, 4 % de ce montant par année de services et de bonifications | L. 17 `000006362711` ; art. 17 `000006368221` | lu |
| Revalorisation par la valeur du point (péréquation), et non par les prix | L. 16, rédaction d'avant 2004 | lu ; réformes statutaires non reprises |

### Droit à pension : 15 ans, puis 2 ans

**Jusqu'au 31/12/2010, il fallait 15 ans de services** (L. 4 `000006362667` ; 2003-1306, art. 7 `000006400865`, lus) ; 2 ans depuis (L. 4 `000023096809`, radiations depuis le 1/1/2011). En dessous du seuil, les services sont rétablis au régime général. C'est la radiation des cadres, et non la date d'effet de la pension, qui choisit le seuil. Décision D4, § 8.

### Montée en charge de la réforme de 2003

Loi 2003-775, art. 66 (`000006758610`, lu) ; CNRACL : art. 65 (`000006400937`, lu). L'année est celle où l'agent remplit les conditions d'ouverture : ses 60 ans, ou ses 55 ans s'il est actif avec 15 ans de services.

| Année d'ouverture | Durée du pourcentage maximum | Décote par trimestre | Annulation : limite d'âge moins |
| -: | -: | -: | -: |
| jusqu'en 2003 | 150 | — | — |
| 2004 | 152 | — | — |
| 2005 | 154 | — | — |
| 2006 | 156 | 0,125 % | 16 trimestres |
| 2007 | 158 | 0,25 % | 14 |
| 2008 | 160 | 0,375 % | 12 |
| 2009 | selon la génération | 0,5 % | 11 |
| 2010 | selon la génération | 0,625 % | 10 |
| 2011 | selon la génération | 0,75 % | 9 |
| 2012 | selon la génération | 0,875 % | 8 |
| 2013 | selon la génération | 1 % | 7 |
| 2014 | selon la génération | 1,125 % | 6 |
| 2015 | selon la génération | 1,25 % | 5 |
| 2016 | selon la génération | 1,25 % | 4 |
| 2017 à 2019 | selon la génération | 1,25 % | 3, 2, 1 |

- Depuis 2009, un sédentaire a la durée de sa **génération** (§ 3), même si son âge d'ouverture a été relevé. Qui peut partir avant 60 ans prend la durée de ceux qui ont 60 ans l'année où il peut partir : 161 pour un actif ouvrant ses droits en 2009 (art. 5, VI, `000020627929`, `000023030932`, lu).
- Pension : 75 % × trimestres liquidables / durée ; décote de 20 trimestres au plus, sur la durée **tous régimes** (L. 13 `000006362702`, L. 14 `000006362704`, lus).
- **Surcote** : 0,75 % par trimestre cotisé après 60 ans depuis le 1/1/2004, **vingt trimestres au plus** (L. 14, III `000006362704`, lu) ; 1,25 % pour les trimestres effectués depuis 2009, pensions prenant effet depuis le 1/4/2009 (`000019959691`, lu) ; plafond supprimé dans la rédaction du 11/11/2010 (`000023033613`, lu).
- Revalorisation sur les prix depuis 2004 (L. 16), aux mêmes dates et taux que le régime général : dates et taux recoupés avec l'IPP (`revalorisation_pension_servie.yaml`) de 2005 à 2021 : 2008 y compte quatre mois sur douze, et juillet 2022 en est absent. Avant 2004, valeur du point d'indice (EAD-078).

### Âges depuis le 1er juillet 2011

Décret n° 2011-2103, art. 1 et 2 (`000025100414`, `000025100416`, lus). Le décret n° 2011-754 (4 mois par génération) ne s'est appliqué qu'au second semestre de 2011, aux mêmes âges.

| Sédentaire né | Ouverture | Actif (55 ans auparavant) né | Ouverture |
| :- | :- | :- | :- |
| avant 7/1951 | 60 ans | avant 7/1956 | 55 ans |
| 7 à 12/1951 | 60 ans 4 mois | 7 à 12/1956 | 55 ans 4 mois |
| 1952 | 60 ans 9 mois | 1957 | 55 ans 9 mois |
| 1953 | 61 ans 2 mois | 1958 | 56 ans 2 mois |
| 1954 | 61 ans 7 mois | 1959 | 56 ans 7 mois |
| depuis 1955 | 62 ans | depuis 1960 | 57 ans |

- Limite d'âge : 65 ans (60 ans pour un actif), relevée au même rythme jusqu'à 67 et 62 ans (loi 2010-1330, art. 31 `000025014560`, lu).
- Services actifs exigés : 15 ans, puis 15 ans 4 mois (second semestre 2011), 15 ans 9 mois (2012), 16 ans 2 mois (2013), 16 ans 7 mois (2014), **17 ans** depuis 2015 (loi 2010-1330, art. 35 `000025014546`, lu ; paliers : IPP `duree_seuil_actif.yaml`).

### Minimum garanti de 2004 à 2013

Loi 2003-775, art. 66, V (lu). Montant à 15 ans de services, en part de la valeur au 1/1/2004 de l'indice majoré, puis points par année.

| Liquidation | À 15 ans | Indice majoré | Points par an, jusqu'à | Puis points par an, jusqu'à 40 ans |
| -: | -: | -: | :- | -: |
| 2003 | 60 % | 216 | 4, jusqu'à 25 ans | — |
| 2004 | 59,7 % | 217 | 3,8, 25 ans ½ | 0,04 |
| 2005 | 59,4 % | 218 | 3,6, 26 ans | 0,08 |
| 2006 | 59,1 % | 219 | 3,4, 26 ans ½ | 0,13 |
| 2007 | 58,8 % | 220 | 3,2, 27 ans | 0,21 |
| 2008 | 58,5 % | 221 | 3,1, 27 ans ½ | 0,22 |
| 2009 | 58,2 % | 222 | 3, 28 ans | 0,23 |
| 2010 | 57,9 % | 223 | 2,85, 28 ans ½ | 0,31 |
| 2011 | 57,6 % | 224 | 2,75, 29 ans | 0,35 |
| 2012 | 57,5 % | 225 | 2,65, 29 ans ½ | 0,38 |
| depuis 2013 | 57,5 % | 227 | 2,5, 30 ans | 0,5 |

- Bonifications comptées dans les services : 5 ans au plus en 2004, 4 en 2005, 3 en 2006, 2 en 2007, 1 en 2008, aucune ensuite.
- **Sous condition de taux plein depuis le 1/1/2011** (L. 17 `000023033916`), sauf pour qui avait atteint son âge d'ouverture avant cette date (loi 2010-1330, art. 45, V `000025500350`, lu). L'âge d'annulation y est abaissé de 9 trimestres (ouverture en 2011), 7 (2012), 5 (2013), 3 (2014) et 1 (2015) : décret n° 2010-1744, art. 3 `000023401791` ; CNRACL, art. 65-1 `000023402075`, lus.
- Écrêtement tous régimes : pensions liquidées depuis le 1/7/2013 (même loi, art. 45, VI, lu).

### Carrières longues et RAFP

- Carrières longues (L. 25 bis `000006362733`, `000019959540`, lus) : 59 ans depuis le 1/1/2005 (168 trimestres validés, 160 cotisés, début avant 17 ans) ; 58 ans depuis le 1/7/2006 (164 cotisés, avant 16 ans) ; 56 ans depuis le 1/1/2008 (168 cotisés). Du 1/1/2011 au 31/10/2012 : D. 16-1 `000023383582`, mêmes âges et durées qu'au régime général pour les nés avant 1952 (lu ; les générations suivantes n'ont pas été comparées ligne à ligne).
- **RAFP**, valeurs réelles depuis 2005 : déjà dans `legislation/baremes/rafp_*.csv` ; IPP et COR concordants, sauf 2016 (changement au 1/4). Acquisition 2005 : 1 € ; 2019 : 1,2317 €. Service 2005 : 0,04 € ; 2019 : 0,04605 €.

## 5. Arrco et Agirc avant 2019 (tâche 5)

La convention du 14 mars 1947 (Agirc) et l'accord du 8 décembre 1961 (Arrco) **n'ont pas été lus en entier** : la base KALI n'en a que des avenants récents, et le site de l'Agirc-Arrco, qui les publie, était fermé le 29/12/2026. Chaque ligne dit ce qui est lu, exposé par un tiers, ou « barème ».

| Grandeur | Source | Repères |
| :- | :- | :- |
| Arrco, salaire de référence et valeur de service, 1957-2018 | COR, `hypo_paramètres_2026.xlsx`, feuille `ARRCO` ; IPP `…/arrco/` depuis 1999 | référence : 10,954 € (1999), 16,7226 € (2018) ; service : 1 € (1/1/1999), 1,2513 € (1/4/2013), 1,2588 € (1/11/2018) |
| Agirc, idem, 1947-2018 | COR, feuille `AGIRC` ; IPP `…/agirc/` | référence 2018 : 5,8166 € ; service : 0,4352 € (1/4/2013), 0,4378 € (1/11/2018) |
| Taux contractuel Arrco, tranche 1 | IPP `prelevements_sociaux/regimes_complementaires_retraite_secteur_prive/arrco/taux_contractuels/` | 2,5 % (1962), 4 % (1967), 4,5 % (1996), 5 % (1997), 5,5 % (1998), 6 % (1999), 6,1 % (2014), 6,2 % (2015-2018) |
| Taux contractuel Arrco, tranche 2 (1 à 3 plafonds, non-cadres), entreprises d'avant 1997 | même dossier | comme la tranche 1 jusqu'en 1999, puis 10 % (2000), 12 % (2002), 14 % (2004), 16 % (2005), 16,1 % (2014), 16,2 % (2015-2018) |
| Taux contractuel Agirc, tranche B (1 à 4 plafonds), entreprises d'avant 1981 | `…/agirc/taux_contractuels/` | 8 % (1948), 10 % (1994), 12 % (1995), 13 % (1996), 14 % (1997), 15 % (1998), 16 % (1999), 16,24 % (2006), 16,34 % (2014), 16,44 % (2015-2018) ; tranche C (4 à 8 plafonds) : même taux depuis 1991 |
| Taux d'appel | `…/taux_appel.yaml` | Arrco 125 % depuis 1992, Agirc 125 % depuis 1995. **Ne donne pas de points** |
| Conversion au 1/1/2019 | [sources-J3.md](sources-J3.md), § 2 | 1 point Arrco = 1 ; 1 point Agirc = 0,347791548 ; lu |
| Minoration viagère avant 65 ans | IPP `coefficient_de_minoration.yaml` | de 0,96 (un an) à 0,78 (cinq ans), 0,43 (dix ans) ; aucune si le régime de base est au taux plein |
| Garantie minimale de points (Agirc) | IPP `gmp.yaml` | 144 points par an, puis 120 de 1997 à 2018 ; non reprise (EAD-080) |
| Taux **moyens** des entreprises | COR, feuilles `ARRCO` et `AGIRC` | Arrco 5,42 % avant 1994, puis 5,6 à 6,6 % ; Agirc 13,5 à 14,4 % avant 1994, 14,65 à 15,69 % de 1994 à 1998, puis le taux obligatoire. **Repris par le modèle de 1957 à 2018** (décision du 30/12/2026, EAD-080), hors taux d'appel, qui a sa propre colonne. Arrondis au cent-millième. Une seule valeur à l'Arrco de 1957 à 1993 (5,4157 %) : sans doute une estimation. Tranche 2 de l'Arrco, 8 % avant 1999, puis 9 à 16,2 % : seulement dans la mesure de sensibilité |

- Points d'une année = salaire de la tranche × taux ÷ salaire de référence de l'année. Les taux obligatoires du tableau servent de repère : le modèle prend les taux moyens.
- **Agirc 2014** : 16,344 % selon le COR, 16,34 % selon l'IPP. Le premier est retenu : multiplié par le taux d'appel de 125 %, il donne exactement 20,43 %, alors que 16,34 % donnerait 20,425 %. L'IPP a sans doute arrondi. Écart : 0,02 % des points d'une année.
- **Conversion** (circulaire Agirc-Arrco 2020-02-DRJ, fiche 1, lue) : total de la personne arrondi au centième. Pension déjà servie : son montant annuel au 31/12/2018 ÷ 1,2588 ; majorations maintenues.
- **Majoration pour enfants** (ANI du 17/11/2017, art. 94 ; circulaire 2020-02-DRJ, fiche 4, II.2 ; guide des salariés n° 9, mars 2017 ; lus) : taux selon la période d'acquisition. Arrco : 5 % de 1999 à 2011, 10 % depuis 2012 ; avant 1999, 10 à 30 % pour trois à sept enfants si l'ancien règlement de l'institution prévoyait une majoration. Agirc avant 2012 : 8, 12, 16, 20 et 24 % pour trois à sept enfants, 10 % ensuite. Plafond de 1 000 € par an et par régime pour les nés depuis le 2/8/1951 et les effets depuis 2012.
- **Anticipation avant 2019** (fiches GERESO B80, B81 et C150, exposé) : même table qu'aujourd'hui ; aucune minoration au taux plein du régime de base, dès 60 ans depuis l'accord du 4/2/1983.
- **Coefficients temporaires** (ANI, art. 98 à 100, versions successives, et circulaire 2020-02-DRJ, fiche 4, III ; lus). Solidarité : 0,90, ou 0,95 au taux réduit de CSG, pour les nés depuis 1957 au taux plein sans décote et pour un effet du 2/1/2019 au 30/11/2023 ; trois ans au plus, jusqu'à 67 ans et jusqu'au 31/3/2024. Aucun coefficient si la pension est exonérée de CSG, ou prise un an au moins après la date du taux plein. Majorants : 1,10, 1,20 ou 1,30 pendant un an pour deux, trois ou quatre ans de report ; depuis décembre 2023, seulement pour les nés avant le 1/9/1961 et pour qui remplissait déjà les conditions du taux plein. Jamais pour une réversion.
- **Seuils de CSG** sur les pensions (CSS, art. L. 136-8 ; barème IPP) : revenu fiscal de référence de l'avant-dernière année.
- Agirc 2007 : la valeur « nominale » de l'IPP est fausse, celle en euros est bonne.

## 6. Cibles

Quatre fichiers dans `params/cibles/`, produits par script à partir des classeurs d'origine, sans recopie à la main. Lus par `charger_moments` (`calibration/moments.hpp`) et `charger_cibles` (`engine/alignment_targets.hpp`).

| Fichier | Contenu |
| :- | :- |
| `moments.csv` | 337 lignes : les moments du protocole (§ 7), avec usage, unité et tolérance |
| `taux_retraites_2000_2019.csv` | 400 taux : part des retraités par sexe, de 60 à 69 ans, de 2000 à 2019. **Hors protocole** : règle seulement les départs d'avant 2020 (D16) |
| `population_insee.csv` | population au 1/1 par sexe et groupe de cinq ans (2020, 2030, 2050, 2070) ; solde migratoire, total de 2020 à 2022, par sexe et âge de 2023 à 2026, constant ensuite |
| `demographie_insee.csv` | quotients de mortalité et taux de fécondité par âge, 2020-2070 |

**Contrôles** : la population de 2020 redonne le total de l'Insee (67 439 393) ; le solde de 2026 vaut 150 000 ; l'espérance de vie à 60 ans recalculée avec les quotients retombe à moins de 0,15 an de celle qui est publiée ; l'âge conjoncturel du COR est retrouvé à 0,001 an près.

### Ce que l'on sait des sources

| Source | À savoir avant de s'en servir |
| :- | :- |
| Insee, quotients et fécondité | « âge atteint dans l'année » : même définition que l'alignement du modèle (`age_reached`). 2023 à 2025 provisoires. Projection : fécondité de 1,45, solde de 150 000. Très irréguliers après 100 ans |
| Insee, solde migratoire | total seul de 2020 à 2022 (140 005 ; 189 687 ; 270 777), par âge ensuite (176 000 de 2023 à 2025). Soldes négatifs et usage : § 13 |
| DREES, EACR | flux par **sexe** de la CNAV inutilisables en 2022 et 2023 (266 000 femmes en 2023, contre 340 000 en 2024) : seul l'ensemble est repris. Surcote absente en 2020. Départs pour inaptitude compris dans les totaux |
| DREES, « tous régimes » | montants **hors majorations pour enfants** (m1), à la différence de l'EIR (« dont les majorations ») |
| DREES, EIR 2020 | retraités résidant en France au 31/12/2020 ; durées de la génération 1953 : majorations et bonifications comprises (fiche 11) |
| DREES, EIC 2017 | affiliés vivants fin 2017 ; trimestres validés **sans** majorations. L'assurance vieillesse des parents au foyer est dans les validés, pas dans les cotisés |
| COR, taux de retraités | numérateur : retraités de droit direct de tous les régimes, **résidents à l'étranger compris** |
| COR, réversion (figure 3.25) | la part « réversion » semble comprendre d'autres éléments que la réversion (4,2 % pour les hommes, contre 1,3 % dans l'EIR) : non reprise |

## 7. Protocole

**Figé le 28 décembre 2026, avant tout calage.** Toute modification ultérieure de `moments.csv` est datée et motivée ici ; `tests/calibration/test_moments.cpp` échoue si une ligne change d'usage.

#### Modification du 1er janvier 2027 : `taux_retraites` des hommes à 60 et 61 ans

Décidée par l'utilisateur après la tâche 13 bis, avant tout calage (tâche 13 ter). **Motif** : la cible du COR compte les retraités de tous les régimes. Six sont absents du modèle et font partir tôt : militaires, SNCF, industries électriques et gazières (CNIEG), RATP, mines (CANSSM) et marins (ENIM). À ces deux âges, aucun paramètre ne peut les remplacer.

**Définition** : cible = taux du COR × (1 − retraités de ces six régimes ÷ retraités de tous les régimes). Même année, même âge, droits directs, hommes, lieu de naissance et de résidence quelconques ; DREES, EACR, feuille C, et modèle Ancêtre pour le total.

| Année | Âge | Usage | COR | Six régimes | Tous régimes | Part retirée | Cible |
| :- | :- | :- | -: | -: | -: | -: | -: |
| 2021 | 60 ans | `calage_abc` | 22,87 | 23 777 | 95 124 | 25,0 % | **17,15** |
| 2022 | 60 ans | `calage_abc` | 21,15 | 20 896 | 88 226 | 23,7 % | **16,14** |
| 2023 | 60 ans | `calage_abc` | 19,74 | 19 141 | 85 037 | 22,5 % | **15,30** |
| 2024 | 60 ans | `validation` | 12,01 | 17 200 | 53 399 | 32,2 % | **8,14** |
| 2021 | 61 ans | `calage_abc` | 34,22 | 25 521 | 139 951 | 18,2 % | **27,98** |
| 2022 | 61 ans | `calage_abc` | 32,61 | 24 267 | 134 899 | 18,0 % | **26,74** |
| 2023 | 61 ans | `calage_abc` | 27,92 | 21 440 | 115 984 | 18,5 % | **22,76** |
| 2024 | 61 ans | `validation` | 26,88 | 19 723 | 116 076 | 17,0 % | **22,31** |

- **Ce qui ne change pas** : tolérances, usages, autres âges, femmes (moins de 1 point à ces âges).
- **Lignes de 2024** : corrigées avec la même formule et les mêmes sources, sans regarder l'écart du modèle. Elles restent des validations.
- **Biais** : un retraité de l'un de ces régimes qui touche déjà une pension d'un régime du modèle est retiré à tort. À 60 et 61 ans c'est rare, mais un ancien militaire recruté dans le public ou parti pour carrière longue existe : la cible est un peu trop basse. Un retraité de deux des six régimes est retiré deux fois.
- **Écart de méthode avec la tâche 13 bis**, qui retirait 6,0 et 6,5 points : effectif rapporté à la population de 393 000 hommes par âge. Ici, le rapport de deux effectifs de même source évite de choisir ce dénominateur : 5,7 et 6,2 points en 2021.

#### Précision du 1er janvier 2027 : moments du régime général

Cibles et tolérances inchangées ; le modèle connaît maintenant les inaptes, donc le calcul suit la source. Le dénominateur de `part_decote_rg`, `part_surcote_rg` et `part_carriere_longue_rg` retire les départs pour inaptitude et garde les ex-invalides.

### Usages

| Usage | Lignes | Années | Qui s'en sert |
| :- | -: | :- | :- |
| `entree` | 36, plus `population_insee.csv` | 2020-2070 | imposé par l'Insee : contrôle d'exécution, pas une preuve de réalisme (tâches 8 à 10) |
| `calage_population` | 81 | jusqu'en 2023 | générateur et poids (tâches 7 à 9) |
| `calage_abc` | 75 | **2021 à 2023** | ABC (tâche 14) |
| `calage_direct` | 14 | 2020 ou 2021 à 2023 | non-recours à l'ASPA, cumul, retraite progressive (tâches 12 et 14) |
| `validation` | 123 | surtout **2024 et 2025** | jamais lue par le calage ; publiée à la tâche 14, échecs compris |
| `projection` | 8 | 2030-2070 | écart au COR à expliquer s'il dépasse la tolérance (tâche 15) |

Une même cellule (moment, année, sexe, âges) ne peut avoir qu'un usage : le chargeur le refuse. La chaîne ABC ne doit lire que `calage_abc`.

### Règle de décision

1. **Mesure** : 10⁵ personnes, 4 réplications, population calée. L'ABC tourne à 10⁴ personnes ; le verdict, non.
2. Pour chaque (moment, sexe, âges, usage), on compare la **moyenne sur les années** du modèle à celle de la cible. Les valeurs annuelles servent au diagnostic.
3. **Tenu** si l'écart absolu ne dépasse pas la tolérance (moyenne des tolérances des lignes). L'erreur Monte Carlo est publiée à côté.
4. Un moment de validation manqué est publié tel quel. Il ne déclenche pas de recalage : revenir au calage après l'avoir lu exige de le dire ici, et ce moment cesse d'être une validation.

### D'où viennent les tolérances

- **Bruit Monte Carlo.** À 10⁵ personnes et 4 réplications, un âge et un sexe comptent environ 2 400 personnes : écart type de 1,0 point sur une part de 50 % une année donnée, 0,6 point sur trois ans. Un flux annuel du régime général (environ 950 départs par réplication) : 0,7 point sur une part de 20 %. Un flux de l'État ou de la CNRACL (80 à 110 départs) : 2 à 3 points.
- **Champ.** Le modèle n'a ni indépendants, ni agriculteurs, ni militaires, ni contractuels, ni étrangers arrivés avant 2020. D'où des moments en parts, en moyennes et en âges, jamais en effectifs.
- **Source.** Arrondi au dixième de point ou d'année ; enquête Emploi : quelques dixièmes de point.

La tolérance couvre au moins deux écarts types de bruit, plus une marge de champ fixée par jugement. **Ces marges sont des choix, pas des estimations.**

### Définitions

« Au 31/12 » : état au 1er janvier suivant, comme dans `aggregates`. Âge : année moins génération. **Retraité** : personne vivante qui a au moins une pension de droit propre en service (`kind` 1), retraite progressive exclue. Tables et colonnes : [scenarios.md](scenarios.md), § « Dossier d'exécution », et `include/microsim/population/schema.hpp`. Panel requis : `persons`, `pensions`, `pensions_annual`, `droits_rg`, `droits_fp`, `unions`, `filiations`, `allocations`.

**Montants hors majoration pour enfants** : montant ÷ (1 + *t*), avec *t* = 10 % dès trois enfants (`filiations`) au régime général, à l'Agirc-Arrco et dans la fonction publique, plus 5 points par enfant au-delà du troisième dans cette dernière.

#### Départs et emploi

| Moment | Source | Définition sur les sorties | Tolérance |
| :- | :- | :- | :- |
| `taux_retraites`, 60 à 67 ans, par sexe | COR, données complémentaires (DREES, modèle Ancêtre) | `aggregates` : `retraites` / `alive_end`, par génération et sexe | 3 points |
| `age_conjoncturel_depart` | COR, fig. 2.5 | 50 + Σ (1 − taux de retraités à l'âge *a*), *a* de 50 à 70 ans, deux sexes réunis | 0,25 an ; projection : 0,5 |
| `taux_emploi`, 55-59, 60-64, 65-69 ans, par sexe | Insee, enquête Emploi (COR, fig. 4.1) | `states` : états `employment_*` / vivants ; moyenne du 31/12 de l'année et de celui d'avant | 2 points |
| `part_carriere_longue_rg` | EACR, CNAV | flux de l'année : `departures_carriere_longue` parmi les pensions RG ouvertes / `pensions_opened` | 3 points |
| `part_decote_rg`, `part_surcote_rg` | EACR, CNAV | `pensions` (RG, droit propre, `start` dans l'année) : `base_amount` < `base_amount_taux_plein` ; `surcote_amount` > 0. Part des lignes | 3 points |
| `part_decote_sre`, `_cnracl` ; `part_surcote_sre`, `_cnracl` | EACR | idem, par régime | 5 et 8 points |

Le dénominateur de la CNAV est le total **moins les départs pour inaptitude** (7,7 à 8,9 % des flux). Dans les sorties, sont retirées les pensions des personnes `inapte` (`persons.inaptitude`) dont le départ n'est pas marqué `carriere_longue` ; celles des `ex_invalide` restent. Seul `calibration/microsim_abc/moments.py` calcule ces moments. Le recouvrement entre inaptitude et décote est nul en droit.

#### Une dépendance à connaître : `taux_retraites`

Les départs d'avant 2020 sont réglés sur les taux de retraités du COR de 2000 à 2019 (D16), la même série que celle du moment `taux_retraites`. Aucune cellule n'est commune, mais un taux est un stock : qui est parti avant 2020 compte encore en 2021 et après. Le moment dépend donc en partie de ce réglage, surtout aux âges où la plupart des gens étaient déjà partis à T0 (63 ans et plus en 2021, 65 ans et plus en 2023). Il est **moins indépendant qu'il n'en a l'air**, y compris pour ses lignes de validation. Les flux (`age_conjoncturel_depart` excepté, qui vient de la même série) et les parts de décote, de surcote et de carrières longues n'ont pas ce défaut. Constaté le 30 décembre 2026 (tâche 7) ; moments et tolérances inchangés.

#### Droits et pensions

| Moment | Source | Définition sur les sorties | Tolérance |
| :- | :- | :- | :- |
| `trimestres_cotises`, `trimestres_valides`, à 30, 40 et 50 ans, par sexe | EIC 2017, générations 1958 à 1986 | personnes vivantes fin 2017 ayant au moins une ligne de `droits_rg` ou `droits_fp` avant 2018 ; cumul jusqu'à l'année des 30, 40 ou 50 ans : `trimestres_cotises` (+ `trimestres_assimiles`) + `droits_fp.trimestres`, 4 par an au plus | 4, 6 et 8 trimestres |
| `duree_cotisee_retraites`, `duree_validee_retraites`, `part_carriere_complete` | DREES, fiche 11 et EIR 2020, génération 1953 | retraités de la génération au 31/12/2020 ; durée validée avec majorations pour enfants ; carrière complète : `trimestres_manquants` = 0 | 8 trimestres ; 8 points |
| `pension_moyenne_majorations_comprises`, `pension_mediane`, `_d1`, `_d9` | EIR 2020, par sexe | retraités au 31/12/2020 : somme de leurs `monthly_amount` de droit propre, tous régimes | 6 % ; 8 % ; 15 % |
| `pension_droit_direct` | EACR, tous régimes, résidents en France, stock | idem, hors majorations, au 31/12 de chaque année | 8 % |
| `pension_nouveaux_retraites` | EACR, tous régimes, résidents en France, flux | idem, personnes dont la première pension prend effet dans l'année | 8 % |
| `pension_nouveaux_sre`, `_cnracl` | EACR | `amount_at_start` hors majorations, pensions du régime ouvertes dans l'année | 10 % |
| `part_minimum_garanti_sre`, `_cnracl` | EACR | mêmes pensions, `minimum_amount` > 0 | 3 et 5 points |
| `part_minimum_contributif` | EACR 2024, estimation de la DREES | pensions du RG ouvertes dans l'année, `minimum_amount` > 0 | 5 points |
| `part_services_actifs_sre` | EACR, `elig_active` | pensions du SRE ouvertes dans l'année dont le titulaire a au moins 17 ans de `jours_actifs` | 5 points |
| `pension_relative` | COR, fig. 2.3 | (`total_pension_monthly_sum` / `retraites`) ÷ salaire annuel moyen des personnes en emploi / 12, **sans la RAFP** | 3 points |

#### Famille, minimum vieillesse, transitions

| Moment | Source | Définition sur les sorties | Tolérance |
| :- | :- | :- | :- |
| `part_reversion_masse`, 2020 | EIR 2020 | parmi les retraités : réversions / (droit propre + réversions), majorations comprises | femmes : 3 points ; hommes : 1 |
| `part_maries`, `part_veufs`, 65-69, 75-79, 85-89 ans | Insee, MAR5 au 1/1 suivant | `unions` au 31/12 : union en cours avec `marriage_date` (mariés ou pacsés) ; dernière union célébrée close par décès, sans union en cours | 5 et 4 points |
| `part_minimum_vieillesse`, 65 ans et plus | DREES, enquête minimum vieillesse | `allocations` en service / vivants. Numérateur publié : ASV et ASPA | 0,5 point |
| `part_cumulants`, 55 ans et plus | DREES, fiche 22 (enquête Emploi) | (`cumulants_in_service` + `progressives_in_service`) / (`retraites` + `progressives_in_service`) | 0,6 point |
| `part_progressive_rg`, 60 à 66 ans | EACR, CNAV | `pensions` RG de `kind` 3 en service / vivants de 60 à 66 ans | 0,15 point |

#### Entrées et projections

| Moment | Source | Définition | Tolérance |
| :- | :- | :- | :- |
| `esperance_vie_naissance`, `esperance_vie_60` | Insee | espérance du moment, avec les décès et les effectifs par âge de `aggregates` | 0,3 an |
| `population_1er_janvier` | Insee | effectif simulé × (population de 2020 / effectif de 2020) | 1 % en 2020, 3 % ensuite |
| `solde_migratoire` | Insee | arrivées nettes de l'année, même échelle | 10 %, au moins 100 personnes |

### Moments écartés

| Écarté | Raison |
| :- | :- |
| Part de polypensionnés | l'EIR compte les régimes absents du modèle |
| Pension moyenne de la CNAV et de l'Agirc-Arrco, en stock | beaucoup de carrières courtes d'indépendants, d'agriculteurs et d'étrangers |
| Dépenses en part du PIB | pas de PIB dans le modèle ; restent comparables les évolutions (tâche 15) |
| Âge des liquidants par régime | la CNRACL n'est détaillée par âge qu'en 2024 |
| Part des actifs à la CNRACL | non publiée dans l'EACR |

## 8. Décisions

Prises par défaut le 28/12/2026. L'utilisateur peut les changer ; « * » marque celles qui le méritent le plus.

| | Question | Décision | Raison |
| :- | :- | :- | :- |
| D1 * | Départ anticipé des fonctionnaires **parents de trois enfants** | non modélisé, ni avant ni après 2020 (EAD-066) | voie fermée à qui n'avait pas 15 ans de services et trois enfants au 1/1/2012 (loi 2010-1330, art. 44, lu). À l'État, 1 694 à 2 003 départs par an de 2021 à 2023, 1 275 en 2024 : 3 à 4 % des liquidations civiles, 5 à 7 % de celles des femmes. Plus fréquent avant 2012, sans série trouvée |
| D2 * | **Surmortalité de 2020 à 2022** | gardée : quotients observés de 2020 à 2025, sans lissage, puis scénario central | la population de 2023 est ainsi la bonne. Même facteur pour tous les diplômes |
| D3 * | Années de l'ABC | **2021 à 2023**, et non 2020 à 2023 | 2020 cumule le confinement, l'absence de donnée sur la surcote et les départs dus à la construction de T0 |
| D4 * | Seuil de **15 ans de services** publics avant 2011 | à appliquer aux agents qui ont quitté la fonction publique avant 2011 (tâche 4), même s'ils prennent leur retraite plus tard (lettre de la loi n° 2010-1330, art. 53, VI ; décision de l'utilisateur du 29/12/2026, EAD-076), avec le rétablissement au régime général qui existe déjà (EAD-040) | texte clair, code en place pour le seuil de 2 ans |
| D5 | Salaire moyen | série du COR **corrigée de l'activité partielle** | le modèle n'a pas d'activité partielle ; sinon les salaires de 2020 baisseraient de 3,4 % |
| D6 | Coefficients des salaires | tables de la CNAV jusqu'en 1993, règle de troncature ensuite | § 2 |
| D7 * | **Statut de cadre** (tâche 5) | cadre l'année où le salaire dépasse le plafond : tranche B à l'Agirc ; tranche 1 à l'Arrco pour tous. Garantie minimale de points ignorée | le modèle ne connaît pas le statut. Surestime les droits des non-cadres au-dessus du plafond, surtout avant 2005, et ignore les cadres en dessous. **Choix confirmé par l'utilisateur le 29/12/2026, et le 30/12/2026 après la mesure de sensibilité** (EAD-080), à refaire à la tâche 7 |
| D8 | Revalorisation de 2020 selon la pension totale | à appliquer telle quelle : la pension totale est connue au rejeu | barème complet, § 2 |
| D9 | Majoration de durée pour enfants avant 2004 | 8 trimestres par enfant, femmes seulement, pour tout effet d'avant le 22/8/2003 | la règle d'avant 1972 ne touche que des pensions déjà ramenées aux règles de 1983 |
| D10 | Départs pour inaptitude | retirés du dénominateur au régime général, ex-invalides gardés ; invalidité laissée dans la fonction publique | non séparables des autres à la CNRACL |
| D11 | Non-recours à l'ASPA | un seul taux, réglé pour retrouver `part_minimum_vieillesse` ; repère : près de la moitié des personnes seules éligibles en 2016 (DREES) | le modèle n'a pas de patrimoine : le taux réglé absorbe aussi cet écart |
| D12 | Solde migratoire par âge de 2020 à 2022 | total publié de l'année, profil par âge de 2023 | profil non publié |
| D13 | Pensions d'avant le 1/4/1983 | règles de 1983 | décidé au plan ; au moins 96 ans en 2020 |
| D14 | **Taux de cotisation d'avant 2019** (tâche 5) | taux moyens du COR, Arrco T1 et Agirc TB, de 1957 à 2018, au lieu des taux obligatoires | le taux de chaque entreprise est inconnu ; la moyenne donne la bonne masse de points, le taux obligatoire la sous-estimait (masse de 2020 : 42 % de celle du régime général, contre 58 %). Chacun reçoit la moyenne : EAD-080. **Décidé par l'utilisateur le 30/12/2026** |
| D15 | **Majoration pour enfants des points Arrco d'avant 1999** (tâche 5) | 10 % pour tous, à partir de trois enfants | le droit dépend de l'ancien règlement de chaque institution. Enjeu : -1,1 à +0,4 % de la masse de 2020 (EAD-032). **Décidé par l'utilisateur le 30/12/2026** |
| D16 | **Départs d'avant 2020** (tâche 6) | risques mensuels, un par sexe et par situation (décote, taux plein, surcote), réglés sur les taux de retraités de 2000 à 2019 | source : COR, rapport de juin 2026, [Données complémentaires](https://www.cor-retraites.fr/sites/default/files/2026-10/Donn%C3%A9es_compl%C3%A9mentaires.xlsx), feuille `Tx_retraités_an`, la même que celle du moment `taux_retraites`, dont la première année est 2021 : aucune cellule commune avec le protocole (§ 7). 2020 n'est ni réglée, ni comparée (D3) |

## 9. Ce qui manque

| Manque | Effet | Tâche |
| :- | :- | :- |
| Convention Agirc de 1947 et accord Arrco de 1961 en entier : points gratuits, chômage avant 2019, revenus d'avant la création du régime | barèmes et textes qui les exposent ; pas bloquant | – |
| Pensions servies de la fonction publique de 1983 à 2003 : réformes statutaires | péréquation par le point seul | 4 |
| Part de la catégorie active dans l'emploi public, par versant | cherchée à la tâche 7 : seuls des ordres de grandeur, cités de seconde main (§ 10) | – |
| Déciles de salaire par sexe, âge et diplôme croisés | la loi des salaires combine des sources à une dimension (§ 10) | – |
| Persistance de l'écart de salaire d'un emploi au suivant | valeur arbitraire (§ 10) | – |
| Mortalité, fécondité et ruptures d'unions projetées par diplôme ou par situation conjugale | l'Insee ne les publie pas : rapports de 2020-2022 et taux constants (§ 11) | – |

Aucun document n'est à fournir par l'utilisateur pour les tâches 2 à 10. Seul reste souhaité, sans bloquer, l'article de Mahieu et Blanchet (tâche 14, [plan-J5.md](plan-J5.md#documents)).

## 10. Carrières et salaires (tâche 7)

Consultées le 30 décembre 2026. Une même loi (`include/microsim/population/carriere.hpp`) produit les carrières passées du générateur et celles de la simulation. Rien n'est réglé sur un moment d'usage `calage_abc` ou `validation`.

### Diplôme

- **Insee**, *France, portrait social*, 2021, fiche F7, figure 1 (enquête Emploi 2020 ; [5432451](https://www.insee.fr/fr/statistiques/5432451)) : diplôme le plus élevé par sexe, de 25 à 64 ans, par tranche de dix ans. Donne les générations 1956 à 1995.
- **Insee**, recensement de 2021, tableau FOR2 ([8202328](https://www.insee.fr/fr/statistiques/8202328)), agrégé sur la France : 65 ans et plus. Donne les générations d'avant 1956.
- Trois classes : aucun diplôme ou brevet ; CAP, BEP ou baccalauréat ; bac + 2 et au-delà. La dernière tranche vaut pour les générations suivantes, naissances simulées comprises.

### Emploi

- **Insee**, enquête Emploi, tableau T207 ([8977303](https://www.insee.fr/fr/statistiques/8977303)) : taux d'emploi par sexe et groupe de cinq ans d'âge, de 15 à 54 ans, **de 1975 à 2019 seulement**. `params/taux_emploi.csv`, écrit par `scripts/series-emploi.py`. L'accès à l'emploi est réglé au chargement pour les retrouver (`src/population/acces_emploi.cpp`) ; il ne change plus après 2019 (moyenne des cinq dernières années).
- **Avant 1975** : taux de 1975, sauf de 15 à 19 ans, tirés des trimestres cotisés de l'EIC 2017 (DREES), générations 1942 à 1950.
- **Fin des études** : 14 ans au plus tôt, 16 ans à partir de la génération 1953 (ordonnance n° 59-45 du 6 janvier 1959, de mémoire, texte non lu).
- **Arrivées tardives** : 14 % des hommes et des femmes n'ont aucun épisode avant une date uniforme entre 23 et 55 ans. Part tirée de l'EIC 2017 : affiliés après 23 ans, générations de calage seulement. Ce sont surtout des personnes venues de l'étranger, dont la carrière d'avant ne compte pas en France. L'intervalle d'âge est arbitraire.

### Salaires, en euros de 2020

| Paramètre | Valeur | Source |
| :- | :- | :- |
| Privé, forme et dispersion | plancher de 17 700 €, plus un excès log-normal d'écart type 0,71 à sexe, âge et diplôme donnés | Insee Première n° 1898 ([6436313](https://www.insee.fr/fr/statistiques/6436313)) : déciles des salaires nets de 2020, en équivalent temps plein ; brut moyen 3 300 € par mois, net 2 518 € |
| Privé, écart entre diplômes | excès médian de 11 800, 14 900 et 32 200 € | *France, portrait social*, 2021, fiche F15 ([5432465](https://www.insee.fr/fr/statistiques/5432465)) |
| Femmes | excès × 0,737 dans le privé ; temps de travail × 0,92 partout | même fiche : écart de 16 % en équivalent temps plein, 23 % en revenu salarial |
| Part permanente de l'écart | 0,52 (permanent) et 0,49 (emploi), en écart type | Insee, document de travail G2014/03 ([1381039](https://www.insee.fr/fr/statistiques/1381039)), tableau 3 : un tiers de variance transitoire |
| Persistance d'un emploi à l'autre | 0,5 | **arbitraire** |
| Profil par âge | 0,60 à 16 ans, 0,63 à 22, 0,81 à 32, 1 à 45, 1,05 à 52, 1,065 dès 55 | fiche F15, corrigée de la hausse des diplômes ; plat en fin de carrière, comme dans Destinie 2 (G2014/01, [1381043](https://www.insee.fr/fr/statistiques/1381043)) |
| Fonctionnaires | médiane de 30 800 € (43 500 € avec un diplôme du supérieur), dispersion de 0,21 (0,33) fois celle du privé, sans plancher | DGAFP, *Rapport annuel*, édition 2026, rémunérations, figure 1 : moyennes, médianes et déciles de 2024 par catégorie ; ramenés à 2020 par le salaire moyen (÷ 1,147) |

Le salaire d'un épisode est celui de 45 ans ; le bilan de chaque année lui applique le profil, sans couper l'épisode.

**Correction de structure.** Les salaires du modèle évoluent comme le salaire moyen par tête (SMPT), qui compte déjà la hausse des diplômes et le vieillissement des salariés. Un facteur par année évite de les compter deux fois : 1,18 en 1970, 1,045 en 2010, 1 en 2020, 0,955 depuis 2040. Il vaut le salaire moyen du modèle en 2020, divisé par celui de l'année, à 10⁵ personnes environ, sur trois graines. Recalculé à la tâche 8 : chaque sexe et chaque âge pèse désormais comme dans la population de l'Insee de l'année, sans quoi 1970 ne compte guère que des jeunes. Le salaire moyen de 2020 n'est pas réglé : 36 656 € dans le modèle, 36 231 € pour le SMPT.

### Emploi public

- **Effectifs et primes** par catégorie : DGAFP, même rapport. `params/fonction_publique.csv`. Catégorie A et moitié de la B : diplôme du supérieur ; le reste : sans. **Ce partage est une hypothèse.**
- **Versant par génération** : DREES, EACR (jeu `donnes_eacr`), effectifs de droit direct par âge détaillé au 31 décembre 2019. Part du SRE dans les retraités du SRE et de la CNRACL : 66 % pour les générations d'avant 1945, 57 % autour de 1950, 45 % pour 1955-1957. Quatre points de cote, linéaires entre eux, ajustés à la main (EAD-036).
- Les primes dépassent partout 20 % du traitement : l'assiette de la RAFP reste au plafond, comme avant (EAD-046).
- **Catégorie active** : un cinquième des entrées dans l'emploi public. Ordres de grandeur cités par la Banque des territoires pour 2015, non lus à la source : la moitié de l'hospitalière, 10 % de l'État, 7 % de la territoriale.
- **Contractuels** : comptés dans le privé (EAD-016). Fonctionnaires civils : environ 9 % des hommes et 16 % des femmes en emploi.
- **Mobilité** : un fonctionnaire quitte l'emploi public avec un risque de 0,85 % par an ; après 35 ans, l'accès est réduit à 15 % de ce qu'il était. **Arbitraire** : ajusté à la main pour rapprocher de l'EACR (moments `calage_population` de 2021 à 2023) la pension des nouveaux retraités de la fonction publique et la part du minimum garanti. La comparaison à ces mêmes moments n'est donc pas une validation indépendante.

### Départs passés

Les nouvelles carrières changent le réglage de la décision D16, refait sur la même série du COR : 2,3 % par mois avec décote pour les deux sexes, 3 fois le risque de base au taux plein, 0,2 en surcote (EAD-057).

## 11. Démographie (tâche 8)

Consultées les 30 et 31 décembre 2026. Fichiers produits par `scripts/series-demographie.py` : `params/demographie/` et `params/cibles/alignement_insee.csv`.

| Source | Adresse | Lu | Usage |
| :- | :- | :- | :- |
| Insee, projections de population de juin 2026, scénario central, classeur `00_central.xlsx` | https://www.insee.fr/fr/statistiques/8990858 | feuilles de population, de mortalité et de fécondité | quotients, taux, cibles d'alignement |
| Insee, tables de mortalité par diplôme, 2020-2022, `TABLE_DIP.xlsx` | https://www.insee.fr/fr/statistiques/8208816 (sommaire : `…/8208818`) | classeur entier | écart entre diplômes |
| Insee, population par sexe, âge et situation conjugale, tableau MAR5 | https://www.insee.fr/fr/statistiques/8999021 | feuille de 2020 | population de départ |
| Costemalle, « Formations et ruptures d'unions : quelles sont les spécificités des unions libres ? », Insee, 2017 | https://www.insee.fr/fr/statistiques/3197269 | dossier entier | flux de ruptures et de mariages |
| Insee, enquête Famille et logements 2011, dossier sur la fécondité | https://www.insee.fr/fr/statistiques/1288287 | dossier, annexe 1 comprise | femmes et hommes selon le nombre d'enfants |
| Insee Première n° 1613, « De plus en plus de couples dans lesquels l'homme est plus jeune que la femme » | https://www.insee.fr/fr/statistiques/2121591 | article | écart d'âge moyen |
| Insee, Bilan démographique 2019, nuptialité, tableaux rétrospectifs | https://www.insee.fr/fr/statistiques/1892240 | classeur | âge au mariage, contrôle |
| Insee, document de travail 2024-17, méthode des tables par diplôme | https://www.insee.fr/fr/statistiques/8219333 | parcouru seulement | rien de repris |
| Insee Première n° 2005 sur l'espérance de vie selon le diplôme | https://www.insee.fr/fr/statistiques/8220688 | extrait de recherche seulement | rien de repris |

### Mortalité

- Quotients par âge atteint dans l'année, observés jusqu'en 2025 et projetés ensuite, comme les cellules de l'alignement. Années 1962 à 2070 : le générateur s'en sert aussi, pour les veuvages passés.
- Les quotients publiés sont irréguliers après 100 ans et parfois absents. **Choix** : à partir de 96 ans, droite des logits ajustée sur les âges 85 à 95, plafond de 0,7.
- Diplôme : cinq classes publiées, ramenées aux trois du modèle par moyenne simple. Seuls les rapports servent ; la moyenne de chaque sexe, âge et année reste celle des projections.

### Fécondité

Taux par âge atteint, de 15 à 50 ans. Les multiplicateurs selon la vie en couple (1,6 et 0,3) sont gardés ; ceux selon le rang (1,6, 1,8, 0,6, 0,45) sont **réglés à la main** sur la répartition de 2011. Le taux moyen de chaque âge n'en dépend pas : la part des femmes en couple vient du tableau MAR5.

### Unions

Ruptures et mariages réglés à la main sur les flux publiés : 160 000 ruptures de couples mariés ou pacsés par an (128 700 divorces et 31 800 pacs) et 265 000 ruptures d'unions libres. Aucune ligne `validation` de `moments.csv` n'a servi. Les parts de mariés et de veufs de 2020 sont des **données d'entrée** : les retrouver ne valide rien. Celles de 2023 sont une vérification.

### Alignement

Actif dans `scenarios/base.toml` : les taux de base donnent déjà l'Insee en moyenne (θ voisin de 1), et l'alignement retire le bruit d'échantillonnage du nombre de décès et de naissances. Une réforme ne change pas les cibles ni les effectifs exposés : les θ sont les mêmes dans une variante et dans sa référence. Bandes d'âges : 1 à 34 ans, 35 à 49, 50 à 59, cinq ans de 60 à 79, un an de 80 à 95, 96 et plus ; mères de 15 à 19 ans, un an de 20 à 40, 41 à 50. Des bandes plus étroites plafonnaient des cellules par hasard à 10⁵ personnes.

## 12. Calage de la population de départ (tâche 9)

Aucune source nouvelle : les cibles sont celles de `params/cibles/population_insee.csv` et de `moments.csv` (§ 6 et 7). Méthode et code : `include/microsim/calibration/calage.hpp` et `poids.hpp`. Clés du scénario : [scenarios.md](scenarios.md), § « Calage ».

### Marges retenues

Soixante-cinq marges, plus le nombre de personnes (61 à la tâche 9 : les durées des femmes ont été ajoutées à la tâche 10 bis, § 14 ; les mesures de cette section datent de la tâche 9). Usages `entree` et `calage_population` seulement : le code ne lit pas les autres lignes, et un test le vérifie.

| Famille | Marges | Pourquoi |
| :- | -: | :- |
| `population` | 40 | effectifs de 2020 par sexe et cinq ans d'âge, en **parts** de la population totale : la taille simulée est un choix du scénario |
| `situation_conjugale` | 12 | mariés ou pacsés, veufs, à 65-69, 75-79 et 85-89 ans. Déjà tenues avant calage (données d'entrée, § 11) : elles empêchent les autres marges de les déplacer |
| `durees` | 8 | trimestres **validés**, par sexe, au plus grand âge publié de chaque génération : 50 ans pour 1958 et 1966, 40 ans pour 1974, 30 ans pour 1982 |
| `pensions` | 5 | par sexe, pension moyenne de droit propre et part de la réversion ; médiane des **hommes** |

- **Générations voisines.** Une génération compte 650 hommes environ à 10⁵ : la caler seule laisserait un creux entre ses voisines. Chaque cible vaut pour huit générations, de quatre ans avant à trois ans après, soit toutes celles de 1954 à 1985, sans trou ni recouvrement. **Hypothèse** : la tendance à l'intérieur de huit générations est celle du modèle.
- **Date.** Les pensions publiées sont au 31 décembre 2020, le calage porte sur le 1er janvier. L'écart est de +0,6 % pour les hommes et +1,8 % pour les femmes : loin des tolérances, il n'est pas corrigé. Les parts de mariés sont celles du 31 décembre 2019, donc de T0.

### Marges écartées

| Écartée | Raison |
| :- | :- |
| **Médiane des pensions des femmes** | le modèle ne peut pas la porter : 1 196 € au lieu de 1 013 €. Les poids y arrivent, mais en retirant 13 % des retraités du SRE et de la CNRACL, dont les pensions entourent cette médiane ; la dispersion des poids passe de 0,18 à 0,26. **Choix confirmé** le 31 décembre 2026, chiffré plus bas |
| Trimestres cotisés | contredisent les validés : le modèle a trop peu de trimestres assimilés, et aucun poids ne corrige un écart commun à tous. Le validé ouvre les droits |
| Durées à 30 et 40 ans des générations suivies plus longtemps | contrôle, publié plus bas |
| Flux de 2021 à 2023 (nouveaux retraités, minimum garanti, services actifs) | pas mesurables à T0 ; contrôle, publié plus bas |
| Taux de retraités de 2000 à 2019 | hors du protocole ; règlent déjà les départs passés (D16) |
| Espérances de vie, solde migratoire, population après 2020 | pas mesurables à T0 |
| `calage_abc`, `calage_direct`, `validation` | interdits à cette étape |

### Avant et après

10⁵ personnes (43 000 foyers), quatre réplications, `TauxPlein`, moyenne ± erreur Monte Carlo. « Avant » : `scenarios/reference.toml` ; « après » : `scenarios/base-calee.toml`. Règle de décision du § 7 : moyenne sur les années de la cible, ✗ hors tolérance. Pensions au 1er janvier 2020 ; flux de 2021 à 2023.

| Moment | Sexe | Cible | Tolérance | Avant | Après |
| :- | :- | -: | -: | -: | -: |
| `part_minimum_garanti_sre` | ensemble | 3,8 | 3,0 | 19,3 ± 1,7 **✗** | 19,4 ± 1,5 **✗** |
| `part_minimum_garanti_cnracl` | ensemble | 28,6 | 5,0 | 22,1 ± 1,7 **✗** | 22,5 ± 1,8 **✗** |
| `part_services_actifs_sre` | ensemble | 23,0 | 5,0 | 13,5 ± 0,7 **✗** | 12,7 ± 0,7 **✗** |
| `pension_nouveaux_retraites` | femmes | 1 313 | 105 | 1 587 ± 4 **✗** | 1 564 ± 6 **✗** |
| `pension_nouveaux_sre` | femmes | 2 155 | 216 | 1 696 ± 26 **✗** | 1 675 ± 15 **✗** |
| `pension_nouveaux_cnracl` | femmes | 1 309 | 131 | 1 404 ± 11 | 1 413 ± 14 |
| `pension_nouveaux_retraites` | hommes | 1 843 | 147 | 2 057 ± 18 **✗** | 2 007 ± 18 **✗** |
| `pension_nouveaux_sre` | hommes | 2 416 | 242 | 1 693 ± 50 **✗** | 1 698 ± 50 **✗** |
| `pension_nouveaux_cnracl` | hommes | 1 407 | 141 | 1 475 ± 46 | 1 480 ± 49 |
| `pension_moyenne_majorations_comprises` | femmes | 1 177 | 71 | 1 192 ± 2 | 1 176 ± 1 |
| `pension_mediane` | femmes | 1 013 | 81 | 1 196 ± 4 **✗** | 1 177 ± 3 **✗** |
| `part_reversion_masse` | femmes | 18,3 | 3,0 | 19,2 ± 0,1 | 18,3 ± 0,0 |
| `pension_moyenne_majorations_comprises` | hommes | 1 957 | 117 | 1 832 ± 5 **✗** | 1 961 ± 1 |
| `pension_mediane` | hommes | 1 745 | 140 | 1 712 ± 5 | 1 747 ± 1 |
| `part_reversion_masse` | hommes | 1,3 | 1,0 | 1,9 ± 0,0 | 1,2 ± 0,0 |
| `trimestres_cotises` 30 ans | femmes | 25,5 | 4,0 | 28,8 ± 0,2 | 28,8 ± 0,1 |
| `trimestres_valides` 30 ans | femmes | 34,1 | 4,0 | 29,8 ± 0,2 **✗** | 29,7 ± 0,1 **✗** |
| `trimestres_cotises` 40 ans | femmes | 50,0 | 6,0 | 57,4 ± 0,3 **✗** | 57,4 ± 0,3 **✗** |
| `trimestres_valides` 40 ans | femmes | 65,1 | 6,0 | 59,0 ± 0,3 **✗** | 59,0 ± 0,3 **✗** |
| `trimestres_cotises` 50 ans | femmes | 77,8 | 8,0 | 88,2 ± 0,6 **✗** | 88,2 ± 0,6 **✗** |
| `trimestres_valides` 50 ans | femmes | 96,5 | 8,0 | 90,5 ± 0,6 | 90,4 ± 0,7 |
| `trimestres_cotises` 30 ans | hommes | 30,5 | 4,0 | 36,1 ± 0,2 **✗** | 33,4 ± 0,2 |
| `trimestres_valides` 30 ans | hommes | 36,5 | 4,0 | 36,9 ± 0,2 | 34,1 ± 0,2 |
| `trimestres_cotises` 40 ans | hommes | 61,2 | 6,0 | 70,7 ± 0,4 **✗** | 65,6 ± 0,4 |
| `trimestres_valides` 40 ans | hommes | 68,7 | 6,0 | 71,8 ± 0,5 | 66,7 ± 0,5 |
| `trimestres_cotises` 50 ans | hommes | 94,1 | 8,0 | 107,0 ± 0,4 **✗** | 100,9 ± 0,5 |
| `trimestres_valides` 50 ans | hommes | 102,4 | 8,0 | 108,6 ± 0,5 | 102,4 ± 0,6 |
| `part_veufs` 65 ans | femmes | 13,6 | 4,0 | 13,7 ± 0,1 | 13,6 ± 0,1 |
| `part_maries` 65 ans | femmes | 60,2 | 5,0 | 60,8 ± 0,3 | 60,3 ± 0,1 |
| `part_veufs` 65 ans | hommes | 3,8 | 4,0 | 3,8 ± 0,0 | 3,9 ± 0,0 |
| `part_maries` 65 ans | hommes | 72,1 | 5,0 | 71,9 ± 0,0 | 72,1 ± 0,1 |
| `part_veufs` 75 ans | femmes | 32,9 | 4,0 | 32,5 ± 0,1 | 33,0 ± 0,2 |
| `part_maries` 75 ans | femmes | 49,4 | 5,0 | 48,6 ± 0,1 | 49,5 ± 0,1 |
| `part_veufs` 75 ans | hommes | 9,0 | 4,0 | 9,0 ± 0,1 | 9,0 ± 0,1 |
| `part_maries` 75 ans | hommes | 75,4 | 5,0 | 74,5 ± 0,3 | 75,5 ± 0,1 |
| `part_veufs` 85 ans | femmes | 65,3 | 4,0 | 64,9 ± 0,1 | 65,2 ± 0,1 |
| `part_maries` 85 ans | femmes | 22,7 | 5,0 | 22,6 ± 0,1 | 22,5 ± 0,1 |
| `part_veufs` 85 ans | hommes | 24,4 | 4,0 | 24,4 ± 0,2 | 24,4 ± 0,1 |
| `part_maries` 85 ans | hommes | 65,2 | 5,0 | 64,8 ± 0,4 | 65,0 ± 0,1 |

**Seize moments sur 39 hors tolérance avant, douze après.** Le calage répare la pension moyenne et les durées cotisées des hommes. Les échecs qui restent ne relèvent pas des poids :

- **fonction publique** (SRE trop bas de 20 à 30 %, minimum garanti cinq fois trop fréquent au SRE, services actifs trop rares) : carrières et traitements, réglés à la tâche 7 ;
- **nouveaux retraités** encore trop hauts de 19 % (femmes) et 9 % (hommes) : ils arrivent après T0 ;
- **femmes** : médiane des pensions, durées.

Écart de mesure sur le flux : pension à la date d'effet, hors majorations et hors RAFP. La définition du § 7 lit le montant au 1er janvier suivant, revalorisation comprise (+5,3 % début 2024) ; l'écart au modèle serait un peu plus grand.

**Population.** Avant calage, 15 des 40 effectifs sortent de la tolérance de 1 % (enfants de 0 à 4 ans : +5 à +7 %). Avec les poids, les 61 marges sont exactes. Après l'arrondi, 237 mesures sur 244 (quatre réplications) tiennent dans leur tolérance. Les sept autres sont des effectifs. Trois portent sur les hommes de 95 ans et plus : 66 personnes pour une tolérance de 0,66 ; l'arrondi en ajoute ou en retire deux. Les quatre autres dépassent de 0,1 à 1 point les 1 %.

### Poids

| 43 000 foyers, quatre réplications | |
| :- | -: |
| Bornes des rapports de poids | 0,2 et 5 |
| Rapports atteints | 0,21 à 4,21 |
| Coefficient de variation | 0,172 à 0,183 |
| Taille d'échantillon effective, poids calés | 41 607 à 41 767 foyers (97 %) |
| Taille effective, nombres de copies | 38 749 à 38 921 foyers (90 %) |
| Copies par foyer, réplication 0 | 0 : 2 244 ; 1 : 38 553 ; 2 : 2 178 ; 3 : 24 ; 4 : 1 |
| Itérations de Newton | 5 |

Aucune borne n'est touchée ; des bornes de 0,1 à 10 donnent la même dispersion à 2 % près (mesuré avec la médiane des femmes). Vingt réplications sur vingt réussissent à 4 300 comme à 2 000 foyers ; à 1 000, la deuxième échoue, et à 600 il n'y a pas assez de veufs de 65 à 69 ans. Le programme s'arrête alors en nommant les marges.

### Effet sur les masses

Écart à la population non calée, `reference.toml`, 10⁵ personnes, deux graines. À titre de repère, changer de graine sans caler déplace les droits propres de 2020 de 1,7 % et le cumul de 2020 à 2070 de 0,1 %.

| | 2020 | 2030 | 2040 | Cumul 2020-2070 |
| :- | -: | -: | -: | -: |
| Droits propres, tous régimes | +2,5 et +4,5 % | −0,7 et +1,0 % | −1,8 et −1,1 % | −0,7 et −0,3 % |
| dont régime général | +0,7 et +1,7 % | −1,5 et −0,4 % | −2,1 et −1,6 % | −0,9 et −0,6 % |
| dont Agirc-Arrco | +6,6 et +10,3 % | +1,6 et +4,5 % | −1,0 et 0,0 % | −0,4 et +0,3 % |
| Réversions, tous régimes | −6,6 et −8,7 % | −0,8 et −0,4 % | +0,7 et +2,5 % | −0,1 et −1,6 % |
| ASPA | −7,1 et −10,3 % | +4,9 et +1,7 % | +6,9 et +8,6 % | +4,9 et +8,1 % |
| **Total** | | | | **−0,6 et −0,4 %** |

Le stock de 2020 monte parce que la pension moyenne des hommes était trop basse ; les réversions baissent parce que leur part était trop haute. Les générations de 1954 à 1985 ont des carrières plus courtes : l'effet s'inverse vers 2030.

### Choix confirmé le 31 décembre 2026 : la médiane des femmes

| | Sans (retenu) | Avec |
| :- | -: | -: |
| Médiane des femmes (cible 1 013 € ± 81) | 1 177 € ✗ | 1 013 € |
| Coefficient de variation des poids | 0,18 | 0,26 |
| Retraités du SRE, de la CNRACL en 2020 | −1,3 et +1,0 % | −13,1 et −12,5 % |
| Masse du SRE, de la CNRACL en 2020 | −1,9 et +0,3 % | −10,2 et −12,8 % |
| ASPA en 2020 | −7 % | +1 % |
| Masse totale, cumul 2020-2070 | −0,6 % | −0,6 % |

Même graine dans les deux colonnes. Le total ne départage pas les deux options ; la fonction publique, si. **Retenu** : sans, le plus prudent. La médiane trop haute vient sans doute des carrières courtes de femmes qui manquent au modèle : c'est au générateur de la corriger, pas aux poids.

### Correction de structure des salaires (EAD-082)

À refaire, et refaite. Les hommes aux plus fortes pensions, que le calage favorise, ont eu les plus hauts salaires : avec les facteurs du § 10, le salaire moyen de la population calée dépasse le SMPT de 3,2 à 3,6 % de 1980 à 2005, pour une tolérance de 3 %. Facteurs recalculés par la même règle sur la population calée, jusqu'à ce qu'ils ne bougent plus (chaque passage divise l'écart par trois environ), sur deux graines :

| | 1970 | 1980 | 1990 | 2000 | 2010 | 2020 | 2030 | 2040 |
| :- | -: | -: | -: | -: | -: | -: | -: | -: |
| Défaut (`reference.toml`) | 1,18 | 1,16 | 1,135 | 1,085 | 1,045 | 1 | 0,97 | 0,955 |
| `base-calee.toml` | 1,155 | 1,12 | 1,095 | 1,055 | 1,025 | 1 | 0,97 | 0,955 |

Écart au SMPT ensuite : 0,9 à 1,7 % jusqu'en 2040, 2,7 % en 2050. Le défaut ne change pas. Sans cette correction, la masse cumulée de 2020 à 2070 serait plus haute de 0,5 point (mesuré avec la médiane des femmes).

## 13. Immigration nette (tâche 10)

Lectures faites le 31 décembre 2026. Code : `include/microsim/population/immigration.hpp` (volumes) et `include/microsim/engine/immigration.hpp` (personnes). Clés du scénario : [scenarios.md](scenarios.md), § « Immigration nette ». Rien n'est réglé sur un moment d'usage `calage_abc` ou `validation` : seules des lignes `entree` sont lues.

### Sources

| Source | Lu | Usage |
| :- | :- | :- |
| Insee, *Projections de population 2026*, documents de travail n° 2026-22, vol. 1, partie 4 ([9187761](https://www.insee.fr/fr/statistiques/9187761)) | lu | sens des soldes négatifs, construction du profil par âge |
| Insee, classeur du scénario central ([8990858](https://www.insee.fr/fr/statistiques/8990858)) | lu | soldes par sexe et âge, totaux de 2020 à 2022, ajustement statistique |
| Insee Première n° 2051, immigrés entrés en 2023 ([8570442](https://www.insee.fr/fr/statistiques/8570442)) | passages cités | diplôme des 25 ans et plus : 22 % sans diplôme, 26 % du brevet au bac, 52 % du supérieur |
| Insee Première n° 2107, immigrés entrés en 2024 ([8998082](https://www.insee.fr/fr/statistiques/8998082)) | passages cités | en emploi au début de 2025 : 41 % des hommes et 26 % des femmes de plus de 15 ans. En couple : 50 et 63 %. Enfants : 22 % des entrants, dont 43 % rejoignent un parent déjà installé (ces trois derniers chiffres : contrôle) |
| Insee Première n° 1524, immigrés entrés en 2012 ([1281393](https://www.insee.fr/fr/statistiques/1281393)) | passages cités | contrôle : 57 % des femmes et 46 % des hommes en couple |
| CSS, art. L. 816-1, condition de dix ans de l'ASPA | exposé : circulaire CNAV n° 2018-6, § 2, et fiche [F16871](https://www.service-public.gouv.fr/particuliers/vosdroits/F16871) (23 juin 2026) | écart au droit (EAD-035, EAD-087) |

« Passages cités » : phrases et figures relevées dans la page par un outil de lecture, page non relue en entier.

### Volume

- **Totaux de 2020 à 2022**, 140 005, 189 687 et 270 777, sans détail. Chacun reçoit le profil par sexe et âge de 2023 (D12). L'Insee calcule lui-même le profil de 2023 à 2025 à partir des soldes de 2020 à 2022 : c'est donc celui de ces années-là.
- **Échelle** : population simulée à T0 / population de l'Insee à T0, fixe ensuite.
- **Soldes négatifs.** Il y en a deux sortes :
  - à la naissance (−22 102 filles en 2023) : l'Insee y voit surtout de jeunes enfants omis du recensement, pas des départs ;
  - de 18 à 24 ans environ : départs pour les études ou un premier emploi, compensés par des retours plus tard.
- **Règle retenue** : le modèle ne sait pas faire partir quelqu'un. Un solde négatif est donc retiré des arrivées voisines de la **même génération et du même sexe**. En pratique, le cumul des soldes de chaque génération est remplacé par la suite croissante la plus proche (régression isotone), et les arrivées sont ses accroissements.

Règles comparées, projection par sexe et âge hors du modèle, avec la mortalité et la fécondité de l'Insee ; écart à la population publiée en 2030, 2050 et 2070, et nombre de groupes (sexe × cinq ans, sur 40) à plus de 3 % :

| Règle | Total | Groupes hors 3 % |
| :- | -: | -: |
| Sans immigration | −3,3 / −8,4 / −14,2 % | 18 / 32 / 38 |
| Soldes bruts, négatifs compris (impossible dans le modèle) | −0,54 / −0,54 / −0,59 % | |
| Soldes bruts et ajustement statistique (contrôle de la projection) | −0,05 / −0,08 / −0,16 % | 0 / 0 / 0 |
| Négatifs mis à zéro, le reste réduit pour garder le total | | 12 / 15 / 18 |
| Négatifs reportés sur les âges suivants | +0,7 à +1,1 % | 5 / 5 / 7 |
| **Suite croissante par génération (retenue)** | +0,25 / −0,14 / −0,03 % | 5 / 3 / 4 |

La règle retenue fait arriver 7,96 millions de personnes de 2020 à 2069, contre 7,73 millions pour l'Insee (+3 %) : une génération dont le cumul reste négatif ne peut pas être ramenée sous zéro.

**Ajustement statistique, non repris.** L'Insee ajoute à sa population, hors solde migratoire, 343 000 personnes de 2020 à 2027 pour raccorder deux recensements (0,5 % de la population). Ce ne sont pas des arrivées. L'excédent de la règle retenue le compense par hasard dans le total.

### Qui arrive

| Caractère | Valeur | Origine |
| :- | :- | :- |
| Sexe, âge | profil de l'Insee ; naissance uniforme dans l'année | sourcé |
| Diplôme, 25 ans et plus | 22 / 26 / 52 % | sourcé (entrées, pas solde) |
| Diplôme, plus jeunes | celui de la génération née en France | arbitraire |
| Emploi à l'arrivée, 23 à 59 ans | 41 % des hommes, 26 % des femmes, privé, temps plein | sourcé, mais mesuré quelques mois après l'arrivée |
| Accès à l'emploi ensuite, salaire | lois communes, sans pénalité | arbitraire |
| Vie en couple | probabilité des habitants de même sexe et de même âge en 2020 ; partenaire arrivé le même jour | arbitraire |
| Enfants mineurs | rattachés à une arrivante de l'année, à défaut un arrivant, à défaut hébergés chez un habitant sans filiation | arbitraire |
| Carrière à l'étranger | inconnue | absente du modèle |

Contrôles sur 12 142 arrivants (10⁵ personnes, une réplication) : 22 / 27 / 51 % par diplôme à plus de 25 ans ; en couple, 68 % des hommes et 63 % des femmes majeurs (Insee, 2024 : 50 et 63 %) ; 23 % de mineurs (22 %). En emploi un an après l'arrivée, de 26 à 59 ans : 49 et 32 % ; cinq ans après : 69 et 54 %.

**Double compte avec les arrivées tardives d'avant T0** (EAD-081) : le générateur ne donne cette carrière tardive qu'à des personnes déjà là en 2020. Après T0, une carrière tardive ne vient que d'une arrivée. Les personnes arrivées après T0 entre 23 et 55 ans font 11 à 13 % des générations 1990, 2010 et 2014, 6 à 10 % de celles de 2000 et 2005, contre 14 % imposés aux générations d'avant 1970 : même ordre de grandeur, rien à retrancher.

### Population obtenue

10⁵ personnes, quatre réplications, écart à l'Insee ± erreur Monte Carlo. Groupes : sexe × cinq ans, 40 en tout, tolérance de 3 %.

| | 2030 | 2050 | 2070 |
| :- | -: | -: | -: |
| Total, sans immigration | −3,31 ± 0,01 % | −8,15 ± 0,04 % | −13,66 ± 0,05 % |
| **Total, avec** | **+0,26 ± 0,01 %** | **+0,08 ± 0,04 %** | **+0,48 ± 0,04 %** |
| Groupes hors tolérance, sans | 18 | 33 | 40 |
| Groupes hors tolérance, avec | 5 | 9 | 8 |
| Total, population calée, avec | +0,26 ± 0,01 % | −0,12 ± 0,01 % | −0,04 ± 0,02 % |
| Groupes hors tolérance, population calée, sans | 19 | 32 | 38 |
| Groupes hors tolérance, population calée, avec | 6 | 3 | 4 |

Restent hors tolérance avec la population **calée** (`base-calee.toml`), en % :

| Âge | Hommes 2030 / 2050 / 2070 | Femmes 2030 / 2050 / 2070 | Cause |
| :- | :- | :- | :- |
| 0 à 4 | +5,7 / +5,7 / +7,1 | +5,3 / +4,3 / +5,5 | solde négatif à la naissance, reporté plus tard dans la vie |
| 15 à 19 | −3,1 / −3,0 / −3,9 | (−1,2) / (−2,4) / −3,5 | arrivées retardées, pour compenser les départs de 18 à 24 ans |
| 20 à 24 | +3,5 / (+2,4) / (+2,5) | +4,8 / (+2,5) / (+1,6) | départs de 18 à 24 ans non simulés |
| 25 à 29 | +6,7 / (+1,0) / (+2,1) | (+2,5) / (−0,1) / (+2,1) | générations de 15 à 19 ans à T0 : leurs départs ne peuvent être retirés d'aucune arrivée antérieure |

Entre parenthèses : dans la tolérance. La population **non calée** (`reference.toml`) a d'autres écarts, de 3 à 6 %, sur les générations déjà mal représentées en 2020 (enfants, 15 à 19 ans) et sur leurs enfants.

### Effet sur les masses

`reference.toml`, écart entre avec et sans immigration ; la population calée donne les mêmes chiffres à 0,3 point près, sauf l'ASPA (cumul : +81 %).

| | 2030 | 2040 | 2050 | 2060 | 2070 | Cumul 2020-2070 |
| :- | -: | -: | -: | -: | -: | -: |
| Personnes en emploi | +3,7 % | +6,9 % | +10,6 % | +13,2 % | +16,7 % | |
| Retraités | +0,4 % | +1,5 % | +3,4 % | +8,4 % | +12,7 % | |
| Droits propres, tous régimes | +0,03 % | +0,2 % | +0,9 % | +4,2 % | +7,2 % | +2,75 % |
| Réversions | +0,03 % | +0,3 % | +0,8 % | +2,7 % | +6,1 % | +1,7 % |
| ASPA | +13 % | +47 % | +109 % | +197 % | +243 % | +87 % |
| **Total** | +0,2 % | +0,6 % | +1,5 % | +4,9 % | +7,8 % | **+3,2 %** |
| Emploi par retraité, sans | 1,82 | 1,67 | 1,54 | 1,46 | 1,34 | |
| Emploi par retraité, avec | 1,88 | 1,76 | 1,64 | 1,52 | 1,39 | |
| ASPA, milliers de personnes, sans | 1 094 | 903 | 630 | 449 | 356 | |
| ASPA, milliers de personnes, avec | 1 159 | 1 121 | 1 034 | 1 028 | 991 | |

L'ASPA passe de 0,3 à 1,0 % des masses en 2070. L'emploi à l'arrivée compte : avec tous les adultes inactifs le premier jour, les droits propres de 2070 ne monteraient que de 6,6 %, au lieu de 7,2 %.

**Correction de structure des salaires** (EAD-082) : le salaire moyen change de +0,4 % au plus, jusqu'en 2060 ; les facteurs restent les mêmes.

## 14. Carrières des mères et parents au foyer (tâche 10 bis)

Consultées le 31 décembre 2026. Rien n'est réglé sur un moment d'usage `calage_abc` ou `validation`, ni sur la médiane des pensions des femmes, qui reste hors du calage.

### Activité des mères

- **Dares**, *Dares Analyses* n° 2010-027, « L'activité féminine et la composition familiale depuis 1975 », et son classeur (data.gouv.fr ; enquêtes Emploi de l'Insee) : taux d'activité des femmes de 25 à 49 ans selon le nombre d'enfants et l'âge du plus jeune, de 1975 à 2008 ; rapports des chances d'être active, à caractéristiques données, en 1976, 1985, 1994, 1998 et 2007.
- **Loi** (`EffetEnfants`, `include/microsim/population/carriere.hpp`) : pour une mère, le risque d'accéder à l'emploi est multiplié par *a* × chances^0,8 et celui de se retirer par *r* × chances^−1, où *a* vaut 1, 2,6 et 0,36 et *r* 2,5, 0,8 et 0,55 selon que le plus jeune a moins de 3 ans, de 3 à 5 ou de 6 à 17 ans. Ces huit nombres sont **réglés à la main** sur les taux d'activité ci-dessous. La même loi vaut avant et après T0, pour les arrivantes aussi.
- **Taux d'emploi tenus** : l'accès à l'emploi est calculé au chargement avec la répartition des femmes selon leurs enfants (fécondité de l'Insee). L'effet des enfants déplace l'emploi d'une femme à l'autre, sans en changer le total.

Taux d'activité de 25 à 49 ans, en %, modèle avant → après (Dares), 1,4 × 10⁵ personnes :

| Enfants, âge du plus jeune | 1975-1979 | 1990-1994 | 2005-2008 |
| :- | :- | :- | :- |
| Aucun | 72 → 86 (76) | 77 → 85 (84) | 80 → 90 (90) |
| 1, moins de 3 ans | 72 → 75 (71) | 78 → 76 (80) | 82 → 79 (82) |
| 1, 6 à 17 ans | 69 → 74 (69) | 77 → 79 (81) | 83 → 86 (88) |
| 2, moins de 3 ans | 72 → 54 (48) | 78 → 64 (67) | 81 → 57 (62) |
| 2, 6 à 17 ans | 68 → 66 (57) | 78 → 77 (77) | 82 → 84 (87) |
| 3 ou plus, moins de 3 ans | 70 → 24 (21) | 77 → 31 (30) | 81 → 30 (39) |
| 3 ou plus, 3 à 5 ans | 69 → 38 (29) | 78 → 42 (46) | 84 → 53 (63) |
| 3 ou plus, 6 à 17 ans | 67 → 49 (41) | 79 → 55 (57) | 84 → 70 (74) |
| Ensemble | 70 → 65 (61) | 77 → 74 (76) | 82 → 80 (83) |

Écart quadratique moyen sur les 70 cases : 20,7 points avant, 4,4 après, dont l'essentiel tient au niveau d'ensemble : le chômage de chaque époque n'est pas celui de l'enquête. Taux d'emploi des femmes de 25 à 49 ans, en 1975, 1985, 1995, 2005 et 2015 : 61,3 / 68,3 / 72,6 / 76,9 / 77,1 % avant, 61,9 / 67,6 / 72,6 / 77,8 / 77,8 % après.

### Pourquoi les durées cotisées restent trop longues

À 40 ans, 59 trimestres cotisés au lieu de 50 pour les femmes, 71 au lieu de 61 pour les hommes, alors que les taux d'emploi de l'Insee sont tenus. Ce qui a été mesuré, contre l'EIC 2017 (DREES) :

| Cause | Ordre de grandeur | Correction |
| :- | :- | :- |
| L'EIC compte moins de trimestres que l'enquête Emploi n'en implique | 92 à 96 % pour les hommes, 88 à 95 % pour les femmes | aucune : les deux sources se contredisent |
| Quatre trimestres pour une année partielle : aucun salaire n'est très bas | environ 5 % de trop | aucune source sur la répartition des petits emplois |
| Arrivées tardives : 16 trimestres à 40 ans dans le modèle, 10 dans l'EIC | effet sur la moyenne : moins d'un trimestre | intervalle d'âge arbitraire, laissé |
| Service national compté comme de l'emploi | 1,7 à 2,6 trimestres, hommes | non modélisé (EAD-008) |

**Définition du moment `trimestres_valides`** : le « cumul validé » de l'EIC est une moyenne sur les seules personnes qui ont déjà validé un trimestre à l'âge donné. Le modèle le compare à la moyenne de tous les affiliés. Sur tous, la cible serait plus basse : femmes de la génération 1958, environ 36, 66 et 97 trimestres à 30, 40 et 50 ans ; génération 1966, 32, 62 et 94. Le moment reste tel que le protocole le définit.

### Assurance vieillesse des parents au foyer (AVPF) : droit

Textes lus dans la base LEGI (§ 1).

| Règle | Texte | État |
| :- | :- | :- |
| Affiliation de la personne isolée et, « pour un couple, [de] l'un ou l'autre de ses membres n'exerçant pas d'activité professionnelle » : enfant de moins de trois ans, ou trois enfants avec le complément familial | L. 381-1, LEGIARTI000006742941 (21/12/1985) à LEGIARTI000047453431 (1/9/2023) ; D. 381-1, D. 381-2, D. 381-2-1 | lu |
| Aidants | L. 381-2, LEGIARTI000047453417 | lu, non modélisé |
| Assiette : SMIC horaire du 1er juillet précédent, × 52/12 de la durée légale hebdomadaire | R. 381-3, LEGIARTI000006750080 à …83 | lu |
| Assiette : 169 heures depuis le 13 octobre 2002 | R. 381-3, LEGIARTI000006750084 à LEGIARTI000047961951 | lu |
| Assiette réduite de l'allocation parentale à taux partiel | R. 381-3-1 | lu, ignoré |
| Trimestres et salaire porté au compte | R. 351-9 ; R. 351-29, LEGIARTI000053335651 | lu |
| Minimum contributif majoré : 24 trimestres au plus, depuis le 1er septembre 2023 | L. 351-10 ; D. 351-2-2, LEGIARTI000047961311 | lu |
| Carrière longue : 4 trimestres au plus, depuis le 1er septembre 2023 | D. 351-1-2, 7°, LEGIARTI000047634564 ; D. 16-2 CPCMR | lu |
| Surcote : trimestres « à la charge de l'assuré », donc sans l'AVPF | L. 351-1-2, LEGIARTI000025014540 ; circulaire Cnav [n° 2024-28](https://legislation.lassuranceretraite.fr/Pdf/circulaire_cnav_2024_28_14102024.pdf), § 3.3, 3.4 et 3.7 | lu |

**Non lus** : la loi du 3 janvier 1972, celle du 12 juillet 1977 et leurs décrets. Les conditions de 1972 à 1985 viennent d'exposés de la Cnav, de la Cnaf et du COR ([document de mars 2007](https://www.cor-retraites.fr/sites/default/files/2019-06/doc-764.pdf)) : mères seulement, enfant de moins de trois ans ou quatre enfants, puis trois avec le complément familial en 1978. La Cnaf date ce dernier point de 1980-1981, la Cnav de 1978 : la date de la Cnav est retenue. Les hommes ont pu être affiliés dès 1979, mais pour un enfant ou un adulte handicapé seulement. Un rapport de l'IGAS n'a pas pu être ouvert.

`legislation/baremes/avpf.csv` (1972 à 2026) est produit par `scripts/series-historiques.py`, avec le SMIC des barèmes de l'IPP.

### AVPF : incidence dans le modèle et repères

- **Cnaf**, [*L'e-ssentiel* n° 89](https://www.caf.fr/sites/default/files/medias/cnaf/Nous_connaitre/Recherche_et_statistiques/Essentiel/89_2008_ESSENTIEL_Beneficiaires_de_lAVPF_CNAF.pdf), août 2009 : affiliés en équivalents temps plein, de 1975 à 2007 ; couverture de 87,7 % des allocataires de la petite enfance et de 101,3 % de ceux du complément familial. **Seule source du réglage.**
- **Cnav**, étude [2023-051](https://www.statistiques-recherche.lassuranceretraite.fr/app/uploads/2024/04/AVPF-hommes-2020.pdf), octobre 2023 : nouveaux retraités de 2005, 2013 et 2020.
- **DREES**, EIC 2017 : trimestres que l'AVPF ajoute aux cotisés, par génération et par âge.

Modèle : `reference.toml`, 10⁵ personnes, deux réplications. Les trimestres sont ceux que l'assiette valide, sans retrancher ceux du salaire, comme à la Cnav ; pour l'EIC, ceux qu'elle ajoute.

| Repère | Source | Modèle |
| :- | -: | -: |
| Affiliés en 2007, femmes (équivalents temps plein) | 1 389 000 | 1 390 000 et 1 434 000 |
| Affiliés en 2007, hommes | 103 000 | 103 000 et 97 000 (réglé) |
| Affiliés en 1975 | 1 110 000 | 860 000 |
| Affiliés en 1978 | 1 077 000 | 1 490 000 |
| Affiliés en 1980 | 1 520 000 | 1 480 000 |
| Femmes nées en 1935 : part, trimestres | 23,7 %, 23 | 32 %, 17 à 18 |
| Femmes nées en 1948 | 46,5 %, 30 | 57 à 60 %, 27 à 28 |
| Nouvelles retraitées de 2013 | 51,3 %, 29 | 62 à 65 %, 28 à 29 |
| Nouvelles retraitées de 2020 | 57,0 %, 32 | 66 à 73 %, 30 à 32 |
| Nouveaux retraités hommes de 2020 | 9,4 %, 11 | 8 %, 11 à 14 |
| EIC, femmes de 1950, à 30, 40 et 50 ans | 4,1 / 9,5 / 11,3 | 3,6 / 10,0 / 12,3 |
| EIC, femmes de 1958 | 5,2 / 10,6 / 12,3 | 3,9 / 9,9 / 13,0 |
| EIC, femmes de 1966 | 4,7 / 9,5 / 11,1 | 2,8 / 7,9 / 11,0 |

Le nombre d'affiliés, la durée par bénéficiaire et les trimestres ajoutés sont proches des sources. La **part de femmes concernées est trop haute d'environ 10 points** : le modèle étale l'affiliation sur plus de personnes, avec plus de courtes durées (premier quartile de 12 trimestres comme à la Cnav, mais médiane de 23 au lieu de 20).

### Moments `calage_population`, avant et après

10⁵ personnes (43 000 foyers), quatre réplications, `TauxPlein`, moyenne ± erreur Monte Carlo ; ✗ : hors tolérance. « Volet 1 » : l'effet des enfants seul (`legislation.avpf.affiliation = "aucune"`). La dernière colonne a aussi les durées validées des femmes comme marges.

| Moment | Sexe | Cible | Tolérance | Avant | Volet 1 | Deux volets | Calé, avant | Calé, volet 1 | Calé, deux volets |
| :- | :- | -: | -: | -: | -: | -: | -: | -: | -: |
| `part_minimum_garanti_sre` | ensemble | 3,8 | 3,0 | 19,5 ± 1,7 **✗** | 21,8 ± 1,1 **✗** | 21,2 ± 1,0 **✗** | 19,4 ± 1,5 **✗** | 20,7 ± 1,1 **✗** | 21,8 ± 2,3 **✗** |
| `part_minimum_garanti_cnracl` | ensemble | 28,6 | 5,0 | 22,1 ± 1,7 **✗** | 24,9 ± 0,9 | 25,3 ± 0,9 | 22,5 ± 1,8 **✗** | 24,9 ± 1,6 | 25,8 ± 1,4 |
| `part_services_actifs_sre` | ensemble | 23,0 | 5,0 | 13,6 ± 0,6 **✗** | 15,3 ± 0,5 **✗** | 14,9 ± 1,0 **✗** | 12,7 ± 0,7 **✗** | 14,4 ± 0,8 **✗** | 13,8 ± 1,2 **✗** |
| `pension_nouveaux_retraites` | femmes | 1 313 | 105 | 1 587 ± 4 **✗** | 1 589 ± 8 **✗** | 1 592 ± 6 **✗** | 1 564 ± 6 **✗** | 1 564 ± 8 **✗** | 1 545 ± 5 **✗** |
| `pension_nouveaux_sre` | femmes | 2 155 | 216 | 1 696 ± 26 **✗** | 1 630 ± 37 **✗** | 1 606 ± 35 **✗** | 1 675 ± 15 **✗** | 1 620 ± 34 **✗** | 1 589 ± 45 **✗** |
| `pension_nouveaux_cnracl` | femmes | 1 309 | 131 | 1 404 ± 11 | 1 340 ± 24 | 1 327 ± 22 | 1 413 ± 14 | 1 339 ± 27 | 1 318 ± 29 |
| `pension_nouveaux_retraites` | hommes | 1 843 | 147 | 2 056 ± 19 **✗** | 2 056 ± 19 **✗** | 2 057 ± 19 **✗** | 2 007 ± 18 **✗** | 2 005 ± 13 **✗** | 1 999 ± 23 **✗** |
| `pension_nouveaux_sre` | hommes | 2 416 | 242 | 1 691 ± 49 **✗** | 1 691 ± 49 **✗** | 1 697 ± 52 **✗** | 1 698 ± 50 **✗** | 1 711 ± 61 **✗** | 1 732 ± 74 **✗** |
| `pension_nouveaux_cnracl` | hommes | 1 407 | 141 | 1 475 ± 46 | 1 475 ± 46 | 1 476 ± 48 | 1 480 ± 49 | 1 472 ± 52 | 1 481 ± 49 |
| `pension_moyenne_majorations_comprises` | femmes | 1 177 | 71 | 1 192 ± 2 | 1 183 ± 3 | 1 226 ± 3 | 1 176 ± 1 | 1 178 ± 1 | 1 178 ± 1 |
| `pension_mediane` | femmes | 1 013 | 81 | 1 196 ± 4 **✗** | 1 182 ± 4 **✗** | 1 221 ± 4 **✗** | 1 177 ± 3 **✗** | 1 171 ± 3 **✗** | 1 176 ± 3 **✗** |
| `part_reversion_masse` | femmes | 18,3 | 3,0 | 19,2 ± 0,1 | 19,6 ± 0,1 | 18,8 ± 0,1 | 18,3 ± 0,0 | 18,2 ± 0,0 | 18,2 ± 0,0 |
| `pension_moyenne_majorations_comprises` | hommes | 1 957 | 117 | 1 832 ± 5 **✗** | 1 832 ± 5 **✗** | 1 833 ± 5 **✗** | 1 961 ± 1 | 1 958 ± 2 | 1 958 ± 1 |
| `pension_mediane` | hommes | 1 745 | 140 | 1 712 ± 5 | 1 713 ± 5 | 1 714 ± 5 | 1 747 ± 1 | 1 744 ± 1 | 1 745 ± 2 |
| `part_reversion_masse` | hommes | 1,3 | 1,0 | 1,9 ± 0,0 | 1,8 ± 0,0 | 1,9 ± 0,0 | 1,2 ± 0,0 | 1,3 ± 0,0 | 1,2 ± 0,0 |
| `trimestres_cotises` 30 ans | femmes | 25,5 | 4,0 | 28,8 ± 0,2 | 29,2 ± 0,1 | 29,2 ± 0,1 | 28,8 ± 0,1 | 29,2 ± 0,1 | 27,3 ± 0,1 |
| `trimestres_valides` 30 ans | femmes | 34,1 | 4,0 | 29,8 ± 0,2 **✗** | 29,9 ± 0,1 **✗** | 32,8 ± 0,1 | 29,7 ± 0,1 **✗** | 29,9 ± 0,1 **✗** | 30,8 ± 0,2 |
| `trimestres_cotises` 40 ans | femmes | 50,0 | 6,0 | 57,4 ± 0,3 **✗** | 58,9 ± 0,2 **✗** | 58,9 ± 0,2 **✗** | 57,4 ± 0,3 **✗** | 58,9 ± 0,2 **✗** | 54,6 ± 0,2 |
| `trimestres_valides` 40 ans | femmes | 65,1 | 6,0 | 59,0 ± 0,3 **✗** | 59,7 ± 0,2 | 67,5 ± 0,2 | 59,0 ± 0,3 **✗** | 59,8 ± 0,2 | 62,9 ± 0,2 |
| `trimestres_cotises` 50 ans | femmes | 77,8 | 8,0 | 88,2 ± 0,6 **✗** | 90,1 ± 0,4 **✗** | 90,1 ± 0,4 **✗** | 88,2 ± 0,6 **✗** | 90,2 ± 0,4 **✗** | 84,5 ± 0,4 |
| `trimestres_valides` 50 ans | femmes | 96,5 | 8,0 | 90,5 ± 0,6 | 91,5 ± 0,4 | 101,8 ± 0,5 | 90,4 ± 0,7 | 91,5 ± 0,4 | 95,9 ± 0,5 |
| `trimestres_cotises` 30 ans | hommes | 30,5 | 4,0 | 36,1 ± 0,2 **✗** | 36,1 ± 0,2 **✗** | 36,1 ± 0,2 **✗** | 33,4 ± 0,2 | 33,4 ± 0,2 | 33,4 ± 0,2 |
| `trimestres_valides` 30 ans | hommes | 36,5 | 4,0 | 36,9 ± 0,2 | 36,9 ± 0,2 | 37,0 ± 0,2 | 34,1 ± 0,2 | 34,1 ± 0,2 | 34,2 ± 0,2 |
| `trimestres_cotises` 40 ans | hommes | 61,2 | 6,0 | 70,7 ± 0,4 **✗** | 70,7 ± 0,4 **✗** | 70,7 ± 0,4 **✗** | 65,6 ± 0,4 | 65,6 ± 0,4 | 65,4 ± 0,4 |
| `trimestres_valides` 40 ans | hommes | 68,7 | 6,0 | 71,8 ± 0,5 | 71,8 ± 0,5 | 72,1 ± 0,5 | 66,7 ± 0,5 | 66,7 ± 0,4 | 66,8 ± 0,4 |
| `trimestres_cotises` 50 ans | hommes | 94,1 | 8,0 | 107,0 ± 0,4 **✗** | 107,0 ± 0,4 **✗** | 107,0 ± 0,4 **✗** | 100,9 ± 0,5 | 101,0 ± 0,5 | 100,7 ± 0,4 |
| `trimestres_valides` 50 ans | hommes | 102,4 | 8,0 | 108,6 ± 0,5 | 108,6 ± 0,5 | 109,0 ± 0,5 | 102,4 ± 0,6 | 102,5 ± 0,5 | 102,7 ± 0,5 |
| `part_veufs` 65 ans | femmes | 13,6 | 4,0 | 13,7 ± 0,1 | 13,7 ± 0,1 | 13,7 ± 0,1 | 13,6 ± 0,1 | 13,5 ± 0,1 | 13,6 ± 0,0 |
| `part_maries` 65 ans | femmes | 60,2 | 5,0 | 60,8 ± 0,3 | 60,8 ± 0,3 | 60,8 ± 0,3 | 60,3 ± 0,1 | 60,5 ± 0,1 | 60,2 ± 0,1 |
| `part_veufs` 65 ans | hommes | 3,8 | 4,0 | 3,8 ± 0,0 | 3,8 ± 0,0 | 3,8 ± 0,0 | 3,9 ± 0,0 | 4,0 ± 0,0 | 3,9 ± 0,0 |
| `part_maries` 65 ans | hommes | 72,1 | 5,0 | 71,9 ± 0,0 | 71,9 ± 0,0 | 71,9 ± 0,0 | 72,1 ± 0,1 | 72,3 ± 0,2 | 72,2 ± 0,1 |
| `part_veufs` 75 ans | femmes | 32,9 | 4,0 | 32,5 ± 0,1 | 32,5 ± 0,1 | 32,5 ± 0,1 | 33,0 ± 0,2 | 33,0 ± 0,1 | 32,9 ± 0,2 |
| `part_maries` 75 ans | femmes | 49,4 | 5,0 | 48,6 ± 0,1 | 48,6 ± 0,1 | 48,6 ± 0,1 | 49,5 ± 0,1 | 49,3 ± 0,2 | 49,5 ± 0,1 |
| `part_veufs` 75 ans | hommes | 9,0 | 4,0 | 9,0 ± 0,1 | 9,0 ± 0,1 | 9,0 ± 0,1 | 9,0 ± 0,1 | 9,1 ± 0,1 | 9,0 ± 0,1 |
| `part_maries` 75 ans | hommes | 75,4 | 5,0 | 74,5 ± 0,3 | 74,5 ± 0,3 | 74,5 ± 0,3 | 75,5 ± 0,1 | 75,4 ± 0,2 | 75,4 ± 0,2 |
| `part_veufs` 85 ans | femmes | 65,3 | 4,0 | 64,9 ± 0,1 | 64,9 ± 0,1 | 64,9 ± 0,1 | 65,2 ± 0,1 | 65,2 ± 0,1 | 65,2 ± 0,2 |
| `part_maries` 85 ans | femmes | 22,7 | 5,0 | 22,6 ± 0,1 | 22,6 ± 0,1 | 22,6 ± 0,1 | 22,5 ± 0,1 | 22,7 ± 0,1 | 22,8 ± 0,1 |
| `part_veufs` 85 ans | hommes | 24,4 | 4,0 | 24,4 ± 0,2 | 24,4 ± 0,2 | 24,4 ± 0,2 | 24,4 ± 0,1 | 24,2 ± 0,2 | 24,4 ± 0,2 |
| `part_maries` 85 ans | hommes | 65,2 | 5,0 | 64,8 ± 0,4 | 64,8 ± 0,4 | 64,8 ± 0,4 | 65,0 ± 0,1 | 65,1 ± 0,2 | 65,3 ± 0,1 |

**Hors tolérance, sur 39** : `reference.toml`, 16, puis 14, puis 13 ; `base-calee.toml`, 12, puis 10, puis 7. Sans les nouvelles marges, la population calée en aurait 9. La **médiane des pensions des femmes reste fausse** : 1 221 € et 1 176 € au lieu de 1 013 €. L'effet des enfants la baisse de 14 €, l'AVPF la remonte de 39 €.

### Durées des femmes : devenues des marges

Le calage tient désormais les trimestres validés des femmes, comme ceux des hommes. Il reste sain : taille d'échantillon effective de 95 % (97 % avant), coefficient de variation de 0,23 (0,19), rapports de poids de 0,22 à 4,61 pour des bornes de 0,2 et 5, cinq itérations. Sur 260 mesures après l'arrondi, cinq sortent de leur tolérance, toutes des effectifs (quatre aux âges de 90 ans et plus). Les durées **cotisées** des femmes, qui ne sont pas des marges, rentrent dans leur tolérance à 40 et 50 ans.

Restent hors tolérance dans la population calée : la médiane des femmes, les pensions des nouveaux retraités (femmes, hommes, et SRE des deux sexes), le minimum garanti et les services actifs du SRE.

### Contrôles de la tâche 10 bis

- **Salaires** (EAD-082) : le salaire moyen s'écarte du SMPT de 2,2 % au plus dans `reference.toml` et de 2,4 % dans `base-calee.toml`, de 1970 à 2050, pour une tolérance de 3 %. Facteurs inchangés.
- **Départs passés** (EAD-057) : écart quadratique à la série du COR de 4,0 points pour les hommes, comme avant, et 5,9 pour les femmes, au lieu de 7. Réglage inchangé.
- **Population** : effectifs, naissances, décès et arrivées identiques, cellule par cellule, à ceux d'avant dans `reference.toml`.

## 15. Non-recours à l'ASPA (tâche 12)

Consultée le 1er janvier 2027. Aucune valeur n'est réglée sur un moment d'usage `calage_abc` ou `validation`.

- **Lu** : Pauline Meinzel (DREES), [« Estimer le non-recours au minimum vieillesse »](https://www.cor-retraites.fr/sites/default/files/2022-10/4%20Pr%C3%A9sentation%20DREES%20Estimer%20le%20non-recours%20aux%20prestations%20vieillesse.pdf), présentation au colloque du COR du 20 octobre 2022.
- **Non lu** : le rapport lui-même, *Les Dossiers de la DREES* n° 97, mai 2022. Le site de la DREES refuse les requêtes automatiques. La présentation ne donne ni effectif par tranche, ni intervalle de confiance.
- **Champ** : personnes **seules** au sens fiscal, résidant en France, de 65 ans et plus, ou inaptes dès l'âge légal, titulaires d'au moins une pension (échantillon interrégimes de retraités apparié aux données fiscales), fin 2016. Ressources fiscales seulement : le patrimoine n'est pas entièrement compté.
- **Taux d'ensemble** : 49,6 %. Les non-recourants auraient droit à 205 € par mois en moyenne, les recourants perçoivent 337 €. Montants non demandés : 790 M€, soit 59 % des montants servis aux personnes seules ; 1 090 M€ pour toutes les personnes seules, Saspa compris.

| Montant mensuel dû, euros de 2016 | < 100 | 100-200 | 200-300 | 300-400 | 400-500 | 500-600 | 600-700 | > 700 |
| :- | -: | -: | -: | -: | -: | -: | -: | -: |
| Taux de non-recours, % (graphique, p. 10) | 77 | 55 | 45 | 37 | 28 | 22 | 33 | 43 |

Effectifs publiés du minimum vieillesse, même présentation : 552 000 allocataires et 2,5 Md€ en 2016, 635 000 et 3,5 Md€ en 2020.

### Contrôle et variantes

Le taux simulé n'est réglé sur rien d'autre que ces tranches. Parmi les personnes seules qui ont une pension, il vaut 50 % en 2020 (49,6 % publié), 48 % en 2030 et en 2050, 46 % en 2070, à mesure que les montants dus montent. Trois réplications de 10⁵ personnes vivantes, `reference.toml`, milliers d'allocataires et Md€ de 2020 par an, au 1er janvier suivant :

| | 2020 | 2030 | 2050 | 2070 |
| :- | -: | -: | -: | -: |
| Chacun demande | 874 ; 3,13 | 868 ; 3,71 | 794 ; 4,27 | 753 ; 4,28 |
| **Taux par tranche (retenu)** | **443 ; 2,06** | **431 ; 2,28** | **432 ; 2,72** | **408 ; 2,73** |
| Taux unique de 49,6 % | 456 ; 1,76 | 442 ; 1,97 | 404 ; 2,27 | 381 ; 2,30 |
| Taux par tranche, personnes seules seulement | 626 ; 2,28 | 585 ; 2,53 | 539 ; 3,05 | 510 ; 3,06 |
| Chacun demande, `base-calee.toml` | 856 ; 3,06 | 976 ; 4,21 | 953 ; 4,89 | 783 ; 4,45 |
| Taux par tranche, `base-calee.toml` | 419 ; 1,95 | 483 ; 2,58 | 498 ; 3,04 | 433 ; 2,86 |

Part des 65 ans et plus (une réplication) : 6,2 % puis **3,1 %** fin 2020, 5,6 % puis **2,7 %** fin 2025 ; publié, 4,2 et 4,7 %. L'imputation fait donc passer l'ASPA d'une surestimation à une **sous-estimation** : le modèle a trop peu d'ayants droit. Les 991 000 allocataires de 2070 du § 13 datent d'avant la tâche 10 bis ; ils étaient 753 000 avant le non-recours.

**Personnes arrivées après T0** (une réplication) : 355 000 ayants droit en 2050, 565 000 en 2070, soit 74 % du total ; 205 000, puis 315 000 allocataires. Leurs pensions étrangères ne sont pas comptées. Arrivées depuis moins de dix ans, donc souvent sans droit : 35 000 allocataires en 2070, 8 %. Ces deux points ne sont pas corrigés (EAD-035, EAD-087).

## 16. Diagnostic avant la calibration, inaptes et ex-invalides (tâche 13 bis)

Lectures du 1er janvier 2027. Mesures et conclusions : [plan-J5.md](plan-J5.md), tâche 13 bis.

### Emploi et départs des seniors

- **Insee**, « La situation des seniors sur le marché du travail en 2023 » ([7767123](https://www.insee.fr/fr/statistiques/7767123), figures 2 et 3), lu. Emploi **hors cumul**, en % de tous les habitants de cet âge ; « ni en emploi ni retraité » :

  | Âge | 55 | 59 | 60 | 61 | 62 | 63 | 64 | 65 |
  | :- | -: | -: | -: | -: | -: | -: | -: | -: |
  | Emploi hors cumul | 80,2 | 72,7 | 58,1 | 49,0 | 26,9 | 16,9 | 12,8 | 9,5 |
  | Emploi et retraite | | | 2,7 | 3,8 | 6,6 | 6,1 | 7,1 | 7,9 |
  | Ni l'un ni l'autre | | | 25,0 | 24,3 | 12,0 | | | |

  Dont raison de santé ou handicap : 10 à 11 % des habitants à 60 et 61 ans, 2,8 % à 62 ans. La chute entre 61 et 62 ans est celle des départs pour inaptitude et après invalidité.
- **Insee Première n° 1946** ([7617420](https://www.insee.fr/fr/statistiques/7617420)), **exposé** (résumé d'un moteur de recherche, publication non ouverte) : la moitié des 55-61 ans sans emploi ni retraite pour raison de santé sont peu ou pas diplômés.

### Retraités par régime et par âge

DREES, EACR, droits directs, fin 2021 (fin 2022 pour la fonction publique de l'État), lu. En % de la génération (393 000 hommes, 431 000 femmes, soit la moyenne des 60-64 ans). Un retraité de plusieurs régimes compte dans chacun.

| | Hommes, 60 ans | 61 | 62 | 63 | 65 | Femmes, 60 ans | 61 | 62 | 63 | 65 |
| :- | -: | -: | -: | -: | -: | -: | -: | -: | -: | -: |
| CNAV | 13,7 | 24,2 | 51,7 | 60,6 | 71,3 | 5,5 | 11,5 | 47,8 | 58,0 | 68,7 |
| État, civils | 1,5 | 2,3 | 4,5 | 5,8 | 7,5 | 1,9 | 2,7 | 5,5 | 6,9 | 8,2 |
| CNRACL | 1,6 | 2,8 | 4,8 | 5,6 | 6,1 | 3,3 | 4,6 | 9,3 | 10,8 | 11,9 |
| **Régimes absents du modèle** : militaires, SNCF, IEG, RATP, mines, marins | **6,0** | **6,5** | 6,9 | 7,0 | 7,1 | **0,8** | 0,9 | 1,0 | 0,9 | 0,9 |

Les militaires font à eux seuls 2,7 points chez les hommes. MSA, professions libérales et notaires ne sont pas dans la dernière ligne : à 60 ans, presque tous leurs retraités le sont aussi de la CNAV.

### Décote et surcote : ce que mesurent les cibles

DREES, EACR, CNAV, droits directs, lu. `part_decote_rg` = décote ÷ (flux − inaptes) ; `part_surcote_rg` et `part_carriere_longue_rg` ont le même dénominateur.

| | 2021 | 2022 | 2023 |
| :- | -: | -: | -: |
| Flux | 661 875 | 693 238 | 692 416 |
| Inaptes | 51 278 | 53 368 | 54 067 |
| Ex-invalides | 56 512 | 56 088 | 60 856 |
| Carrières longues | 129 516 | 128 703 | 122 964 |
| Décote | 87 041 | 95 078 | 94 724 |
| Surcote | 109 605 | 118 018 | 128 443 |

- **Ex-invalides** : gardés au dénominateur (le modèle en a depuis la tâche 13 ter). Sans eux ni les départs pour handicap, incapacité ou amiante, la décote de 2021 vaudrait 16,0 % au lieu de 14,3 %.
- **Champ** : indépendants compris, résidents à l'étranger compris. Décote de la génération 1953 : 32 % à l'étranger, 10 % en France.
- **Trimestres de décote** en 2022 : 1 à 4, 17 075 ; 5 à 12, 37 460 ; 13 à 19, 20 102 ; 20, 20 441.

### Inaptes et ex-invalides

- **DREES, EACR**, CNAV, 2021, lu. Âge de départ des inaptes : 62 ans, 35 121 ; 63, 8 632 ; 64, 2 901 ; 65, 2 756 ; 66, 1 543. Des ex-invalides : 62 ans, 51 074 ; 63, 5 087. Femmes : 29 004 inaptes et 31 269 ex-invalides ; hommes, 22 274 et 25 243. Rapporté à une génération : 6,9 et 7,3 % des femmes, 5,8 et 6,4 % des hommes.
- **DREES, EIR 2020**, génération 1953, lu : départs pour ex-invalidité 7,9 %, pour inaptitude 7,0 %. Ont la durée requise : 67 % des premiers, 16 % des seconds. Durée validée moyenne : 42 ans (29 cotisés) et 30 ans (19 cotisés). Minimum vieillesse : 6,9 % et **33,2 %**, contre 4,7 % pour l'ensemble ; 59 % des allocataires de cette génération sont partis pour l'un de ces motifs.
- **DREES, enquête minimum vieillesse** 2025, lu : 64 670 allocataires de moins de 65 ans.
- **Igas**, rapport 2022-041R sur les départs pour inaptitude, § 2.1.3 et 2.1.4, lu. Chiffres de la CNAV, départs de 2019 :
  - durée validée : ex-invalides, 44 ans (femmes) et 42 (hommes) ; autres inaptes, 30 et 27 ; pension normale, 40,5 ;
  - part cotisée de cette durée : ex-invalides, 57 % (femmes) et 72 % (hommes) ; autres inaptes, 54 et 82 % ; pension normale, 77 et 95 % ;
  - part des trimestres d'invalidité chez les ex-invalides : 15 et 16 %. Part du chômage : 7 % chez eux, 10 et 14 % chez les autres inaptes. Droits familiaux des femmes : 15 et 34 % ;
  - emploi des autres inaptes : hommes, plus de 60 % à 25 ans, moins de 20 % à 62 ans ; femmes, environ 45 % à 20 et 45 ans, puis baisse rapide. Ex-invalides : deux tiers des hommes en emploi à 35 ans ; l'invalidité monte à partir de 40 ans, surtout après 50.

### Textes de l'inaptitude (LEGI, lus)

| Règle | Article | Versions (LEGIARTI) |
| :- | :- | :- |
| Taux plein sans la durée requise, inaptes | L. 351-8, 2° CSS | `000028498855` (1/2/2014), `000051289852` (pensions depuis le 1/1/2026) ; celles de 2003, 2011 et 2023 repérées, non lues |
| Âge abaissé pour les inaptes | L. 351-1-5 | `000047449233` (1/9/2023) |
| Cet âge : 62 ans | D. 351-1-14 | `000047634688` (1/9/2023), `000053355951` (1/1/2026) |
| Définition ; taux d'incapacité de 50 % | L. 351-7 ; R. 351-21 | `000006742675` ; `000006749360` |
| La pension d'invalidité devient pension de vieillesse pour inaptitude | L. 341-15 | `000019959677` (2008), `000047453137` (1/9/2023) |
| Sauf si l'invalide travaille et ne demande rien | L. 341-16 | `000041398892` (2020), `000047453121` (1/9/2023) |
| Liquidation d'office des allocataires de l'AAH | L. 351-7-1 A | `000039795377` (1/7/2020), `000047453128` (1/9/2023) |
| ASPA dès l'âge d'ouverture | L. 815-1, R. 815-1 | § 4 de [sources-J3.md](sources-J3.md) |

Avant le 1er septembre 2023, l'inaptitude n'abaissait pas l'âge : elle donnait seulement le taux plein à l'âge légal. Depuis, l'âge légal monte et celui des inaptes reste à 62 ans. L'écart entre les deux grandit donc avec la réforme de 2023.

## 17. Inaptes et ex-invalides : état et carrière (tâche 13 ter)

Les parts par sexe viennent du § 16. Le reste :

| Grandeur | Source | Valeur retenue |
| :- | :- | :- |
| Diplôme | Insee Première n° 1946, figure 5 : 55-61 ans sans emploi pour raison de santé, 51 % sans diplôme, 40 % du CAP au bac, 9 % du supérieur (en emploi : 20, 48 et 32 %) | risques relatifs 1,80, 0,88, 0,34 : ces parts rapportées aux diplômes des 55-61 ans du modèle (28, 45 et 26 %) |
| Début de l'invalidité | DREES, EACR, pensionnés d'invalidité de la CNAM par âge fin 2021, rapportés à la génération : environ 15 % du total final à 40 ans, 43 % à 50, 69 % à 55, 90 % à 58 | 40 % entre 32 et 49 ans, 60 % entre 50 et 61 ans |
| Emploi des invalides | même source : la catégorie 1 (capables de travailler) fait 24 à 30 % des pensionnés | cessation de 45 % par an, reprise de 4 % |
| Carrière avant l'état | Igas, emploi par âge des deux groupes : ex-invalides, deux tiers des hommes à 35 ans, plus de 60 % des femmes à 20 et 45 ans ; autres inaptes, moins de 60 % des hommes à 35 ans, 45 % des femmes à 45 ans | accès et perte d'emploi réglés sur les durées ci-dessous |

**Durées, générations 1950 à 1958, à 62 ans**, `reference.toml`, 10⁵ personnes, graine 20201 (environ 300 à 400 personnes par case, soit ± 1 an) :

| | Ex-invalides H | F | Inaptes H | F |
| :- | -: | -: | -: | -: |
| Années validées, source | 42 | 44 | 27 | 30 |
| Années validées, modèle | 40,0 | 41,7 | 28,0 | 29,0 |
| Années cotisées, source | 30 | 25 | 22 | 16 |
| Années cotisées, modèle | 31,5 | 25,8 | 25,5 | 18,6 |
| Part ayant la durée requise, source (deux sexes) | 67 % | | 16 % | |
| Part ayant la durée requise, modèle | 65 % | 70 % | 9 % | 12 % |

Les durées validées comptent les majorations pour enfants. Les années cotisées des inaptes sont trop
nombreuses de 2 à 4 ans, comme celles de toute la population (§ 14).

Écarts qui restent : les ex-invalides valident deux ans de moins que dans la source ; les inaptes ont un
peu moins souvent la durée requise (9 à 12 %, contre 16 %).

**Départs** (base calée, 10⁵ personnes, `TauxPlein`, pensions du régime général ouvertes de 2021 à 2023) :

| | EACR, 2021-2023 | Modèle |
| :- | -: | -: |
| Inaptes, part des départs | 7,7 à 7,8 % | 8,2 % |
| Ex-invalides, part des départs | 8,1 à 8,8 % | 9,6 % |
| Âge des inaptes : 62, 63, 64, 65, 66 ans | 68,9 ; 16,9 ; 5,7 ; 5,4 ; 3,0 % | 75,3 ; 16,0 ; 1,7 ; 2,6 ; 1,3 % |
| Ex-invalides partis à 62 ans | 91 % | 94 % |

Le modèle a 231 départs d'inaptes : ± 3 points à 62 ans. Le délai est tiré selon la répartition publiée (`departure.delai_inaptes`), mais les morts avant le départ et les carrières publiques la déforment un peu.

**Ce qui ne devait pas bouger**, avant et après, même population :

| | `reference.toml` | `base-calee.toml` |
| :- | :- | :- |
| Taux d'emploi par sexe, quatre tranches d'âge, cinq années de 1985 à 2019 | écart moyen de + 0,2 point (hommes) et 0,0 (femmes), au plus 1,2 point | même calcul d'accès |
| Moments de durée `calage_population` hors tolérance, sur 36 | 20, puis 18 | 9, puis 8 |
| Somme des carrés des écarts, en tolérances | 54,2, puis 50,0 | 24,2, puis 21,0 |
