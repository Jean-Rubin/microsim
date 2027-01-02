# Plan du jalon J5 : passé reconstitué, population calée, calibration

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. Jalon précédent : [plan-J4-bis.md](plan-J4-bis.md), clos le 28 décembre 2026. Plan mis à jour ce jour-là.

Une tâche n'est close que si quatre conditions sont réunies :

1. son critère de fin est vérifié, et la preuve (commande lancée + sortie) figure dans le résumé ;
2. `scripts/check-full.sh` passe, puis la CI, sur la pull request en brouillon du jalon ;
3. si elle change les sorties, la référence de non-régression est régénérée et le message de commit explique l'écart ;
4. ce fichier est mis à jour : case cochée, et notes si un choix a été fait en cours de route.

**Critère de fin du jalon** : moments de calage dans la tolérance fixée à la tâche 1 ; moments de validation publiés, échecs compris ; contrefactuels du dépôt rejoués avec des bandes d'incertitude décomposées ; CI verte.

**Règles de travail** (28 décembre 2026, tirées de J4 bis) :

1. **Pull request en brouillon dès la première tâche** ; chaque tâche close y est poussée et sa CI lue avant de commencer la suivante. La CI compile avec GCC 14 et la libstdc++ 14, plus stricts que le GCC 13 local : en J4 bis, une erreur de la tâche 2 n'a été vue qu'à la fin. Dans un `CHECK`, deux `std::tuple` se comparent entre doubles parenthèses, sinon clang 19 échoue en CI. Un passage de la CI dure un peu plus d'une heure.
2. **Lectures juridiques validées avant le code.** Un texte ambigu dont l'enjeu est fort (ordre de grandeur : 1 % d'une masse de pensions) est soumis à l'utilisateur avec les lectures possibles et leur effet estimé. En attendant sa réponse, la règle en place est gardée et l'écart inscrit. En J4 bis, une lecture codée sans cet accord déplaçait de 11 % les réversions du régime général et a été défaite.
3. **Suite complète une fois par tâche**, à la clôture ; avant, tests ciblés sur ce qui change (`scripts/check-fast.sh`, puis les tests `[long]` et `[slow]` du domaine, y compris en `dev` et `tsan` pour les nouveaux). En cas d'échec, corriger et relancer d'abord les tests en cause. Les tests de `check-full.sh` durent une heure à la fin de J4 bis.

## Contexte

J1 à J4 bis ont construit la mécanique sur une population purement synthétique : les montants valident la chaîne, ils ne chiffrent aucune réforme. J5 doit rendre les résultats interprétables (SPEC.md § 4.3 phase 2, § 5.3 et § 8) :

- une population de 2020 qui ressemble à la France ;
- des comportements calibrés sur des moments publiés ;
- des bandes d'incertitude.

Le jalon a une tâche de reprise (0), puis 16 tâches en quatre lots, avec une **clôture intermédiaire (J5-A)** après le lot A. Les règles historiques sont en effet un jalon à elles seules, et leur résultat est utile même si la suite glisse.

## Décisions prises avant de commencer (25 et 28 décembre 2026)

| Sujet | Décision | Conséquence |
| :- | :- | :- |
| Ordre | J4 bis d'abord | fait : les carrières longues, le cumul et la retraite progressive sont dans le modèle avant le calage, qui n'est fait qu'une fois |
| Q6, langage de la chaîne ABC | Python | environnement épinglé, avec numpy et pyarrow |
| Migrations (SPEC.md § 5.1) | module d'immigration nette | tâche 10 |
| Passé d'avant 2020 | séries réelles **et** règles historiques | lot A |
| Garde-fou de temps | **20 s** au lieu de 15 s (`TauxPlein`, 10⁵ personnes, 2020-2070, backend natif, 1 thread) | **3,7 s de marge** sur les 16,3 s de la fin de J4 bis ([mesures-catala-J4bis.md](mesures-catala-J4bis.md)) : pas d'optimisation tant qu'il est tenu. L'objectif de 30 s, `ValeurOption` comprise, ne change pas |
| `HasardCale` et le garde-fou (28/12) | non couvert | temps relevé à chaque tâche, sans plafond : 20,8 s à la fin de J4 bis, mais l'ABC le lancera sur 10⁴ personnes |
| Emploi des retraités et retraite progressive (28/12) | sans réaction aux règles en J5 | niveaux réglés sur la DREES (tâche 14), faute de données pour estimer une réaction. Le contrefactuel du cumul reste un effet mécanique |

## Retours de J4 et de J4 bis, suite donnée

| Retour | Suite |
| :- | :- |
| Versants, primes, catégories actives, unions arbitraires | tâches 7 et 8 |
| `HasardCale` arbitraire | tâche 14 |
| Carrières publiques trop courtes, 40 % des pensions publiques au minimum garanti | tâche 7 |
| Personnes sans carrière (EAD-035) | tâche 7 |
| Non-recours à l'ASPA (EAD-035) | tâche 12 |
| Patrimoine (EAD-035) | hors de J5, reste au registre |
| RAFP absente des projections du COR | retirée des comparaisons (tâches 1 et 15) |
| Deux tiers du temps dans le moteur ; coût de `ValeurOption` | tâches 11 et 16 |
| J4 bis : lectures à confirmer, première pension (EAD-062), ASPA dès 62 ans (EAD-035), champ des réformes, conventions de décès | tâche 0 |
| J4 bis : aucun départ pour carrière longue avant 2020, pic de départs en 2020 (EAD-057) | tâches 3, 4 et 6 : fait |
| J4 bis : aucun retraité ne travaille à T0 (EAD-058) | tâche 6 : fait |
| J4 bis : 44 % de débuts d'activité avant 20 ans, aucun avant 16 ans | tâche 7 |
| J4 bis : emploi des retraités et retraite progressive arbitraires (EAD-058, EAD-065) | tâche 14 |
| J4 bis : pension publique suspendue faute d'avoir demandé celle du régime général (EAD-039) | tâche 11 |

La liste complète est dans [plan-J4-bis.md](plan-J4-bis.md), « Points laissés à J5 ».

## Constats qui structurent le plan

- **Le passé était en euros de 2020 constants** jusqu'à la tâche 2, qui lui a donné ses barèmes (EAD-015). Les salaires des épisodes restent au niveau de 2020 : l'indice du salaire moyen les convertit.
- **Les générations d'avant 1958 ont les règles de 1958** (EAD-011), et le générateur ne faisait partir personne avant 62 ans, même pour carrière longue, jusqu'à la tâche 6 (EAD-057). D'où un pic de départs en 2020 : 1 653 à 10⁵ personnes avec `TauxPlein`, contre 534 à 621 par an ensuite. L'année 2020 ne se lisait pas.
- **Deux lois de carrière coexistent** : `SyntheticParams::Careers` pour le passé, `LabourParams` pour la simulation. Il y a donc une rupture à T0, et tout serait à caler deux fois.
- **Le salaire est uniforme par diplôme**, tiré à chaque embauche. L'effet individuel et la composante persistante de SPEC.md § 5.2 n'existent pas. Avec des carrières publiques trop morcelées, c'est la cause probable de la part trop élevée du minimum garanti (EAD-050).
- **L'unité à dupliquer est le foyer d'origine, pas le ménage.** Le générateur met les ex-conjoints et les enfants partis dans d'autres ménages : seul le foyer d'origine est fermé pour les unions et les filiations.
- **`TauxPlein` et `HasardCale` ne lisent aucun montant ; `ValeurOption` en lira.** Une réforme de montant changera alors des dates de départ, ce que `ReformScope` suppose impossible aujourd'hui.

## Dépendances

```
0 ─> 1 ─> 2 ─> 3 ─> 4 ─> 5 ─> 6 (clôture J5-A) ─┬─> 7 ─> 8 ─> 9 ─> 10 ─> 10 bis ─┐
     │                                          └─> 11 ─> 12 ────────────────────┼─> 14 ─> 15 ─> 16
     └─> 13 (le moteur actuel suffit) ───────────────────────────────────────────┘
```

La tâche 10 bis, ajoutée le 31 décembre 2026, passe avant la 11 : elle change les carrières et les pensions que la 11 lira.

La tâche 0 passe avant tout calage : elle change des pensions. Les tâches 1 et 13 ne dépendent pas de son code.

## Reprise de J4 bis

- [x] **0. Lectures à confirmer et corrections**
  - **Lectures** : les sites de la CNAV et de l'Agirc-Arrco répondent depuis le 28/12/2026. Parcourir la liste de [plan-J4-bis.md](plan-J4-bis.md) (« À vérifier quand les sites… »), du plus grand enjeu au plus petit, et soumettre à l'utilisateur celles à fort enjeu avant tout code :
    - réversion publique dans les ressources de celle du régime général (EAD-024) : elle compte dès son effet, par décision des 27 et 28/12/2026. Le même jour, l'autre lecture vaut +11,5 % de réversions du régime général. Ouverte plus tard, la question est de savoir si le § 22 de la circulaire 2010-58 et R. 173-17 visent les réversions publiques ;
    - prorata de D. 161-2-19 (EAD-059) : −19,7 % sur les réductions du cumul. Instructions de la CNAV sur 2027 à paraître ;
    - première pension, trimestres de l'année de l'effet (EAD-062).
  - **Corrections**, un commit par point :
    - première pension : jusqu'à quatre trimestres validés l'année de l'effet, même au 1er avril (EAD-062), une fois la règle confirmée. Toutes les pensions sont touchées ;
    - ASPA dès 62 ans pour un retraité pour carrière longue (EAD-035, circulaire CNAV 2026-29) : Catala, natif, module et audit ensemble, un cas type ;
    - `reform_scope` lit les deux scénarios pour tous les leviers, pas seulement pour le cumul : indispensable si la référence change ;
    - audit annuel : date obligatoire pour un levier de durée ; décès du 1er janvier et du 1er du mois comptés partout de la même façon ; aide de `microsim compare` ;
    - réversions de défunts différents additionnées (EAD-024) : mesurer le nombre de cas, corriger s'il n'est pas négligeable.
  - *Fin* : chaque lecture confirmée, corrigée ou laissée au registre avec son enjeu ; un cas type et un défaut volontaire par règle changée ; golden régénéré, un commit par cause ; les cinq contrefactuels du dépôt rejoués, écart nul hors du champ.
  - **Compte rendu** (28 décembre 2026) :
    - **Lectures** : [sources-J4bis.md](sources-J4bis.md), § 12, un statut par ligne ; registre à jour.
      - *Confirmé* : première et seconde pension, trimestres de l'année de l'effet (EAD-062) ; ASPA dès 62 ans (EAD-035), pour un départ à compter du 1er septembre 2023 ; clause de sauvegarde (EAD-055) ; surcote provisoire et taux de 37,5 % (EAD-064).
      - *Contredit et corrigé* : réversions de défunts différents (EAD-024).
      - *Contredit, laissé au registre* : table Agirc-Arrco propre à la retraite progressive, plancher de la pension complète, quotité de 90 % à l'État (EAD-064) ; ASPA pendant une retraite progressive (EAD-035, 16 périodes sur 8 548).
      - *À trancher par l'utilisateur* : réversion publique ouverte **après** celle du régime général (EAD-024). La circulaire n° 2010-58, § 22, la compte le mois suivant. Enjeu presque nul : 8 droits sur 15 197, aucune masse de fin d'année.
      - *Non tranché* : D. 161-2-19 (EAD-059, −19,7 % des réductions), instructions de 2027 non parues ; EAD-061, EAD-063, EAD-018 et EAD-027. *Non lu* : EAD-040, EAD-051.
    - **Effets**, à 10⁵ personnes, 2020-2070, `TauxPlein`, sommes des montants mensuels de fin d'année :

      | Correction | Effet |
      | :- | :- |
      | trimestres de l'année de l'effet | pensions du régime général −1,0 %, tous régimes −0,6 % ; départs pour carrière longue 9 686 → 9 248 ; ASPA +1,2 % ; retenues du cumul sur les pensions de base −5,3 % |
      | réversions de défunts différents | 837 bénéficiaires sur 13 145 concernés, dont 668 avec une réduction ; réversions du régime général +1,0 %, tous régimes +0,4 % |
      | ASPA dès 62 ans | allocataires 8 210 → 8 314, masse +0,4 % (levier `age_carriere_longue` à 65 ans dès 2021 contre droit en vigueur) ; aucune ligne du golden |
      | décès du 1er du mois | une mensualité de plus dans `servi_annee` et les cumuls appariés |

    - **Preuves** : un cas type et au moins un défaut volontaire détecté par règle changée ; golden expliqué dans chaque commit ; les cinq contrefactuels rejoués avec `checks.audit = "yearly"`, code 0, et aucun écart parmi les personnes ni concernées ni liées (de 3 383 à 11 922 selon la réforme, 26 paires de colonnes). `TauxPlein` : 16,96 s en médiane de cinq (garde-fou de 20 s).
    - **Vérification complète** : lancée à la clôture. En `dev`, 628 tests sur 629 ; le dernier (agrégats du cumul) avait un calcul de contrôle resté à l'ancienne convention des décès, corrigé puis repassé en `dev`. Ensuite `tsan` 547 sur 547, `release` 631 sur 631, Clerk 164 cas types sur 164, interprétés et en C. Le banc `bench.smoke` et ce test ont montré qu'il faut lancer `ctest -L fast` et les `[slow]` du domaine touché avant de pousser : le hook a vu le premier, la CI le second.
    - **Couverture** : les carrières longues refermées en septembre 2023 par un levier de durée sont devenues rares, puisque la durée n'avance plus que d'un trimestre par trimestre civil. Les tests les atteignent avec un levier de −8.
    - **Pour la suite** :
      - tâches 3 et 6 : la limite d'un trimestre par trimestre civil vaut aussi pour les départs passés (la circulaire n° 2018-04 l'illustre avec un effet de 2009) ;
      - tâche 14 : les départs pour carrière longue ont baissé de 4,5 % avant tout calage ;
      - les autres leviers sans date de `reforme_rg` rendent encore le code 3 avec l'audit annuel ([scenarios.md](scenarios.md), « Dates d'effet des leviers ») ;
      - il reste 3 s de marge sur le garde-fou.

## Lot A : le passé

- [x] **1. Sources, cibles et protocole** (`docs/sources-J5.md`, sur le modèle de [sources-J4.md](sources-J4.md))
  - **Règles historiques** : pour chaque période, article marqué « lu » ou « non lu ». Pistes : base LEGI, circulaires CNAV, barèmes de l'IPP (licence ouverte annoncée, à vérifier). Accès : voir [Documents](#documents).
  - **Cibles** :
    - Insee, projections de population de juin 2026 : hypothèses de mortalité jusqu'en 2125, scénario central, et scénario à solde migratoire nul ;
    - DREES : enquête annuelle auprès des caisses (EACR), échantillons interrégimes de retraités (EIR) et de cotisants (EIC, droits validés en cours de carrière), panorama 2026, dont les durées moyennes cotisées et validées par sexe et génération ;
    - COR, rapport de juin 2026, sans la RAFP ; DGAFP ; enquête Emploi.
  - **Protocole figé avant tout calage** : liste des moments, tolérance de chacun, et partage entre moments de calage et moments de **validation**, jamais montrés à l'ABC. Proposition : caler sur 2020-2023, valider sur 2024-2025, où la réforme de 2023 monte en charge.
  - À trancher par écrit : départ anticipé des fonctionnaires parents de trois enfants ; traitement de la surmortalité de 2020-2022.
  - *Fin* : chaque cible a une source lue, une définition calculable sur les sorties du modèle et une tolérance ; CSV chargés et testés ; aucun point à trancher restant.
  - **Compte rendu** (28 décembre 2026) : tout est dans [sources-J5.md](sources-J5.md).
    - **Règles** : régime général depuis 1983 et fonction publique (avant 2004, 2003, 2010, 2014) lus dans LEGI ; séries croisées entre IPP, CNAV, COR et Insee, quatre erreurs de l'IPP relevées. Arrco et Agirc d'avant 2019 : barèmes seulement, accords non lus.
    - **Cibles** : `params/cibles/` (337 moments, population et solde migratoire, mortalité et fécondité jusqu'en 2070), chargeur `charger_moments`, tests `[calibration]`.
    - **Protocole figé** ([sources-J5.md](sources-J5.md), § 7) : ABC sur **2021 à 2023** et non 2020 à 2023, validation sur 2024 et 2025 ; écart entre moyennes, à 10⁵ personnes et 4 réplications.
    - **Décisions par défaut** : § 8, treize points ; EAD-066 inscrit (parents de trois enfants).
    - **Aucune sortie de simulation changée** : aucun module n'utilise encore ces fichiers.
    - **Pour la suite** :
      - tâche 2 : revalorisations à **tronquer** au millième depuis 1994, tables de la CNAV avant ; la trajectoire annuelle du salaire moyen de 2026 à 2039 existe (EAD-015 à réviser) ;
      - tâche 3 : pension de 2020 revalorisée selon la pension totale (D8) ;
      - tâche 4 : quinze ans de services exigés avant 2011 (D4) ; décote par année d'ouverture des droits, durée par génération ;
      - tâche 5 : statut de cadre à confirmer (D7) ;
      - tâche 7 : distribution des salaires par sexe, âge et diplôme encore à chercher ;
      - tâche 8 : à 10⁵ personnes, une bande d'un seul âge donne zéro décès par arrondi jusque vers 40 ans. Regrouper les âges, ou tirer l'arrondi ;
      - tâche 10 : solde migratoire négatif à l'âge 0, inexpliqué.
- [x] **2. Séries historiques**
  - Prix, salaire moyen, PASS et SMIC avant 2020, anciens francs et francs convertis en euros. Barèmes publiés jusqu'en 2026, projetés ensuite : aujourd'hui, les valeurs publiées de 2021 à 2026 ne servent pas à la simulation.
  - `params/hypotheses_macro.csv`, `src/macro/hypotheses.cpp`, `src/legislation/baremes_rg.cpp`.
  - Vérifier chaque endroit qui suppose un indice égal à 1 avant 2020 : euros constants des écarts appariés, déciles de carrière, barèmes de J3 et J4.
  - *Fin* : EAD-015 réduit ; SAM d'une carrière 1975-2015 recalculé à la main.
  - **Compte rendu** (28 décembre 2026) : la simulation lit les barèmes publiés à leurs dates jusqu'en 2026, et les projette ensuite. Aucune règle historique (âges, durées, nombre d'années, décote) n'est touchée.
    - **Séries** : `scripts/series-historiques.py` écrit `params/hypotheses_macro.csv` (prix 1901-2025, salaire moyen 1949-2025, trajectoire du COR jusqu'en 2039), `pass_smic.csv` (plafond depuis 1930, SMIC depuis 1951, salaire validant un trimestre de 1930 à 2013), `coefficients_salaires.csv` (tables de la CNAV de 1949 à 1993, et 2026) et `revalorisations.csv` (pensions et salaires depuis 1949). Les fichiers d'origine restent hors du dépôt.
    - **Règles** : de 1994 à 2025, chaque revalorisation tronque l'ancien coefficient au millième, y compris en cours d'année ; les 33 tables publiées sont retrouvées. Une pension reçoit au 1er janvier les seules hausses postérieures à sa date d'effet. Avant 2014, un trimestre se valide sur le montant publié (R. 351-9), et non sur 150 heures de SMIC.
    - **Effet à 10⁵ personnes**, masses cumulées de 2020 à 2070, un commit par cause :

      | Régime | Prix et salaires depuis 2021 | Barèmes historiques | Salaire validant |
      | :- | -: | -: | -: |
      | Régime général | −1,26 % | −7,00 % | −0,21 % |
      | Agirc-Arrco | −0,05 % | +4,48 % | −0,05 % |
      | SRE | −1,55 % | −0,98 % | −0,04 % |
      | CNRACL | −1,60 % | −1,02 % | −0,02 % |
      | RAFP | −3,01 % | +3,09 % | +0,10 % |
      | Réversion du régime général | −6,22 % | +4,18 % | +0,04 % |
      | Réversion Agirc-Arrco | −0,05 % | +4,91 % | +0,03 % |
      | ASPA | +1,17 % | +7,32 % | +0,75 % |
      | Total | −1,12 % | −2,70 % | −0,12 % |

      L'effet des barèmes historiques se concentre sur les pensions déjà servies : au régime général, −22,8 % en 2020 et −0,7 % en 2070. En 1990, le salaire moyen réel valait 0,82 fois celui de 2020, et le plafond 1,02 fois le salaire moyen, contre 1,14 en 2020 : moins de salaire porté au compte, plus de points sur la tranche 2.
    - **Endroits qui supposaient un indice égal à 1 avant 2020** :

      | Endroit | Verdict |
      | :- | :- |
      | Écarts appariés, pension à la liquidation (`paired.cpp`, `liquidation`) | déflatée par les prix de l'année d'effet : correct, le déflateur est maintenant réel pour les effets d'avant 2020 |
      | Écarts appariés, cumuls (`PensionCumul::after_year`) | années simulées seulement : correct |
      | Déciles de carrière (`career_deciles`) | salaires des épisodes au niveau de 2020, donc relatifs au salaire moyen : correct, inchangé |
      | Conversions du bilan (`aspa.cpp`, `reversion_rg.cpp`, `lots_rg.cpp`, `agirc_arrco.cpp`, `fonction_publique.cpp`, `adaptation_rg.cpp`) | × I_w de l'année : correct |
      | Revalorisation des pensions (`catala_backend.cpp`, `native_service.cpp`) | une par an au plus : **corrigé**, coefficient selon la date d'effet |
      | Pension du défunt (`reversion_rg.cpp`, `reversion_publique.cpp`) | datée de la réversion : **corrigé**, la hausse de juillet 2022 se perdait |
      | Valeur d'achat du point avant 2019 | suivait le salaire de l'année précédente : **corrigé**, elle suit celui de l'année |
      | Coefficients avant 1949 | barème manquant pour la réversion d'un assuré mort jeune : **corrigé**, coefficient 1 |
      | Dernier salaire du cumul (`cumul.cpp`) | rapport des prix, et non coefficients publiés : gardé, inscrit à EAD-015 |
      | Traitement moyen de 25 ans (`fp_traitement_reference`) | coefficients des salaires : correct ; approché quand la cessation tombe une année à hausse intermédiaire |
      | Barèmes de J3 et J4 | valeurs publiées, puis projections ; avant leur première valeur, rétroprojetés (EAD-015) |
      | Barèmes de J4 bis (`baremes_transitions.cpp`) | partent de 2027 : correct |
      | Audit et validation (`audit.cpp`, `module_rg.cpp`) | relisent les mêmes barèmes et la même date d'effet : correct |
      | Bancs et tests (`bench_support.cpp`, `engine_support.hpp`) | les bancs lisent les séries réelles ; les hypothèses synthétiques des tests, sans observation, gardent l'ancienne règle |
      | `scenarios/mico_releve.toml` | levier inchangé (+13,405 %), commentaire refait : 121 € par mois au niveau de 2026 |

    - **Preuves** : cas type 25 (salaire annuel moyen de 1975 à 2015, 23 771,76 €), Clerk et C++ ; treize défauts volontaires, tous détectés ; audit annuel sans écart et sorties identiques entre Catala et natif, à 10⁴ personnes ; cinq contrefactuels rejoués avec `checks.audit = "yearly"`, code 0, aucun écart hors champ (3 383 à 11 940 personnes, 26 paires de colonnes). `TauxPlein` : 16,65 s en médiane de cinq (garde-fou de 20 s ; 16,96 s à la tâche 0).
    - **Pour la suite** :
      - tâche 3 : minimum contributif et plafond d'avant 2013 rétroprojetés ; majoration exceptionnelle de septembre 2023 des pensions déjà servies absente ; revalorisation de 2020 selon la pension totale (D8) ;
      - tâche 4 : minimum garanti lu pour 2026 seulement, déduit de 2013 à 2025, rétroprojeté avant ;
      - tâche 5 : valeurs du point d'avant 2019 rétroprojetées ; la part de la tranche 2 dépend désormais du vrai plafond ;
      - tâche 14 : en 2020, pension moyenne du régime général de 747 € contre 970 € avant les barèmes historiques, allocataires de l'ASPA +49 %, réversions du régime général +35 % ;
      - les flux d'une année à hausse intermédiaire (2022) sont trop bas, le niveau du 1er janvier suivant est juste (EAD-015) : à garder en tête pour les cibles de 2021 à 2023.
- [x] **3. Régime général historique**
  - Champ : pensions prenant effet à compter du 1er avril 1983. Les plus anciennes reçoivent les règles de 1983 (registre) : parties à 60 ans ou plus, ces personnes ont au moins 96 ans en 2020.
  - Âge d'ouverture, durée requise et durée de proratisation, SAM de 10 à 25 années, décote et surcote, trimestres pour enfants, minimum contributif, revalorisation des salaires et des pensions.
  - Carrières longues depuis 2004 : les rédactions de 2012 à 2026 sont lues ([sources-J4bis.md](sources-J4bis.md), § 2), celles de 2004 à 2012 restent à lire. `params/duree_requise_avant_2023.csv` donne déjà la durée requise de la loi de 2014.
  - Catala (`rg_parametres.catala_fr`, `rg_liquidation.catala_fr`) et natif (`native_liquidation.cpp`) dans le même commit, différentiel exact, aussi à 20 000 tirages.
  - *Fin* : un cas type par période (avant 1993, 1993-2003, 2003-2010, 2010-2023) ; EAD-011 levé pour le régime général ; pensions prenant effet à compter du 1er septembre 2023 inchangées à carrière égale.
  - **Compte rendu** (29 décembre 2026) : une pension du régime général prenant effet depuis le 1er avril 1983 est calculée avec les règles de sa date d'effet, en Catala et en natif.
    - **Avant la tâche**, décision sur la réversion publique : ouverte après celle du régime général, elle compte dans les ressources dès le mois qui suit son effet ; ouverte le même jour, dès l'ouverture. Sorties identiques à 10⁵ personnes, golden compris.
    - **Règles** (textes et dates : [sources-J5.md](sources-J5.md), § 3) :

      | Règle | Périodes codées |
      | :- | :- |
      | Âge d'ouverture et du taux plein automatique | 60 et 65 ans jusqu'aux nés de juin 1951, puis montée jusqu'à 62 et 67 ans (nés en 1955) |
      | Durée requise | 150 trimestres avant 1994, 150 à 160 jusqu'en 2002, 160 jusqu'en 2008, puis par génération |
      | Proratisation | sur 150 trimestres jusqu'aux nés de 1943, 152 à 158 pour les nés de 1944 à 1947, puis la durée requise |
      | Salaire annuel moyen | 10 années avant 1994, 11 à 24 jusqu'aux nés de 1947, puis 25 |
      | Décote | 2,5 % par trimestre avant 2004, puis baisse par génération jusqu'à 1,25 % (nés depuis 1953) |
      | Surcote | aucune avant 2004 ; 0,75 % ; barème par rang et âge de 2007 à 2008 ; 1,25 % depuis 2009 |
      | Trimestres pour enfants | règles d'avant avril 2010, réservées aux mères |
      | Minimum contributif | montants publiés depuis avril 1983, majoration de 2004, seuil de 120 trimestres (avril 2009), plafond (2012) |
      | Pensions déjà servies | revalorisation de 2020 selon le total ; majoration exceptionnelle de septembre 2023 |
      | Carrières longues | rédactions de janvier 2004, juillet 2011 et novembre 2012 |

    - **Effet à 10⁵ personnes**, masses de 2020 à 2070, un commit par cause :

      | Cause | Régime général, 2020 | Régime général, cumul | Tous régimes, cumul |
      | :- | -: | -: | -: |
      | Âges, durée requise, proratisation | +12,0 % | +1,36 % | +0,66 % |
      | Années du salaire moyen | +6,2 % | +0,55 % | +0,25 % |
      | Décote | −0,3 % | −0,05 % | −0,02 % |
      | Surcote | −7,4 % | −0,66 % | −0,30 % |
      | Trimestres pour enfants | −0,0 % | −0,01 % | −0,00 % |
      | Minimum contributif | +0,2 % | +0,01 % | +0,01 % |
      | Revalorisation de 2020 | −0,2 % | −0,04 % | −0,02 % |
      | Majoration de 2023 | nul | +0,12 % | +0,05 % |
      | Carrières longues | nul | nul | nul |

      Ensemble, par régime :

      | Régime | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Régime général | +9,6 % | +6,2 % | +0,9 % | +1,29 % |
      | Agirc-Arrco | +1,9 % | +0,8 % | +0,1 % | +0,22 % |
      | SRE | −0,3 % | −0,2 % | −0,0 % | −0,04 % |
      | CNRACL | −0,2 % | −0,1 % | −0,0 % | −0,03 % |
      | RAFP | +0,0 % | +0,0 % | +0,0 % | +0,00 % |
      | Réversion du régime général | −9,4 % | −7,4 % | −1,2 % | −1,26 % |
      | Réversion Agirc-Arrco | +0,0 % | +0,0 % | +0,0 % | +0,01 % |
      | ASPA | −25,8 % | −9,3 % | −1,8 % | −3,50 % |
      | Total | +4,6 % | +2,9 % | +0,4 % | +0,63 % |

      Pension moyenne du régime général en 2020 : 813 € au lieu de 747 €. Les carrières longues restent sans effet tant que le générateur ne fait partir personne avant 62 ans avant 2020 (EAD-057).
    - **Pensions prises depuis septembre 2023** : inchangées pour les nés depuis 1958, soit 4 000 carrières tirées au sort dont l'empreinte est celle du code d'avant la tâche (`test_rg_depuis_2023.cpp`), et 1 464 pensions simulées de 2023 à 2025, toutes identiques. **Une exception, voulue par le droit** : les nés de 1955 à 1957 ont 166 trimestres requis au lieu de 167. Leurs pensions prises depuis septembre 2023 augmentent de 0,6 % (576 pensions comparées ; 1,4 % de la masse avec celles d'autre date d'effet).
    - **Preuves** : cas types à la main en Clerk et en C++ pour chaque période (1992 à 1994, 1999-2000, 2007-2008, 2011 et 2013) et pour chaque règle du minimum ; carrières longues d'avant novembre 2012 ; différentiel natif = Catala à 20 000 tirages, avec toutes les périodes couvertes, et 20 000 autres pour les carrières longues ; 36 défauts volontaires, tous détectés, dont quatre seulement après l'ajout d'un test ; rejeu de 10⁵ personnes sur 4 graines sans refus ; audit annuel de 2020 à 2070 sans écart et sorties identiques entre Catala et natif, à 10⁴ personnes ; cinq contrefactuels rejoués avec audit annuel, aucun écart hors champ (3 383 à 11 929 personnes, 26 paires de colonnes).
    - **Vérification complète** : `scripts/check-full.sh` vert en 71 min (dev 664 tests, tsan 582, release 666, Clerk 175). La CI a refusé ensuite un nom masqué dans un test, que seul clang 19 signale, puis un tirage au sort dont l'ordre dépendait du compilateur (deux tirages dans les arguments d'un même appel) : corrigés.
    - **Temps** : `TauxPlein`, 17,78 s en médiane de cinq (17,47 à 17,99), garde-fou de 20 s. Le code d'avant la tâche donne 16,97 et 17,18 s dans la même séance, contre 17,43 et 17,57 s : la tâche coûte environ 0,4 s, le reste vient de la machine.
    - **Écarts** : EAD-001 et EAD-011 réduits, EAD-010, 033 et 057 complétés, EAD-067 à EAD-074 ajoutés.
    - **À trancher** : majoration de durée après l'âge du taux plein (L. 351-6, EAD-073). Elle s'applique encore et manque au modèle : 0,5 % de la masse servie fin 2025. La coder changerait des pensions futures ; l'enjeu tient aux départs tardifs du générateur. Tranché après la tâche 6 : voir son compte rendu.
    - **Pour la suite** :
      - tâche 4 : revalorisation de 2020 des pensions publiques selon le total (EAD-069) ; carrières longues publiques des nés avant 1958 ; `kPremiereGenerationFp` borne ce que lit la fonction publique dans `carriere_longue.csv` ;
      - tâche 6 : départs passés dès 60 ans, et avant pour carrière longue ; les règles sont prêtes, le générateur ne s'en sert pas ; remesurer EAD-071, 072 et 073 ;
      - tâche 14 : la pension moyenne de 2020 se rapproche de l'ordre de grandeur d'avant les barèmes historiques (970 €), sans l'atteindre.
- [x] **4. Fonction publique historique**
  - Avant 2004 : 37,5 années, 2 % par année, pas de décote. Montée en charge des réformes de 2003, 2010 et 2014 ; ancien minimum garanti ; 15 ans de services actifs avant le passage à 17 ; carrières longues d'avant 2020 ; valeurs réelles du point RAFP depuis 2005.
  - *Fin* : un cas type par période, sédentaire et actif ; EAD-011 levé ; `native_liquidation_fp.cpp` et `native_rafp.cpp` à jour, différentiel exact.
  - **Compte rendu** (29 décembre 2026) : une pension de la fonction publique est calculée avec les règles de sa date d'effet, en Catala et en natif.
    - **Règles** (textes et dates : [sources-J5.md](sources-J5.md), § 4) :

      | Règle | Périodes codées |
      | :- | :- |
      | Âges | 60 ans, ou 55 ans pour les actifs, puis relèvement par génération depuis juillet 2011 |
      | Durée requise | 150 trimestres avant 2004, deux de plus par an jusqu'à 160 en 2008, puis par génération |
      | Décote | aucune avant 2006 ; de 0,125 % (2006) à 1,25 % (2015) par trimestre, âge d'annulation relevé chaque année jusqu'en 2020 |
      | Décompte des services | par semestres avant 2004, par trimestres ensuite |
      | Surcote | aucune avant 2004 ; 0,75 % jusqu'à mars 2009 ; 1,25 % ensuite, autres régimes compris ; vingt trimestres au plus jusqu'au 10 novembre 2010 |
      | Services exigés | quinze ans pour qui a quitté la fonction publique avant 2011, deux ans depuis (D4, EAD-076) ; services actifs : quinze ans, portés à dix-sept de 2011 à 2015 |
      | Minimum garanti | indice 216 avant 2004, montée en charge de 2004 à 2013, condition de durée ou d'âge depuis 2011 |
      | Carrières longues | 59 ans depuis 2005, 58 ans depuis juillet 2006, 56 ans depuis 2008 ; règles du régime général depuis juillet 2011 |
      | Pensions déjà servies | point d'indice jusqu'en 2003, 1,5 % en 2004, puis dates et taux du régime général ; 2020 selon la pension totale |
      | RAFP | valeurs publiées de chaque année depuis 2005 (déjà en place, désormais testées) |

    - **Effet à 10⁵ personnes**, masses de 2020 à 2070, un commit par cause :

      | Cause | SRE, 2020 | SRE, cumul | CNRACL, cumul | Tous régimes, cumul |
      | :- | -: | -: | -: | -: |
      | Âges, durée, décote | +14,2 % | +1,78 % | +1,85 % | +0,56 % |
      | Surcote | −4,1 % | −0,42 % | −0,47 % | −0,14 % |
      | Services exigés | −10,3 % | −0,94 % | −1,06 % | −0,20 % |
      | Minimum garanti | +3,4 % | +0,35 % | +0,34 % | +0,10 % |
      | Revalorisation par le point | −1,5 % | −0,18 % | −0,19 % | −0,06 % |
      | Revalorisation de 2020 | −0,2 % | −0,04 % | −0,04 % | −0,01 % |
      | Carrières longues | nul | nul | nul | nul |
      | Radiation avant 2011 (EAD-076) | −5,2 % | −3,08 % | −3,05 % | −0,28 % |

      Ensemble, par régime :

      | Régime | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | SRE | −5,4 % | −4,6 % | −4,6 % | −2,58 % |
      | CNRACL | −6,4 % | −5,1 % | −4,6 % | −2,66 % |
      | Régime général | +5,7 % | +3,7 % | +2,6 % | +1,73 % |
      | Agirc-Arrco | +0,9 % | −0,4 % | −0,2 % | −0,07 % |
      | RAFP | +1,1 % | −0,2 % | −0,2 % | −0,05 % |
      | Réversion du régime général | +10,5 % | +9,4 % | +4,5 % | +3,09 % |
      | Réversion Agirc-Arrco | −1,0 % | −1,2 % | −0,6 % | −0,39 % |
      | ASPA | −33,8 % | −1,1 % | +3,2 % | −1,56 % |
      | Total | +1,1 % | +0,2 % | −0,2 % | −0,04 % |

      En 2020, le SRE sert 4 483 pensions au lieu de 6 708, la CNRACL 6 530 au lieu de 10 018 : les agents qui ont quitté la fonction publique avant 2011 avec moins de quinze ans de services sont rétablis au régime général. La pension moyenne du SRE passe de 751 à 1 063 €, celle de la CNRACL de 755 à 1 085 €.
    - **Pensions futures** : inchangées, sauf si l'agent a quitté la fonction publique avant 2019 et part plus tard. Son traitement suit alors la revalorisation des pensions (L. 25 CPCMR : 1,003 en 2019) et non celle des salaires (1,015). Preuve : l'empreinte de `test_fp_inchangee.cpp`, calculée avec l'ancienne formule sur les autres agents et retrouvée avec la nouvelle.
    - **Preuves** : cas types à la main par période, sédentaires et actifs, en Clerk (`test_fp_historique.catala_fr`, six cas) et en C++ ; différentiel natif = Catala exact à 20 000 tirages ; 38 défauts volontaires, tous détectés, dont huit seulement après l'ajout d'un cas ; rejeu de 10⁵ personnes sur 4 graines sans refus ; audit annuel de 2020 à 2070 sans écart et sorties identiques entre Catala et natif, à 10⁴ personnes ; cinq contrefactuels rejoués avec audit annuel, aucun écart hors champ (3 383 à 11 931 personnes, 26 paires de colonnes).
    - **Corrigé en route** : l'audit complet signalait à tort le total de 2019 des agents publics sans réversion ; le barème simplifié des tests de carrière longue n'avait pas de minimum garanti avant 2010, et ces tirages publics n'étaient pas comparés.
    - **Vérification complète** : `scripts/check-full.sh` vert en 75 min (dev 685 tests, tsan 603, release 687, Clerk 181) ; CI verte sur `75bbfea`, gcc 14 et clang 19.
    - **Temps** : `TauxPlein`, 17,73 s en médiane de cinq (17,57 à 17,82), garde-fou de 20 s. Exécution entière, rejeu compris, dans la même séance : 22,66 et 22,90 s avant la tâche, 22,73 et 22,52 s après.
    - **Écarts** : EAD-011 levé ; EAD-001, 069 et 071 réduits, ainsi que 015, 050 et 051 pour le minimum garanti ; EAD-040, 041 et 042 complétés ; EAD-075 à EAD-078 ajoutés.
    - **Tranché** : radiation des cadres avant 2011 (EAD-076). La loi de 2010 réserve les deux ans de services aux agents « radiés des cadres » depuis le 1er janvier 2011 ; le modèle lisait la date d'effet de la pension. Décision de l'utilisateur (29 décembre 2026) : appliquer la lettre du texte. Un agent parti avant 2011 avec moins de quinze ans de services est rétabli au régime général, même s'il prend sa retraite plus tard. La date lue est la fin du dernier emploi public. Réserve : la population ne distingue pas une radiation d'une disponibilité, d'un détachement ou d'une interruption ; des agents en disponibilité sont donc rétablis à tort, et leur pension publique est sous-estimée. L'essai donnait −6,4 % au SRE en 2026, la règle codée −6,7 % : il partait de l'état d'avant le minimum garanti, et rangeait avant 2011 l'agent dont le dernier jour de services est le 31 décembre 2010 (cinq pensions en 2020).
      - **Où ce droit est lu** : un seul calcul (`carriere_effective.hpp`), pour les essais de départ, la liquidation, la clause de sauvegarde des carrières longues, la retraite progressive, les réversions (publique, régime général, Agirc-Arrco), les ressources de la réversion et l'audit. Le minimum garanti et les services actifs ne concernent que qui a une pension publique. La RAFP est inchangée : l'agent rétabli garde ses points.
      - **Pensions futures** : l'empreinte de `test_fp_inchangee.cpp` ne change pas, parce que le calcul d'une pension publique n'est pas touché, seulement le droit à en recevoir une. Ne changent que les agents partis avant 2011 avec deux à quinze ans de services, dont la pension prend effet depuis 2011 : pour les autres, la radiation et la date d'effet donnent le même seuil. Dans `tests/golden/run-reference`, cinq personnes, toutes dans ce cas.
      - **Preuves** : cas types à la main de part et d'autre du 1er janvier 2011 (Clerk et C++ : onze ans, quinze ans, un jour de moins, retour en 2009 ou en 2012 ; défunt retraité ou mort sans pension) ; droit comparé, sur les deux backends, à la règle écrite à part sur 20 000 tirages (le natif délègue cette règle à Catala) ; balayage naïf des 12 mois, avec 110 départs de tels agents ; six défauts volontaires détectés, un septième équivalent (la clause de sauvegarde ne lit que 2023, et qui a des services en 2023 est radié après 2010) ; 4 graines à 10⁵ personnes sans refus ; audit annuel sans écart et sorties identiques entre Catala et natif, à 10⁴ ; cinq contrefactuels, aucun écart hors champ (3 385 à 11 938 personnes, 26 paires de colonnes).
      - **Test statistique adapté** : « Monte Carlo : gain des nombres aléatoires communs » compare des variances sous une loi F. Il reste 0,7 réversion du SRE et 1,0 de la CNRACL par génération et par réplication, et deux rapports de la génération 1972 sortaient des bornes (6,13 et 7,19 pour 6). Sur trois jeux indépendants, les rapports extrêmes changent de génération ; ceux de la somme des générations vont de 0,82 à 2,78. Ces bornes portent donc sur la somme, comme pour les retenues du cumul.
      - **Vérification complète** : `scripts/check-full.sh` vert en 69 min sur `58d025d` (dev 689 tests, tsan 607, release 691, Clerk 181) ; CI verte sur le même commit, gcc 14 et clang 19.
      - **Temps** : `TauxPlein`, 17,58 s en médiane de cinq (17,44 à 17,96).
    - **Pour la suite** :
      - tâche 5 : les réversions Agirc-Arrco et l'ASPA dépendent maintenant de l'historique public ; mesurer à partir de cette base ;
      - tâche 6 : les règles des carrières longues publiques et du départ des actifs dès 55 ans sont prêtes, le générateur ne s'en sert pas (EAD-057) ;
      - tâche 7 : la part des pensions portées au minimum garanti (EAD-050) date de J4, à remesurer avec les nouveaux salaires.
- [x] **5. Complémentaires historiques**
  - Points Arrco et Agirc distincts avant 2019, taux et salaires de référence, conversion, coefficient de solidarité des pensions liquidées de 2019 à 2023.
  - Le modèle ignore le statut de cadre : règle d'imputation à choisir et à inscrire.
  - Les réversions ouvertes avant 2014 gardent leur traitement actuel (EAD-028).
  - *Fin* : cas types de carrières à cheval sur 2019 ; `native_agirc_arrco.cpp` à jour, différentiel exact ; EAD-001 réduit.
  - **Compte rendu** (30 décembre 2026) : les points d'avant 2019 sont ceux de l'Arrco et de l'Agirc, et une pension complémentaire suit les règles de sa date d'effet, en Catala et en natif.
    - **Règles** (textes et barèmes : [sources-J5.md](sources-J5.md), § 5) :

      | Règle | Ce qui est codé |
      | :- | :- |
      | Points Arrco | jusqu'au plafond, pour tous ; taux moyen des entreprises (COR), de 5,416 % à 6,61 %, et salaire de référence de chaque année |
      | Points Agirc | au-delà du plafond, jusqu'à quatre plafonds, huit depuis 1991 ; taux moyen de 13,53 % à 16,44 % |
      | Statut de cadre | cadre l'année où le salaire dépasse le plafond (D7, EAD-080) |
      | Conversion | au 1er janvier 2019, 1 point Agirc = 0,347791548 point |
      | Pension prise avant 2019 | valeur de service de chaque régime, table d'anticipation inchangée, majorations sous le plafond de chaque régime depuis 2012 |
      | Majoration pour enfants | taux de la période d'acquisition : Arrco 10, 5 puis 10 % ; Agirc 8 à 24 % avant 2012, puis 10 % |
      | Pensions déjà servies | valeurs publiées du point, de 1961 à 2026 |
      | Coefficient de solidarité | 0,90, 0,95 ou rien selon la CSG ; trois ans au plus, jusqu'à 67 ans et jusqu'au 31 mars 2024 ; effets de janvier 2019 à novembre 2023 |
      | Majorants | 1,10, 1,20 ou 1,30 pendant un an, après deux, trois ou quatre ans de report |

    - **Effet à 10⁵ personnes**, un commit par cause, sur la masse Agirc-Arrco de droit propre :

      | Cause | 2020 | 2026 | 2040 | Cumul 2020-2070 | Tous régimes, cumul |
      | :- | -: | -: | -: | -: | -: |
      | Valeur du point de 1961 à 2018 | 0 | 0 | 0 | 0 | 0 |
      | Points de l'Arrco et de l'Agirc, aux taux obligatoires | −27,96 % | −19,20 % | −6,99 % | −6,23 % | −1,36 % |
      | Majorations par période | −0,10 % | −0,14 % | −0,15 % | −0,11 % | −0,03 % |
      | Solidarité et majorants | −0,17 % | 0 | 0 | −0,01 % | 0 |
      | Taux moyens au lieu des taux obligatoires | +38,72 % | +27,19 % | +11,78 % | +9,57 % | +1,96 % |

      Ensemble, par régime (SRE, CNRACL et RAFP : moins de 0,01 %) :

      | Régime | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Agirc-Arrco | −0,3 % | +2,6 % | +3,8 % | +2,61 % |
      | Réversion Agirc-Arrco | −2,8 % | +0,2 % | +3,3 % | +2,26 % |
      | Régime général | 0 | 0 | 0 | −0,01 % |
      | Réversion du régime général | −1,5 % | −2,3 % | −2,3 % | −1,49 % |
      | ASPA | −3,5 % | −2,5 % | −1,9 % | −1,59 % |
      | Total | −0,2 % | +0,6 % | +0,8 % | +0,54 % |

      L'ancien calcul donnait à toutes les années les taux de 2019 (6,20 et 17 %) et un salaire de référence projeté en arrière. Les taux moyens d'avant 2019 en sont proches, et la masse de 2020 change peu : 12,20 M€ par mois, soit 58 % de celle du régime général. La réversion du régime général et l'ASPA baissent parce que les ressources montent.
    - **Sensibilité au statut de cadre** (demandée avec D7), à 10⁵ personnes : si personne n'est cadre, avec le taux moyen de la tranche 2 de l'Arrco, la masse de droit propre baisse de 9,8 % en 2020, 8,6 % en 2026, 5,2 % en 2040 et 3,7 % en cumul ; les réversions, de 9,9, 9,9, 6,9 et 4,4 %. Par décennie de naissance, droits propres puis réversions : 1920, −10,8 et −10,3 % ; 1930, −10,8 et −11,2 % ; 1940, −10,1 et −10,2 % ; 1950, −7,9 et −9,0 % ; 1960, −5,0 et −7,0 % ; 1970, −1,8 et −2,8 % ; moins de 1 % ensuite. La garantie minimale de points ajouterait 0,8 % au cumul au-dessus du plafond, de l'ordre de 3,4 % si elle s'étendait dès 80 % du plafond.
    - **Points et pensions acquis depuis 2019** : inchangés. Preuve : l'empreinte de `test_aa_depuis_2019.cpp`, calculée avec l'ancien code et retrouvée avec le nouveau. Trois exceptions, toutes dues au nouveau droit : le coefficient temporaire ; les pensions de base et réversions qui lisent la complémentaire (plafond du minimum contributif, ressources) ; les points d'avant 2019 d'une pension prise ensuite.
    - **Preuves** : cas types à la main en Clerk (`test_aa_avant_2019`, `test_aa_liquidation`, `test_aa_coefficients_temporaires`) et en C++ ; taux et tranches vérifiés pour chacune des 62 années ; différentiel natif = Catala exact à 20 000 tirages ; 47 défauts volontaires, tous détectés, dont huit seulement après l'ajout d'un cas ; rejeu de 10⁵ personnes sur 4 graines sans refus ; audit annuel de 2020 à 2070 sans écart et sorties identiques entre Catala et natif, à 10⁴ personnes ; cinq contrefactuels rejoués avec audit annuel, aucun écart hors champ (3 385 à 11 937 personnes, 26 paires de colonnes).
    - **Corrigé en route** : la liquidation d'essai à une date antérieure comptait l'emploi repris après le départ (une personne sur 4 650) ; trois mutateurs de la date d'effet cassaient deux invariants au lieu d'un ; le test de la réforme de la valeur du point supposait autant de pensions avec et sans elle, alors qu'une complémentaire plus basse peut ouvrir une réversion du régime général.
    - **Vérification complète** : `scripts/check-full.sh` vert en 71 min (dev 706 tests, tsan 623, release 708, Clerk 193) ; CI verte sur `5e535d4`, gcc 14 et clang 19.
    - **Temps** : `TauxPlein`, 1 thread, 17,84 s en médiane de trois (17,67 à 17,88), garde-fou de 20 s ; 17,68 s (17,54 à 17,90) pour le code d'avant la tâche, dans la même séance.
    - **Écarts** : EAD-001 réduit ; EAD-015, 031 et 032 revus ; EAD-079 (solidarité, revenu fiscal estimé) et EAD-080 (cadres, taux, garantie minimale) ajoutés.
    - **Décisions de l'utilisateur** (30 décembre 2026) :
      - **taux de cotisation d'avant 2019** : taux moyens du COR, jusqu'en 2018, à la place des taux obligatoires codés d'abord (D14). Chacun reçoit la moyenne, alors que le droit dépendait de son entreprise ; après 2019, un taux d'entreprise supérieur à 6,20 % reste ignoré (EAD-031, EAD-080) ;
      - **majoration pour enfants des points Arrco d'avant 1999** : 10 % pour tous, inchangé (D15). Sans aucune majoration : −1,1 % en 2020, −0,29 % en cumul ; de 10 à 30 % pour tous : +0,4 et +0,10 % ;
      - **statut de cadre** : règle gardée malgré l'écart mesuré (D7).
    - **Pour la suite** :
      - tâche 6 : les départs passés dépendent maintenant aussi des valeurs d'avant 2019 ; le coefficient de solidarité ne concerne que des départs au taux plein de 2019 à 2023, à remesurer ;
      - tâche 7 : la part des salaires au-dessus du plafond commande les points Agirc ; remesurer la sensibilité au statut de cadre avec les nouvelles carrières ;
      - tâche 14 : comparer la masse Agirc-Arrco de 2020 à celle du régime général avant de juger le calage des pensions.
- [x] **6. Départs passés et rejeu**
  - Le générateur tire les départs passés par génération, sexe et catégorie. L'âge plancher est demandé à la législation (`legislation/ouverture.hpp`), pas recopié. Départs pour carrière longue compris (EAD-057).
  - Emploi de retraité déjà en cours à T0 (EAD-058) : épisodes privés après `DateDepart`, que les invariants acceptent déjà.
  - `ValidationBounds` et les invariants d'âge au départ suivent.
  - *Fin* : aucun refus du rejeu à 10⁵ personnes sur 4 graines ; audit par recalcul sans écart ; golden régénéré, écart décomposé (séries, règles, dates) ; plus de pic de départs en 2020, ou pic expliqué ; temps de rejeu mesuré.
  - **Clôture intermédiaire J5-A** : registre relu, temps `release` relevé, CI verte.
    - **Close le 30 décembre 2026** : registre relu, `TauxPlein` à 17,5 s, CI verte (6 sur 6) sur `d71fa51`. La CI lance les mêmes étapes que `scripts/check-full.sh`, avec GCC et Clang : elle vaut relance complète après la correction du test Monte Carlo (714 tests sur 714 en release).
  - **Compte rendu** (30 décembre 2026) : les départs d'avant 2020 suivent la loi de leur époque et les taux de retraités du COR ; le pic de 2020 a disparu.
    - **Écart au texte de la tâche** : c'est le rejeu qui tire les départs, pas le générateur. Celui-ci ne connaît pas les droits : il aurait fallu y recopier les âges, ou accepter des refus à la liquidation. Le rejeu a les droits de chaque année et demande l'ouverture à la législation. La sortie du générateur a un type à part, `PopulationSansDeparts`.
    - **Départs tirés par sexe** : la génération et la catégorie n'ont pas de risque propre ; elles agissent par la loi (âges, durées, carrières longues, services actifs). Un risque par génération se serait réglé sur l'effet que les règles historiques doivent produire.
    - **Aléa** : mêmes flux Philox que la simulation, à des années antérieures. Naissances, décès, foyers, diplômes et carrières d'avant le départ sont inchangés, comme la date de départ des 109 019 personnes en activité à T0 dans les deux versions. Le golden ne change que par les dates : ni série, ni règle.
    - **Réglage** : taux de retraités de 60 à 69 ans, de 2000 à 2019 (COR), dans un fichier à part, hors du protocole (D16) : le moment `taux_retraites` commence en 2021. Écart quadratique de 8,9 points pour les hommes et 7,5 pour les femmes, contre 48,7 et 42,7. **Restent arbitraires** : la forme de la loi, les multiplicateurs après 65 et 67 ans, le départ certain à 70 ans, 2009 comme début des emplois de retraités, et les risques de ces emplois.
    - **Effet à 10⁵ personnes**, `TauxPlein` :

      | | Fin 2020 | Fin 2026 | Fin 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Régime général | −15,9 % | −10,0 % | −1,3 % | −2,2 % |
      | Agirc-Arrco | −13,2 % | −6,4 % | −0,5 % | −1,7 % |
      | SRE | −17,9 % | −11,3 % | −1,7 % | −2,4 % |
      | CNRACL | −19,0 % | −12,3 % | −1,9 % | −2,5 % |
      | RAFP | −54,1 % | −19,2 % | −1,8 % | −1,1 % |
      | Réversion du régime général | +39,7 % | +31,2 % | +5,2 % | +5,4 % |
      | ASPA | +101,9 % | +26,4 % | −0,3 % | +7,2 % |
      | Tous régimes | | | | −1,97 % |

      Des départs plus précoces, au taux plein seulement, donnent −1,06 % en cumul ; les départs avec décote, −0,92 % de plus ; les emplois de retraités, 0,00 %. Pension moyenne du régime général fin 2020 : 735 € au lieu de 848 €.
    - **Départs autour de 2020** : 878 en 2019, 585 en 2020 (1 706 avant), 614 en 2021, 777 en 2022. Le creux vient de `TauxPlein`, qui ne fait partir personne avec une décote. Avec `HasardCale` : 611, 734, 829 et 836 de 2020 à 2023.
    - **Emploi de retraité** : 871 cumulants fin 2020 au lieu de 280 ; 3,4 % des retraités de 55 ans ou plus, puis 3,3 à 3,7 % jusqu'en 2025.
    - **Preuves** : rejeu de 10⁵ personnes sur 4 graines sans refus, avec Catala, audit complet sans écart ; audit annuel de 2020 à 2070 sans écart et 11 tables sur 11 identiques entre Catala et natif, à 10⁴ personnes, pour `TauxPlein` et `HasardCale` ; cinq contrefactuels rejoués avec audit annuel, code 0, aucun écart parmi les personnes ni concernées ni liées (3 369 à 11 973 personnes, 26 paires de colonnes).
    - **Corrigé en route** : un ancien agent public passé au privé pouvait partir pour carrière longue au régime général avant que la fonction publique ne l'admette (5 refus de 2004 à 2008). Le droit est maintenant demandé aux deux régimes.
    - **Vérification complète** : `scripts/check-full.sh`, 93 min, vert en dev (711 tests) et tsan (625) ; en release, 713 tests sur 714. L'échec, « Monte Carlo : gain des nombres aléatoires communs », a été corrigé, puis ce test relancé seul ; Clerk, que le script n'avait pas atteint, lancé à part (193 cas, interpréteur et C). Le script entier n'a pas été relancé. Cause : les générations 1950 à 1954 n'ont presque plus de capital RAFP après 2020, et un rapport de variances valait 6,02 pour une borne de 6. Mesuré sur trois jeux de réplications (6,02, 1,85, 0,83) : pour ces cinq générations, la borne porte désormais sur la somme des générations.
    - **Temps** (natif, 1 thread, 10⁵ personnes, même séance) :

      | | Avant | Après |
      | :- | -: | -: |
      | `TauxPlein`, simulation, médiane de six (garde-fou : 20 s) | 17,61 s | 17,51 s |
      | `HasardCale`, simulation, médiane de trois | 22,30 s | 20,79 s |
      | Rejeu, natif | 4,51 s | 6,40 s |
      | Rejeu, Catala | 19,8 s | 52,4 s |

    - **Coût pour l'ABC** : à 10⁴ personnes, le rejeu passe de 0,37 à 0,51 s, et un tirage (rejeu, puis 2020 à 2023) de 0,49 à 0,63 s. Pour 1 000 tirages, 10 min 30 s au lieu de 8 min 10 s, à 1 thread. Ces départs ne dépendent pas des paramètres calés : si des tirages partageaient une graine, un seul rejeu suffirait. Avec Catala, le rejeu prend 5,1 s au lieu de 1,8 s : la calibration doit rester en natif.
    - **Écarts** : EAD-057 réécrit, EAD-058 et 061 revus ; EAD-071 : 12 départs ouverts trop tôt, 0,04 % de la masse du régime général en 2020 ; EAD-072 : 0,003 % ; EAD-079 : −0,19 % de la masse Agirc-Arrco fin 2020, −0,41 % au plus, −0,02 % en cumul.
    - **Tranché par l'utilisateur** (30 décembre 2026) :
      - **majoration de durée après l'âge du taux plein (EAD-073)** : plus aucun effet avec `TauxPlein` ; avec `HasardCale`, au plus +0,08 % de la masse du régime général fin 2040 et +0,10 % en cumul. Elle n'est pas codée maintenant : l'enjeu sera remesuré à la fin de la tâche 7, et la règle codée avant la tâche 14 s'il dépasse 0,1 % ;
      - **départs avec décote avant 2020 (EAD-057)** : gardés, parce que le COR les réclame. Sans eux, l'écart des hommes passe de 8,9 à 18,9 points, celui des femmes de 7,5 à 8,6. Ils pèsent −0,92 % sur la masse de tous les régimes en cumul, −5 % sur celle des droits propres fin 2020, et multiplient par 2,8 la masse de l'ASPA fin 2020 (1 596 allocataires, contre 739 avant la tâche).
    - **Pour la suite** :
      - tâche 7 : refaire le réglage de `departure.passes` avec les nouvelles carrières, qui différeront entre femmes et hommes ; tant qu'elles sont identiques, les risques portent tout l'écart entre les sexes. Trop peu de départs avant 60 ans : ni militaires, ni régimes spéciaux, ni invalidité ;
      - tâche 9 : le rejeu se scinde après les départs passés, avant l'ASPA et les départs de T0 ;
      - tâche 11 : `ValeurOption` ne s'applique qu'à partir de 2020 ; le passé garde ses risques ;
      - tâche 12 : l'ASPA de 2020 dépend beaucoup des départs passés, à regarder avant de fixer le non-recours ;
      - tâche 14 : le passé est commun à tous les modules de départ. Fin 2020, la masse Agirc-Arrco vaut 0,59 fois celle du régime général.

## Lot B : la population

- [x] **7. Carrières et salaires réalistes**
  - **Une seule loi** : le générateur produit le passé avec les risques de `LabourParams` ; `SyntheticParams::Careers` disparaît.
  - **Salaire** : effet individuel permanent (nouvelle colonne de `Persons`), composante persistante d'un emploi à l'autre, profil par âge. Le profil est appliqué par `bilan` (`src/engine/bilan.cpp`), sans épisode de plus ; EAD-042 est à revoir.
  - **Emploi public** : mobilité faible avec le privé, parts des versants et des catégories actives calées, primes dispersées (EAD-036, EAD-037, EAD-046).
  - Diplôme par génération et sexe ; quelques personnes sans carrière.
  - **Âge de début d'activité** : aujourd'hui, 44 % avant 20 ans et aucun avant 16. Il commande les carrières longues (`persons::DebutActivite`).
  - *Fin* : pas de rupture des taux d'emploi à T0 ; part des pensions publiques au minimum garanti et part des rentes RAFP comparées aux valeurs publiées ; de même pour la part des départs pour carrière longue (DREES : 25 % des retraités nés en 1957 ; modèle : 21,5 % des départs de 2024 avec `TauxPlein` à la fin de J4 bis, 17,6 % à la fin de la tâche 6).
  - **Compte rendu** (30 décembre 2026) : les pensions de 2020 rejoignent les valeurs publiées, et l'écart entre femmes et hommes vient enfin des carrières. Les pensions de l'État restent trop basses, et l'ASPA est très surestimée.
    - **Une seule loi** (EAD-081) : le générateur tire le passé avec `LabourParams`, événement par événement. L'accès à l'emploi est réglé au chargement sur les taux d'emploi de l'Insee de 1975 à 2019 (`params/taux_emploi.csv`), retrouvés à 0,8 point près en moyenne de 1985 à 2019, 3,1 points au plus. `SyntheticParams::Careers` a disparu. Un diplôme par génération et par sexe ; des études qui finissent dès 14 ans pour les générations d'avant 1953 ; 14 % d'arrivées tardives, d'où 0,1 à 2 % de gens sans aucune cotisation.
    - **Salaires** (EAD-082) : écart permanent (`persons::EffetSalaire`), écart d'emploi corrélé au précédent, profil par âge dans `bilan` sans épisode de plus, loi à part pour les fonctionnaires. **Correction de structure**, non prévue au plan : sans elle, la hausse des diplômes comptait deux fois, une fois dans le modèle et une fois dans le SMPT.
    - **Emploi public** (EAD-016, 036, 037, 046, 050) : calé sur les seuls fonctionnaires ; versant selon le diplôme et la génération ; primes selon le versant, le diplôme et le rang de salaire. Les contractuels passent au privé.
    - **Départs passés** (EAD-057) : risque avec décote de 2,3 % par mois pour les deux sexes, au lieu de 5 et 0,75 %. Écart au COR : 4,0 points pour les hommes (8,9 avant), 8,7 pour les femmes (7,5 avant).
    - **Comparaison aux valeurs publiées**, 10⁵ personnes, `TauxPlein`, natif :

      | | Publié | Avant | Après |
      | :- | -: | -: | -: |
      | Pension moyenne des retraités de 2020, femmes | 1 177 € | 1 577 € | 1 146 € |
      | Pension moyenne des retraités de 2020, hommes | 1 957 € | 1 419 € | 1 866 € |
      | Nouveaux retraités 2021-2023, femmes | 1 313 € | 1 683 € | 1 617 € |
      | Nouveaux retraités 2021-2023, hommes | 1 848 € | 1 607 € | 2 164 € |
      | Nouvelles pensions du SRE, femmes et hommes | 2 171 et 2 446 € | 1 044 et 935 € | 1 743 et 1 740 € |
      | Nouvelles pensions de la CNRACL, femmes et hommes | 1 330 et 1 429 € | 920 et 923 € | 1 446 et 1 593 € |
      | Minimum garanti, SRE et CNRACL | 4 et 25 % | 55 et 58 % | 20 et 21 % |
      | Rentes parmi les prestations RAFP de 2025 | 67 % | 34 % | 87 % |
      | Départs pour carrière longue en 2024 | 25 % (nés en 1957) | 17,6 % | 23,8 % |
      | Trimestres cotisés à 50 ans, nés en 1958, hommes et femmes | 98 et 79 | – | 108 et 88 |
      | Débuts d'activité avant 20 ans, nés de 1953 à 1965 | – | 43 % | 55 % |

      Les lignes du SRE et de la CNRACL ne valident rien : la mobilité de l'emploi public a été ajustée à la main sur ces moments, et elles portent sur 58 à 101 personnes chacune.

    - **Effet sur les masses**, avant et après la tâche :

      | | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Régime général | +9,2 % | +13,4 % | +17,9 % | +26,4 % |
      | Agirc-Arrco | +28,9 % | +27,3 % | +25,2 % | +34,4 % |
      | SRE | -24,2 % | -35,5 % | -50,7 % | -44,8 % |
      | CNRACL | -65,7 % | -60,8 % | -58,4 % | -59,6 % |
      | RAFP | -51,1 % | -43,1 % | -41,8 % | -47,1 % |
      | Réversions | +7,1 % | +7,5 % | +1,6 % | +3,7 % |
      | ASPA | +473 % | +321 % | +218 % | +207 % |
      | Droits propres, tous régimes | -0,1 % | +0,1 % | -1,6 % | +3,7 % |

    - **Échecs** : pensions du SRE trop basses de 20 à 29 %, avec trop de minimum garanti ; nouveaux retraités trop bien pensionnés de 17 à 23 % ; durées cotisées trop longues d'environ 10 % ; durées validées des femmes trop courtes (pas d'AVPF) ; un cinquième des 65 ans et plus à l'ASPA (EAD-035).
    - **Mesures refaites** : EAD-073, 0 avec `TauxPlein` et au plus 0,098 % en cumul avec `HasardCale` : **le seuil de 0,1 % n'est pas franchi**, de justesse ; la règle n'est pas codée. EAD-080, personne n'est cadre : -28,3 % de la masse Agirc-Arrco en 2020 et -11,9 % en cumul, contre -9,8 et -3,7 %.
    - **Preuves** : pas de rupture des taux d'emploi à T0 (générateur de 2010 prolongé dix ans contre générateur de 2020) ; rejeu de 10⁵ personnes sur 4 graines sans refus ; audit annuel de 2020 à 2070 sans écart ; Catala et natif identiques sur 11 tables, avec les deux modules de départ ; cinq contrefactuels sans écart hors champ ; quinze défauts volontaires (accès à l'emploi, arrivées tardives, profil, structure, versant, génération, primes, persistance, enfants, droits projetés, cumul, audit…), tous détectés. Quatre échappaient d'abord aux tests rapides : trois tests ajoutés.
    - **Temps**, 1 thread, 10⁵ personnes : `TauxPlein` 14,74 s en médiane de cinq (14,72 à 14,91), garde-fou de 20 s, 17,5 s avant ; `HasardCale` 17,6 s (une mesure) ; rejeu 5,7 s en natif, 51 s avec Catala ; `TauxPlein` avec Catala, 93 s.
    - **Vérification complète** : dev 728 sur 728, tsan 640, release 731, `clerk test` vert ; mêmes étapes que `scripts/check-full.sh`, en deux fois : tsan a d'abord refusé deux nouveaux tests, qui appellent OpenMP sans l'étiquette `[omp]`. Fichiers Parquet identiques avec 1 et 4 threads.
    - **Tests lents adaptés**, après recherche de la cause :
      - `test_paired.cpp` : deux cas nouveaux et justes. Une veuve qui n'a jamais travaillé voit sa réversion révisable jusqu'à l'âge légal, que la réforme recule ; une réversion et une réduction de cumul changent la même année.
      - `test_apres_depart.cpp` : il fallait plus de 5 pensions du régime général postérieures à la reprise d'emploi ; il n'y en a plus que 5 avec `TauxPlein`, faute de fonctionnaires. **Borne abaissée** à plus de 2 pour ce module seul.
      - `test_paired.cpp`, Monte Carlo : les rentes RAFP des générations 1950 à 1954, devenues trop rares, passent par la borne sur la somme des générations, comme déjà leurs capitaux.
      - Sous sanitizers, où la population est dix fois plus petite, quatre fichiers de tests n'exigent plus certaines situations rares. En taille réelle, ils les exigent toujours.
      - Effectifs ou risques relevés, bornes inchangées : `test_paired.cpp` (réforme du traitement de référence), `test_hasard_cale.cpp`, `test_progressive.cpp`, `test_progressive_filtres.cpp`. `test_simulate_full.cpp` prend les paramètres de référence et relève les situations d'ASPA en 2030 aussi.
    - **Tranché par l'utilisateur** (30 décembre 2026) : statut de cadre avant 2019 (EAD-080), dont l'enjeu a triplé. La règle est gardée pour l'instant (cadre si le salaire dépasse le plafond). La variante qui exige aussi un diplôme du supérieur est à mesurer avant la tâche 14.
    - **Pour la suite** : tâches 8 et 9 : 77 % des 65 ans et plus vivent seuls, ce qui gonfle l'ASPA ; refaire la correction de structure des salaires après le calage. Tâche 10 : les arrivées tardives comptent déjà les immigrés d'avant 2020. Tâche 12 : non-recours à l'ASPA. Tâche 14 : le moment `taux_retraites` dépend en partie du réglage des départs passés ([sources-J5.md](sources-J5.md), § 7).
- [x] **8. Démographie Insee**
  - Quotients de mortalité par âge à la place de la loi de Gompertz, mortalité différentielle par diplôme, fécondité, unions.
  - Cibles annuelles 2020-2070 par `alignment.source = "file"`, déjà pris en charge.
  - *Fin* : θ médian proche de 1 ; aucune cellule plafonnée hors des âges extrêmes ; espérance de vie comparée à l'Insee.
  - **Compte rendu** (31 décembre 2026) : l'espérance de vie, trop courte de cinq ans, rejoint l'Insee à 0,2 an près. Les retraités vivent plus longtemps et plus souvent en couple : les masses de pensions montent de moitié en cumul, et l'ASPA baisse des deux tiers en 2020. Elle reste presque deux fois trop fréquente.
    - **Mortalité** (EAD-083) : quotients de l'Insee par sexe et âge atteint, de 1962 à 2070, à la place de la loi de Gompertz, qui ne sert plus qu'aux essais. Ils valent aussi pour le passé : veuvages et décès d'enfants avant 2020. Lissage à partir de 96 ans. Les manques relevés dans `demographie_insee.csv` ne gênent plus : les taux viennent du classeur source. Écart entre trois classes de diplôme (Insee, 2020-2022), sans effet sur la moyenne d'un sexe et d'un âge.
    - **Fécondité** (EAD-085) : taux de l'Insee par âge. Multiplicateurs de la vie en couple gardés ; effet du rang ajouté, réglé à la main sur l'enquête Famille et logements de 2011.
    - **Unions** (EAD-084, EAD-086) : le générateur part de la situation conjugale observée au 1er janvier 2020, puis tire un passé compatible. Les parts de mariés et de veufs de 2020 sont donc des données d'entrée. Ensuite, risques de rupture et de mariage par ancienneté, réglés à la main sur les flux publiés.
    - **Enfants adultes** : un enfant majeur à T0 sort du modèle à ses 18 ans (EAD-085). Un foyer d'origine compte 2,3 vivants au lieu de 3,4 : 4 300 foyers pour 10⁴ personnes, 43 000 pour 10⁵.
    - **Alignement** : `params/cibles/alignement_insee.csv`, produit par `scripts/series-demographie.py`, est **actif dans `scenarios/base.toml`**. Les risques de base donnent déjà l'Insee en moyenne ; l'alignement retire le bruit des petits effectifs, et une réforme ne change ni cibles ni exposés. Arrondi des cibles réparti entre bandes et années, au lieu de l'arrondi au plus proche qui annulait les petites bandes ; aucune cellule ne dépend de la cible d'une autre.
    - **Alignement mesuré**, 10⁵ personnes, 2020-2070, graines 20201, 7 et 99 : aucune cellule plafonnée ; θ médian de 1,00 à 1,02 pour les décès et de 1,05 à 1,06 pour les naissances.
    - **Comparaison à l'Insee**, graine 20201 :

      | | Insee | Avant | Après |
      | :- | -: | -: | -: |
      | Espérance de vie à la naissance en 2020, hommes et femmes | 79,1 et 85,1 | 74,1 et 79,5 | 79,2 et 85,2 |
      | Espérance de vie à 60 ans en 2020 | 22,8 et 27,3 | 18,0 et 22,3 | 22,8 et 27,3 |
      | Espérance de vie à la naissance en 2069 | 86,7 et 89,5 | 79,4 et 84,6 | 86,6 et 89,4 |
      | Espérance de vie à 60 ans en 2069 | 28,8 et 30,9 | 22,0 et 26,4 | 28,7 et 30,7 |
      | Mariés ou pacsés en 2023, hommes de 65-69, 75-79 et 85-89 ans | 69, 74 et 66 % | – | 68, 72 et 62 % |
      | Mariées ou pacsées en 2023, femmes, mêmes âges | 59, 50 et 25 % | – | 58, 48 et 23 % |
      | Veufs en 2023, mêmes âges | 4, 9 et 23 % | – | 4, 9 et 25 % |
      | Veuves en 2023, mêmes âges | 13, 30 et 63 % | – | 13, 31 et 62 % |
      | Ruptures par an, 2020-2029, mariés ou pacsés et union libre (milliers) | 160 et 265 | 55 et 233 | 157 et 288 |
      | 65 ans et plus sans union en 2020 | – | 75 % | 40 % |

      Espérances de vie, parts de 2020 et ruptures comparent le modèle à ses propres données d'entrée ou de réglage : elles vérifient le code, elles ne valident rien. Seules les parts de 2023 n'ont pas servi.

    - **Population par âge** : en 2020, 4 % d'enfants de moins de dix ans en trop, le reste à 2 % près. Ensuite il manque du monde, faute d'immigration (tâche 10) : −3 % en 2030, −8 % en 2050, −14 % en 2070. Les 30-39 ans manquent les premiers (−10 % en 2030) ; les 70 ans et plus restent à 2 % près jusqu'en 2030.
    - **Effet sur les masses**, avant et après la tâche, graine 20201. La population de départ compte aussi 6,5 % de personnes de plus (100 988 au lieu de 94 783), à retrancher en gros de chaque ligne pour un effet par habitant :

      | | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Régime général | -6,3 % | +33,1 % | +55,1 % | +49,6 % |
      | Agirc-Arrco | -11,8 % | +29,3 % | +54,5 % | +49,5 % |
      | SRE | -9,2 % | +34,2 % | +56,3 % | +43,9 % |
      | CNRACL | +0,7 % | +31,4 % | +43,7 % | +45,3 % |
      | Droits propres, tous régimes | -8,1 % | +31,7 % | +54,0 % | +48,9 % |
      | Réversions, tous régimes | +151,6 % | +105,2 % | +145,3 % | +87,0 % |
      | ASPA | -71,6 % | -50,3 % | -25,5 % | -28,4 % |

      Avec la graine 7, +49,6 % en cumul tous régimes, contre +50,4 %.

    - **ASPA** : 7,7 % des 65 ans et plus en 2020 au lieu de 19,7 %, contre 4 à 5 % en réalité ; 6,6 % en 2030, 2,7 % en 2060. Première cause restante : aucun non-recours (tâche 12).
    - **Réglages de la tâche 7 revus** : correction de structure des salaires refaite, de 1,18 en 1970 à 0,955 depuis 2040 (1,22 à 0,95 avant), chaque sexe et chaque âge pesant comme dans la population de l'Insee (EAD-082) ; taux d'emploi inchangés, mêmes écarts de 0,5 à 3 points ; départs d'avant 2020 non refaits, plus proches du COR qu'avant (5,5 points d'écart au lieu de 6,7).
    - **Échecs** : les hommes ont trop peu d'enfants (1,6 contre 1,8 à 1,95), donc trop peu de majorations de 10 % ; trop de jeunes hommes mariés de 2 points ; un survivant pacsé reçoit une réversion à tort, moins de 0,8 % des masses en cumul (EAD-086) ; nouveaux retraités encore trop bien pensionnés (femmes 1 654 € pour 1 313 € publiés, hommes 2 085 € pour 1 848 €) ; pensions du SRE toujours trop basses.
    - **Preuves** : audit annuel de 2020 à 2070 sans écart ; Catala et natif identiques sur 11 tables avec les deux modules de départ ; cinq contrefactuels sans écart hors champ (14 107 personnes) ; fichiers Parquet identiques avec 1 et 4 threads ; onze défauts volontaires, tous détectés.
    - **Temps**, 1 thread, 10⁵ personnes : `TauxPlein` **19,9 s** en médiane de cinq (19,6 à 20,2), 14,7 s avant : **le garde-fou de 20 s est tenu sans marge**. `HasardCale` 21,6 s ; rejeu 6,5 s. Le surcroît vient des réversions du régime général, calculées en Catala pour deux fois plus de survivants (3,5 s), et des lignes d'anciens conjoints et d'enfants partis (154 000 personnes en table).
    - **Référence** : `tests/golden/` régénérée, à 90 foyers au lieu de 60, pour garder les mêmes situations avec des foyers plus petits.
    - **Tests adaptés** :
      - effectifs de foyers relevés de moitié environ, bornes inchangées ;
      - `test_alignment.cpp` : une bande qui attend moins d'un décès peut maintenant recevoir une cible de 1, hors d'atteinte. Le test admettait déjà la cible nulle hors d'atteinte ; il admet les deux ;
      - `test_carriere.cpp` : salaire moyen pondéré par la pyramide de l'Insee, tolérance de 3 % inchangée ; femmes de 55 à 59 ans de 1970 écartées, faute de survivantes ;
      - `test_ressources_reversion.cpp` : ruptures de couples annulées, le test ne tenait que par le tirage ;
      - `test_cumul_simulation.cpp` : la nouvelle pension d'une veuve qui a repris un emploi change sa réversion révisable ; le test écartait déjà l'ASPA pour cette raison, il écarte aussi cette réversion ;
      - `test_coverage.cpp` : une quarantaine d'orphelins complets existent maintenant à T0 pour 10⁵ personnes ; le test exigeait qu'il n'y en ait pas ;
      - `test_replay.cpp` : écart au COR mesuré sur la population de référence, borne des hommes resserrée de 0,10 à 0,06 ; dans l'audit, la personne altérée est choisie selon ce que le test suppose d'elle, plus selon son rang ;
      - `test_alignment.cpp`, dérive de θ : la régression écartait les années sans décès, ce qui faussait la pente à 10⁴ personnes ; elle ne garde que les cellules qui attendent au moins un décès, tolérance inchangée ;
      - `test_paired.cpp`, minimum contributif relevé : la baisse stricte de l'ASPA n'est plus exigée qu'à la taille de référence, comme celle de la réversion. À 10³ personnes, aucune allocation ne change.
    - **Vérification complète** : dev 738 sur 738, tsan 641 sur 641, release 741 sur 741, `clerk test` (interpréteur et C) vert. `check-full.sh` n'a pas été vert d'une seule traite : dev est passé en entier, puis tsan a signalé deux tests sans `[omp]`. Huit étiquettes corrigées, tsan, release et `clerk test` relancés en entier, dev sur ces huit tests seulement.
    - **Pour la suite** : tâche 9, population de départ déjà proche des marges, sauf les enfants. Tâche 10, tout l'écart de population après 2020. Tâche 11 ou 16, `ValeurOption` n'a plus de marge de temps : un double natif de la réversion du régime général rendrait environ 3 s.
- [x] **8 bis. Réversion du régime général en natif** (décidée le 31 décembre 2026 : la tâche 8 ne laissait aucune marge sous le garde-fou, et la tâche 10 ajoute des personnes)
  - **Compte rendu** (31 décembre 2026) : la réversion du régime général est écrite en natif, à l'égalité exacte avec Catala. La simulation gagne 3,35 s et aucune sortie ne change. Le droit non plus : rien au registre, `tests/golden/` intacte.
    - **Temps**, 1 thread, 10⁵ personnes, avant et après dans la même séance :

      | | Avant | Après |
      | :- | -: | -: |
      | `TauxPlein`, simulation, médiane de cinq (garde-fou : 20 s) | 19,62 s (19,49 à 19,75) | **16,27 s** (16,14 à 16,43) |
      | dont réversion du régime général, 494 860 lignes | 3,49 s | 0,09 s |
      | Rejeu, dont 36 245 lignes de réversion | 6,32 s | 6,08 s |
      | `HasardCale`, simulation (une mesure avant, deux après) | 21,4 s | 18,0 s |

      Le code d'avant, relancé après ces mesures, redonne 19,64 s : la machine n'a pas dérivé. **3,7 s de marge** sous le garde-fou. La législation passe de 39 à 26 % de la simulation.
    - **Méthode** : `src/legislation/native_reversion.cpp`, en entiers de 128 bits. Le montant réduit du dépassement se simplifie en m × marge / (m + autres réversions), ce qui évite tout débordement ; le maximum se compare après arrondi, ce qui revient au même puisque l'arrondi est croissant.
    - **Repli** : une ligne refusée par la règle, négative ou démesurée revient à Catala. Aucune des 531 105 lignes de la simulation de référence, rejeu compris, n'est dans ce cas.
    - **Preuves** :
      - différentiel exact : 20 000 lots tirés au hasard, soit 1 194 980 lignes, avec leviers et barèmes aléatoires. Cinquante compteurs, tous non nuls au réglage courant, couvrent les branches, les seuils et les demi-centimes ;
      - 46 défauts volontaires, au moins un par étape : 44 détectés. Les deux autres ne changent rien : l'âge du taux plein automatique lu à une autre date, alors qu'il ne dépend que de la naissance ;
      - à 10⁴ personnes, avec `TauxPlein`, `HasardCale` et `reversion_sans_plafond.toml` : Catala et natif identiques sur 17 fichiers Parquet, panel individuel compris ; audit annuel sans écart. Avec les deux modules de départ, fichiers identiques avant et après, et avec 1 et 4 threads.
- [x] **9. Calage et entiérisation**
  - **Compte rendu** (31 décembre 2026) : la population de départ se cale sur 61 marges publiées, puis se duplique. Désactivé par défaut : `scenarios/reference.toml` donne les mêmes fichiers qu'avant, `tests/golden/` ne change que du texte du schéma. Nouveau scénario `scenarios/base-calee.toml`. Mesures détaillées et justification de chaque marge : [sources-J5.md](sources-J5.md), § 12.
    - **Ordre** : `rejouer_passe`, puis `caler` (qui duplique), puis `ouvrir_t0`. Entre les deux temps, la population a son propre type : le moteur refuse de la simuler.
    - **Marges** : population par sexe et cinq ans d'âge (40), mariés et veufs (12), trimestres validés des hommes (4), pensions (5). Avec les poids, toutes sont exactes. Après l'arrondi, à 10⁵ personnes et sur quatre réplications, 237 mesures sur 244 tiennent leur tolérance ; les sept autres sont des effectifs d'âge, dont trois celui des hommes de 95 ans et plus (66 personnes, tolérance de 0,66).
    - **Moments `calage_population`** : 16 hors tolérance sur 39 avant, 12 après. Réparés : pension moyenne et durées cotisées des hommes. Restent la fonction publique, les nouveaux retraités, la médiane des pensions et les durées des femmes : aucun ne relève des poids.
    - **Poids** : rapports de 0,21 à 4,21 pour des bornes de 0,2 et 5 ; coefficient de variation de 0,17 à 0,18 ; 97 % de taille efficace, 90 % après l'arrondi. Copies, sur 43 000 foyers : 2 244 disparaissent, 38 553 restent uniques, 2 203 sont copiés deux à quatre fois.
    - **Masses**, deux graines : droits propres de 2020 +2,5 et +4,5 %, réversions −6,6 et −8,7 %, cumul de 2020 à 2070 −0,6 et −0,4 %. Pension moyenne de droit propre en 2020 : hommes de 1 832 à 1 961 €, femmes de 1 192 à 1 176 €.
    - **Choix confirmé** par l'utilisateur le 31 décembre 2026 : la médiane des pensions des femmes n'est **pas** une marge. La tenir par les poids retire 13 % des retraités de la fonction publique. Les deux options donnent la même masse totale à 0,1 point près.
    - **Correction de structure des salaires (EAD-082)** : refaite pour la population calée seulement, dans `base-calee.toml`. Sans cela, le salaire moyen dépassait le SMPT de 3,6 % au plus, pour une tolérance de 3 %.
    - **Temps** : 1 thread, natif, 10⁵ personnes, médiane de cinq mesures alternées.

      | | Sans calage | Avec calage |
      | :- | -: | -: |
      | `TauxPlein`, simulation de 2020 à 2070 (garde-fou : 20 s) | 15,73 s (15,68 à 16,06) | 15,73 s (15,54 à 15,90) |
      | Rejeu | 6,06 s | 6,00 s |
      | Calage et duplication | | 0,84 s (0,84 à 0,85) |
      | Mémoire, maximum | 513 Mo | 635 Mo |

      Le calage coûte une fois 0,84 s, pas dans la simulation. `bench/sim_profile.cpp` le mesure à part. La marge sous le garde-fou est de 4,3 s.
    - **Preuves** :
      - à 10⁴ personnes, de 2020 à 2070, avec `TauxPlein` et `HasardCale` : 17 fichiers Parquet identiques avant et après la tâche sans calage ; et, avec calage, entre Catala et natif et entre 1 et 4 threads ; audit annuel et invariants de chaque année sans écart. Audit annuel aussi à 10⁵ personnes, et à 4 300 foyers gonflés à 30 000 personnes ;
      - `compare` sur la population calée, cinq contrefactuels : aucun écart hors du champ de la réforme, même `calage.csv` dans les cinq ;
      - propriétés testées : marges, bornes, espérance et total de l'arrondi, identifiants, aucun lien entre deux copies, cibles interdites jamais lues ;
      - 21 défauts volontaires, tous détectés puis retirés. Le premier essai en laissait passer un, la somme non compensée : le test a été refait sur un cas qui l'exige
    - **Défaut trouvé en route** : une réplication à 10⁵ personnes échouait avec des bornes **plus larges**. Le bruit de sommation de l'objectif faisait refuser le dernier pas de Newton. Somme compensée, et un test.
    - **Limites** : vingt réplications sur vingt se calent à 2 000 foyers ; à 1 000, la deuxième échoue déjà ; un échec arrête le programme, qui nomme les marges. Les cibles de pension sont au 31 décembre 2020 et appliquées au 1er janvier (+0,6 et +1,8 % d'écart).
    - **Vérification complète** : `scripts/check-full.sh` vert le 31 décembre 2026 : 761 tests en `dev`, 654 en `tsan`, 764 en `release`, cas types Catala. `clang++-19` sans avertissement sur les 15 fichiers `.cpp` ajoutés ou modifiés.
    - **Pour la suite** : tâche 10, les arrivants s'ajoutent après T0, le calage n'a pas à changer. Tâches 13 et 14, `base-calee.toml` est la base de l'ABC ; ses simulations à 10⁴ personnes ont 4 300 foyers, assez pour les marges.
  - **Ordre** : générer, rejouer le passé, **caler, dupliquer**, puis ASPA et départs de T0. Les cibles peuvent ainsi porter sur les durées et les pensions, et les copies divergent dès 2020. `src/population/replay.cpp` se scinde en deux.
  - **Poids** par foyer d'origine : calage sur marges, à rapports de poids bornés, en C++, en série, déterministe.
  - **Entiérisation** : arrondi aléatoire systématique, qui préserve l'espérance avec moins de variance que des tirages indépendants, sur un nouveau flux Philox. Chaque copie reçoit ses identifiants dans toutes les tables, droits et pensions compris.
  - Nouvelle section `[calage]`, désactivée par défaut : elle ne change ni `base.toml`, ni le golden. Nouveau `scenarios/base-calee.toml`.
  - *Fin* : marges tenues à leur tolérance ; tous les invariants et l'audit verts après duplication ; résultats identiques entre 1 et N threads ; dispersion des poids et nombre de copies publiés.
- [x] **10. Immigration nette**
  - **Compte rendu** (31 décembre 2026) : le module `NetImmigration` ajoute chaque année le solde migratoire de l'Insee. La population suit celle de l'Insee à moins de 0,5 % jusqu'en 2070, au lieu de −14 %. Actif dans `scenarios/base.toml` ; `immigration.source = "none"` redonne exactement les sorties d'avant, à deux colonnes nouvelles près (`arrivals`, `arrivee`). Sources, choix et mesures : [sources-J5.md](sources-J5.md), § 13 ; écarts : EAD-087, 035 et 081.
    - **Place** : étape propre, e ter, et non juste après les naissances. Les arrivants sont datés du 1er janvier t+1 : la législation de t ne doit pas les voir, la décision de départ pour t+1 doit les voir.
    - **Volume** : solde par sexe et âge, × population simulée / population de l'Insee à T0. De 2020 à 2022, total publié et profil de 2023. Un solde négatif est retiré des arrivées voisines de la même génération. Un seul tirage d'arrondi par an : espérance exacte à toutes les tailles.
    - **Qui arrive** : sexe, âge, diplôme et emploi à l'arrivée sont sourcés ; vie en couple, enfants accompagnants, accès à l'emploi ensuite et salaire sont arbitraires.
    - **Population**, 10⁵ personnes, quatre réplications ; groupes de sexe et de cinq ans à plus de 3 % de l'Insee, sur 40 :

      | | 2030 | 2050 | 2070 |
      | :- | -: | -: | -: |
      | `reference.toml`, total | +0,26 % | +0,08 % | +0,48 % |
      | groupes hors tolérance, sans puis avec immigration | 18, 5 | 33, 9 | 40, 8 |
      | `base-calee.toml`, total | +0,26 % | −0,12 % | −0,04 % |
      | groupes hors tolérance, sans puis avec immigration | 19, 6 | 32, 3 | 38, 4 |

      Erreur Monte Carlo : 0,01 à 0,04 point sur le total, 0,1 à 1,3 point par groupe. **La tolérance n'est donc pas tenue partout** : enfants de moins de 5 ans (+4 à +8 %), 20 à 29 ans en 2030, 15 à 19 ans ensuite. Cause : le modèle ne fait partir personne.
    - **Masses**, avec contre sans : droits propres +0,9 % en 2050, +7,2 % en 2070 ; réversions +0,8 et +6,1 % ; total de 2020 à 2070 +3,2 %. Emploi par retraité en 2070 : 1,39 au lieu de 1,34. ASPA : 1,16 million d'allocataires en 2030 au lieu de 1,09, puis 0,99 en 2070 au lieu de 0,36.
    - **Double compte** (EAD-081) : aucun. Les arrivées tardives du générateur ne concernent que des personnes déjà là à T0.
    - **Salaires** (EAD-082) : salaire moyen changé de 0,4 % au plus ; facteurs inchangés.
    - **Temps**, 1 thread, natif, 10⁵ personnes, médiane de cinq mesures alternées :

      | | Sans immigration | Avec |
      | :- | -: | -: |
      | `TauxPlein`, simulation (garde-fou : 20 s) | 16,40 s (16,17 à 17,05) | **17,52 s** (17,25 à 17,90) |
      | Mémoire, maximum | 527 Mo | 558 Mo |

      Il reste 2,5 s de marge.
    - **Preuves** :
      - à 10⁴ personnes, de 2020 à 2070, avec `TauxPlein` et `HasardCale` : immigration coupée, 14 fichiers Parquet identiques à ceux d'avant, panels compris ; Catala et natif identiques ; 1 et 4 threads identiques (`TauxPlein`) ; invariants et audit de chaque année sans écart, population calée comprise ;
      - `compare`, cinq contrefactuels, avec audit annuel : code 0, aucun écart hors champ ; les 1 213 arrivants sont tous dans le champ ;
      - dix-huit défauts volontaires, tous détectés puis retirés. Le premier essai en laissait passer trois (âge des couples, second parent, part de mariés) : trois contrôles ajoutés.
    - **Reste faux** : pensions étrangères absentes et condition de dix ans de l'ASPA non appliquée, d'où une ASPA trop forte à long terme ; pas de pénalité d'emploi ni de salaire après l'arrivée. Une personne sans aucun trimestre compte comme retraitée, avec une pension nulle (déjà vrai avant ; 1 % des retraités en 2070).
    - **Vérification complète**, le 31 décembre 2026, mais pas d'une seule traite : `scripts/check-full.sh` s'est arrêté en `dev`, 772 tests sur 773. Le dernier attendait 83 colonnes dans `aggregates.parquet`, qui en a 84. Test corrigé et rejoué en `dev` avec ceux du même groupe (17 sur 17), puis étapes suivantes avec les mêmes commandes : 665 tests en `tsan`, 776 en `release`, cas types Catala (interpréteur et C), tous verts. `clang++-19` sans avertissement sur les 21 fichiers `.cpp` ajoutés ou modifiés.
    - **Pour la suite** : tâche 10 bis, l'accès à l'emploi des mères vaudra aussi pour les arrivantes. Tâche 12, le non-recours à l'ASPA se règle avant 2024, quand les arrivants pèsent peu (2 % des allocataires en 2025).
- [x] **10 bis. AVPF et carrières des mères** (décidée le 31 décembre 2026, après la tâche 9)
  - **Compte rendu** (31 décembre 2026) : l'activité des mères dépend du nombre et de l'âge de leurs enfants, et l'assurance vieillesse des parents au foyer (AVPF) existe, en Catala et en natif. Moments `calage_population` hors tolérance : de 16 à 13 sur 39 dans `reference.toml`, de 12 à 7 dans `base-calee.toml`. **La médiane des pensions des femmes reste fausse** : 1 221 et 1 176 € au lieu de 1 013 €. Sources, tableaux complets et mesures : [sources-J5.md](sources-J5.md), § 14 ; écarts : EAD-088, et 008, 033, 057, 081, 082, 085 révisés.
    - **Carrières** : accès à l'emploi et retrait d'une mère suivent les rapports de chances de la Dares (1976 à 2007). Huit paramètres réglés à la main sur ses taux d'activité : l'écart passe de 20,7 à 4,4 points. Même loi pour le passé et la simulation. Les taux d'emploi de l'Insee par sexe et âge restent tenus.
    - **AVPF** : assiette, trimestres, report au compte, limites de 24 (minimum contributif) et de 4 trimestres (carrières longues), surcote exclue : le droit, texte par texte. **Qui est affilié est imputé**, à partir des enfants, de l'emploi et d'un rang tiré une fois par personne. Réglage sur les effectifs de la Cnaf seulement.
    - **Incidence**, modèle contre source :

      | | Source | Modèle |
      | :- | -: | -: |
      | Affiliés en 2007, femmes | 1 389 000 | 1 390 000 et 1 434 000 |
      | Femmes nées en 1948 : part, trimestres | 46,5 %, 30 | 57 à 60 %, 27 à 28 |
      | Nouvelles retraitées de 2020 | 57 %, 32 | 66 à 73 %, 30 à 32 |
      | Nouveaux retraités de 2020 | 9,4 %, 11 | 8 %, 11 à 14 |
      | Femmes nées en 1950, trimestres ajoutés à 50 ans | 11,3 | 12,3 |

      Dix points de bénéficiaires en trop, pour une durée juste.
    - **Durées des femmes**, `reference.toml`, avant puis après (cible) : validés à 30, 40 et 50 ans, 29,8 / 59,0 / 90,5 puis 32,8 / 67,5 / 101,8 (34,1 / 65,1 / 96,5) : toutes dans la tolérance. Cotisés à 40 ans : 57,4 puis 58,9 (50,0) : toujours trop.
    - **Cotisés trop nombreux** : causes mesurées, aucune corrigée faute de source. L'EIC compte 5 à 10 % de trimestres de moins que l'enquête Emploi n'en implique ; une année partielle vaut toujours quatre trimestres dans le modèle ; le service national est compté comme de l'emploi.
    - **Calage** : les trimestres validés des femmes sont devenus des marges (65 au lieu de 61). Taille effective de 95 %, rapports de poids de 0,22 à 4,61. Correction des salaires et réglage des départs passés contrôlés, inchangés.
    - **Masses**, 10⁵ personnes, quatre réplications, contre l'état d'avant :

      | | 2020 | 2030 | 2050 | 2020 à 2070 |
      | :- | -: | -: | -: | -: |
      | `reference.toml`, régime général | +4,8 % | +5,2 % | +4,6 % | +4,7 % |
      | Agirc-Arrco | −0,1 % | +0,1 % | −0,2 % | 0,0 % |
      | SRE | −1,0 ± 1,1 % | −0,3 ± 1,0 % | +0,2 ± 1,0 % | +0,7 ± 0,5 % |
      | CNRACL | −2,8 ± 1,3 % | −2,2 ± 0,6 % | −0,8 ± 0,9 % | −0,7 ± 0,8 % |
      | Droits propres, tous régimes | +2,2 % | +2,6 % | +2,6 % | +2,7 % |
      | Réversions | +0,4 % | −0,2 % | −0,7 % | −0,5 % |
      | ASPA | −28 % | −28 % | −20 % | −22 % |
      | Total | +1,6 % | +1,9 % | +2,0 % | +2,1 % |
      | dont effet des enfants seul | −0,7 % | −0,3 % | 0,0 % | +0,2 % |
      | `base-calee.toml`, total | +0,2 % | +0,2 % | +1,4 % | +1,4 % |

      Erreur Monte Carlo : 0,1 à 0,2 point sur les lignes sans mention. Population inchangée.
    - **Choix laissé ouvert** : des parts d'affiliation plus basses (60, 70 et 80 % au lieu de 75, 87,7 et 100 %) baisseraient le total de 0,4 point sur 2020 à 2070, mais s'écarteraient des effectifs de la Cnaf. Non retenu.
    - **Temps**, 1 thread, natif, 10⁵ personnes, médiane de cinq mesures alternées :

      | | Avant | Après |
      | :- | -: | -: |
      | `TauxPlein`, simulation (garde-fou : 20 s) | 16,78 s (16,62 à 17,07) | **18,81 s** (18,79 à 18,89) |
      | Rejeu | 6,11 s | 7,29 s |
      | Mémoire, maximum | 545 Mo | 593 Mo |

      Il reste 1,2 s de marge.
    - **Preuves**, 10⁴ personnes jusqu'en 2070 : Catala et natif, 1 et 4 threads, mêmes sorties, octet pour octet, à l'empreinte du scénario près ; invariants et audit de chaque année verts, aussi dans la population calée et avec `hasard_cale` ; `compare` sur les cinq contrefactuels sans écart hors du champ de la réforme ; Catala, 196 tests sur 196 dans l'interpréteur et en C ; 31 défauts volontaires détectés, puis retirés.
    - **Reste faux ou non vérifié** : trimestres cotisés des femmes trop nombreux à 40 et 50 ans ; dix points de bénéficiaires de l'AVPF en trop ; montée en charge de 1978 et 1979 non reproduite ; textes de 1972 à 1985 non lus ; prestations et ressources absentes, donc affiliation imputée ; aidants non modélisés.
    - **Trouvé en passant, non corrigé** : le rejeu refuse une population sur 192 essayées (barèmes des tests, 1 000 foyers, graine 20201, réplication 186). Un homme né en 1899 demande en 1953 un départ d'essai dont le barème manque (`MissingBareme`). Défaut antérieur à la tâche : même refus sur `18e7bf4`.
    - **Vérification** : `scripts/check-full.sh` s'est arrêté en `dev` à 787 tests sur 788 ; le reste a été lancé étape par étape : tsan 677 sur 679, release 791 sur 792, Catala 196 sur 196 dans les deux modes. Les quatre échecs venaient des tests, pas du modèle, et passent après correction : seuil de couverture du tirage des carrières longues, étiquette `[omp]` absente de deux tests, seuil du gain des nombres aléatoires communs sur les retenues du cumul (3,96 pour 4 ; 12,8 sur 80 réplications).
  - **Constat** : à 40 ans, les femmes du modèle ont 57 trimestres cotisés au lieu de 50, et 59 validés au lieu de 65. L'arrêt de travail ne dépend pas des enfants, et l'assurance vieillesse des parents au foyer (CSS, art. L. 381-1) n'existe pas (EAD-008, EAD-081). Pension médiane des femmes en 2020 : 1 201 € au lieu de 1 013 €.
  - **Essai préalable**, hors du dépôt, à 10⁵ personnes, une réplication, sans calage : l'AVPF seule, donnée aux mères sans emploi d'un enfant de moins de 3 ans ou d'au moins trois mineurs, porte les durées validées à 64,3 trimestres à 40 ans et 32,6 à 30 ans, dans leur tolérance ; mais la médiane **monte** à 1 225 €, et les nouvelles retraitées restent à 1 650 € environ. Les deux volets vont donc ensemble.
  - **Carrières** : sorties et retours à l'emploi des mères selon l'âge et le nombre de leurs enfants, sans quitter les taux d'emploi de l'Insee par sexe et par âge. Même loi pour le passé et la simulation.
  - **AVPF** : conditions de chaque époque depuis 1972, report au compte, trimestres validés mais non cotisés, plafonds du minimum contributif et des carrières longues. Catala et natif. Ce que la population ne permet pas (ressources, prestations, aidants) est imputé et inscrit au registre.
  - **Repères** hors protocole : 46,5 % des retraitées nées en 1948 en ont, 30 trimestres chacune (Cnav, [COR, document n° 2369](https://www.cor-retraites.fr/sites/default/files/2019-06/doc-2369.pdf)) ; 57 % des nouvelles retraitées de 2020 (Cnav) ; 10 à 11 trimestres en moyenne pour les femmes nées dans les années 1950 ([COR, 24 octobre 2012, document n° 5](https://www.cor-retraites.fr/sites/default/files/2019-06/doc-1855.pdf)).
  - Correction de structure des salaires (EAD-082) et calage de `base-calee.toml` refaits si besoin. Revoir si les durées des femmes peuvent devenir des marges.
  - *Fin* : durées des femmes et incidence de l'AVPF comparées aux sources ; tableau des moments `calage_population` avant et après, échecs compris, dont la médiane des femmes ; garde-fou de 20 s tenu.

## Lot C : les comportements

- [x] **11. Module `ValeurOption`**
  - **Compte rendu** (1er janvier 2027) : chaque personne peut désormais choisir sa date de départ en comparant les valeurs. `TauxPlein` reste le défaut ; ses sorties et celles de `HasardCale` sont inchangées.
    - **Avant le module** : le rejeu ne refuse plus un assuré né avant 1901 (`866ef3f`) ; l'acquisition annuelle a un double natif, et la simulation `TauxPlein` passe de 19,0 à 16,0 s (`afb64f8`).
    - **Le module** : `engine/valeur_option.hpp` calcule les intégrales exactes, `RechercheDepart` (`departure.cpp`) cherche la meilleure date. Chaque pension essayée vient de la législation, sur des droits prolongés jusqu'à la date : aucune formule approchée. Préférence pour le loisir : un tirage permanent par personne, flux `ValeurOption`.
    - **Paramètres** : points de départ lus dans Bachelet, Beffy et Blanchet (2011), non calés (EAD-090). La forme de la loi, les parts nettes et l'escompte commun à tous sont des choix du modèle. Article de Mahieu et Blanchet non lu.
    - **Date d'annonce** : `legislation.date_annonce`. Une réforme de 2028 annoncée en juillet 2025 ne change aucun départ avant 2026.
    - **EAD-039 revu** : avec ce module seulement, la pension du régime général d'un agent public prend effet au départ dès que le droit y est ouvert, même avec une décote.
    - **Temps** (43 000 foyers, 154 000 personnes, 2020-2070, natif ; médianes de trois mesures, seules sur la machine) :

      | | 1 thread | 4 threads |
      | :- | -: | -: |
      | `TauxPlein` (garde-fou : 20 s) | 16,2 s | 14,0 s (une mesure) |
      | `ValeurOption` (objectif : 30 s) | **36,6 s** | **27,8 s** |
      | `ValeurOption`, 99 852 personnes | 23,4 s (une mesure) | |

      L'objectif est donc tenu à 1 thread pour 10⁵ personnes, et seulement à 4 threads pour la population du banc. Décision de l'utilisateur, le 1er janvier 2027, pour l'instant : il se lit à 10⁵ personnes. L'examen de toutes les dates prenait 88 s à 1 thread.
    - **Critères de J1** : non franchis. La législation fait 28 % du temps (seuil : 50 %) ; tout passer en natif gagnerait au mieux un facteur 1,39 (seuil : 2). La liquidation Agirc-Arrco coûte 2,6 s : pas de double natif. Un tri natif évite Catala pour les pensions sans minimum contributif.
    - **Recherche bornée** : elle écarte une date quand même une pension majorée n'y suffirait pas. Ces majorants sont **mesurés, non démontrés** : sur 600 000 mois, la pension d'un mois dépasse celle du suivant de 0,29 % au plus, hors cas traités à part (agents publics en janvier, réformes de septembre 2023 et 2026, régime général attendu) ; marge prise, 0,5 %. D'un 1er janvier au suivant, la pension au taux plein croît de 31 % au plus la première année et de 16,5 % par an sur deux ans, sur 8 000 foyers.
    - **Âges de départ** (43 000 foyers, une réplication, paramètres non calés). Âge conjoncturel, et taux de retraités moyen de 60 à 67 ans fin 2024, face à la cible du COR (`params/cibles/moments.csv`), qui ne publie l'âge que pour les deux sexes réunis :

      | | `TauxPlein` | `HasardCale` | `ValeurOption` | Cible |
      | :- | -: | -: | -: | -: |
      | Âge 2024, hommes | 63,8 | 63,6 | **64,9** | |
      | Âge 2024, femmes | 64,1 | 63,9 | **64,6** | |
      | Âge 2024, ensemble | 63,9 | 63,8 | **64,8** | 62,95 |
      | Âge 2030, hommes / femmes | 64,8 / 65,0 | 64,5 / 65,0 | **65,9 / 65,4** | 63,9 (ensemble) |
      | Âge 2070, hommes / femmes | 65,3 / 65,1 | 65,1 / 65,1 | **67,6 / 66,4** | 64,6 (ensemble) |
      | Retraités 60-67 ans, hommes | 53 % | 55 % | **41 %** | 65 % |
      | Retraités 60-67 ans, femmes | 49 % | 51 % | **44 %** | 58 % |

      Les trois modules font partir trop tard, `ValeurOption` le plus, et de plus en plus. C'est l'affaire de la tâche 14.
    - **Preuves** : valeurs et cas limites calculés à la main ; balayage naïf personne par personne, qui ne partage avec le module que les liquidations (agents actifs, chômeurs, deux jeux de paramètres, 2020 et 2024) ; recherche bornée égale à l'examen complet ; Catala et natif, 1 et 4 threads, mêmes tables. Le balayage a trouvé un défaut, corrigé : un agent actif parti à 59 ans ignorait que son régime général s'ouvrirait à 60 ans pour carrière longue.
    - **Défauts volontaires** : 22 essayés, 19 détectés, puis retirés. Trois ne le sont pas : le tri du minimum appliqué dès 2006 (même résultat, il est seulement prudent) ; la règle qui examine tous les mois d'un agent public en 2023 et 2026 ; un an de trop dans l'attente du régime général, qui décale presque autant toutes les dates comparées.
    - **Reste faux ou non vérifié** : EAD-089 (ni réversion, ni ASPA, ni conjoint, allocation de chômage sans fin) ; majorants ci-dessus ; `microsim compare` suppose encore qu'un montant ne change pas un départ, à corriger à la tâche 12 avant toute comparaison avec ce module.
    - **Vérification** : `scripts/check-full.sh` s'est arrêté en `dev` à 805 tests sur 806 ; le reste a été lancé étape par étape : release 809 sur 809, tsan 686 sur 689, Catala sans échec dans les deux modes. Corrigés ensuite, et seuls les tests concernés relancés dans les trois versions : tirages trop rares dans le test du tri du minimum (seuils inchangés) ; étiquette `[omp]` absente de trois tests qui ouvrent des threads ; une fausse alerte de GCC sous TSan sur un tri de huit bornes, réécrit. Les tests de `ValeurOption` passent aussi sous TSan avec Clang et Archer, à 4 threads, sans course signalée, sauf la simulation complète, non lancée ainsi.
  - Troisième variante de `DepartureSlot` (`include/microsim/engine/departure.hpp`). Chaque année, la personne compare la valeur d'un départ à chaque date candidate : salaires jusqu'au départ, puis pension pondérée par la préférence pour le loisir, le tout actualisé et pondéré par la survie. Elle part si la meilleure date tombe dans l'année.
  - **Aléa** : un seul tirage par personne, permanent, sa préférence pour le loisir. Les nombres aléatoires communs restent intacts.
  - **Candidats** : les mois de l'année qui vient, puis un par an jusqu'à 70 ans. Pension de tous les régimes, sans réversion ni ASPA (registre). L'âge d'ouverture dépend de la carrière : carrières longues comprises.
  - **Transitions de J4 bis** : la valeur ignore l'emploi après le départ, la seconde pension et la retraite progressive (registre). Revoir ici le report de la pension du régime général, qui fait suspendre des pensions publiques pendant un cumul (EAD-039).
  - **Anticipation** : le droit de référence est supposé connu d'avance (registre). Une réforme de scénario n'est connue qu'à partir d'une **date d'annonce**, nouveau levier : sans elle, une réforme de 2028 changerait des départs dès 2020.
  - *Fin* : comparaison exacte à un balayage naïf ; cas limites à la main (loisir sans valeur : départ le plus tardif) ; simulation en 30 s au plus à 10⁵ personnes (SPEC.md § 8.3), soit 13,7 s de marge sur `TauxPlein` à la fin de J4 bis. Critères de J1 réappliqués ; double natif de la liquidation Agirc-Arrco s'ils sont franchis.
- [x] **12. Contrefactuels quand les montants changent les départs**
  - `ReformScope` (`include/microsim/output/paired.hpp`) : sous `ValeurOption`, est concernée toute personne qui n'est pas partie à la date d'annonce. Liens par la réversion et par l'ASPA revus, `divergence_kind` aussi.
  - Non-recours à l'ASPA : imputation par personne, flux dédié, taux publié.
  - *Fin* : écart nul hors concernés et liés, pour les cinq réformes du dépôt et les trois modules de départ ; résultats inchangés pour `TauxPlein` et `HasardCale` à non-recours nul.
  - **Compte rendu** (1er janvier 2027) :
    - **Champ des réformes** : `ReformScope` a un « départ à décider » (`DepartScope`), pour `ValeurOption` seulement. Est concernée une personne pas encore partie quand la réforme est connue (1er janvier qui suit l'annonce, ou effet de la réforme s'il vient avant), en vie le jour où elle devient candidate, et qui peut envisager, avant 70 ans, une date où la réforme s'applique.
    - **Sans date d'annonce** : la réforme est connue depuis toujours. Les départs de T0, que `compare` replanifie avec la loi réformée, et tous les suivants peuvent changer ; ceux d'avant 2020, rejoués avec le droit en vigueur, jamais.
    - **Plus étroit que prévu** : réversion, ASPA et cumul n'élargissent rien. La valeur d'un départ ne les compte pas (EAD-089), et aucun départ n'a changé dans les simulations. À revoir si la valeur d'un départ les compte un jour.
    - **Liens** : une personne dont le départ est à décider lie comme défunt et comme partenaire, à tout titre, dès sa candidature, donc avant l'effet de la réforme. Aucun module démographique ne lit un départ : rien d'autre ne passe d'une personne à l'autre.
    - **`divergence_kind`** : pas de nouvelle modalité, pour garder les fichiers de `TauxPlein` et `HasardCale` identiques. `other` reçoit les départs avancés, reconnaissables à `divergence_date = departure_reforme`, et de rares retraites progressives.
    - **Largeur du champ**, 4 300 foyers, 2020-2070, `ValeurOption` sans annonce : concernées, et celles dont quelque chose change, sur environ 15 200 personnes.

      | Réforme | Concernées | dont changent | Départs changés (avancés) | Avec annonce, concernées |
      | :- | -: | -: | -: | -: |
      | `aod_plus_1an` | 12 005 | 2 833 | 1 822 (90) | 12 005 |
      | `reversion_sans_plafond` | 2 547 | 1 823 | 0 | 2 547 |
      | `mico_releve` | 12 806 | 216 | 62 (42) | 12 388 |
      | `fp_traitement_reference` | 1 143 | 660 | 327 (29) | 1 079 |
      | `cumul_anciennes_regles` | 1 144 | 1 144 | 0 | 1 144 |

      Le minimum contributif vise presque tout le monde, car la référence ne dit pas qui approchera du minimum à une autre date. Il visait déjà 12 206 personnes avec `TauxPlein`.
    - **Preuves** : aucun écart hors du champ pour les cinq réformes, `TauxPlein`, `HasardCale`, `ValeurOption` avec et sans annonce, scénarios pris dans les deux sens ; de même sur la population calée à quatre marges. Contrôle négatif : avec le champ d'avant, des personnes changent hors du champ sous `ValeurOption`.
    - **Gain des nombres aléatoires communs**, à titre indicatif : rapport de la variance de l'écart sans et avec appariement, générations 1966 à 1975, douze réplications de 2 000 foyers, 2020-2050.

      | Réforme, indicateur | `TauxPlein` | `ValeurOption` |
      | :- | -: | -: |
      | `aod_plus_1an`, âge au départ | 69 | 29 |
      | `aod_plus_1an`, pension à la liquidation | 547 | 98 |
      | `aod_plus_1an`, pensions versées, total | 990 | 515 |
      | `mico_releve`, âge au départ | sans objet | 962 |
      | `fp_traitement_reference`, âge au départ | sans objet | 103 |
      | `fp_traitement_reference`, pensions du SRE | 300 | 191 |

      L'appariement reste donc très utile. Aucun seuil n'est testé pour ce module.
    - **Non-recours à l'ASPA** (EAD-091 ; [sources-J5.md](sources-J5.md), § 15) : par personne, rang permanent, flux `NonRecoursAspa`, taux publiés par tranche de montant. Un couple où un seul demande n'a qu'un allocataire : règle écrite en Catala (cas type 13). L'audit refait les tirages. Levier : `legislation.non_recours_aspa.coefficient`, actif dans `base.toml`, nul par défaut.
    - **Effet** : 443 000 allocataires au lieu de 874 000 fin 2020, 408 000 au lieu de 753 000 fin 2070 ; masse de 2,06 au lieu de 3,13 Md€, puis 2,73 au lieu de 4,28. Le taux simulé des personnes seules, 50 % en 2020, retrouve les 49,6 % publiés sans réglage.
    - **Ce que cela révèle** : l'ASPA était surestimée par l'absence de non-recours, et elle est maintenant **sous-estimée** : 3,1 % des 65 ans et plus fin 2020, contre 4,2 % publiés ; 2,7 % contre 4,7 % fin 2025. Il manque des ayants droit.
    - **Ce qui reste, non codé** : pensions étrangères des arrivants (74 % des ayants droit de 2070 sont arrivés après T0) ; dix ans de séjour (8 % des allocataires de 2070) ; inaptes ; patrimoine.
    - **Identité** : à non-recours nul, `run` et `compare` de `TauxPlein` et `HasardCale` donnent les mêmes fichiers qu'avant la tâche, octet pour octet, à l'empreinte du scénario près (métadonnée qui change avec toute nouvelle clé).
    - **Défauts volontaires** : 18 essayés, 18 détectés, puis retirés : neuf sur le champ (année d'annonce décalée, annonce sans l'effet, limite d'âge au mois, défunt qui ne transmet pas, effet au lieu de la candidature, services publics ignorés, horizon, anticipation non transmise, annonce oubliée) et neuf sur le non-recours (prix ignorés, réplication ignorée par le tirage puis par le module, taux des seuls pour les couples, couple partagé malgré un refus, tirage refait chaque année, demande ignorée par le tri natif puis par l'adaptateur Catala, audit muet sans clé). L'annonce oubliée avait d'abord échappé aux tests : un contrôle a été ajouté.
    - **Non vérifié** : rapport complet de la DREES, non lu ; taux des couples, aucune source ; constance des taux après 2016.
    - **Temps** : `TauxPlein`, 10⁵ personnes, backend natif, 1 thread : 16,3 s, non-recours actif, contre 16,4 s avant la tâche, binaires alternés le même jour.
    - **Vérification** : `scripts/check-full.sh` vert sur `5bc093a`, dernier commit de code : dev 817 tests sur 817, tsan 693 sur 693, release 821 sur 821, cas types Catala dans les deux modes. Un premier lancement s'était arrêté à l'édition de liens, parce que le hook `Stop` compilait le même dossier : relancé en entier. `clang++-19 -fsyntax-only` passe sur les fichiers modifiés ; `catala_aspa.cpp` a demandé les en-têtes générés de `build/dev`, ceux de `build/clang-19-dev` étant périmés.

## Lot D : calibration et projections

- [x] **13. Chaîne ABC** (`calibration/`, Python)
  - Versions épinglées avec empreintes, tests en CI. La chaîne lance `microsim run` par processus avec des `--set`, lit les fichiers Parquet et calcule les moments. Elle reste séparée du moteur (SPEC.md § 8.2).
  - ABC séquentiel, puis ajustement par régression. Graine différente à chaque tirage. Un terme d'erreur de modèle évite des bandes trop étroites.
  - *Fin* : loi a posteriori exacte retrouvée sur un modèle jouet ; sur des données simulées par microsim, vrais paramètres couverts au taux nominal ; reprise après interruption ; coût d'un tirage mesuré, budget de calcul fixé à partir de cette mesure.
  - **Compte rendu** (1er janvier 2027) : la chaîne est prête ; **rien n'est calé sur les vraies cibles**. Le moteur n'a pas changé. Mode d'emploi : [calibration/README.md](../calibration/README.md).
    - **Ce qu'elle fait** : une calibration se décrit dans un fichier TOML (paramètres, lois a priori, moments, erreur de modèle, budget). La chaîne compare les 25 moyennes sur 2021-2023 que le protocole retient (75 cellules `calage_abc`). Le moteur lit ces cibles mais ne calcule aucun de ces moments : leur définition n'existe que dans la chaîne.
    - **Garde-fou des cibles** : les 262 lignes d'un autre usage ont été demandées une à une, toutes sont refusées, médiane des pensions des femmes comprise. Le fichier de cibles ne se choisit pas.
    - **Erreur de modèle** : la moitié de la tolérance en écart type, dont la moitié de la variance commune aux lignes d'un même moment. **C'est un choix, à confirmer à la tâche 14** : il fixe la largeur minimale des bandes.
    - **Loi exacte retrouvée**, modèle linéaire à trois paramètres, 40 chaînes : biais de 0,02 écart type a posteriori au plus, écart type juste à 0,5 % près. Couverture sur 300 répétitions : 89, 91 et 90 % pour 90 %. Une loi tronquée, collée à sa borne, est retrouvée aussi. Critère des tests : biais sous 0,1 écart type, écart type à 7 % près, soit une couverture réelle de 87 à 92 % pour 90 % annoncés.
    - **Couverture sur données simulées par microsim**, vrais paramètres tirés dans la loi a priori, quatre paramètres par module :

      | Contrôle | Répétitions | `HasardCale` | `ValeurOption` |
      | :- | -: | -: | -: |
      | Chaîne complète, 1 300 foyers | 40 + 40 | 92,5 ± 2,0 % | 90,6 ± 2,5 % |
      | Rejet et régression sur une banque de 4 000 tirages, 1 300 foyers | 600 + 600 | 90,6 ± 0,6 % | 90,4 ± 0,6 % |
      | Les mêmes, 900 tirages, 14 300 foyers, population calée | 900 + 900 | 89,9 ± 0,5 % | 89,1 ± 0,6 % |

      Part des vrais paramètres dans l'intervalle à 90 %, les quatre ensemble, et son erreur type. À 50, 80 et 95 %, les écarts au nominal ne dépassent pas 3,5 points. **Conclusion** : couverture nominale à un ou deux points près pour l'ensemble. Pour **un** paramètre, les banques donnent 88 à 94 %. Ce que ces nombres ne permettent pas : les 80 répétitions de la chaîne complète n'excluraient pas un écart de 3 à 4 points (erreur type de 4,7 points par paramètre) ; elles écartent seulement un défaut grossier des étapes suivantes. À 14 300 foyers, un premier découpage de la même banque (1 500 tirages, 300 observations) donnait 87,8 ± 1,1 % pour `ValeurOption`, dont 84,7 % pour la préférence des hommes ; avec 600 et 900 observations, l'écart disparaît, quel que soit le nombre de retenus.
    - **Reprise**, avec le vrai moteur : calcul de 1 500 tirages tué à 300 puis à 1 101 tirages (`kill -9`), repris avec 9 puis 16 processus au lieu de 14 : `resultats.json` et `posterieur.csv` identiques octet pour octet à ceux d'un calcul continu. Testé en CI sur un faux moteur, avec une ligne de journal coupée en deux.
    - **Coût d'un tirage**, 2020-2023, backend natif, 1 thread, panel écrit :

      | Foyers (personnes vivantes, environ) | `HasardCale` | `ValeurOption` | Mémoire | Débit, tirages par seconde (les deux modules) |
      | :- | -: | -: | -: | :- |
      | 430 (10³) | 0,45 s | 0,45 s | 25 Mo | 15 à 16 processus (`HasardCale`) |
      | 1 300 (3 × 10³) | 0,57 s | 0,60 s | 33 Mo | 11,5 et 10,7 à 16 processus |
      | 4 300 (10⁴) | 1,0 s | 1,2 s | 55 et 62 Mo | 6,4 et 5,7 à 16 processus |
      | 4 300, calée | 1,1 s | 1,3 s | 73 Mo | |
      | 14 300, calée | | | | 2,0 et 1,7 à 12 processus |
      | 43 000 (10⁵), calée | | 10,9 s | 619 Mo | 0,49 et 0,41 à 6 processus |

      De 8 à 16 processus, le débit ne gagne que 15 à 35 % : la machine a 11 cœurs.
    - **Bruit Monte Carlo** d'un tirage : sa part moyenne dans la variance totale (bruit et erreur de modèle), sur les 25 moments, 24 à 64 graines.

      | Foyers | 430 | 1 300 | 4 300 | 4 300, calée | 14 300, calée | 43 000, calée |
      | :- | -: | -: | -: | -: | -: | -: |
      | `HasardCale` | 96 % | 88 % | 71 % | 72 % | 49 % | 24 % |
      | `ValeurOption` | 97 % | 91 % | 77 % | 77 % | 51 % | 29 % |

      À 10⁴ personnes, la taille prévue par SPEC.md § 8.3, le bruit domine : écart type de 3 à 4 points sur un taux de retraités à un âge donné, pour une tolérance de 3. Les bandes y seraient larges à cause de la simulation, pas des données. À 430 foyers, 1 à 7 tirages sur 64 n'ont aucun départ une année donnée : taille à écarter.
    - **Budget proposé pour la tâche 14** : population calée, **43 000 foyers, 6 processus** (3,7 Go), 4 000 tirages, 1 000 à 2 000 retenus : **2 h 20 pour `HasardCale`, 2 h 45 pour `ValeurOption`**. Avant, un passage à 14 300 foyers et 12 processus (35 à 40 minutes chacun) pour vérifier les lois a priori. Sur un modèle linéaire à neuf paramètres réglé sur les sensibilités ci-dessous, ce nombre de tirages place la moyenne a posteriori à 0,15 à 0,25 écart type de la valeur exacte ; retenir 300 tirages sur 3 000 la placerait à 0,54.
    - **Ce que les moments identifient** (`etudes.py sensibilite`, 4 300 foyers, 12 graines communes). Chaque paramètre passe du bas au haut d'une plage large, les autres à leur défaut. Dernière colonne : écart type a posteriori rapporté à l'a priori, à 43 000 foyers, modèle linéarisé ; 1 : rien d'appris.

      | Paramètre | Moments qu'il déplace | Reste |
      | :- | :- | -: |
      | `HasardCale`, `risque_taux_plein` | retraités à 62 et 63 ans, surcote (en sens inverse), emploi à 60-64 ans | 0,15 |
      | `risque_decote`, 5 à 12 trimestres | retraités de 64 à 66 ans, décote | 0,27 |
      | `risque_decote`, 4 trimestres au plus | décote, retraités à 66 ans | 0,35 |
      | `risque_decote`, 13 trimestres et plus | retraités de 63 à 65 ans, décote | 0,47 |
      | `risque_surcote` | surcote, retraités à 63 ans | 0,61 |
      | `age_multiplier`, 65-66 ans, puis 67 ans et plus | décote et retraités à 66 ans ; presque rien | 0,72 ; 0,79 |
      | `ValeurOption`, `preference_mediane` des hommes | retraités et emploi des hommes, carrières longues | 0,31 |
      | la même, des femmes | retraités et emploi des femmes | 0,40 |
      | `escompte` | les mêmes moments que les deux préférences, plus la décote | 0,48 |
      | `hausse_preference` | retraités de 63 à 67 ans, emploi à 65-69 ans | 0,52 |
      | `preference_premier_centile` | un peu, chez les hommes | 0,82 |
      | `aversion`, `allocation_chomage` | presque rien | 0,96 |
      | Mobilité de l'emploi, 50-59 ans | emploi à 55-59 et 60-64 ans | 0,60 |
      | Mobilité de l'emploi, 60 ans et plus | emploi des femmes à 60-64 ans | 0,86 à 0,88 |

      Trois conséquences pour le choix des paramètres :
      - `ValeurOption` : préférences et escompte se compensent (corrélation de −0,85 à −0,93). Seule une loi a priori tirée de la littérature, ou un escompte fixé, les sépare. `aversion` et `allocation_chomage` sont à laisser fixes.
      - `HasardCale` : les trois classes de décote, le taux plein et la surcote suffisent presque ; l'effet après 67 ans ne se voit pas.
      - Sorties d'emploi des seniors : `engine.labour.age_multiplier` multiplie toutes les transitions, entrées **et** sorties d'emploi (`carriere.hpp`), d'où son faible effet, et il change aussi les carrières d'avant 2020, qui suivent la même loi. Un levier propre aux sorties après 55 ans manque sans doute au moteur : à décider au début de la tâche 14.
    - **Défauts volontaires** : 25 essayés, 24 détectés du premier coup. Le dernier, un filtre qui mêle des lignes de calage et de validation, l'est depuis l'ajout d'un test.
    - **Reste faux ou non vérifié** :
      - la cible publiée n'a pas de bruit Monte Carlo, le modèle simulé si : les bandes sont trop larges d'autant, d'où la taille proposée ;
      - la couverture suppose que le modèle est vrai à l'erreur près ; si l'écart réel dépasse l'erreur de modèle, aucune bande ne le rattrape. `resultats.json` signale chaque moment observé hors de la bande simulée ;
      - l'analyse d'identification est locale et linéaire, un paramètre à la fois ;
      - la couverture n'a pas été mesurée à 43 000 foyers, ni à plus de quatre paramètres avec microsim ;
      - un tirage en échec n'est pas rejoué à la reprise, sauf s'il a été tué par un signal (une fois). Avec `ValeurOption`, des paramètres extrêmes peuvent ne donner aucun départ, donc des moments indéfinis : 1 tirage sur 4 600 à 1 300 foyers ;
      - la CI teste la chaîne sur un faux moteur. Le test avec le vrai (`test_moteur_reel.py`) demande `build/release/microsim` et ne tourne que sur la machine de développement.
    - **Installation** : `python3-venv` manque sur la machine ; `installer.sh` s'en passe, sans paquet système. Dépendances : numpy et pyarrow.
    - **Vérification** : aucun fichier C++ ne change, donc ni `check-full.sh` ni `clang++-19`. `scripts/check-fast.sh` et les 26 tests Python passent. La CI du commit précédent (`a7fe838`) est verte sur ses six configurations.
- [x] **13 bis. Préparation de la calibration : diagnostic** (décidée le 1er janvier 2027, après la tâche 13)
  - Motif : les paramètres de départ ne suffisent pas à rejoindre les cibles. Sur 1 800 tirages par module (population calée, 14 300 foyers, quatre paramètres, 2021-2023), les vingt plus proches gardent ces écarts moyens (`HasardCale` ; `ValeurOption`) : part de décote +15,7 et +28,9 points, part de surcote −15,6 et −16,2, emploi des femmes de 60 à 64 ans +11,7 et +12,8, des hommes +6,5 et +6,6, femmes retraitées à 61 ans −5,9 et −6,5. Calibrer maintenant ferait porter ces défauts aux paramètres.
  - **Compte rendu** (1er janvier 2027) : **les inaptes et les ex-invalides pèsent beaucoup, la tâche 13 ter est recommandée avant la calibration.** Les sorties d'emploi des seniors sont l'autre cause majeure ; le nouveau levier `engine.sorties_seniors` les corrige. Même avec les deux, une douzaine de moments sur 25 restent hors de leur tolérance de trois points, surtout à 60, 61 et 62 ans, en décote et en surcote : une partie vient du champ des cibles, pas du modèle. Aucune cible, aucune tolérance et aucun paramètre de départ n'a changé. Sources : [sources-J5.md](sources-J5.md), § 16.
    - **Méthode** : trois banques de tirages à 14 300 foyers calés (480 et 598 tirages de `HasardCale` sans et avec le levier, 479 de `ValeurOption` avec), lois a priori larges. Pour chaque cause, le meilleur réglage est cherché sur une approximation quadratique des 25 moments, puis **vraiment simulé** à 43 000 foyers avec trois graines. Distance : somme des carrés des écarts, rapportés aux tolérances. Les inaptes, les ex-invalides et les régimes absents sont **ajoutés après la simulation**, sans code dans le moteur.
    - **Poids des causes**, `HasardCale`, chaque colonne ajoutant une cause à la précédente, réglages refaits à chaque fois. Écarts en points :

      | Moment (moyenne 2021-2023) | Cible | Tolérance | Départs seuls | + levier d'emploi | + inaptes et ex-invalides | + régimes absents | Avec la 13 ter et le levier |
      | :- | -: | -: | -: | -: | -: | -: | :- |
      | Femmes retraitées, 60 ans | 10,6 | 3 | −5,9 | −6,4 | −6,6 | −6,1 | hors d'atteinte |
      | 61 ans | 16,3 | 3 | −6,8 | −7,7 | −7,9 | −7,2 | hors d'atteinte |
      | 62 ans | 55,6 | 3 | −5,2 | −8,6 | −6,1 | −7,0 | hors d'atteinte |
      | 63 ans | 69,9 | 3 | +2,1 | +3,5 | +3,1 | +2,5 | à la limite |
      | 64 ans | 76,3 | 3 | +3,8 | +5,2 | +4,8 | +4,3 | manqué de peu |
      | 65, 66 et 67 ans | 81,1 à 95,2 | 3 | +0,6 à +4,2 | −2,1 à +2,9 | −0,6 à +2,6 | −1,0 à +2,1 | atteint |
      | Hommes retraités, 60 ans | 21,3 | 3 | −4,1 | −7,3 | −7,9 | −2,9 | champ de la cible |
      | 61 ans | 31,6 | 3 | −2,9 | −4,4 | −4,6 | +1,0 | champ de la cible |
      | 62 ans | 62,7 | 3 | −12,7 | −13,7 | −11,0 | −9,1 | hors d'atteinte |
      | 63 ans | 75,6 | 3 | −4,0 | −2,9 | −4,4 | −3,8 | manqué de peu |
      | 64 et 65 ans | 80,8 et 86,3 | 3 | −1,4 et −3,2 | +0,1 et −3,2 | −1,2 et −2,9 | −0,9 et −2,9 | atteint |
      | 66 ans | 90,7 | 3 | −3,9 | −6,2 | −4,7 | −4,7 | manqué de peu |
      | 67 ans | 97,3 | 3 | +1,8 | +0,4 | +0,4 | −0,1 | atteint |
      | Emploi, 55-59 ans, femmes et hommes | 73,8 et 78,6 | 2 | +2,7 et +1,4 | −1,1 et −1,3 | −0,8 et −0,7 | −1,0 et −0,6 | atteint |
      | Emploi, 60-64 ans, femmes | 36,8 | 2 | **+11,5** | −0,6 | −1,2 | −0,8 | atteint par le levier |
      | Emploi, 60-64 ans, hommes | 37,0 | 2 | **+6,4** | −0,8 | 0,0 | 0,0 | atteint par le levier |
      | Emploi, 65-69 ans, femmes et hommes | 8,4 et 11,1 | 2 | +3,8 et +1,1 | +2,3 et +0,2 | +2,0 et +0,3 | +2,1 et +0,3 | à la limite ; atteint |
      | Carrières longues | 20,2 | 3 | −2,2 | −3,1 | −1,3 | −1,2 | atteint |
      | **Décote** | 14,7 | 3 | **+14,2** | +12,5 | **+6,3** | +5,3 | hors d'atteinte |
      | **Surcote** | 18,8 | 3 | **−18,8** | −11,6 | −10,0 | −7,3 | hors d'atteinte |
      | **Distance** | | | **154** | **96** | **66** | **45** | |
      | Moments hors tolérance, sur 25 | | | 16 | 14 | 13 | 10 | |

      `ValeurOption` : distance de 222 avec le levier, 175 avec les inaptes et ex-invalides en plus (14, puis 12 moments hors tolérance). Les retraités de 62 à 65 ans sont bien placés, mais la décote reste à +37, puis +23 points.
    - **Ce que chaque cause explique**, et d'où elle vient :
      1. **Emploi des seniors : le modèle.** La part en emploi des non-retraités reste vers 78 % de 52 à 62 ans ; l'Insee la fait baisser de 82 % à 55 ans à 67 % à 61 ans. Cause de presque tout l'écart d'emploi à 60-64 ans. Corrigé par le levier.
      2. **Inaptes et ex-invalides : le modèle** (EAD-006). Environ 16 % des départs du régime général, surtout à 62 ans et sans décote. Détail plus bas.
      3. **Régimes absents : le champ.** La cible du COR couvre tous les régimes. Militaires, SNCF, industries électriques et gazières, RATP, mines et marins font 6,0 % des hommes de 60 ans et 6,5 % à 61 ans : tout l'écart à ces âges. Moins de 1 % des femmes. Après 62 ans, la part de ceux qui n'ont pas encore de pension d'un régime du modèle est **supposée** (40 % à 62 ans).
      4. **Résidents à l'étranger : le champ.** Comptés au numérateur du COR (7,9 % des retraités hommes, 3,3 % des femmes). Au plus 5 points à 62 ans pour les hommes, 1,8 pour les femmes : borne, car le dénominateur du COR n'a pas été trouvé. Avec elle, la distance tombe encore d'un tiers.
      5. **Règle de départ : le modèle.** Même si chacun part dès le taux plein, 47 % des hommes sont retraités à 62 ans, pour 62,7 % publiés, et la surcote tombe à 0,3 %. Une surcote juste demande d'attendre, donc 40 % de retraités à 62 ans. **Aucun réglage ne donne les deux.** Trois risques de décote au lieu d'un seul, comme dans les tirages de la tâche 13, gagnent peu. Dans `ValeurOption`, la préférence pour l'inactivité qu'il faut pour remplir la cible à 62 ans fait partir avec une forte décote : écart propre au module.
      6. **Durées validées : peu.** Génération 1953, carrière complète : femmes 58,5 % pour 57,3 % publiés, hommes 66,7 % pour 70 %. La cible à 62 ans y perdrait environ 2,5 points chez les hommes (règle de trois). Le modèle dépend pourtant beaucoup des 14 % de carrières commencées après 23 ans : sans elles, hors calage, 6 à 9 points de retraités de plus de 62 à 65 ans et 4,2 points de décote en moins. Ces carrières sont fondées sur l'EIC 2017 ; leurs trimestres étrangers, qui comptent souvent pour le taux plein, sont absents.
      7. **Femmes à 60 et 61 ans : le modèle.** À 60 ans, il manque 1,7 point à la CNRACL, 0,9 à l'État, 1,7 au régime général ; à 61 ans, 4,7 au régime général, donc des carrières longues de femmes. Les hommes en ont trop (28,2 % à 61 ans, pour 24,2 %). Cause non cherchée.
      8. **Arrivées après 2020 : rien**, au plus 0,6 point. **Indépendants et agriculteurs** : compris dans les flux de la CNAV ou presque tous retraités de la CNAV aussi ; effet non mesuré sur la décote.
    - **Cibles à discuter**, sans rien changer :
      - `part_decote_rg` et `part_surcote_rg` retirent les inaptes de leur dénominateur, mais **gardent les ex-invalides**. Sans ces derniers, la décote de 2021 vaudrait 16,0 % au lieu de 14,3 %. Avec la 13 ter, le modèle pourra suivre exactement la définition publiée : c'est préférable à une nouvelle cible ;
      - `taux_retraites` : le modèle ne peut pas atteindre la cible des hommes à 60 et 61 ans. Propositions : retirer de la cible la part des régimes absents, lue dans l'EACR, ou élargir la tolérance à ces deux âges. **Tranché le 1er janvier 2027 : retirer la part des régimes absents (tâche 13 ter).**
    - **Poids des inaptes et ex-invalides**, effet sur chaque moment à paramètres constants (18 tirages, points). Bas : effectif réduit de 13 %, pris parmi les personnes sans emploi. Haut : effectif entier, et 65 % hors emploi dès 55 ans.

      | Moment | Inaptes seuls, bas à haut | Ex-invalides seuls | Les deux, bas à haut | Tolérance |
      | :- | -: | -: | -: | -: |
      | Retraités à 62 ans, femmes | **+3,1 à +3,6** | **+3,2** | **+5,9 à +6,8** | 3 |
      | Retraités à 62 ans, hommes | +2,7 à **+3,1** | **+3,2** | **+5,8 à +6,6** | 3 |
      | 63 ans, femmes | **+3,1 à +3,4** | +2,1 | **+5,2 à +5,6** | 3 |
      | 63 ans, hommes | +2,6 à +2,8 | +1,9 | **+4,4 à +4,7** | 3 |
      | 64 ans, puis 65, puis 66 | | | +2,4 à **+4,8**, +0,9 à **+3,8**, +0,5 à +1,9 | 3 |
      | 60, 61 et 67 ans | 0 | 0 | 0 | 3 |
      | Emploi à 55-59 ans | 0 | 0 | 0 à **−2,1** | 2 |
      | Emploi à 60-64 ans | | | −0,4 à **−6,2** | 2 |
      | Emploi à 65-69 ans | | | −0,2 à −1,4 | 2 |
      | Carrières longues | | | −0,3 à +1,3 | 3 |
      | Décote | −1,5 à −1,6 | −2,1 | **−3,6 à −3,9** | 3 |
      | Surcote | +0,1 à +0,4 | −1,7 | −0,7 à −1,7 | 3 |

      Les deux seuils fixés sont franchis : des moments bougent de plus que leur tolérance, et l'écart de décote baisse de moitié une fois les paramètres réajustés (+12,5 à +6,3), bien plus du quart. Les inaptes seuls suffisent à passer le premier ; les ex-invalides comptent autant. **ASPA** (hors des moments de calage) : il manque environ 190 000 allocataires sur 635 000 en 2020 ; 64 670 allocataires ont moins de 65 ans (2025), et 59 % de ceux de la génération 1953 sont inaptes ou ex-invalides.
    - **Levier `engine.sorties_seniors`** ([scenarios.md](scenarios.md)) : multiplicateur des sorties d'emploi vers un état sans emploi, par sexe, à 55-59 ans et à partir de 60 ans ; à partir de T0 seulement ; neutre à 1. Au mieux : hommes 1,5 et 6 ; femmes 1,8 et 9. Effet, 43 000 foyers, `HasardCale` par défaut :

      | | Femmes | Hommes |
      | :- | -: | -: |
      | Emploi à 55-59 ans | −3,9 points | −1,8 |
      | Emploi à 60-64 ans | −14,8 | −7,9 |
      | Emploi à 65-69 ans | −2,3 | −1,4 |
      | Trimestres validés au départ (2021-2023) | −0,45 | −0,31 |
      | Retraités à chaque âge | −0,7 au plus | −1,0 au plus |

      À la valeur neutre, 33 tables (trois modules, 43 000 foyers, 2020-2023) sont identiques, à l'empreinte du scénario près. Golden : deux lignes ajoutées au schéma.
      Un multiplicateur de 6 à 9 est très fort : il dit que le risque de sortie du modèle à 60 ans est bien trop faible, ou que trop de gens retrouvent un emploi. À 65-69 ans, l'excès chez les femmes vient des emplois de retraité (7,7 points d'emploi), que la tâche 14 règle hors de l'ABC.
    - **Statut de cadre, variante « et diplôme du supérieur »** (EAD-080), `reference.toml`, 43 000 foyers, `TauxPlein`. Mesure seulement, la règle ne change pas :

      | Écart à la règle en vigueur | 2020 | 2026 | 2040 | Cumul 2020-2070 |
      | :- | -: | -: | -: | -: |
      | Pensions Agirc-Arrco, variante | **−4,5 %** | −3,5 % | −1,4 % | **−1,0 %** |
      | Toutes pensions, variante | −1,5 % | −1,1 % | −0,4 % | −0,3 % |
      | Pensions Agirc-Arrco, personne n'est cadre | −11,6 % | −10,2 % | −6,0 % | −3,7 % |

      Pension moyenne de 2020 : hommes 1 844 puis 1 805 € ; femmes 1 245 puis 1 236 €. Aucun moment `calage_abc` ne porte sur une pension : la calibration ne dépend pas de ce choix. Dans `base-calee.toml`, le calage sur les pensions reprend l'effet : −1,4 % à l'Agirc-Arrco en 2020, −0,1 % en tout, moyennes inchangées à 2 € près. Recommandation : garder la règle en vigueur, sans presser.
    - **À corriger avant la calibration**, par gain et par coût :
      1. inaptes et ex-invalides : tâche 13 ter, une session. Distance de 96 à 66 ;
      2. cible des retraités hommes à 60 et 61 ans : décision de l'utilisateur, aucun code. Distance de 66 à 45 ;
      3. décote de `ValeurOption` : aucun paramètre ne la corrige. Propositions : calibrer `HasardCale` d'abord et garder l'écart dans `ValeurOption`, ou ajouter un coût fixe à partir avec décote, à décider avant la tâche 14.
    - **Écarts assumés** : surcote, retraités à 62 ans, femmes à 60 et 61 ans, résidents à l'étranger, trimestres étrangers.
    - **Défauts volontaires** : sept essayés sur le levier (absent, âge décalé d'un an, sexes inversés, changements d'emploi multipliés, appliqué deux fois, contrôles retirés, âge figé au début de l'épisode), sept détectés, puis retirés.
    - **Reste faux ou non vérifié** :
      - les inaptes et ex-invalides ont été ajoutés après coup : leur emploi, leurs salaires et la réaction des autres départs ne sont pas simulés ;
      - l'approximation se trompe de 2 à 5 points sur le pire moment : seuls les écarts simulés sont donnés ;
      - dénominateur du taux de retraités du COR, part des régimes absents après 62 ans, et diplôme des inaptes (chiffre exposé, non lu) ;
      - « personne n'est cadre » vaut −11,6 % en 2020, pour −28,3 % au registre après la tâche 7 : différence non expliquée, sans doute les salaires de la tâche 10 bis ;
      - **lignes de validation vues** : un filtre mal écrit a affiché une fois des lignes `validation` de `moments.csv` (taux de retraités, âge conjoncturel et pension relative de 2024, emploi de 2024 et 2025, quelques parts de 2021 à la fonction publique). Elles n'ont servi à rien choisir ni régler ; les extractions suivantes ne lisent que `calage_abc`.
    - **Temps** : `TauxPlein`, 10⁵ personnes vivantes, 2020-2070, backend natif, 1 thread : 16,75 s (16,62 à 16,99), garde-fou de 20 s tenu.
    - **Vérification** : `scripts/check-full.sh` n'est pas passé d'une traite. Vert en `dev` (820 tests), il s'est arrêté en `tsan` à 694 tests sur 696 : deux tests du levier, sans l'étiquette `[omp]`, y donnaient de fausses courses avec GCC (`tests/CMakeLists.txt`). Étiquettes ajoutées (`9f5b431`, seul changement), puis étapes suivantes lancées à part : `release` 824 sur 824, Clerk sans échec dans les deux modes, et les tests du levier rejoués en `dev` et `tsan`. Avec Clang, ces deux tests ne tournent sous TSan qu'en CI. 26 tests Python et `clang++-19 -fsyntax-only` verts. CI de `a2f737c` : verte sur ses sept travaux.
- [x] **13 ter. Inaptes au travail et ex-invalides** (recommandée par la tâche 13 bis ; décision de l'utilisateur, 1er janvier 2027 : à faire s'ils pèsent beaucoup)
  - **Compte rendu** (2 janvier 2027) : **les inaptes et les ex-invalides sont dans le modèle, et le moteur se rapproche nettement des cibles.** Au meilleur réglage simulé de `HasardCale`, la distance passe de 112 à 38, et les moments hors tolérance de 10 à 8 sur 25. La décote, principal écart, passe de +15,2 à +2,4 points.
    - **Ce qui est codé** (EAD-006, EAD-035, EAD-079, EAD-091, EAD-092 ; [sources-J5.md](sources-J5.md), § 7 et 17) :
      1. état et début, tirés une fois par personne, avant comme après T0 ;
      2. carrière des deux groupes, l'accès à l'emploi des autres étant recalculé pour tenir les taux d'emploi d'ensemble ;
      3. droit, en Catala et en natif : taux plein sans la durée, 62 ans depuis septembre 2023, ASPA dès cet âge ;
      4. départ fixé avant les modules, donc le même sous les trois : d'office pour un invalide sans emploi, au terme d'un délai tiré pour un inapte ;
      5. moments du régime général sans les inaptes, dans la seule définition qui existe (`calibration/microsim_abc/moments.py`) ;
      6. cible des hommes à 60 et 61 ans sans les régimes absents.
    - **Interrupteur** : `engine.labour.inaptitude.active = false` rend les sorties d'avant, aux colonnes ajoutées et à l'empreinte du scénario près (vérifié : 14 fichiers sur 14 identiques, de 2020 à 2070, `reference.toml` avec `TauxPlein` et `base-calee.toml` avec `HasardCale`).
    - **Parts, âges et durées** (base calée, 10⁵ personnes, départs du régime général de 2021 à 2023, 2 815 pensions) :

      | | Source | Modèle |
      | :- | -: | -: |
      | Inaptes, part des départs | 7,7 à 7,8 % | 8,2 % |
      | Ex-invalides, part des départs | 8,1 à 8,8 % | 9,6 % |
      | Femmes parmi les inaptes ; parmi les ex-invalides | 57 % ; 55 % | 54 % ; 61 % |
      | Inaptes partis à 62 ans ; 63 ; 64 ; 65 ; 66 | 68,9 ; 16,9 ; 5,7 ; 5,4 ; 3,0 % | 75,3 ; 16,0 ; 1,7 ; 2,6 ; 1,3 % |
      | Ex-invalides partis à 62 ans | 91 % | 94 % |
      | Durées validées et cotisées | | à un ou deux ans près, sauf 2 à 4 ans cotisés de trop chez les inaptes (§ 17) |

      Effectif de 231 inaptes : l'écart à 62 ans (± 3 points) n'est pas loin du hasard.
    - **Emploi et calage** : taux d'emploi par sexe et âge inchangés (+0,2 point en moyenne pour les hommes, 0,0 pour les femmes, 1,2 au plus). Moments `calage_population` hors tolérance, sur 36 : 20 puis 18 sur `reference.toml`, 9 puis 8 sur `base-calee.toml`.
    - **ASPA** (base calée, `TauxPlein`) :

      | | Publié | Avant | Après |
      | :- | -: | -: | -: |
      | Allocataires, fin 2020 | 635 000 | 415 000 | 428 000 |
      | Allocataires, fin 2025 | | 514 000 | 522 000 |
      | dont moins de 65 ans, fin 2025 | 64 670 | 0 | 18 000 |
      | Part des 65 ans et plus, fin 2020 | 4,2 % | 3,0 % | 3,0 % |
      | Part des inaptes, générations 1950 à 1955 (publié : 1953) | 33,2 % | | 10,6 % |
      | Part des ex-invalides, idem | 6,9 % | | 4,0 % |

      **L'ASPA reste trop rare.** Les inaptes du modèle ont encore de trop bonnes pensions : trop d'années cotisées, et salaires de tout le monde. Les taux de non-recours leur sont appliqués sans correction, alors qu'ils renoncent moins. L'allocataire de l'AAH, souvent sans pension, est absent.
    - **Effet sur les 25 moments, à paramètres constants** (18 tirages a priori de `HasardCale`, 14 300 foyers, moyennes de 2021 à 2023, erreur type de 0,2 à 0,8) :

      | Moment | Annoncé par la tâche 13 bis | Mesuré |
      | :- | -: | -: |
      | Retraités à 62 ans, femmes ; hommes | +5,9 à +6,8 ; +5,8 à +6,6 | **+8,2 ; +9,0** |
      | 63 ans | +5,2 à +5,6 ; +4,4 à +4,7 | +9,0 ; +8,0 |
      | 64 ans | +2,4 à +4,8 | +8,2 ; +7,5 |
      | 65 ans | +0,9 à +3,8 | +6,5 ; +5,2 |
      | 66 ans | +0,5 à +1,9 | +3,8 ; +3,3 |
      | 60 et 61 ans | 0 | −0,4 à +1,4 |
      | Emploi, 55-59 ans | 0 à −2,1 | +0,1 ; +0,7 |
      | Emploi, 60-64 ans | −0,4 à −6,2 | −0,7 ; −1,3 |
      | Carrières longues | −0,3 à +1,3 | +1,3 |
      | Décote | −3,4 à −3,9 | **−6,7** |
      | Surcote | | +0,6 |

      **Pourquoi plus qu'annoncé** : l'annonce changeait le départ des seuls inaptes et ex-invalides. Ici, le taux d'emploi d'ensemble est tenu, donc les autres travaillent davantage, valident plus et atteignent plus tôt le taux plein. Mêmes personnes avec et sans l'interrupteur (`reference.toml`, 10⁵ personnes), retraités à 62 ans :

      | Points | Inaptes | Ex-invalides | **Autres** | Total |
      | :- | -: | -: | -: | -: |
      | Femmes | +1,6 | +4,0 | **+3,4** | +8,9 |
      | Hommes | +0,7 | +2,9 | **+6,1** | +9,7 |

      Les deux groupes seuls donnent un peu moins que l'annonce (+5,6 et +3,6) : sans le dispositif, 38 à 53 % d'entre eux étaient déjà partis. Même partage pour la décote : 18,5 à 0 % chez les ex-invalides, 14,3 à 12,6 % chez les autres.
    - **Meilleur réglage simulé** (43 000 foyers calés, trois graines ; réglage cherché sur un émulateur, 520 tirages de `HasardCale` et 420 de `ValeurOption`, puis simulé). « Avant » : moteur d'avant la tâche, à son propre meilleur réglage. Mêmes cibles, celles de l'étape 6 :

      | Moment (moyenne 2021-2023) | Cible | Tol. | `HasardCale` avant | `HasardCale` après | `ValeurOption` avant | `ValeurOption` après |
      | :- | -: | -: | -: | -: | -: | -: |
      | Retraités, femmes, 60 ans | 10,6 | 3 | **−5,0** | **−6,2** | **−6,3** | **−6,3** |
      | Retraités, femmes, 61 ans | 16,3 | 3 | **−6,6** | **−7,0** | **−8,4** | **−7,9** |
      | Retraités, femmes, 62 ans | 55,6 | 3 | **−7,7** | **−5,9** | −2,1 | −2,9 |
      | Retraités, femmes, 63 ans | 69,9 | 3 | +0,7 | +1,2 | **+3,1** | +0,8 |
      | Retraités, femmes, 64 ans | 76,3 | 3 | +1,6 | +1,4 | **+3,9** | +2,8 |
      | Retraités, femmes, 65 ans | 81,1 | 3 | −0,6 | −0,8 | **+4,1** | **+4,1** |
      | Retraités, femmes, 66 ans | 85,3 | 3 | −1,4 | −0,8 | **+4,8** | **+5,8** |
      | Retraités, femmes, 67 ans | 95,2 | 3 | **+4,0** | +2,2 | −0,7 | +0,0 |
      | Retraités, hommes, 60 ans | 16,2 | 3 | +0,5 | −2,7 | −2,3 | −1,0 |
      | Retraités, hommes, 61 ans | 25,8 | 3 | +2,4 | +2,1 | −0,2 | +1,8 |
      | Retraités, hommes, 62 ans | 62,7 | 3 | **−13,2** | **−8,9** | −1,1 | +0,9 |
      | Retraités, hommes, 63 ans | 75,6 | 3 | **−5,7** | **−3,7** | +0,7 | +0,9 |
      | Retraités, hommes, 64 ans | 80,8 | 3 | −2,0 | −0,1 | +0,6 | +2,0 |
      | Retraités, hommes, 65 ans | 86,3 | 3 | **−3,9** | −2,4 | −0,3 | +1,9 |
      | Retraités, hommes, 66 ans | 90,7 | 3 | **−5,0** | **−3,3** | +0,7 | +2,3 |
      | Retraités, hommes, 67 ans | 97,3 | 3 | +1,8 | +0,7 | −2,2 | −0,8 |
      | Emploi, femmes, 55-59 ans | 73,8 | 2 | −1,2 | −1,7 | **+5,7** | −1,6 |
      | Emploi, hommes, 55-59 ans | 78,6 | 2 | −0,7 | −1,0 | +1,8 | **−2,8** |
      | Emploi, femmes, 60-64 ans | 36,8 | 2 | −0,4 | +0,5 | +1,6 | **+4,9** |
      | Emploi, hommes, 60-64 ans | 37,0 | 2 | −1,9 | −0,5 | +0,3 | **+3,6** |
      | Emploi, femmes, 65-69 ans | 8,4 | 2 | +1,9 | **+3,2** | **+2,7** | **+3,9** |
      | Emploi, hommes, 65-69 ans | 11,1 | 2 | −0,3 | +0,0 | +0,1 | +0,3 |
      | Carrières longues | 20,2 | 3 | −1,6 | +1,1 | **−3,2** | +1,3 |
      | Décote | 14,7 | 3 | **+15,2** | +2,4 | **+39,4** | **+22,9** |
      | Surcote | 18,8 | 3 | **−18,6** | **−6,7** | **−13,4** | **−13,6** |
      | **Distance** | | | **112** | **38** | **226** | **116** |
      | **Hors tolérance, sur 25** | | | 10 | 8 | 11 | 10 |

      À réglage constant (celui d'avant), `HasardCale` passe de 112 à 78. L'annonce était de 66, ou 45 avec les régimes absents.
    - **Ce qui reste hors d'atteinte** avec `HasardCale` : femmes retraitées à 60 et 61 ans (−6 et −7 points : carrières longues et agents publics), 62 ans dans les deux sexes (−6 et −9), surcote (−7) et emploi des femmes de 65 à 69 ans (+3). Hommes de 63 et 66 ans : manqués de peu. Avec `ValeurOption`, la décote reste à +23 points : écart déjà assumé.
    - **Liste des paramètres de la tâche 14 : confirmée**, 10 pour `HasardCale` et 8 pour `ValeurOption`. Aucun paramètre des inaptes n'y entre : tous viennent des sources. Deux bornes de la loi a priori sont à élargir vers le bas, l'optimum étant posé dessus : `risque_decote` de 5 à 12 trimestres (0,0005) et `age_multiplier` à 65-66 ans (0,3).
    - **Défauts trouvés en route**, corrigés avec leur test : 62 ans d'une personne née un 29 février (Catala) ; délai du dernier groupe d'inaptes, jusqu'à 71 mois au lieu de 60 ; **inapte encore agent public**, dont la pension publique ne s'ouvre que pour carrière longue : son départ n'était pas marqué ainsi, et la simulation s'arrêtait, pour une personne sur 150 000, en 2065.
    - **Défauts volontaires**, détectés puis retirés : inapte agent public non marqué « carrière longue » (36 échecs du balayage) ; 63 ans au lieu de 62 dans le double natif (cas types et différentiel) ; ASPA des inaptes inversée en natif (cas types et différentiel) ; ex-invalides retirés du dénominateur en Python (`test_moments.py`).
    - **Temps**, 2020-2070, backend natif, 1 thread, outil du banc : `TauxPlein`, 43 000 foyers, **16,65 s** (16,62 à 16,93 ; 16,75 avant), garde-fou de 20 s tenu. `ValeurOption`, 99 779 personnes, commande entière, génération et rejeu compris : **28,1 s** (27,7 avant), objectif de 30 s tenu.
    - **Reste faux, ou non vérifié** :
      - mortalité ordinaire pour les deux groupes, parts constantes d'une génération à l'autre ;
      - retraite pour invalidité des fonctionnaires, handicap, incapacité permanente, pension d'invalidité et AAH : absents (EAD-006) ;
      - la pension publique d'un inapte garde son âge et sa décote ;
      - aucune ligne `validation` n'a été lue ; l'étape 6 a corrigé la définition de deux d'entre elles, sans regarder l'écart du modèle ;
      - **départs d'avant 2020** (EAD-057) : l'écart aux taux de retraités du COR passe de 5,9 à 7,1 points pour les femmes, de 4,0 à 4,2 pour les hommes. Les risques de `departure.passes` avaient été réglés sans départs d'office. Décision à prendre : les régler à nouveau avant la tâche 14, ou garder ;
      - pourquoi les femmes partent trop peu à 60 et 61 ans : non cherché ici.
    - **Vérification** : `dev` 837 tests, `tsan` 706, `release` 841, Clerk (interpréteur et C) et `calibration/tester.sh` verts ; `clang++-19` sans avertissement sur 44 fichiers. La première passe a trouvé deux échecs de `test_paired.cpp`, en `dev` puis en `release` ; les tests corrigés ont été rejoués, avec les 33 tests appariés en `release`, pas la suite entière. Corrections du test seul :
      - il n'admettait que les carrières longues parmi les départs d'avant l'âge légal dont la réforme change l'emploi de retraité, pas les inaptes ;
      - il ignorait la fin des révisions d'une réversion, quand elle tombe après l'horizon.
    - **Défaut antérieur, non corrigé** : `paired.cpp` compte cette fin des révisions à venir comme une différence, et date alors la divergence de l'effet de la réversion, parfois des années trop tôt (une personne sur 10⁴).
  - **Décisions de l'utilisateur**, 1er janvier 2027, après la tâche 13 bis :
    - la tâche 13 ter est faite avant la calibration ;
    - cible `taux_retraites` des hommes à 60 et 61 ans : la part publiée des régimes absents du modèle (EACR) en est retirée ; la tolérance ne change pas. Modification datée et motivée au protocole ([sources-J5.md](sources-J5.md), § 7) ;
    - décote de `ValeurOption` : `HasardCale` est calibré d'abord, l'écart de `ValeurOption` est assumé et publié ;
    - statut de cadre (EAD-080) : règle en vigueur gardée.
  - Textes et données : [sources-J5.md](sources-J5.md), § 16. Dans l'ordre :
  - **État** : une colonne de `persons`, aucun, inapte ou ex-invalide, et la date du début, tirées une fois par personne sur un flux Philox propre, pour les carrières d'avant T0 comme pour la suite.
    - Part d'une génération : inaptes 5,8 % des hommes et 6,9 % des femmes ; ex-invalides 6,4 et 7,3 %. Parts de 2021, supposées constantes.
    - Début : ex-invalides surtout après 50 ans, à partir de 40 ; autres inaptes, carrière peu remplie dès 25 ans, emploi en chute après 45.
    - Diplôme : la moitié peu ou pas diplômés (source à lire avant de coder).
  - **Carrière** : ex-invalides en `SicknessDisability` jusqu'au départ, avec trimestres assimilés ; une partie travaille encore. Autres inaptes : accès à l'emploi réduit, sorties plus fréquentes. **Le taux d'emploi de l'ensemble ne doit pas baisser** : l'accès des autres est réglé à nouveau sur les mêmes taux observés. À retrouver (EIR, génération 1953 ; Igas) : 16 et 67 % avec la durée requise, 30 et 42 ans validés, 19 et 29 ans cotisés.
  - **Droit, en Catala et en natif, avec cas types** :
    - taux plein sans la durée : L. 351-8, 2° CSS, par date d'effet ;
    - âge : âge légal jusqu'au 31 août 2023, puis 62 ans (L. 351-1-5, D. 351-1-14) ;
    - remplacement de la pension d'invalidité à cet âge (L. 341-15), sauf emploi sans demande (L. 341-16) ;
    - Agirc-Arrco : pas de minoration quand le régime général est au taux plein, règle déjà codée ;
    - ASPA dès cet âge, au lieu de 65 ans (L. 815-1, R. 815-1 ; EAD-035).
    - Hors du champ, au registre : pension d'invalidité elle-même et AAH, retraite pour invalidité des fonctionnaires, retraite anticipée pour handicap, incapacité permanente.
  - **Départ** : ex-invalides sans emploi au premier mois possible ; autres inaptes selon la répartition publiée (68 % à 62 ans, 17 % à 63, puis 5 à 6 % par an). Commun aux trois modules, et aux départs d'avant T0.
  - **Modules touchés** : générateur et calage, `Transitions`, départs et `departure.passes`, liquidation du régime général, ASPA, audit, `compare`, sorties.
  - **Moments dont le calcul change** : `part_decote_rg`, `part_surcote_rg` et `part_carriere_longue_rg` : inaptes retirés du dénominateur, ex-invalides gardés, comme la cible ; en C++ et dans `calibration/microsim_abc/moments.py`. Cibles et tolérances inchangées.
  - *Fin* : parts, âges et durées comparés aux sources ; moments `calage_population` avant et après ; ASPA avant 65 ans ; diagnostic de la 13 bis refait avec les vrais inaptes ; garde-fou de 20 s tenu.
- [ ] **14. Calibration**
  - **Paramètres proposés par la tâche 13 bis, confirmés par la 13 ter** (lois a priori de `HasardCale` à élargir vers le bas pour `risque_decote` de 5 à 12 trimestres et `age_multiplier` à 65-66 ans) :
    - communs, 4 : `engine.sorties_seniors.multiplicateur`, par sexe et tranche d'âge. Loi a priori : de 0,5 à 4 à 55-59 ans, de 0,5 à 12 ensuite ;
    - `HasardCale`, 6 de plus, soit 10 : `risque_decote` (trois classes), `risque_taux_plein`, `risque_surcote`, `age_multiplier` à 65-66 ans ;
    - `ValeurOption`, 4 de plus, soit 8 : `preference_mediane` des hommes et des femmes, `escompte` (loi a priori étroite, tirée de la littérature), `hausse_preference` ;
    - laissés fixes, car les moments n'en disent presque rien : `aversion`, `allocation_chomage`, `preference_premier_centile`, `age_multiplier` après 67 ans.
  - Douze paramètres au plus : `HasardCale`, `ValeurOption`, sorties d'emploi des seniors. Tirages à 10⁵ personnes (43 000 foyers calés) et erreur de modèle d'une demi-tolérance, retenus le 1er janvier 2027. Tout le reste vient directement des sources. Une calibration par module de départ.
  - **Hors ABC** : reprise d'emploi des retraités et propension à la retraite progressive, réglées directement sur la DREES une fois la population calée (EAD-058, EAD-065). Le total et les âges des cumulants étaient incompatibles en J4 bis, trois quarts des retraités ayant 70 ans ou plus.
  - Lois a priori de `ValeurOption` tirées de la littérature. Point de départ : le calibrage du modèle de Stock et Wise publié par Bachelet, Beffy et Blanchet (*Économie et Statistique* n° 441-442, 2011). Préférence pour l'inactivité à 60 ans de médiane 1,5 (hommes) et 1,8 (femmes), en hausse de 1 % par an ; dépréciation du futur de médiane 20 % ; substituabilité de 0,5. Ce sont des valeurs **calibrées, pas estimées** : les lois a priori restent larges. Les estimations de Mahieu et Blanchet les compléteraient ([Documents](#documents)).
  - *Fin* : moments de calage dans leur tolérance ; moments de validation publiés, échecs compris ; tirages a posteriori versionnés, avec les empreintes du code et des cibles.
- [ ] **15. Projections avec incertitude**
  - K tirages a posteriori × R réplications, avec `run` et `compare`, dont les `--set` s'appliquent déjà aux deux scénarios.
  - Variance décomposée : incertitude des paramètres d'un côté, Monte Carlo de l'autre.
  - *Fin* : les cinq contrefactuels du dépôt (`aod_plus_1an`, `reversion_sans_plafond`, `mico_releve`, `fp_traitement_reference`, `cumul_anciennes_regles`) rejoués avec leurs bandes, par génération, sexe et décile ; `HasardCale` et `ValeurOption` comparés ; écarts au COR expliqués.
- [ ] **16. Mesures et clôture**
  - Étape `j5` de `scripts/bench-catala.sh`, `docs/mesures-catala-J5.md`, critères de J1 réappliqués.
  - Registre relu en entier ; SPEC.md, CLAUDE.md, [scenarios.md](scenarios.md) et `legislation/README.md` à jour ; bilan et suites pour J6.
  - *Fin* : critère du jalon vérifié point par point, `scripts/check-full.sh` et CI verts.

## Documents

Mis à jour à la tâche 1, le 28/12/2026. « Lu » : fichiers ouverts, adresses exactes dans [sources-J5.md](sources-J5.md), § 1. « Accessible » : l'adresse répond, contenu non lu.

| Source | Usage | Accès |
| :- | :- | :- |
| Insee, [hypothèses de mortalité](https://www.insee.fr/fr/statistiques/fichier/8990899/hyp_mortalite.xlsx) et [autres scénarios](https://www.insee.fr/fr/statistiques/8990858) | tâches 8 et 10 | lu ; repris dans `params/cibles/` |
| DREES, [données ouvertes](https://data.drees.solidarites-sante.gouv.fr/) (EACR, EIR, EIC, minimum vieillesse) et [panorama 2026](https://www.vie-publique.fr/files/rapport/pdf/305111.pdf) | tâches 7, 9, 12 et 14 | lu ; repris dans `params/cibles/` |
| COR (rapport de juin 2026), base LEGI, DGAFP | tâches 1, 4 et 15 | lu |
| [*Économie et Statistique* n° 441-442](https://www.insee.fr/fr/statistiques/fichier/1377519/ES441G.pdf) ; [COR, 25/01/2012, document n° 4](https://www.cor-retraites.fr/sites/default/files/2019-06/doc-1624.pdf) | tâches 11 et 14 | accessible |
| Circulaires et barèmes de la CNAV | tâches 0, 2 et 3 | lu : barèmes en JSON, coefficients de 1949 à 2026 ([sources-J5.md](sources-J5.md), § 1 et 2) |
| Agirc-Arrco : taux, salaires de référence et valeurs du point avant 2019 | tâche 5 | **lus** dans les barèmes du COR et de l'IPP ([sources-J5.md](sources-J5.md), § 5) ; convention de 1947 et accord de 1961 pas lus en entier |
| Barèmes de l'IPP | tâches 2 à 5 | **lus** : dépôt YAML public sur GitLab, licence ouverte ([sources-J5.md](sources-J5.md), § 1). Rien à fournir |
| Mahieu et Blanchet, « Estimating Models of Retirement Behavior on French Data » (NBER, c10702) | tâche 14, utile sans être bloquant | refusé (403) : à fournir par l'utilisateur |

**Fournir un document** : le déposer dans `~/microsim-documents/`, hors du dépôt, qui est public. Garder le fichier d'origine (PDF, xlsx ou csv, pas de capture d'écran), et indiquer l'adresse et la date de téléchargement. Seules les valeurs reprises et leur référence entrent dans le dépôt, jamais le document.

## Au registre des écarts

À inscrire dans le commit qui crée l'écart : règles de 1983 appliquées aux pensions plus anciennes ; statut de cadre imputé ; émigration, carrière étrangère et condition de résidence ; anticipation parfaite du droit de référence ; réversion, ASPA, emploi après le départ et retraite progressive absents de la valeur d'option ; non-recours imputé. Nouveaux écarts à partir de EAD-067. EAD-001, 011, 015, 035, 039, 057, 058, 062 et 065 sont à réviser.

## Hors de J5

Réaction de l'emploi des retraités et de la retraite progressive aux règles, patrimoine, santé et invalidité, émigration individuelle, contractuels et Ircantec, indépendants, règles de réversion d'avant 2014, bouclage macroéconomique, interface web (J6).

**Inaptes au travail** : la tâche 13 bis montre qu'ils pèsent beaucoup dans la calibration. Ils passent avant elle, à la tâche 13 ter ; rien n'est à prévoir après J5, sauf ce que son cadrage met hors du champ.

## Risques

| Risque | Parade |
| :- | :- |
| Lot A trop long (textes anciens, trois régimes) | clôture J5-A ; un cas type par période, le reste au registre |
| Cible introuvable ou mal définie | tranché à la tâche 1 : toutes les cibles retenues sont lues ; celles qui ont été écartées sont motivées dans [sources-J5.md](sources-J5.md), § 7 |
| Surajustement | moments de validation figés d'avance ; douze paramètres au plus |
| Poids de calage extrêmes | générateur amélioré d'abord (tâche 7) ; rapports de poids bornés |
| Écart de golden illisible | tâches 2 à 6 : un commit par cause ; calage désactivé par défaut |
| Catala et natif divergents | même commit, différentiel exact |
| Temps et mémoire (7,6 Go de RAM) | ABC à 10⁴ personnes et horizon court ; une session par tâche, `-j4` |
| Garde-fou de 20 s (`TauxPlein`) : il reste 3,7 s depuis la tâche 8 bis (16,3 s), et la tâche 10 ajoute des personnes | temps relevé à chaque tâche, sans optimiser tant qu'il est tenu ; la prochaine économie est dans le moteur, à la préparation des lots ([mesures-catala-J4bis.md](mesures-catala-J4bis.md), § 4) |
| Jalon plus long que J4 bis (environ 38 h pour 12 tâches, dont 85 % d'attente des outils) | règle de travail n° 3 ; clôture J5-A |

## Vérification

À chaque tâche :

1. `scripts/check-fast.sh`, puis les tests `[long]` et `[slow]` du domaine touché ;
2. `./build/dev/tests/microsim_tests "[golden]"`, avec `scripts/regen-golden.sh` seulement si la tâche change les sorties ;
3. tests Clerk (`legislation/README.md`) et cas types C++ (skill `cas-type`) ; tests de `calibration/` à partir de la tâche 13 ;
4. un défaut volontaire par règle nouvelle, pour prouver que le test le détecte ;
5. `scripts/check-full.sh`, une fois, à la clôture ; puis push sur la pull request en brouillon et lecture de la CI.

De bout en bout à la tâche 15 : population calée, référence et réforme avec audit par recalcul sans écart, `compare` sur les tirages a posteriori, puis lecture de trois trajectoires : deux polypensionnés, l'un parti avant 2020 et l'autre après, et un départ pour carrière longue d'avant 2020.
