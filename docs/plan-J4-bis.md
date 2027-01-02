# Plan du jalon J4 bis : transitions emploi-retraite

Référence : SPEC.md § 13. Une tâche correspond à une session Claude Code : `/clear` entre deux tâches. Jalon précédent : [plan-J4.md](plan-J4.md), clos. Jalon suivant : J5, dont le brouillon est sur la branche `claude/plan-j5`.

## Contexte

Aujourd'hui, la retraite est un état absorbant (EAD-007) et personne ne part au régime général avant l'âge légal (EAD-005). Trois mécanismes manquent :

- **Carrières longues** : 25 % des retraités nés en 1957, environ un nouveau retraité du régime général sur cinq en 2024 (DREES 2026).
- **Cumul emploi-retraite** : 619 000 personnes en 2024, soit 4,2 % des retraités de 55 ans ou plus. La LFSS 2026 (art. 102) en change les règles pour les premières pensions prenant effet dès le 1/1/2027.
- **Retraite progressive** : 42 440 personnes fin 2024. Elle est ouverte à 60 ans depuis le 1/9/2025.

Le brouillon de J5 suppose les trois présents dans le modèle avant le calage, qui n'est fait qu'une fois.

**Résultat attendu** : une personne peut partir avant l'âge légal pour carrière longue, retravailler après son départ, voir sa pension réduite, obtenir une seconde pension, ou réduire son activité avec une fraction de pension. Des cas types calculés à la main le prouvent.

**Critère de fin du jalon** :

1. cas types des trois dispositifs, en Catala et en C++ ;
2. EAD-005 levé pour les carrières longues, EAD-007 réduit aux écarts nommés ;
3. contrefactuel apparié : anciennes règles de cumul maintenues après 2027 ;
4. garde-fou de 20 s tenu.

**Une tâche est close** aux mêmes quatre conditions qu'en J4 : critère de fin prouvé ; `scripts/check-full.sh`, puis la CI ; golden régénéré et expliqué si les sorties changent ; plan mis à jour.

## Décisions prises avant de commencer

Validées avec le plan, le 25/12/2026.

| Sujet | Choix | Raison |
| :- | :- | :- |
| Périmètre | les trois dispositifs, carrières longues comprises | le plan de J5 en dépend |
| Règles de cumul | anciennes **et** nouvelles, selon la date de la première pension de base | les retraités d'avant 2027 gardent les anciennes à vie ; elles servent aussi de contrefactuel |
| Comportements | probabilités exogènes, paramétrées dans le scénario, sans réaction à la réduction de pension | pas de donnée pour l'estimer avant J5 ; le contrefactuel mesure donc un **effet mécanique** |
| Contrefactuel | anciennes règles de cumul maintenues après 2027 | réforme réelle, et critère net : aucune date ni aucun épisode ne doit changer |
| Garde-fou de temps | 20 s au lieu de 15 s | décision du plan J5 qui vaut aussi ici ; 12,79 s à la fin de J4 |
| Emploi après le départ | épisodes ordinaires, après un épisode `Retirement`, et colonne `persons::DateDepart` | le bilan et les salaires marchent sans code nouveau ; seule la lecture « dernier épisode = retraite » devient fausse |
| Nature de cet emploi | secteur privé seulement | pas de droits publics nouveaux. **Corrigé à la tâche 1** : le plafond de L. 85 CPCMR s'applique quand même aux pensions publiques civiles d'avant 2027, quel que soit l'employeur (L. 84, al. 2) |
| Droits après le départ | aucun, sauf en cumul intégral, dans une table à part `DroitsCumul` | L. 161-22-1 ; la première pension, le SAM et l'audit ne les lisent jamais |
| Réduction | table `ReductionsCumul`, une ligne par personne et par année ; `MonthlyAmount` reste le montant **dû** | la pension n'est pas réécrite ; servi = dû − réduction |
| Année de la réduction | celle du revenu | le droit la récupère sur les 12 mois suivants, au plus un tiers par mois : écart à inscrire |
| Nouvelles pensions | `PensionKind::Progressive = 3` et `NouvellePension = 4` | la clé (personne, régime, type, origine) reste unique |
| Quotité de travail | nouveau type fort `Quotite`, colonne d'`episodes`, 100 % par défaut | nécessaire à la retraite progressive et au salaire du cumul |
| Retraite progressive | effets à partir du 1/1/2026 seulement | évite trois jeux de conditions d'âge pour très peu de personnes |
| Ancien agent actif en emploi privé (EAD-044) | ne demande plus sa pension publique avant l'âge légal | dès 2027 elle serait réduite de 100 % du salaire ; aujourd'hui le modèle lui fait quitter son emploi |

## Droit applicable (lu dans LEGI le 25/12/2026)

**Carrières longues** : L. 351-1-1, D. 351-1-1 à -3 CSS ; L. 25 bis, D. 16-1 à -3 CPCMR.

- Durée **cotisée** tous régimes au moins égale à la durée requise ; taux plein d'office. Âge abaissé à 58, 60, 62 ou 63 ans pour un début avant 16, 18, 20 ou 21 ans.
- Début d'activité : 5 trimestres à la fin de l'année du 16e, 18e, 20e ou 21e anniversaire, 4 pour une naissance au dernier trimestre.
- Table transitoire « avant 20 ans » par génération (1961 à 1970), différente avant et après le 1/9/2026.
- Réputés cotisés : 4 trimestres de chômage indemnisé au plus ; 2 trimestres pour enfants dès le 1/9/2026.
- Ajout de la tâche 1 : effets avant le 1/9/2023, durée requise de la rédaction de 2014 (168 trimestres pour 1961-1963), plus 8 pour un départ avant 60 ans ; clause de sauvegarde pour les nés du 1/9/1961 au 31/12/1963 (décret n° 2023-436, art. 8).

**Cumul, première pension dès le 1/1/2027** : L. 161-22 et suivants, D. 161-2-5 à -21 CSS ; L. 84 CPCMR.

| Âge | Réduction | Nouveaux droits |
| :- | :- | :- |
| avant l'âge légal | 100 % du revenu | non |
| de l'âge légal à 67 ans | 50 % du revenu au-delà de 7 000 € par an (2027, indexé sur le PASS) | non |
| dès 67 ans | aucune | seconde pension, sans plafond |

- La réduction porte sur les pensions propres : base d'abord, complémentaires ensuite, par montant décroissant.
- Après l'âge légal, la pension **de base** est **suspendue** si toutes les pensions propres ne sont pas demandées.

**Cumul, première pension avant 2027** : cumul intégral à 67 ans, ou dès l'âge légal avec la durée requise, si tout est liquidé. Sinon, revenu et pensions sont plafonnés à 160 % du SMIC ou au dernier salaire. Précisions de la tâche 1 : chaque pension du régime général est réduite de tout le dépassement ; l'Agirc-Arrco est suspendue en entier ; la pension publique suit L. 85 CPCMR. Seconde pension depuis le 1/9/2023, limitée à 5 % du PASS si elle prend effet avant 2027.

**Retraite progressive** : L. 161-22-1-5 et suivants CSS, L. 89 bis CPCMR.

- 60 ans, 150 trimestres, quotité de 40 à 80 %.
- Fraction servie = 100 % − quotité, la même dans tous les régimes de base. Décote plafonnée à 25 %.
- La pension définitive suit les règles ordinaires et n'est jamais inférieure à la pension entière provisoire revalorisée. Tâche 1 : ce plancher n'est écrit que pour le régime général.

**Lu à la tâche 1** : règles Agirc-Arrco et RAFP des deux dispositifs ; versions des carrières longues de 2012 à 2026. Le détail et les articles sont dans [sources-J4bis.md](sources-J4bis.md), qui prime sur ce résumé. **Non lu** : décisions 2026-918 DC (LFSS 2027) et 2026-919 DC (PLF 2027), non publiées au 25/12/2026 ; circulaires de la CNAV et de l'Agirc-Arrco, sites indisponibles.

## Ce que J4 impose

- **« Dernier épisode = Retirement »** : `date_de_depart` (`adaptation_rg.hpp`), `transitions.cpp`, `departure.cpp`, `module_rg.cpp`, `audit.cpp`, `validate.cpp` (vers 440-470 et 1286-1373), `tables.cpp:251`, `paired.cpp:78`, `coverage.cpp`. Chaque lecture passe à `persons::DateDepart`, ou au premier épisode `Retirement`.
- **Aucune borne après le départ** pour les points Agirc-Arrco et les services publics (`LegislationRg::run`) : un salaire de retraité créerait des droits.
- **Propriétés P et O** (`departure.hpp`) à redémontrer : l'âge d'ouverture dépend désormais de la carrière.
- **`LotOuverture`** écarte sans lire la carrière ceux qui n'ont pas l'âge : il lui faut l'âge de début d'activité.
- **Doubles natifs** : `native_liquidation.cpp` et `native_liquidation_fp.cpp` changent dans le même commit que leur source Catala.

## Ordre des calculs dans l'année (étape e)

1. acquisition, arrêtée au départ ; droits de cumul intégral dans `DroitsCumul` ;
2. liquidations définitives, dans l'ordre de J4 ;
3. liquidations provisoires (retraite progressive), puis secondes pensions ;
4. réductions de l'année, une fois toutes les pensions propres connues ;
5. réversions, puis service au 1er janvier ; ASPA dans son étape.

**Corrigé à la tâche 7** : les droits de cumul intégral et les secondes pensions suivent les réductions (point 4), et précèdent les réversions. C'est la règle de cumul qui date le cumul intégral. Une seconde pension n'est jamais réduite : elle n'existe qu'en cumul intégral.

Ordre confirmé par la tâche 1 : les ressources de la réversion et de l'ASPA comptent la pension **avant** réduction, mais pas une pension suspendue. Le point 4 fixe les suspensions, donc il précède le point 5 ([sources-J4bis.md](sources-J4bis.md), § 6).

## Dépendances

```
1 (textes) ─┬─> 2 (CL : règle) ─> 3 (CL : départ) ───────────────────┐
            │                                                        ├─> 8 (RP : règle) ─> 9 (RP : choix) ─┐
            └─> 4 (retraite non absorbante) ─┬───────────────────────┘                                     │
                                             └─> 5 (emploi) ─> 6 (réduction) ─> 7 (seconde pension) ───────┤
                                                                                                           │
                              12 (mesures, clôture) <─ 11 (contrefactuel) <─ 10 (ressources, sorties) <────┘
```

Le numéro donne l'ordre d'exécution : les tâches 2 à 9 touchent toutes `module_rg.cpp` ou `departure.cpp`, donc une à la fois.

**Liste de contrôle d'une nouvelle table ou colonne** : celle de J4 (schéma, `validate` et son mutateur, rejeu, audit, `person_trajectory.hpp`, panel et `scenarios.md`, golden).

## Tâches

- [x] **0. Installer le plan** (branche `claude/j4-bis`)
  - Ce fichier ; SPEC.md § 1.3, § 8.3 (20 s) et § 13, CLAUDE.md, README.md.
  - `claude/plan-j5` modifie aussi SPEC.md. Le garde-fou de 20 s y est repris mot pour mot. Conflit attendu au § 13, où les lignes J4 bis et J5 se suivent : garder la ligne J4 bis d'ici et la ligne J5 de l'autre branche.

- [x] **1. Textes, barèmes et cas types** (`docs/sources-J4bis.md`, sur le modèle de [sources-J4.md](sources-J4.md))
  - Relire les textes listés plus haut, puis ceux qui manquent.
  - CSV : âges de carrière longue par génération et par date d'effet ; seuil de cumul ; paramètres de la retraite progressive. Règles de projection (EAD-015).
  - À trancher par écrit : durée requise des carrières longues parties de 2020 à août 2023 ; points Agirc-Arrco en cumul intégral ; RAFP pendant une retraite progressive ; pension comptée dans les ressources de réversion et d'ASPA, avant ou après réduction ; droits de cumul d'un assuré décédé avant sa seconde pension ; réversion de celle-ci.
  - Écrire les cas types à la main avant tout code (liste en fin de plan).
  - *Fin* : chaque règle rattachée à un article « lu » ou « non lu » ; CSV chargés et testés ; golden identique.
  - **Compte rendu** (25/12/2026) :
    - **Livré** : [sources-J4bis.md](sources-J4bis.md) (règles, points tranchés au § 6, projection au § 7, cas types au § 9) ; quatre fichiers dans `params/`, chargés par `charger_baremes_transitions`, pas encore lus par la simulation.
    - **Différences avec le plan** : corrigées plus haut, liste au § 8 du même document. Les principales : L. 85 en emploi privé, clause de sauvegarde de 2023, plancher propre au régime général, plafond de 5 % jamais atteint.
    - **Lectures non confirmées**, faute de circulaire : pas de second prorata des revenus (§ 6 k), pension comptée avant réduction dans les ressources (g), anciennes règles pour une retraite progressive d'avant 2027 (o), points Agirc-Arrco dès 67 ans après 2027 (d).
    - **Vérification** : 31 défauts volontaires (barèmes, chargement, projection), tous détectés, dont un après l'ajout d'un test. Golden identique. dev 469/469, tsan 416/416, release 471/471, Catala 122/122 dans les deux modes ; clang 19 (`release`) : 448 tests rapides. Temps de simulation non relevé, le moteur n'a pas changé. CI : non lancée.

- [x] **2. Carrières longues : la règle, sans effet**
  - Nouveau `legislation/regime_general/rg_carriere_longue.catala_fr` : tranche de début d'activité, durée cotisée retenue, âge abaissé.
  - Ajout de la tâche 1 : brancher `duree_requise_avant_2023`. `rg_parametres.catala_fr` et `fp_ages_durees.csv` appliquent les durées de 2023 aux effets antérieurs, ce qui devient faux dès qu'un assuré né après août 1961 part avant septembre 2023. Taux plein d'office. Mesurer l'effet sur les droits des assurés décédés avant cette date : si le golden change, faire la correction dans la tâche 3.
  - `LiquidationRg` et `LiquidationFp` reçoivent la durée cotisée et la tranche ; doubles natifs dans le même commit.
  - Colonne `persons::DebutActivite` (avant 16, 18, 20, 21 ans, ou aucune), fixée une fois à la fin de l'année du 21e anniversaire, à partir des trimestres de `DroitsRg` et `DroitsFp`. Rejeu et audit la recalculent.
  - *Fin* : cas types ; natif = Catala sur 20 000 tirages ; les pensions du golden ne changent pas.
  - **Compte rendu** (26/12/2026) :
    - **Règle** : `Rg_carriere_longue`, trois champs communs aux deux régimes. `DebutActivite` donne la condition la plus stricte remplie ; `DureeCotisee`, la durée retenue ; `DepartAnticipe` essaie toutes les voies que le début ouvre, dans la rédaction en vigueur, puis dans l'ancienne pour la clause de sauvegarde. Les liquidations y ajoutent l'âge légal pour borne, le taux plein d'office, la surcote comptée de l'âge légal et la durée requise de 2014 avant le 1/9/2023.
    - **Actifs de la fonction publique** : leur durée cotisée se compare à la durée de droit commun, pas à celle de leur barème ; la date la plus proche l'emporte, donc presque toujours leur âge anticipé.
    - **Barèmes** : `brancher_carrieres_longues` les attache à `BaremesRg`. Un début d'activité sans barème est une erreur (`MissingBareme`), pas un refus.
    - **Durée de 2014, mesurée** : l'attacher change le golden. Un seul assuré est touché, mort en juillet 2023 : 169 trimestres requis au lieu de 172, réversion de 588,51 € au lieu de 578,25 €. Quatre lignes changent. La correction passe donc à la tâche 3, et la simulation n'attache pas encore ces barèmes (EAD-005).
    - **Colonne** : `persons::DebutActivite`, écrite par `LegislationRg` à la fin de l'année des 21 ans, vivants et morts ; le rejeu passe par le même code. Invariant `DebutActiviteInconsistent` (160), audit `DebutActiviteMismatch`, sortie `debut_activite`.
    - **Sorties** : seul `run-reference/persons.csv` change, par une colonne ajoutée. Les dix autres colonnes et tous les autres fichiers sont identiques octet pour octet. À 10⁵ personnes, 2020-2070, de même : seuls `panel/persons` et `manifest.json` diffèrent du binaire de la tâche 1.
    - **Cas types** : C1 à C11 en Catala et par les deux backends. **Erreur corrigée dans les sources** : le second assuré de C5, parti du 1/7/1983, avait commencé avant 18 ans et non avant 20 ; le cas part maintenant du 1/9/1983.
    - **Différentiel** : exact sur 20 000 tirages (2 000 sous sanitizers), et 20 000 débuts d'activité. Au régime général, 6 245 tirages partent avant l'âge légal, soit 31 % : 1 022 avant septembre 2023, dont 432 par la voie des 16 ans et ses 8 trimestres ; 340 par la clause de sauvegarde ; 104 à 63 ans ; 388 grâce au chômage réputé cotisé ; 64 grâce aux enfants. Fonction publique : 5 770, mêmes branches. Le test fixe un plancher par branche.
    - **Part des débuts précoces** : dans le golden, 105 personnes sur les 237 qui ont passé 21 ans ont débuté avant 20 ans, soit 44 %. Population synthétique non calée : à garder en tête pour la part des départs de la tâche 3.
    - **Écarts** : EAD-005 réécrit, EAD-055 ajouté (deux trimestres pour enfants, tous régimes).
    - **À vérifier, hors de cette tâche** : `fp_ages_durees.csv` donne aux actifs d'avant septembre 2023 la durée de la rédaction de 2023. Pour un agent actif né dès 1968 et mort avant cette date, elle est peut-être fausse. La tâche ne l'a ni relue ni corrigée.
    - **Vérification** : 69 défauts volontaires (33 en Catala, 36 en C++), tous détectés, dont neuf après l'ajout d'un cas type. dev 485/485, tsan 432/432, release 487/487, Catala 130/130 dans les deux modes ; clang 19 (`release`) : 463 tests rapides. Une première passe avait échoué sous sanitizers : 2 000 tirages n'atteignaient pas assez la clause de sauvegarde ; le générateur la vise maintenant, planchers inchangés. Simulation native à 1 thread : 12,81 s (12,72 à 12,93), contre 12,79 s à la fin de J4. CI : non lancée.

- [x] **3. Carrières longues : le départ**
  - `LotOuverture` lit `DebutActivite`, donc seuls les assurés éligibles sont essayés avant l'âge légal.
  - Reporté de la tâche 2 : attacher les barèmes dans `src/app/pipeline.cpp`, entre `charger_baremes_rg` et `Legislation::build`, par `brancher_carrieres_longues`, et de même dans `BasicTestLegislation` et les bancs. Leurs fichiers sont dans `params/` : ils doivent entrer dans les entrées du scénario, donc dans son hash. Écart de golden attendu de ce seul fait : une réversion, 578,25 → 588,51 €.
  - Remplir `debut_activite_` et `annee_2023_` dans `LotLiquidationRg` et `LotLiquidationFp`, laissés vides par la tâche 2. Le compte au 30/6/2023 se calcule comme un bilan de janvier à juin 2023, et ne sert qu'aux assurés nés du 1/9/1961 au 31/12/1963.
  - Le levier `decalage_age_ouverture_droits` ne déplace pas les âges abaissés ; `decalage_duree_requise` déplace le seuil de durée cotisée, sauf celui de la clause de sauvegarde.
  - Redémontrer P et O. La durée cotisée ne diminue pas avec la date, et la bascule du 1/9/2026 doit être favorable à chaque génération : à vérifier ligne à ligne. Fait à la tâche 1 pour le barème de 2026. Au 1/9/2023, la durée requise augmente : sans la clause de sauvegarde, P est fausse (cas C11).
  - Même commit ou suivant : report de la pension publique anticipée des anciens agents actifs en emploi privé (EAD-044).
  - *Fin* : balayage naïf des 12 mois (`tests/support/essai_naif.hpp`) identique en 2020, 2023, 2026 et 2027 ; part des départs pour carrière longue relevée et comparée aux 25 % de la DREES, sans calage. Documenter le pic de 2020 : la population initiale n'a aucun départ avant 62 ans.
  - **Compte rendu** (26/12/2026), en cinq commits, plus ce compte rendu :
    - **Barèmes attachés** : `params/carriere_longue.csv` et `duree_requise_avant_2023.csv` deviennent deux clés obligatoires du scénario, hachées. Les liquidations reçoivent le début d'activité et le compte de 2023 (`CarrieresLongues`). Golden : la seule réversion annoncée, 578,25 → 588,51 €.
    - **Actifs avant septembre 2023** : le doute de la tâche 2 était fondé. `fp_ages_durees.csv` a maintenant les lignes de la rédaction de 2014 (57 ans, 167 à 172 trimestres selon la génération). Golden identique. L'agent mort avant 60 ans reste une question ouverte (EAD-051).
    - **Ancien actif en emploi privé** : il attend l'âge légal (EAD-044). Golden : trois personnes.
    - **Départs** : `LotOuverture` écarte sans lire la carrière qui n'a pas l'âge, abaissé ou non ; la liquidation d'essai tranche. Le module reste une recherche de dates.
    - **Décisions prises en route** :
      - colonne `persons::DepartAnticipe`, marque d'un départ que seule la carrière longue ouvre. Toute transition avant sa date l'annule, sans quoi la liquidation pourrait être refusée (EAD-056) ;
      - après un départ public qui n'est pas anticipé, l'effet au régime général par carrière longue attend le 1er janvier suivant (EAD-056) ;
      - l'ancien actif en emploi privé peut partir pour carrière longue avant l'âge légal ;
      - `run` et `compare` replanifient les départs de T0 d'un scénario réformé avec sa loi : un levier de durée sans date fermait des départs déjà planifiés, et la simulation s'arrêtait en erreur.
    - **Défaut trouvé** par l'audit du test lent : la rente RAFP comptait dans le plafond du minimum contributif dès l'année de son effet, même postérieur à celui du régime général. Sans conséquence avant les carrières longues. Corrigé (EAD-033).
    - **P et O** : démonstration dans `include/microsim/engine/departure.hpp`. Vraies avec le droit en vigueur, clause de sauvegarde comprise. Fausses en 2023 pour les nés du 1/9/1961 au 31/12/1963 si un levier abaisse la durée requise, que la clause ignore : ces personnes sont alors essayées tous les mois. Balayage naïf identique, départs des deux modules et effets au régime général, en 2020, 2023, 2026 et 2027 (et 2028 sous la réforme de l'âge ; 2023 aussi avec 6 trimestres de moins). Chaque branche a un compteur qui doit être non nul.
    - **Leviers** : + 12 mois d'âge légal ne déplace aucun départ anticipé ; + 5 trimestres les ferme, + 4 non ; + 8 laisse intact celui de la clause.
    - **Golden** : colonne ajoutée ; quatre départs avancés, d'un mois à près de quatre ans (personnes 211, 35, 126, 47) ; une réversion Agirc-Arrco (212) ; un départ planifié pour décembre 2036 (180). Sous la réforme de l'âge, 47 et 126 ne bougent plus. Le reste est le décalage des numéros de pensions.
    - **Part des départs**, sans calage, à 10⁵ personnes, 2020-2070 : **20,6 %** avec `TauxPlein` (9 689 sur 47 123), 18,9 % avec `HasardCale` ; 21,5 % et 17,6 % en 2024. Repères de la DREES : 25 % des retraités nés en 1957, environ un nouveau retraité sur cinq du régime général en 2024. Golden : 4 départs sur 35. L'âge moyen de départ passe de 65,30 à 64,90 ans.
    - **Pic de 2020** (EAD-057) : 1 653 départs, dont 474 pour carrière longue et 296 en janvier, contre 534 à 621 par an ensuite, jusqu'en 2024. Sans carrières longues, 2020 en comptait déjà 1 353.
    - **Personne ne débute avant 16 ans** dans la population générée : la voie des 58 ans n'est couverte que par les tests.
    - **Pour la suite** : la tâche 4 doit garder `DepartAnticipe` cohérent avec `DateDepart`. L'audit annuel (`checks.audit = "yearly"`) refuse un levier de durée sans date, parce qu'il recalcule avec la loi réformée des pensions liquidées au rejeu : c'était déjà le cas avant cette tâche, non corrigé.
    - **Vérification** : `scripts/check-full.sh` vert : 500 tests en dev, 443 en tsan, 502 en release, Clerk. Clang 19 : 478 tests rapides en release et 478 en tsan. Un premier passage avait échoué en tsan avec GCC : quatre tests agrandis ou créés ici ouvrent une région OpenMP, où libgomp donne de fausses courses. Ils portent maintenant `[omp]` et passent en tsan avec Clang 19, sans course. Défauts volontaires : 25 essayés, 24 détectés, le dernier équivalent au code (la condition est la même dans les deux régimes) ; deux trous de test comblés. Temps `release` : 14,19 s (14,09 à 14,48), contre 12,81 s à la tâche 2 ; garde-fou 20 s. CI non lancée.

- [x] **4. Retraite non absorbante, sans effet**
  - `persons::DateDepart`, écrite par `Transitions` et par le générateur ; `episodes::Quotite` ; type `Quotite` dans `types.hpp`.
  - Remplacer toutes les lectures du « dernier épisode ». Arrêter au départ les points Agirc-Arrco et les services publics.
  - Invariants : `DateDepart` = début du premier épisode `Retirement` ; après elle, seuls `Retirement` et `EmploymentPrivate` sont permis.
  - *Fin* : golden identique, hors colonnes ajoutées ; une population de test avec un emploi après le départ passe les invariants et l'audit ; chaque ancienne lecture, remise une à une, fait échouer un test.
  - **Compte rendu** (26/12/2026), en deux commits, plus ce compte rendu :
    - **Colonnes** : `persons::DateDepart`, écrite une seule fois, avec le premier épisode `Retirement` ; `episodes::Quotite`, en centièmes d'un temps complet, 100 partout. Deux colonnes de panel, `date_depart` et `quotite`.
    - **Règle unique** : `avant_le_depart(fenêtre, départ)` borne au départ tout ce qui donne un droit, dans l'adaptation légale et dans l'audit : compte du régime général, points, services publics. La fonction `date_de_depart`, qui lisait le dernier épisode, est supprimée.
    - **Lectures remplacées**, toutes par `DateDepart` :
      - *moteur* : présence sur le marché du travail (`transitions.cpp`) ; date de départ de chacun dans le module de départ, donc candidats, effets au régime général et marque `DepartAnticipe` (`departure.cpp`) ;
      - *adaptation légale* (`module_rg.cpp`) : partants publics de l'année ; départ de la personne (effet, RAFP, pension publique) ; existence de la ligne `DroitsRg` ; compte du régime général ; points d'emploi ; points de chômage ; services publics ;
      - *faits de carrière* : date d'effet publique et jours de services avant une date (`carriere_effective.cpp`) ; compte de 2023 de la clause de sauvegarde (`carriere_longue.cpp`) ;
      - *audit* (`audit.cpp`) : points d'emploi ; points de chômage ; services ; compte du régime général ; départs de la RAFP ; effets publics attendus ; effets oubliés ; taux plein d'un effet différé ;
      - *invariants* (`validate.cpp`) : âge minimal et 1er du mois, au départ seulement ; années de droits attendues ; pension exigée au départ ;
      - *sorties* : mesure `departures` (`tables.cpp`) ;
      - *couverture du générateur* (`coverage.cpp`) : interruption de carrière, départ à l'âge minimal, retraité à T0 ;
      - *supports de test* : essai naïf, mutateurs, générateur de populations, trajectoire d'une personne, pension publique, bilan.
    - **Lectures laissées**, déjà justes :
      - « premier épisode `Retirement` », égal à `DateDepart` par l'invariant : `find_departures` et `PensionWithoutRetirement` (`validate.cpp`), départ de référence (`paired.cpp`) ;
      - situation en cours, voulue : `states.parquet` (un retraité qui travaille y est compté en emploi), état des candidats au départ, qui ne sont pas partis ;
      - emploi public seulement, impossible après le départ : cessation, recrutement, réversion publique ;
      - salaire d'un bénéficiaire de réversion ou de l'ASPA : celui d'un retraité compte dans ses ressources, c'est le droit. La tâche 10 le reprend ;
      - rejeu à T0 (il appelle le module), DuckDB, scripts, appariement des couples, ménages, naissances : aucune lecture.
    - **Invariants** : `DateDepartMismatch`, `EpisodeAfterDepart`, `QuotiteOutOfRange`. `DepartAnticipe` n'en demande pas d'autre : le sien porte sur le premier épisode `Retirement`, donc sur `DateDepart`.
    - **Preuve par défauts volontaires** : 40 essayés, tous détectés, dont chaque lecture remplacée du modèle. Trois trous de test comblés en route (chômage et services de l'année du départ). Cinq lectures ne se distinguent dans aucune population valide, puisque chômage et emploi public sont interdits après le départ : points de chômage et services (module et audit), jours de services avant une date. Une sixième, la date d'effet publique, n'a pas de conséquence dans les populations essayées. Un test leur présente donc une suite interdite, ou les appelle directement.
    - **Population de test** (`tests/engine/test_apres_depart.cpp`) : emplois privés greffés après le départ, avant T0 ou pendant la simulation, avec retour en retraite, reprises multiples, décès en emploi, effet au régime général encore attendu. Les droits propres de tous (droits, pensions, départs), et les réversions nées d'un défunt qui travaillait, sont ceux de la même simulation sans ces emplois ; invariants et audit sont vides. Le test lent dure vingt ans, avec les deux modules de départ.
    - **Golden** : 340 colonnes comparées une à une, aucune différente ; deux ajoutées, `date_depart` et `quotite`. À 10⁵ personnes, contre le binaire de la tâche 3, 2020-2070, tables et panels : 199 colonnes avec `TauxPlein` et 199 avec `HasardCale`, aucune différente. `date_depart` est le début du premier épisode de retraite pour toutes les personnes.
    - **Écarts** : EAD-007 et EAD-039 revus. Aucun nouveau : EAD-058 est libre.
    - **Pour la tâche 5** : écrire l'emploi de retraité après `DateDepart`, en épisodes contigus, avec un retour en `Retirement` ; `Transitions` garde hors du marché du travail toute personne partie. L'appariement compare aussi la quotité. L'interdiction d'un emploi public après le départ est un invariant.
    - **Vérification** : `scripts/check-full.sh` vert du premier coup : 512 tests en dev, 451 en tsan, 514 en release, Clerk. Clang 19 : 489 tests rapides en release et 489 en tsan, sans course. Temps `release` : 13,85 s (13,82 à 13,99), contre 14,00 s pour le binaire de la tâche 3 mesuré juste avant ; garde-fou 20 s. CI non lancée.

- [x] **5. Emploi après le départ : comportement**
  - Dans `Transitions` : risque annuel de reprise (âge, ancienneté du départ, diplôme) et risque d'arrêt. Méthode des horloges existante, flux Philox **dédié** `CumulEmploi = 11`.
  - Salaire = dernier salaire d'activité × quotité tirée. Environ deux tiers des emplois de cumul sont à temps partiel (DREES).
  - Paramètres dans le scénario, arbitraires, choisis pour approcher 4,2 % de cumulants parmi les retraités.
  - *Fin* : avec un risque nul, sorties identiques à la tâche 4 ; avec les valeurs par défaut, premières pensions, départs et carrières d'avant le départ identiques ; test de loi (`ks.hpp`) sur les deux risques.
  - **Compte rendu** (26/12/2026), en trois commits, plus ce compte rendu :
    - **Livré** : `Transitions` tire, après les départs de l'année, la reprise d'un emploi privé par un retraité, puis son arrêt et son retour en `Retirement`. Méthode des horloges, une par état, flux `CumulEmploi = 11` : aucun autre tirage n'est décalé. Paramètres dans `engine.cumul_emploi` (hash, schéma, `docs/scenarios.md`).
    - **Risques** : la reprise dépend de l'âge (coupures à 65, 70 et 75 ans), de l'ancienneté du départ (1 et 5 ans) et du diplôme ; l'arrêt, de l'âge. Un changement par jour au plus, à partir du lendemain du départ. Plusieurs reprises sont possibles.
    - **Salaire** : celui du dernier emploi d'avant le départ, multiplié par la quotité tirée (temps partiel : 70 % des emplois, de 20 à 80 centièmes). Qui n'a jamais travaillé ne reprend pas d'emploi.
    - **`en_emploi_prive`** (`departure.cpp`), relue : sans conséquence. Seul l'essai du départ l'appelle, et ses candidats ne sont pas partis. La raison est écrite, une assertion la vérifie.
    - **Part de cumulants obtenue**, au 31 décembre, à 10⁵ personnes. Les risques sont arbitraires (EAD-058), réglés à la main sur les repères de la DREES. Le total et les âges ne peuvent pas être atteints ensemble : trois quarts des retraités du modèle ont 70 ans ou plus.

      | Âge | DREES 2024 | `TauxPlein`, 2024 | `TauxPlein`, 2030-2070 | `HasardCale`, 2030-2070 |
      | :- | -: | -: | -: | -: |
      | 60 à 64 ans | 10,1 % | 11,5 % | 10,8 % | 10,4 % |
      | 65 à 69 ans | 6,6 % | 8,4 % | 8,0 % | 8,1 % |
      | 70 ans ou plus | 1,6 % | 1,4 % | 2,0 % | 2,0 % |
      | 55 ans ou plus | 4,2 % | 3,6 % | 3,6 % | 3,6 % |

      Aucun retraité ne travaille à T0 : les premières années sous-estiment les cumulants. En 2070, le total tombe à 2,8 %, les retraités étant plus âgés.
    - **Preuve, risques nuls** : à 10⁵ personnes, 2020-2070, tables et panels, contre le binaire de la tâche 4 : 201 colonnes comparées avec chaque module de départ, aucune différente.
    - **Preuve, valeurs par défaut** : contre les risques nuls, à la même taille, avec les deux modules : décès, départs, effets, unions, filiations, droits, pensions propres et épisodes d'avant le départ identiques. Un test lent le vérifie sur vingt-cinq ans, invariants et audit compris.
    - **Tests de loi** (`ks.hpp`, `tests/engine/test_cumul_emploi.cpp`) sur les deux risques, par âge, ancienneté et diplôme, et sur les reprises successives.
    - **Réversions et ASPA** : seules pensions qui changent. Les salaires de retraités entrent dans leurs ressources, sans les règles propres au cumul. À 10⁵ personnes, 2020-2070 : masse des réversions du régime général −2,2 % et ASPA −0,9 % avec `TauxPlein` ; −2,4 % et −2,3 % avec `HasardCale`. Les réversions des autres régimes sont identiques.
    - **Golden** régénéré : sept retraités y reprennent un emploi, d'où leurs épisodes, leurs états et les jours d'emploi de la comparaison. Aucune ligne de pension, de réversion ni d'ASPA ne change : la population est trop petite.
    - **Défauts volontaires** : 36, tous détectés et retirés. Quatre ne l'étaient pas d'abord : tests ajoutés. Un seul, le tirage dans le flux d'un autre module, n'est vu que par le golden.
    - **Écarts** : EAD-058 ajouté ; EAD-007 et EAD-039 revus.
    - **Pour la suite** :
      - *tâche 6* : le revenu d'un retraité est `episodes::Wage` de ses emplois commencés après `DateDepart`, déjà à la quotité ;
      - *tâche 7* : la fin du premier emploi est le début de l'épisode `Retirement` suivant ;
      - *tâche 9* : le salaire repris est celui du dernier emploi d'avant le départ, sans diviser par sa quotité. Avec une retraite progressive, il faudra le ramener au temps complet ;
      - *tâche 10* : effet sur les réversions et l'ASPA ci-dessus ;
      - *tâche 11* : si une réforme déplace un départ, l'emploi de retraité change aussi, son risque dépendant de l'ancienneté du départ.
    - **Vérification** : `scripts/check-full.sh` vert du premier coup : 522 tests en dev, 457 en tsan, 524 en release, Clerk. Clang 19 : 498 tests rapides en release et 498 en tsan, sans course. Temps `release` : 14,34 s (14,26 à 14,45), contre 14,09 s pour le binaire de la tâche 4 mesuré juste avant ; garde-fou 20 s. CI non lancée.

- [x] **6. Réduction de la pension**
  - `legislation/commun/cumul.catala_fr` : anciennes et nouvelles règles, changement de tranche d'âge en cours d'année, suspension, ordre d'imputation entre pensions. Anciennes règles : L. 161-22 pour le régime général, L. 85 CPCMR pour la pension publique, article 89 de l'accord Agirc-Arrco.
  - Table `ReductionsCumul` : personne, année, règle, revenu, réduction des pensions de base, réduction des complémentaires.
  - Leviers `contexte` : date d'application des nouvelles règles, seuil, taux. Section de scénario `legislation.reforme_cumul`.
  - *Fin* : cas types de chaque ligne du tableau et des anciennes règles ; réduction ≤ pensions propres de la période ; audit par recalcul ; effectif suspendu faute d'avoir demandé sa pension du régime général mesuré (EAD-039).
  - **Compte rendu** (26/12/2026), en deux commits, plus ce compte rendu :
    - **Règle** : `Cumul`, une ligne par personne et par année civile, et son double natif, identiques au centime et au refus près sur 20 000 lignes tirées au hasard. 17 tests Clerk : N1 à N7, A1 à A5, seuil, âges, décès, leviers.
    - **Simulation** : `LegislationRg` calcule les réductions de l'année après toutes les pensions propres et avant toute réversion. **L'ordre du plan (point 4 avant 5) est en place.** `MonthlyAmount` reste le montant dû.
    - **Décision changée, schéma** : le plan prévoyait six colonnes pour `ReductionsCumul`. Deux s'ajoutent, `SuspensionBase` et `MoisSuspendus` : une pension suspendue n'est pas une pension réduite, et la tâche 10 doit la compter pour zéro dans les ressources. `pensions::TrimestresManquants` s'ajoute aussi : les anciennes règles demandent si la durée requise était atteinte, ce que rien ne gardait.
    - **Une ligne sans réduction** est écrite pour toute année travaillée après le départ : les cumulants se comptent dans la table.
    - **Leviers** : `legislation.reforme_cumul` (date, seuil, une part par tranche d'âge), dans le hash. La date est un 1er janvier, au plus tôt celui de 2027. `legislation.cumul_emploi_retraite` (fichier des seuils) devient une clé obligatoire.
    - **`compare` refuse `reforme_cumul`** (code 2) jusqu'à la tâche 11, qui étend `ReformScope`. L'appariement compare déjà la table.
    - **Appariement** : une réforme de l'âge légal peut ne changer que la réduction, chez un retraité parti pour carrière longue. La divergence (`legislation_only`) est datée du 1er janvier de cette année, sauf si une pension change la même année. Le test lent des paires d'âge le vérifie ; il ne prévoyait pas ce cas.
    - **Suspension** : le service reprend le premier du mois qui **suit** l'effet au régime général (D. 161-2-7), même quand 67 ans sont atteints avant.
    - **Preuve** : réductions et suspensions ≤ pensions propres dues dans l'année, base et complémentaires séparées, dans une simulation où les reprises d'emploi sont fréquentes, avec les deux modules de départ, invariants et audit chaque année. L'audit recalcule chaque ligne depuis la liquidation.
    - **Mesure**, 10⁵ personnes, 2020-2070, euros courants :

      | | `TauxPlein` | `HasardCale` |
      | :- | -: | -: |
      | Lignes, anciennes puis nouvelles règles | 11 211 et 36 047 | 11 691 et 36 492 |
      | dont réduites | 935 et 9 366 | 1 290 et 9 365 |
      | Réduction des pensions de base, des complémentaires | 118,0 et 8,0 M€ | 110,5 et 9,2 M€ |
      | Personnes suspendues, faute de régime général demandé | 471 | 1 258 |
      | part de ceux qui l'attendent, départ dès 2027 | 13 % | 11 % |
      | durée moyenne, montant non versé | 19 mois, 21,5 M€ | 15 mois, 33,5 M€ |

      En tout, 0,4 % des pensions propres.
    - **Golden** régénéré : table `reductions_cumul.csv` (23 lignes), colonne `trimestres_manquants`, schéma des scénarios. Vérifié par programme : aucune autre valeur des tables de pensions ne change, et aucun autre fichier.
    - **Défauts volontaires** : 66, tous retirés ; 65 détectés, dont 8 dans la règle Catala. Six ne l'étaient pas d'abord : tests ajoutés. L'ordre d'imputation entre deux pensions de base, après l'âge légal, n'est vu que par le différentiel. Le dernier défaut, les points Agirc-Arrco non chargés, est sans effet possible : le régime général est toujours à demander en même temps.
    - **Écarts** : EAD-059 (6 000 € et non 3 000 € dans le cas N1, avec l'enjeu), EAD-060 et EAD-061 ajoutés ; EAD-007, 015 et 039 revus.
    - **Hors tâche, non corrigé** : `entity_of(DroitsRgWithoutPrivateActivity)` (`validate.cpp`) annonce `DroitsReversion`, alors que la violation porte une ligne de `DroitsRg`.
    - **Pour la suite** :
      - *tâche 7* : `ResultatCumul::cumul_integral` donne le jour où l'emploi ouvre des droits. Il n'est pas dans la table ;
      - *tâche 10* : une pension suspendue compte encore dans les ressources de la réversion et de l'ASPA (EAD-060). `reversion()` reçoit déjà les mêmes `PensionsPropresRg` que le calcul du cumul. Agrégats : servi = dû − réductions − suspension ;
      - *tâche 11* : `may_differ` (`compare.cpp`) et `ReformScope`.
    - **Vérification** : `scripts/check-full.sh` vert : 546 tests en dev, 479 en tsan, 548 en release, 147 tests Clerk (interpréteur et C). Un premier passage avait échoué en dev sur le test lent des paires d'âge (voir « Appariement »). Clang 19 : 519 tests rapides en release et 519 en tsan, sans course. Temps `release` : 14,40 s (14,36 à 14,45), contre 14,34 s relevés à la tâche 5 ; garde-fou 20 s. CI non lancée.

- [x] **7. Seconde pension**
  - Acquisition en cumul intégral dans `DroitsCumul` : salaire porté au compte, trimestres cotisés, points.
  - Liquidation à la fin du premier emploi qui a donné des droits : taux plein, périodes cotisées seules, ni majoration ni minimum. Plafond de 5 % du PASS si l'effet précède 2027 : il ne peut pas être atteint au régime général (tâche 1), un test unitaire suffit. Points Agirc-Arrco sur la tranche 1 seulement. Plus aucun droit ensuite.
  - *Fin* : cas types avant et après 2027 ; première pension inchangée au centime ; réversion conforme à la décision de la tâche 1.
  - **Compte rendu** (26/12/2026) :
    - **Règle** : `NouvellePensionRg` (`rg_nouvelle_pension.catala_fr`), taux plein, nouveaux trimestres seuls, plafond de 5 % du PASS avant 2027. `RgReversion` reçoit l'indicateur `nouvelle_pension` : 54 %, sans minimum ni majoration. Agirc-Arrco : règle ordinaire des points, coefficient 1, tranche 1.
    - **Droits** : `DroitsCumul`, une ligne par personne et par année, à partir du jour du cumul intégral, au plus tôt le 1/1/2023. Un emploi commencé plus tôt compte à partir de ce jour. Colonnes en plus du plan : `Debut`, qui désigne l'emploi pour toujours, et `Jours`, base du salaire mensuel moyen.
    - **Un seul emploi** : le premier qui se poursuit après l'ouverture des droits ; des emplois contigus n'en font qu'un. À sa fin, les deux pensions sont demandées aussitôt, au plus tôt le 1/9/2023 (régime général) et le 1/1/2024 (Agirc-Arrco). Plus aucun droit ensuite.
    - **Décès** en emploi ou avant l'effet : liquidation fictive au premier du mois suivant, sans ligne dans `Pensions` ; la réversion en part. Un seul examen des ressources pour les deux réversions : celle de la première pension peut donc baisser quand l'autre s'ajoute (décision i des sources).
    - **Décision changée, ordre de l'année** : voir « Ordre des calculs dans l'année ».
    - **Décision changée, salaire de base** : R. 351-29, III (salaire mensuel moyen des années validées), et non les 25 meilleures années. Les cas S1 et S3 des sources sont recalculés.
    - **Décision changée, schéma** : `PensionKind::ReversionNouvelle = 5` et colonne `droits_reversion::Kind`. Sans eux, les deux réversions d'un même défunt auraient la même clé.
    - **Filtres sur `PensionKind`** relus : première pension, minimum, durée manquante, réduction de l'année et polypensionnés ne lisent que `DroitPropre`. En attendant la tâche 10 : agrégats et `paired` comptent la seconde pension dans les montants, pas dans les effectifs ; l'ASPA la compte dans les ressources, la réversion du régime général non.
    - **Date des nouvelles règles** (`reforme_cumul`) : elle change aussi le jour du cumul intégral, donc `DroitsCumul` et la seconde pension.
    - **Preuve, première pension** : à 10⁵ personnes, avec les deux modules de départ, contre le binaire de la tâche 6. Personnes, épisodes, droits, réductions et pensions `DroitPropre` : aucune ligne différente, ni à la liquidation, ni dans le service de chaque année. Seules changent 633 réversions du régime général avec `TauxPlein` et 625 avec `HasardCale`, toutes chez un bénéficiaire qui a aussi la réversion d'une seconde pension, et l'ASPA de 69 et 127 personnes, dont le foyer reçoit chaque fois une seconde pension ou sa réversion.
    - **Mesure**, 10⁵ personnes, 2020-2070, euros courants :

      | | `TauxPlein` | `HasardCale` |
      | :- | -: | -: |
      | Retraités qui travaillent, dont acquièrent des droits | 13 318, 76 % | 13 500, 75 % |
      | Secondes pensions du régime général | 8 524 | 8 530 |
      | montant mensuel à l'effet, moyenne et médiane | 117 € et 70 € | 117 € et 70 € |
      | Secondes pensions Agirc-Arrco | 9 096 | 9 095 |
      | montant mensuel à l'effet, moyenne et médiane | 32 € et 18 € | 32 € et 18 € |
      | Réversions de secondes pensions, régime général et Agirc-Arrco | 1 180 et 1 763 | 1 189 et 1 776 |
      | Masse des secondes pensions, réversions non comprises | 177 M€ | 178 M€ |

      En tout, 0,5 % de la masse des premières pensions.
    - **Golden** régénéré : 6 secondes pensions de plus dans `run-reference`, 9 dans chaque scénario de `compare-aod_plus_1an` ; table `droits_cumul.csv` (15 lignes), colonne `kind` de `droits_reversion`, schéma des scénarios. Vérifié par programme : aux numéros de ligne près, aucune ligne existante ne change ; les agrégats ne changent que par les sommes de pension.
    - **Défauts volontaires** : 69, tous retirés, dont 18 dans les règles Catala. 65 sont détectés, dont huit seulement après l'ajout de tests. **L'un d'eux a révélé une vraie erreur**, corrigée : les trimestres de la première pension ne se déduisaient que si la seconde prenait effet la même année. Deux portaient sur un code superflu, supprimé. Deux sont sans effet possible : redater le cumul intégral d'année en année, et ne pas distinguer les deux réversions Agirc-Arrco à leur extinction, toujours commune.
    - **Écarts** : EAD-062 et EAD-063 ajoutés ; EAD-007 revu.
    - **Hors tâche** : `entity_of(DroitsRgWithoutPrivateActivity)` corrigé dans un commit à part, avec un test. **Non corrigé** : l'année du départ, la première pension retient jusqu'à quatre trimestres, au lieu des seuls trimestres civils entiers (EAD-062) ; la correction changerait toutes les pensions.
    - **Pour la suite** :
      - *tâche 8* : `ajouter_pension_de_base` et `ajouter_pension_agirc_arrco` (`module_rg.cpp`) reçoivent le type de pension. `is_reversion` et `is_nouvelle` (`enums.hpp`) valent faux pour `Progressive` : relire leurs appels ;
      - *tâche 10* : une seconde pension est une ressource de la réversion d'un survivant ; ses agrégats propres restent à créer ;
      - *tâche 11* : `may_differ` doit admettre `DroitsCumul`, les secondes pensions et leurs réversions.
    - **Vérification** : `scripts/check-full.sh` vert : 576 tests en dev, 508 en tsan, 578 en release, 153 tests Clerk (interpréteur et C). Un premier passage avait échoué en dev (33 tests) : l'index des carrières de l'année ne contenait pas un retraité dont l'emploi avait fini le 31 décembre précédent. En release, la lecture rendait un compte vide, sans erreur : corrigé, avec un test. Clang 19 : 548 tests rapides en release et 548 en tsan, sans course. Temps `release` : 15,03 s (14,94 à 15,18) ; le binaire de la tâche 6, remesuré juste avant, donne 14,70 s (14,40 s relevés alors) ; garde-fou 20 s. CI non lancée.

- [x] **8. Retraite progressive : la règle, sans effet**
  - Conditions, fraction, décote plafonnée, plancher de la pension définitive (régime général seulement). Réutiliser `liquider_droits_propres` (`droits_propres.cpp`), avec un indicateur « provisoire » : elle reste le point unique.
  - *Fin* : cas types monopensionné et polypensionné ; différentiel exact si un natif change ; golden identique.
  - **Compte rendu** (26/12/2026) :
    - **Règle** : `OuvertureProgressive` et `FractionProgressive` (`rg_retraite_progressive.catala_fr`), communes à tous les régimes ; paramètres dans `BaremesRg::progressive`. Une liquidation provisoire rend les montants **entiers** ; la fraction se calcule à part.
    - **Réponses des textes**, pour une pension provisoire :

      | | Régime général | Fonction publique |
      | :- | :- | :- |
      | Décote | 25 % au plus (R. 161-19-9) | 20 trimestres au plus, règle ordinaire (L. 14) |
      | Surcote | aucun texte ne l'écarte (L. 351-1-2) : due après l'âge légal, EAD-064 | règle ordinaire (D. 37-2, I) |
      | Proratisation | durée à la date d'effet | services à la date d'effet |
      | Minimum | contributif, « si les conditions en sont remplies » (L. 161-22-1-5) ; plafond comparé aux montants entiers, EAD-064 | garanti, règle ordinaire, donc sans décote (D. 37-2, I) |
      | Majoration pour enfants | comprise (L. 161-22-1-5) | comprise (L. 18 et D. 37-2, I) |
      | Pension complète | plancher (D. 161-2-24-7) | aucun plancher (L. 89 ter, D. 37-3) |

      Agirc-Arrco : même fraction, coefficient ordinaire, 0,78 au moins (EAD-064). RAFP : rien.
    - **Carrière longue et retraite progressive** ouvertes ensemble : aucun texte n'interdit ni n'impose l'une ou l'autre, l'assuré choisit. S'il demande la retraite progressive, ses seules conditions s'appliquent : une quotité de 81 % la fait refuser, même si le départ pour carrière longue est ouvert. Sa pension provisoire a alors le taux plein d'office, et la pension complète peut venir dès l'âge abaissé.
    - **`liquider_droits_propres`** : `DepartEnRetraite::progressive` est la quotité, `plancher_rg` le plancher de la pension complète. En sortie, `servies` (fractions) et `rg_sans_majoration` (le plancher à garder). Une demande incohérente échoue (`InvalidInput`) : dates différentes, pension publique oubliée, pension déjà servie.
    - **Filtres sur `PensionKind`** relus. Nouveau `is_definitive`, `switch` exhaustif, faux pour `Progressive` seule. Cinq lectures la prenaient pour une première pension, corrigées : effectifs des agrégats, revalorisation du régime de base, service Agirc-Arrco, pensions du défunt pour la réversion publique, audit de cette réversion. Test : lignes `Progressive` ajoutées à la main à 201 personnes, simulées de 2020 à 2040 ; rien ne change, sauf l'ASPA, dont elles sont une ressource.
    - **Sources corrigées** : R4, 108 trimestres liquidables et non 107,8 (R. 26), donc 1 318,60 € au lieu de 1 316,16 € ; R3, trois trimestres de surcote parentale oubliés, sans effet sur le montant servi, qui est le plancher.
    - **Différentiel exact** sur 20 000 tirages par régime. Régime général : 3 206 pensions provisoires ouvertes, dont 297 à la minoration limitée, 271 avec surcote et 428 majorées ; refus par la seule date 824, l'âge 1 939, la durée 1 026, la quotité 1 288 ; 888 refus malgré une pension complète ouverte ; 2 094 planchers appliqués, 560 sans effet ; 331 échecs identiques. Fonction publique : 3 234 ouvertes, dont 452 au minimum garanti ; 190 échecs identiques.
    - **Défauts volontaires** : 91, tous retirés, 37 dans les règles Catala et 54 dans le C++. 90 sont détectés, dont neuf seulement après l'ajout de tests et un par des vérifications à la compilation. Le dernier portait sur une garde superflue, supprimée.
    - **Sans effet** : golden identique. À 10⁵ personnes et avec les deux modules de départ, contre le binaire de la tâche 7, les 17 fichiers ont les mêmes lignes : 14 sont identiques à l'octet, et les trois qui ont une colonne `kind` diffèrent par son dictionnaire, qui a une valeur de plus.
    - **Écarts** : EAD-064 ajouté ; EAD-007, EAD-015 et EAD-032 revus.
    - **Vérification** : `scripts/check-full.sh` vert : 588 tests en dev, 518 en tsan, 590 en release, 160 tests Clerk (interpréteur et C). Deux premiers passages avaient échoué, chaque fois sur un test nouveau : un temporaire lu après sa destruction (ASan), puis l'étiquette `[omp]` oubliée (fausses courses de TSan avec GCC). Clang 19 : 557 tests rapides en release et 557 en tsan, plus les douze de la retraite progressive en tsan, sans course. Temps `release` : 14,86 s (14,81 à 15,07) ; binaire de la tâche 7, remesuré ensuite : 14,84 s ; garde-fou 20 s. CI non lancée.

- [x] **9. Retraite progressive : choix, service, départ définitif**
  - Propension tirée une fois par personne (flux dédié `Progressive = 12`), comme le versant. Effet au premier mois où les conditions sont réunies, si la personne est en emploi et n'a pas de départ prévu. Colonne `persons::PlannedProgressive`, écrite à l'étape f.
  - À l'effet, l'épisode d'emploi est fermé et rouvert avec la quotité et le salaire réduit ; les droits continuent de s'acquérir.
  - Fin de l'emploi : fraction supprimée, sans nouvelle demande possible. Le droit la suspend seulement : écart à inscrire. Départ : lignes `Progressive` closes, pensions définitives avec plancher. Décès : réversion comme pour un actif.
  - *Fin* : avec une propension nulle, sorties identiques à la tâche 7 ; sinon, les personnes hors du dispositif sont inchangées, à leurs liens près ; une trajectoire complète relue à la main.
  - **À savoir** (tâche 8) :
    - *entrées* : un `DepartEnRetraite` avec `progressive`, `effet_rg` toujours, et `effet_public` à la même date si la personne a droit à une pension publique. Un ancien agent qui a moins de deux ans de services n'y a pas droit : ses services sont rétablis au régime général. Aucune autre pension personnelle. Les scénarios n'attachent pas encore `retraite_progressive.csv` à `BaremesRg::progressive` : sans lui, `MissingBareme` ;
    - *droits à la date d'effet* : l'emploi continue. Les lignes de l'année (`DroitsRg`, `DroitsAgircArrco`, `DroitsFp`) la couvrent donc en entier, alors que la liquidation provisoire s'arrête à l'effet. Il faut des lignes arrêtées à cette date, comme `arret_du_compte` le fait pour une cessation ;
    - *plancher* : garder `rg_sans_majoration` et le revaloriser chaque année avec la pension, puis le passer en `plancher_rg`. Il n'a pas de colonne dans `Pensions` ; la fraction ne permet pas de le retrouver au centime ;
    - *service* : revaloriser le montant **entier**, puis appliquer `LotFractionProgressive`. `MonthlyAmount` doit être la fraction. Les fonctions de service écartent aujourd'hui les lignes `Progressive`, et `ajouter_pensions` les refuse (`assert`) ;
    - *salaire ramené au temps complet* : diviser par la quotité le traitement qui sert à la pension publique (L. 15), et le dernier salaire que lisent les règles du cumul. Le SAM et les points gardent le salaire perçu ;
    - *services à temps partiel* : jours × quotité dans la liquidation (R. 26 : 1 188 jours à 60 % en font 713, cas R4), mais entiers dans la durée d'assurance, et dans les conditions de 2 ans et de 17 ans de services ;
    - *pension complète* : liquidation ordinaire de tous les droits, Agirc-Arrco compris, sans coefficient gardé ; RAFP à ce moment seulement. Les anciennes règles du cumul restent celles de qui a commencé avant 2027 (sources, § 6 o) ;
    - *invariants* : `validate` accepte une ligne `Progressive`, mais signale sa date de fin, son minimum et ses trimestres manquants. À définir : une seule période, jamais en même temps qu'un `DroitPropre`, mêmes dates dans tous les régimes ;
    - *surcotisation* d'un salarié à temps partiel (L. 241-3-1) : pas de modèle, écart à inscrire.
  - **Compte rendu** (26/12/2026) :
    - **Choix** : disposition et quotité sont deux tirages par personne (flux `Progressive = 12`), refaits à l'identique par le départ et par `Transitions`, sans colonne. `persons::PlannedProgressive` est écrite à l'étape f, après les départs : au premier mois de l'année suivante où chacun des régimes de base l'accorde, si la personne occupe un emploi à temps plein, n'a pas de départ planifié cette année-là et n'a jamais eu de retraite progressive. Effets à partir de 2026.
    - **Emploi** : `Transitions` coupe l'épisode à la date d'effet et le rouvre avec la quotité et le salaire réduit. Une transition ou un décès d'ici là annule la planification. L'emploi garde son ancienneté.
    - **Droits** : `DroitsFp` a deux colonnes de plus, `TraitementTempsPlein` (L. 15) et `JoursLiquidables` (R. 26). La liquidation provisoire part de lignes arrêtées à l'effet, refaites pour elle seule : fin du trimestre civil précédent au régime général, veille de l'effet pour les points et les services.
    - **Service** : une ligne `Progressive` par régime ; `MontantEntier` est revalorisé, puis la fraction s'y applique. Fin au premier du mois qui suit l'emploi. `Plancher` est revalorisé jusqu'à la pension complète du régime général, même après la fin de l'emploi, puis remis à zéro.
    - **Décès** : la réversion est celle d'un actif. Le test compare avec une carrière jumelle au même salaire réduit, sans retraite progressive.
    - **Règles du cumul** : la première entrée en jouissance est l'effet de la retraite progressive (sources, § 6 o). Règle Catala, double natif et cas Clerk A1 ter.
    - **P et O** restent vraies : voir `departure.hpp`. Le salaire réduit peut faire perdre des trimestres, mais leur nombre ne baisse jamais quand la date avance, à quotité constante dans l'année ; la quotité n'entre ni dans les conditions de deux et de dix-sept ans, ni dans la durée d'assurance. `test_progressive.cpp` refait les deux balayages naïfs des douze mois avec des candidats à mi-temps, et celui de la retraite progressive.
    - **Preuve, propension nulle** : 10⁵ personnes, 2020-2070, deux modules, contre le binaire de la tâche 8. Les 15 fichiers ont les mêmes lignes et les 203 colonnes communes sont identiques ; `montant_entier`, `plancher` et `planned_progressive` sont vides.
    - **Preuve, valeurs par défaut** : contre la propension nulle, mêmes populations. Hors des personnes en retraite progressive, épisodes, droits, dates de départ et pensions propres sont identiques. Seules changent les réversions de 113 conjoints (112 avec `HasardCale`) et les pensions qui en dépendent, l'ASPA de 6 (11), et l'effet planifié pour 2071 de 10 personnes.
    - **Valeurs par défaut**, arbitraires (EAD-065) : propension de 2 % pour les hommes et de 3,5 % pour les femmes, quotité uniforme de 40 à 80 %. Au 31 décembre, ramené à 68,4 millions d'habitants :

      | | DREES, fin 2024 | `TauxPlein`, 2026 | `TauxPlein`, 2030-2070 | `HasardCale`, 2030-2070 |
      | :- | -: | -: | -: | -: |
      | Personnes | 42 440 | 39 123 | 44 025 | 42 974 |
      | Part de femmes | 68 % | 56,2 % | 69,6 % | 70,5 % |
      | Âge moyen | 62,3 ans | 62,5 ans | 63,1 ans | 62,9 ans |

      L'effectif repose sur 48 personnes simulées à la fois. L'âge n'est pas réglé.
    - **Effets**, `TauxPlein` : 849 personnes, à 61,5 ans et pour 2,6 ans en moyenne ; 274 perdent l'emploi avant le départ. 733 partent à la même date, 53 plus tard, une plus tôt (un départ pour carrière longue annulé dans le seul scénario de référence, EAD-056). À date égale, pension complète plus faible de 2,6 % en moyenne, de 16 % au plus. Masse des pensions propres : + 0,04 %.
    - **Comparaison appariée**, deux conséquences corrigées ou documentées. Une fraction publique qui commence dans le champ d'une réforme rend la personne concernée, même sans pension complète avant la fin de l'horizon. Un départ reculé d'une année civile peut laisser place à une retraite progressive l'année du départ de référence : divergence `other`, 9 cas sur 9 686 quand chacun y est disposé (nouveau test lent).
    - **Générateur de populations** : il ne tirait presque jamais de retraite progressive. Corrigé ; six mutateurs en étaient dépendants.
    - **Golden** régénéré cinq fois. Quatre fois sans aucune valeur changée : colonnes nouvelles de `droits_fp`, de `persons` et de `pensions`, clés du scénario, valeurs par défaut (seul `scenario-defaut.toml` change). Puis `run-reference` avec une propension d'une sur deux. Huit personnes y prennent une retraite progressive. Vérifié par programme : aucune ligne d'une autre personne ne change, sauf l'effet planifié de deux d'entre elles.
    - **Trajectoire relue à la main** : personne 242 de `tests/golden/run-reference`, un homme né le 2/11/1963, salarié du privé jusqu'en 2011, puis fonctionnaire de l'État. Montants mensuels en euros courants, recalculés des textes et des barèmes, sans le modèle : **tous égaux au centime**.
      - *Au 1/1/2026*, 62 ans. Durée : 96 trimestres au régime général et 56 dans la fonction publique, soit 152 (150 exigés). Il en manque 18 sur 170, taux × 0,775. Quotité tirée : 66 %, donc une fraction de 34 %. Salaire : 28 488,15 € à temps complet, 18 802,18 € ensuite (euros de 2020).
      - *Régime général* : 21 années retenues, moyenne 34 966,23 € × 1,152 = 40 281,09 €. × 50 % × 0,775 × 96/170 / 12 = **734,54 €** ; servi 249,74 €.
      - *SRE* : 5 382 jours, soit 59 trimestres. 25 017,38 € × 75 % × 59/170 × 0,775 / 12 = **420,56 €** ; servi 142,99 €.
      - *Agirc-Arrco* : 8 379,23 points × 1,4315 € × 0,805 / 12 = **804,66 €** ; servi 273,58 €. Coefficient : 12 trimestres à 1 % et 6 à 1,25 %. Pas de RAFP.
      - *Service*, au 1er janvier, montant entier puis servi :

        | | 2027 | 2028 | 2029 | 2030 |
        | :- | -: | -: | -: | -: |
        | Revalorisation | 1,019 | 1,016 | 1,018 | 1,018 |
        | Régime général | 748,50 → 254,49 | 760,48 → 258,56 | 774,17 → 263,22 | 788,11 → 267,96 |
        | SRE | 428,55 → 145,71 | 435,41 → 148,04 | 443,25 → 150,71 | 451,23 → 153,42 |
        | Valeur du point | 1,4587 | 1,4755 | 1,4947 | 1,5142 |
        | Agirc-Arrco | 819,95 → 278,78 | 829,39 → 281,99 | 840,18 → 285,66 | 851,14 → 289,39 |

      - *Droits acquis* : quatre trimestres par an, entiers. En 2026, traitement perçu 16 942,96 €, au temps complet 25 671,16 € ; 365 jours comptent pour 240,9.
      - *Départ le 1/6/2030*, premier mois où la durée atteint 170 : 152 + 16 + 2 (151 jours en 2030). Fractions closes ce jour-là.
      - *Régime général* : même moyenne × 1,235, 50 %, 96/170, soit **1 016,08 €**. Le plancher, 788,11 €, est sans effet.
      - *SRE* : 6 445,92 jours liquidables, 71 trimestres. Traitement annuel au temps complet 28 252,74 € ; 75 % × 71/170, soit 737,48 €. Minimum garanti : 1 464,53 € × 64,375 % = **942,79 €**, versé à sa place.
      - *Agirc-Arrco* : sans minoration, **1 057,32 €**. *RAFP* : 5 997,33 points × 0,06078 € × 1,20 / 12 = **36,45 €**.
    - **Défauts volontaires** : 69, tous retirés, 65 dans le C++ et 4 dans la règle Catala du cumul. 67 sont détectés, dont trois seulement après l'ajout de tests : retraite progressive au 1er janvier d'un emploi commencé ce jour-là, ligne du régime général d'un agent public qui n'y a jamais été affilié, ligne manquante à l'audit. Les deux autres ne changent aucun résultat : à la planification, n'exiger l'accord que d'un seul des deux régimes de base. Ils appliquent les mêmes conditions à la même durée ; l'exigence reste, par prudence.
    - **Écarts** : EAD-065 ajouté ; EAD-007, EAD-058 et EAD-064 revus.
    - **Vérification** : `scripts/check-full.sh` vert : 609 tests en dev, 533 en tsan, 611 en release, 161 tests Clerk (interpréteur et C). Deux premiers passages avaient échoué, chacun sur un test lent : des seuils d'effectifs écrits pour la population de release, alors que les sanitizers en simulent dix fois moins ; puis un test de la tâche 5 qui attendait, pour un emploi repris, le salaire réduit de la retraite progressive, et non celui du temps complet. Les deux tests sont corrigés, le code n'a pas changé. Un test de la tâche 8, qui ajoute des fractions à la main, fixe désormais une propension nulle. Clang 19 : 576 tests rapides en release et 576 en tsan, sans course. Temps `release` : 15,64 s en médiane (15,61 à 15,70) ; binaire de la tâche 8, remesuré juste avant : 15,10 s (14,86 à 15,32) ; garde-fou 20 s. CI non lancée.

- [x] **10. Ressources et sorties**
  - Ressources de la réversion du régime général (`reversion_rg.cpp`) et de l'ASPA (`module_aspa.cpp`) : salaire des retraités, réductions, nouvelles pensions, selon la tâche 1.
  - Reste de J4 (EAD-024) : calculer la réversion Agirc-Arrco avant celle du régime général, pour la majoration de 11,1 %. La réversion publique ouverte le même jour n'est traitée que si la circulaire est accessible.
  - Agrégats annuels : cumulants, réductions, retraites progressives, secondes pensions, départs pour carrière longue. Panel et `docs/scenarios.md`.
  - **À savoir** (tâche 8) : une retraite progressive compte dans les masses des agrégats, pas dans les effectifs ; l'ASPA la compte déjà, à sa fraction ; la réversion du régime général l'ignore (`pensions_propres`).
  - **À savoir** (tâche 9) :
    - *colonnes* : `pensions::MontantEntier` et `pensions::Plancher`, nulles hors des lignes `Progressive`. Après `End`, la fraction, le montant entier et les montants de base sont à zéro ; `AmountAtStart` reste. Le plancher du régime général, lui, court jusqu'à la pension complète de ce régime ;
    - *période* : `periode_progressive` et `emploi_progressif` donnent l'emploi à temps partiel, sa quotité et sa fin. Ne pas la déduire des seules lignes de pension ;
    - *agrégats à créer* : ouvertures, retraites progressives en service au 31 décembre, sommes par régime. Aujourd'hui elles sont dans les masses de pensions propres, dans aucun effectif. Pour l'effectif et l'âge, compter comme la DREES : personnes en cours de retraite progressive au 31 décembre (EAD-065) ;
    - *ressources* : l'ASPA compte la fraction servie tant que la ligne est ouverte. La réversion du régime général l'ignore (`pensions_propres`), mais compte le salaire réduit : les ressources du conjoint sont donc sous-évaluées. À trancher ici ;
    - *écarts* : EAD-007, EAD-064 et EAD-065.
  - *Fin* : chaque filtre sur `PensionKind` est un `switch` exhaustif ou un test positif ; servi = dû − réduction vérifié dans les agrégats.
  - **Compte rendu** (27/12/2026) :
    - **Ressources** de la réversion du régime général et de l'ASPA (`docs/sources-J4bis.md`, § 6 g). Une réduction de cumul n'y change rien. Une pension publique suspendue le mois d'avant compte pour zéro. Les secondes pensions du régime général et de l'Agirc-Arrco comptent, celles du partenaire aussi. La fraction d'une retraite progressive compte, sans être une pension personnelle pour la date définitive. La seconde réversion Agirc-Arrco compte pour l'ASPA, pas pour la réversion du régime général.
    - **Agirc-Arrco avant le régime général** : ses réversions entrent dans le plafond de la majoration de 11,1 % (R. 353-12), pas dans les ressources.
    - **Réversion publique ouverte le même jour** : **elle compte à plein dès l'ouverture**, comme en J4 (décision de l'utilisateur, 27/12/2026). Ses raisons : les ressources s'examinent sur les trois mois civils précédant l'effet, ou sur douze si elles dépassent le quart du plafond ; la circulaire CNAV n° 2010-58 semble distinguer l'ouverture du droit de ses révisions ultérieures. Interprétation provisoire, **à vérifier quand le site de l'Assurance retraite sera sorti de maintenance** (EAD-024). La lecture littérale du commit 358fdcf (zéro à l'ouverture, puis le mois suivant, ou jamais si la réversion du régime général est déjà définitive) est défaite par un nouveau commit, avec ce qui en découlait : date de réexamen à l'ouverture d'une réversion publique, suspension lue le mois d'avant, mensualités du plafond de la majoration de 11,1 %.
    - **Gardé de 358fdcf** : la révision le premier du mois qui suit l'effet d'une pension personnelle, d'une nouvelle pension ou d'une fraction de retraite progressive, ou la fin de celle-ci. Elle ne dépend pas de la lecture de l'ouverture : la circulaire n° 2010-58, § 22 et 24, l'écrit pour une réversion déjà servie, exemples datés à l'appui, et remplace la règle de 2006 (révision à l'effet). Avant, le réexamen avait lieu le jour de l'effet, quand la pension n'avait encore rien versé, et manquait pour les nouvelles pensions et les fractions. Effet : à 10⁵ personnes, 27 dossiers de réversion sur 42 509 (`TauxPlein`) et 28 sur 42 439 (`HasardCale`) diffèrent à la fin, par le servi de l'année ou la date définitive ; aucune masse au 1er janvier ne change.
    - **« Trois mois, ou douze »** (R. 353-1) : le modèle suit la règle pour ouvrir le droit (cas 3 de `test_rg_reversion.catala_fr`), et les réversions publiques comptent pour trois ou douze mensualités selon la période (test ajouté). Restent au registre : période retenue pour la réduction et réversions publiques ouvertes plus tard (EAD-024), montants au niveau de l'année du calcul (EAD-028), rétablissement examiné sur trois mois seulement (EAD-029, ajouté).
    - **Effet sur les masses**, 10⁵ personnes, 2020-2070, montants mensuels au 1er janvier, contre le binaire de la tâche 9 :

      | | `TauxPlein` | `HasardCale` |
      | :- | -: | -: |
      | Réversions du régime général : ressources | − 0,64 % | − 0,62 % |
      | … Agirc-Arrco dans le plafond de la majoration | − 0,002 % | − 0,002 % |
      | … dates de révision des pensions propres | 0 | 0 |
      | … total | − 0,64 % | − 0,62 % |
      | Toutes les réversions | − 0,23 % | − 0,23 % |
      | ASPA | + 0,86 % | + 1,36 % |

      Le calendrier de 358fdcf ajoutait 11,5 % et 10,7 % à la masse des réversions du régime général (total : + 10,8 % et + 10,0 %). Cette hausse a disparu : contre le binaire de fef3f03, le dernier avant ce calendrier, les 48 mesures communes d'`aggregates` sont identiques ligne à ligne, avec les deux modules. Le modèle sans l'élément gardé donne exactement les pensions et les dossiers de fef3f03.
    - **Sans effet ailleurs** : personnes, unions, épisodes, droits, départs, pensions propres (premières, secondes, progressives), réversions publiques, RAFP et Agirc-Arrco, réductions de cumul sont identiques à ceux du binaire de la tâche 9, avec les deux modules.
    - **Agrégats** : 29 mesures de plus, décrites dans `docs/scenarios.md`. Le panel suffit à toutes les refaire. Un programme Python indépendant l'a fait à 10⁵ personnes, année par année et avec les deux modules : toutes égales, sauf le dû et le servi de 2020, invérifiables parce que les montants de T0 ne sont pas dans le panel. Aucune retenue ne dépasse le dû ; personne n'est à la fois cumulant et en retraite progressive.
    - **Filtres sur `PensionKind`** relus un par un. `switch` exhaustifs : les trois fonctions de `enums.hpp`, `columns.hpp`, `pensions_propres` (`module_rg.cpp`), `add_year` (`tables.cpp`). Partout ailleurs, tests positifs sur une valeur ou appels de ces fonctions : `validate.cpp`, `departure.cpp`, `module_rg.cpp`, `module_aspa.cpp`, `reversion_rg.cpp`, `reversion_agirc_arrco.cpp`, `catala_reversion.cpp`, `cumul.hpp`, `audit.cpp`, `coverage.cpp`, `paired.cpp`, `paired.hpp`.
    - **Défaut corrigé** : au rejeu, une fraction était close dès l'année de son ouverture, la fin de l'emploi étant déjà connue. Sans effet avant 2026, donc dans aucune simulation.
    - **Défauts volontaires** : 35, tous retirés, tous détectés, dont six seulement après l'ajout de tests. Douze de plus après la décision du 27/12/2026, tous détectés et retirés : réversion publique du jour comptée pour zéro ou au prorata, trois mensualités sur douze mois, dates de réexamen, plafond de la majoration, mois de suspension.
    - **Golden** régénéré : 29 colonnes. Les réversions du régime général des personnes 101, 108 et 134 (`run-reference`) et 236 (comparaison), changées par 358fdcf, ont repris leur valeur antérieure. Vérifié par programme contre fef3f03 : mêmes pensions, à l'identifiant de ligne près, et mêmes agrégats communs.
    - **Écarts** : EAD-007, EAD-024, EAD-028, EAD-029, EAD-034, EAD-035, EAD-060 et EAD-063 revus.
    - **Hors tâche, non corrigé** : les réversions du régime général de défunts différents s'additionnent dans le dépassement, alors que la circulaire n° 2006-37, § 32, les écarte ; la circulaire n° 2026-29 (carrières longues) est à confronter aux sources ; une personne morte un 1er janvier n'entre pas dans `deaths`.
    - **Vérification** (refaite le 28/12/2026, après la décision) : `scripts/check-full.sh` vert : dev 614/614, tsan 537/537, release 616/616, Catala 161/161 dans les deux modes ; clang 19 : 580 tests rapides en `release` et 580 en `tsan`, plus les 30 de la retraite progressive en `tsan`. Simulation native à 1 thread, médiane de cinq : 16,68 s (16,57 à 16,84), contre 16,46 s (16,40 à 16,67) pour le binaire avec le calendrier de 358fdcf, mesuré juste avant ; garde-fou 20 s. La veille : 16,08 s pour la tâche close, 15,86 s pour la tâche 9. Les 580 tests rapides prennent 12 minutes en dev. CI : non lancée.

- [x] **11. Contrefactuel apparié**
  - `scenarios/cumul_anciennes_regles.toml` ; `ReformScope` (`paired.hpp`) étendu : concernées = première pension de base dès le 1/1/2027 et emploi après le départ.
  - **À savoir** (tâche 9) :
    - la règle de cumul suit la première entrée en jouissance, retraite progressive comprise : une personne dont la retraite progressive commence en 2026 garde les anciennes règles. « Première pension dès le 1/1/2027 » doit donc lire l'effet de la retraite progressive, s'il y en a une ;
    - une retraite progressive peut naître d'un départ reculé, l'année du départ de référence : divergence `other` (`docs/scenarios.md`). Une fraction publique ouverte dans le champ d'une réforme rend la personne concernée.
  - **À savoir** (tâche 10) :
    - `may_differ` et `ReformScope` : la date d'application du cumul déplace `reductions_cumul`, `droits_cumul`, les secondes pensions et leurs réversions. S'y ajoutent, chez une autre personne, la réversion du régime général (ressources : seconde pension du bénéficiaire ou de son partenaire, pension publique suspendue) et l'ASPA. Les seuils et les parts ne changent que les réductions : ils ne touchent aucune ressource ;
    - lien par la réversion : la seconde pension d'un **partenaire** vivant est une ressource, comme celle du bénéficiaire ;
    - `paired/` cumule encore des montants **dus** (`Servi`, malgré son nom). Pour le gain net d'une réforme du cumul, en déduire les réductions et la suspension de `reductions_cumul` ;
    - `YearlyTables::before_year` précède la simulation de chaque année : `simulate_tracked` le fait ;
    - mesures à comparer : `cumulants_nouvelles_regles`, `pensions_reduites`, `reduction_base_sum`, `suspension_base_sum`, `pension_servie_sum`.
  - *Fin* : 16 réplications, audit annuel, code 0 ; aucun épisode ni aucune date de départ changés ; écart nul pour les personnes ni concernées ni liées.
  - **Compte rendu** (28/12/2026) :
    - **Livré** : `scenarios/cumul_anciennes_regles.toml` (`date_application = 2200-01-01`) ; `may_differ` accepte `legislation.reforme_cumul.*` ; `ReformScope` gagne `cumul`.
    - **Champ.** Est concerné qui a au moins une ligne de `reductions_cumul` (un emploi après le départ, une pension de base ouverte) et dont la première entrée en jouissance d'une pension de base, retraite progressive comprise, tombe entre les deux dates d'application. Le champ lit les règles des **deux** scénarios : la comparaison inverse vise les mêmes personnes, pour des écarts opposés.
    - **Liens.** Changer de jeu de règles déplace la date du cumul intégral, donc `droits_cumul`, la seconde pension et la suspension : cela lie par la réversion (conjoint survivant, partenaire d'un bénéficiaire du régime général) et par l'ASPA du foyer. Le seuil et les parts, seuls, ne changent que des réductions : ils ne lient personne.
    - **Gain net** : les montants dus gardent leur colonne, leur sens et leurs valeurs (`total_cumul`). Quatre colonnes s'ajoutent : réductions de base, réductions complémentaires, suspensions, et `total_servi_cumul`, le total dû moins ces retenues. **Le gain net se lit désormais dans `delta_total_servi_cumul`** ; pour les réformes sans effet sur les retenues, les deux écarts sont égaux. Golden régénéré, colonnes antérieures identiques ; `docs/scenarios.md` le dit.
    - **Critère de fin tenu** : 16 réplications l'une après l'autre, 2020-2070, module `TauxPlein`, backend Catala, audit annuel, **code 0**, en 11 min 21 s et 2,4 Go. Un programme Python indépendant relit le panel des 217 247 personnes : épisodes, personnes (dates de départ comprises), unions, droits et premières pensions identiques ; écart nul pour les 191 532 personnes ni concernées ni liées ; les 17 082 concernées, recalculées depuis les épisodes et les pensions, sont exactement celles du modèle.
    - **Résultats : un effet mécanique.** Les comportements sont exogènes : ni départ ni emploi ne réagit à la réduction. L'écart est « anciennes règles maintenues » moins référence ; l'effet de la loi est donc l'**opposé**. Par réplication (13 578 personnes suivies, 10⁴ à T0), 2020-2070, euros de 2020 ; moyenne ± écart-type entre les 16 réplications (erreur type : le quart) :

      | | Référence (nouvelles règles) | Anciennes règles maintenues |
      | :- | -: | -: |
      | Personnes concernées | 1 068 ± 23 (7,9 %) | les mêmes |
      | … dont une retenue au moins | 403 ± 16 | 138 ± 10 |
      | Réductions, pensions de base | 6,55 ± 0,41 M€ | 2,35 ± 0,46 M€ |
      | Réductions, complémentaires | 0,40 ± 0,05 M€ | 0,23 ± 0,04 M€ |
      | Suspensions (50 ± 7 personnes) | 1,40 ± 0,41 M€ | 0 |
      | Total retenu | **8,35 ± 0,64 M€** | **2,58 ± 0,45 M€** |
      | Secondes pensions, personnes concernées | 713 ± 21 | 870 ± 24 |
      | … régime général, montant mensuel moyen à l'effet | 69,8 ± 2,8 € | 67,9 ± 2,7 € |
      | … Agirc-Arrco, montant mensuel moyen à l'effet | 19,0 ± 0,9 € | 18,7 ± 0,9 € |

      Maintenir les anciennes règles verserait **7,35 ± 0,54 M€** de plus aux personnes concernées : 5,78 M€ de retenues en moins et 1,57 ± 0,15 M€ de montants dus en plus, surtout des secondes pensions. Soit 6 879 ± 424 € par personne concernée, 1,79 % de ce qui lui est versé, et 0,32 ± 0,03 % de toutes les pensions et de l'ASPA. Sur 1 068 concernées, 449 ± 18 y gagnent, 21 ± 6 y perdent, 598 ± 16 ne voient aucun écart. Autres personnes : 540 ± 24 liées, dont 51 ± 7 changent, pour 0,02 ± 0,06 M€, un écart qui ne se distingue pas de zéro.
    - **Vérification hors du modèle** : la règle du cumul a été réécrite en Python d'après les textes cités dans `cumul.catala_fr`, sans appeler le modèle, et appliquée à toutes les personnes concernées des 16 réplications. Entrées lues dans le panel : épisodes, dates, première pension à son effet, trimestres manquants. Les 122 002 lignes de réduction (règle, revenu, réductions, suspension, mois), les 92 012 lignes de droits de cumul (salaire, trimestres, jours ; points non refaits) et les 49 101 secondes pensions sont égales **au centime**.
    - **Une personne concernée refaite entièrement à la main** (9751, réplication 0 ; né le 14/7/1962, part à taux plein le 1/4/2027, retravaille à 47 % du 14/7/2027 au 7/5/2031), depuis ses salaires :
      - *première pension* : salaire annuel moyen 45 935,35 €, 172 trimestres pour 169 requis, surcote de 3,75 %, soit 1 985,75 € ; Agirc-Arrco, 4 824,42 points × 1,4587 / 12 = 586,45 € ;
      - *règles de la référence* : moitié du revenu au-delà du seuil jusqu'à 67 ans (1/8/2029). 2027 : (12 306,25 − 7 000) / 2 = 2 653,13 €. 2028 : (26 914,49 − 7 172,36) / 2 = 9 871,07 €. 2029, sept mois : (16 017,43 − 7 348,96) / 2 = 4 334,24 €. Droits nouveaux à partir de 67 ans : 9 trimestres, seconde pension de 63,73 € + 17,27 € le 1/6/2031 ;
      - *anciennes règles* : taux plein après l'âge légal, donc cumul intégral dès le départ. Aucune réduction ; 16 trimestres, seconde pension de 112,54 € + 37,31 € ;
      - *gain net* jusqu'au décès (25/9/2041) : 13 863,69 € de réductions et 6 648,60 € de seconde pension, soit **20 512,29 €** de 2020. Le modèle donne le même montant.
    - **Trois trajectoires relues** (montants en euros courants, tous refaits hors du modèle ; pour 9158 et 5474, à partir des salaires et des points reportés dans le panel) :
      - *carrière longue, puis emploi* (9158, réplication 0 ; née le 18/10/1966, début d'activité avant 20 ans) : départ le 1/4/2028 à 61 ans et 5 mois, avec 174 trimestres ; salaire moyen de ses 23 meilleures années (mère de deux enfants), 1 708,32 € + 572,66 €. Emploi du 24/7/2031 au 17/10/2039. Réductions de 1 692,85 €, 8 940,63 € et 6 952,95 € de 2031 à 2033, puis plus rien : cumul intégral à 67 ans, le 1/11/2033. Seconde pension le 1/11/2039, 181,67 € + 56,59 €. Sous les anciennes règles : aucune réduction, 252,49 € + 78,11 € ;
      - *cumul de 65 à 69 ans, réduction puis seconde pension* : la personne 9751 ci-dessus ;
      - *retraite progressive jusqu'à la réversion*. La personne 242 relue à la tâche 9, prolongée jusqu'en 2070, meurt sans conjoint le 30/11/2039 ; ses pensions de 2039 (1 193,05 €, 1 107,00 €, 1 191,39 € et 42,62 €) sont exactes, mais **elle ne laisse aucune réversion**. La lecture se finit donc sur une autre, 5474 (réplication 1 ; né le 8/1/1965) : emploi à 75 % le 1/1/2030, un quart des pensions provisoires (1 067,10 € et 369,57 €, 151 trimestres sur 170, 9 manquants avant 67 ans), soit 266,78 € + 92,39 €. Départ à 67 ans, le 1/2/2032, avec 159 trimestres : 1 353,03 € + 444,97 € ; le plancher (1 105,86 €) est sans effet. Mort le 7/5/2060. Son ex-épouse, divorcée et non remariée, reçoit au 1/6/2060 la réversion du régime général, 54 % de 2 229,69 €, soit 1 204,03 € entière, car ses ressources, 3 182,57 €, laissent 1 736,63 € sous le plafond de 4 919,20 €. S'y ajoute celle de l'Agirc-Arrco : 60 % des points × 359/477, mois de mariage sur mois d'assurance, soit 308,06 €.
    - **Défauts volontaires** : 41, tous détectés par les tests, tous retirés : champ et liens (23), retenues et gain net (8), `compare` (4), moteur, règle et audit (6). Trois l'ont été seulement après l'ajout de tests : une complémentaire antérieure à la première pension de base, colonnes de réduction interverties, règle qui oublie la retraite progressive. Les contrôles du critère ont été éprouvés aussi sur le programme lui-même (deux réplications de 1 400 foyers) :

      | Défaut | `compare`, audit annuel | Contrôle externe, sans audit |
      | :- | :- | :- |
      | fin d'un emploi qui dépend des règles | code 3 | épisodes différents |
      | date de départ qui dépend des règles | code 3 | dates différentes |
      | règle fausse pour des assurés d'avant 2027 (deux façons) | code 0 : les deux droits sont cohérents | écart d'une personne ni concernée ni liée |
      | réduction fausse d'un centime | code 3 | rien : l'erreur est la même des deux côtés |

      Audit et comparaison sont donc complémentaires : aucun des deux ne suffit.
    - **Écarts** : EAD-007 et EAD-058 revus.
    - **Vérification** : `scripts/check-full.sh` vert : dev 620/620, tsan 539/539, release 622/622, Catala 161/161 dans les deux modes. Un premier passage avait échoué en release sur un seul test, le gain des nombres aléatoires communs, qui appliquait ses règles aux trois retenues, génération par génération : 0,2 à 4 personnes en portent une par génération et par réplication à cette taille. Ces règles s'appliquent maintenant à la somme des générations pour ces trois indicateurs (gains de 12,9, 10,7 et 7,7 pour un minimum de 4), et l'écart nul des générations non concernées, à chacune. Rien ne change pour les autres indicateurs. Clang 19 : 584 tests rapides en `release` et 584 en `tsan`, plus les 30 de la retraite progressive en `tsan`. Simulation native à 1 thread, médiane de cinq : 16,69 s (16,54 à 16,71), contre 16,54 s (16,44 à 16,62) pour le binaire d'avant la tâche, mesuré juste avant ; garde-fou 20 s. CI : non lancée.

- [x] **12. Mesures et clôture**
  - Étape `j4bis` de `scripts/bench-catala.sh`, `docs/mesures-catala-J4bis.md`. Critères du backend natif réappliqués aux nouvelles familles.
  - Registre relu, SPEC.md, CLAUDE.md, `.claude/rules/legislation.md` et `legislation/README.md` à jour. Points laissés à J5.
  - **À savoir** (tâche 11) :
    - *familles à mesurer*. En C++ : `cumul` et l'âge des carrières longues. En Catala seul, même avec le backend natif : `nouvelle_pension_rg` et `fraction_progressive`. Leur appliquer les critères de J1 ;
    - *étape `j4bis`* : reprendre `j4`, et mesurer aussi `cumul_anciennes_regles.toml`. `microsim_sim_profile` applique déjà `reforme_cumul`. Temps : 16,69 s en natif à 1 thread, dont 5,48 s de législation, pour un garde-fou de 20 s ;
    - *seize réplications* en Catala avec audit annuel et panel complet : 11 min 21 s, 2,4 Go, 4 threads ;
    - *documents* : `docs/scenarios.md`, SPEC.md § 9 et 10 et README décrivent déjà le contrefactuel et le gain net. Restent CLAUDE.md (jalon) et les règles ;
    - *signalé, non corrigé* : pour les leviers **autres** que le cumul, `reform_scope` ne lit que le scénario de réforme. Une référence elle-même réformée (comparaison inverse) y donne un champ vide ou faux. Avec `reforme_cumul`, les deux sens marchent ;
    - *signalé, non corrigé* : une personne morte un 1er du mois a la retenue de ce mois, mais pas la mensualité dans les cumuls de `paired/` (convention des cumuls, antérieure) ;
    - *signalé, déjà au registre* (EAD-062) : la première pension valide jusqu'à quatre trimestres l'année de l'effet, même au 1er avril. La personne relue ici en tire toute sa surcote de 3,75 % (172 trimestres au lieu de 169) ;
    - *pour J5* : l'écart mesuré est mécanique. Une réaction de l'emploi des retraités à la réduction en changerait la taille, peut-être le signe pour certaines personnes.
  - **Compte rendu** (28/12/2026) :
    - **Mesures** ([mesures-catala-J4bis.md](mesures-catala-J4bis.md)) : simulation native à 1 thread **16,29 s** (16,14 à 16,44), marge de 3,6 s sous le garde-fou de 20 s ; 14,70 s à 6 threads ; 89,1 s avec Catala seul. À part : `HasardCale` 20,78 s, hors du garde-fou ; anciennes règles du cumul 16,75 s.
    - **Pas de nouveau backend natif** : p₁ = 33,4 % (seuil 50 %), G = 1,48 (seuil 2), adaptateur 5,5 % du temps Catala, 28,6 % au plus par famille en borne haute (seuil 1/3). `nouvelle_pension_rg` et `fraction_progressive`, encore en Catala seul, prennent 0,06 s à elles deux : rien à faire.
    - **Registre relu en entier contre le code** : fichiers, identifiants et tests cités existent. Corrigés : EAD-006, 007, 008, 013, 024, 035, 045, 055, 059 et 061 à 064. Cinq lectures de la tâche 1 n'étaient qu'aux sources (§ 6 b, d, i, j et o) ; elles sont maintenant au registre.
    - **Circulaire CNAV n° 2026-29** lue en entier, confrontée aux sources et au code : conforme sur les âges, les durées, le début d'activité, les périodes réputées cotisées et le taux plein. Elle confirme les deux trimestres pour enfants en tout. **Une contradiction** : l'ASPA est ouverte dès 62 ans au retraité pour carrière longue, le modèle attend 65 ans. Elle n'est pas locale (règle Catala, tri natif, module, audit, golden) : inscrite, non corrigée (EAD-035). Enjeu mesuré par une version provisoire du modèle, défaite ensuite : 118 allocataires de plus sur 8 098, +0,5 % de masse.
    - **Prorata de D. 161-2-19 chiffré** hors du modèle, avec la règle du cumul réécrite à la tâche 11 : la lecture littérale baisserait les réductions de 19,7 %.
    - **Sites** : ceux de la CNAV et de l'Agirc-Arrco répondent de nouveau. Aucune règle rouverte ; liste ci-dessous.
    - **Contrefactuel cohérent avec le code final** : les 16 réplications de la tâche 11 ont été refaites avec le programme de clôture, audit annuel, code 0, 11 min 21 s, 2,4 Go. Les 200 tables Parquet sont identiques à l'octet.
    - **Vérification** : `scripts/check-full.sh` vert : dev 620/620, tsan 539/539, release 622/622, Catala 161/161 dans les deux modes. Clang 19 : 584 tests rapides en `release` et 584 en `tsan`, plus les 30 de la retraite progressive en `tsan`. Golden identique. Temps `release` après ces vérifications : 16,47 s (16,40 à 16,69). Aucun changement du modèle dans cette tâche, donc aucun défaut volontaire. CI : non lancée.

## Cas types à écrire en tâche 1

| Dispositif | Cas |
| :- | :- |
| Carrière longue | début à 17 ans, départ à 60 ans ; un trimestre cotisé manquant ; né en décembre, 4 trimestres ; génération 1965 avant et après le 1/9/2026 ; fonctionnaire et polypensionné |
| Cumul dès 2027 | avant l'âge légal ; entre l'âge légal et 67 ans, sous et au-dessus du seuil ; 67 ans en cours d'année ; réduction qui dépasse la pension de base ; suspension |
| Cumul avant 2027 | intégral ; plafonné par 160 % du SMIC ; plafonné par le dernier salaire |
| Seconde pension | effet en 2026 plafonné (cas fictif, voir § 6 j des sources) ; effet en 2028 non plafonné |
| Retraite progressive | 60 ans, quotité de 60 % ; décote plafonnée à 25 % ; pension définitive au plancher ; polypensionné public et privé |

## Au registre des écarts (à partir de EAD-058)

Comportements exogènes ; lectures de la tâche 1 (tableau du § 10 de [sources-J4bis.md](sources-J4bis.md)) ; réduction rattachée à l'année du revenu ; emploi de retraité dans le privé seulement ; même employeur et rupture du lien ignorés ; revenus de remplacement absents après le départ ; date de demande de la seconde pension ; pas de retraite progressive avant 2026 ; accord de l'employeur et changement de quotité ignorés ; report de la pension anticipée des anciens actifs. EAD-005, 007, 024, 032, 038, 039 et 044 sont à réviser. Chaque écart s'inscrit dans le commit qui le crée.

## Hors de J4 bis

- **J5** : calage des risques et des propensions, réaction des comportements aux règles, `ValeurOption`.
- **Non prévu** : indépendants, handicap et inaptitude (EAD-006), activités exemptées du cumul, départs carrière longue avant T0.

## Risques

| Risque | Parade |
| :- | :- |
| LFSS 2027 ou décisions du Conseil constitutionnel qui changent ces règles | relecture en tâche 1 ; barèmes en CSV, dates en leviers |
| Site de l'Agirc-Arrco inaccessible | lire l'accord national sur Légifrance ; sinon, règle marquée « non lue » et écart inscrit. L'utilisateur peut déposer les documents dans `~/microsim-documents/` |
| Lecture oubliée de la retraite absorbante, fausse sans erreur | tâche 4 sans effet, test par ancienne lecture |
| P ou O fausse pour les carrières longues | balayage naïf des 12 mois |
| Golden illisible | tâches 2, 4 et 8 sans effet sur les pensions ; risques nuls pour isoler 5 et 9 |
| Dépassement de 20 s | temps `release` relevé à chaque tâche ; pas d'optimisation tant qu'il est tenu |

## Vérification

À chaque tâche, avec `CMAKE_BUILD_PARALLEL_LEVEL=4 CTEST_PARALLEL_LEVEL=1 OMP_NUM_THREADS=4` (RAM limitée) :

1. `cmake --build --preset dev && ctest --preset dev -L fast` (tous les tests `[fast]`, environ 12 min) ; en cours de travail, `scripts/check-fast.sh`, lancé aussi par le hook `Stop`, sans les tests `[long]` de plus de 2,5 s (environ 1 min) ;
2. `./build/dev/tests/microsim_tests "[golden]"`, et `scripts/regen-golden.sh` seulement si la tâche change les sorties ;
3. tests Clerk (`legislation/README.md`) et cas types C++ (skill `cas-type`) ; skill `new-module` pour toute colonne lue ou écrite en plus ;
4. un défaut volontaire par règle nouvelle, qu'un test doit détecter ;
5. temps : `microsim_sim_profile --backend native --households 28200 --threads 1 --repetitions 5` ;
6. `scripts/check-full.sh`, puis la CI quand l'utilisateur demande de pousser.

De bout en bout à la tâche 11 : simulation de référence et variante, audit sans écart, `compare` sur 16 réplications. Puis lecture de trois trajectoires : départ pour carrière longue suivi d'un emploi ; cumul de 65 à 69 ans avec réduction puis seconde pension ; retraite progressive jusqu'au départ et à la réversion.

## Clôture du jalon (28 décembre 2026)

**Les quatre points du critère de fin sont tenus.** La CI n'a pas été lancée : la branche n'est pas poussée.

| Point | Preuve | Résultat |
| :- | :- | :- |
| 1. Cas types des trois dispositifs, en Catala | `clerk test` sur `test_rg_carriere_longue`, `test_cumul`, `test_rg_nouvelle_pension` et `test_retraite_progressive` ; puis tous les fichiers, dans les deux modes | 37/37 ; 161/161 deux fois |
| 1. Les mêmes en C++, avec Catala et avec le backend natif | `build/release/tests/microsim_tests` avec les filtres ci-dessous | 4 803 assertions, 36 tests, tous verts |
| 2. EAD-005 levé | `grep -c "^### EAD-005" docs/ecarts-au-droit.md` | 0 ; l'écart figure parmi les levés (tâche 3) |
| 2. EAD-007 réduit aux écarts nommés | relecture : il ne décrit plus que la première liquidation unique, et renvoie à EAD-039, 058, 059 à 065 | tenu |
| 3. Contrefactuel : anciennes règles de cumul maintenues après 2027 | `microsim compare scenarios/reference.toml scenarios/cumul_anciennes_regles.toml`, 16 réplications, audit annuel, programme de clôture | code 0 ; mêmes octets qu'à la tâche 11 : aucun épisode ni aucune date de départ changés, écart nul pour les 191 532 personnes ni concernées ni liées |
| 4. Garde-fou de 20 s | `microsim_sim_profile --backend native --households 28200 --threads 1 --repetitions 5` | 16,29 s (16,14 à 16,44) dans la campagne ; 16,47 s (16,40 à 16,69) après les vérifications |

Filtres C++ : « Carrière longue : cas types\* », « cumul : cas types\* », « cumul : suspension\* », « nouvelle pension : cas types », « nouvelle pension : points Agirc-Arrco de S1 », « nouvelle pension simulée\* », « Retraite progressive : cas types\* », « Retraite progressive : fraction servie », « Retraite progressive : toutes les pensions\* », « retraite progressive simulée\* ».

Ce que J4 bis apporte : une personne peut partir avant l'âge légal pour carrière longue, réduire son activité avec une fraction de pension, retravailler après son départ, voir sa pension réduite ou suspendue, et obtenir une seconde pension.

**Portée** : les comportements (reprise d'emploi, recours à la retraite progressive) sont exogènes et arbitraires, la population est synthétique. Les montants valident la chaîne, ils ne chiffrent aucune réforme. Plusieurs lectures ne sont confirmées par aucune caisse ; la plus lourde est celle des réversions publiques (EAD-024).

## À vérifier quand les sites de la CNAV et de l'Agirc-Arrco seront accessibles

**Le 28/12/2026, ils le sont** : `legislation.lassuranceretraite.fr` et `www.agirc-arrco.fr` répondent. Légifrance refuse toujours les requêtes automatiques (403). Aucune règle n'a été rouverte pour autant : cette liste est à traiter à part. Accès : [sources-J4bis.md](sources-J4bis.md), § 1. La CNAV n'a encore rien publié sur les règles du cumul et de la seconde pension **de 2027** ; ses exposés annoncent une mise à jour.

**Liste traitée à la tâche 0 de J5**, le 28/12/2026 : statut de chaque ligne dans [sources-J4bis.md](sources-J4bis.md), § 12. Ci-dessous, la liste d'origine, dont quatre numéros de circulaire étaient faux (2024-28, 2024-12, 2025-22, 2023-25).

Du plus grand enjeu au plus petit. « Non chiffré » : aucune mesure faite.

| Écart | Lecture retenue, à confirmer | Où chercher | Enjeu |
| :- | :- | :- | :- |
| EAD-024 | une réversion publique **du même jour** que celle du régime général compte à plein dans ses ressources ; décision provisoire du 27/12/2026. L'exposé de la CNAV lu le 28/12/2026 va dans ce sens, sans traiter ce cas | CNAV, réversion : ressources et date de révision (2006-6, 2010-58 et suites) | si l'autre lecture l'emporte, réversions du régime général **+11,5 %** (`TauxPlein`), +10,7 % (`HasardCale`), et +4 % de toutes les réversions ; 5 117 couples sur 6 764 s'ouvrent le même jour. Chiffres communs aux deux lignes |
| EAD-024 | **incertain** : une réversion publique ouverte **plus tard** compte à plein dès son effet, pas le mois suivant ; gardé par décision du 28/12/2026 | circulaire 2010-58, § 22, et R. 173-17 : ce § 22 vise-t-il les réversions publiques ? | 596 réversions du régime général sur 13 955 |
| EAD-059 | D. 161-2-19 (revenus × mois d'affiliation / 12) n'est pas appliqué à des salaires déjà mensuels | instructions CNAV de 2027, à paraître | réductions des nouvelles règles **−19,7 %** (6,95 à 5,58 M€ de 2020 pour 10⁴ personnes, 2020-2070) ; 554 réductions annuelles sur 952 |
| EAD-059 | seuil de 7 000 € jamais proratisé ; deux calculs l'année d'un changement de tranche ; rente de la RAFP réduite | les mêmes | non chiffré |
| EAD-062 | seconde pension : trimestres de l'année de l'effet limités aux trimestres civils entiers ; mois incomplets en trentièmes ; plafond du salaire réduit à la période ; plafond de 5 % du PASS abrogé aussi pour les anciens assurés | CNAV sur le cumul (2024-12, 2025-22, 2026-07) ; instructions de 2027 | faible : au plus deux trimestres l'année de la première pension |
| EAD-062 | **première** pension : quatre trimestres possibles l'année de l'effet. Règle connue par une note de 2008 seulement | CNAV, validation de la durée d'assurance | toutes les pensions ; +3,75 % de surcote pour la personne relue à la tâche 11 |
| EAD-063 | points Agirc-Arrco en cumul dès 67 ans pour une première pension de 2027 ; pas de minimum sur la seconde réversion, un seul examen des ressources ; assuré mort avant sa seconde pension | Agirc-Arrco, cumul ; CNAV, instructions de 2027 | non chiffré |
| EAD-064 | coefficient Agirc-Arrco de 0,78 au-delà de 20 trimestres manquants ; plafond du minimum provisoire sur les montants entiers ; surcote provisoire due ; plancher sans minimum ni majoration ; carrière longue et retraite progressive au choix | CNAV 2023-25 et 2024-28 ; Agirc-Arrco, retraite progressive | coefficient : au plus 14 points sur la fraction Agirc-Arrco. Le reste : non chiffré |
| EAD-064 | quotités de 40 à 80 % appliquées aux fonctionnaires | code général de la fonction publique, L. 612-1 ; service des retraites de l'État | non chiffré |
| EAD-061 | anciennes règles : accord Agirc-Arrco plutôt que L. 161-22, al. 3 ; troisième limite omise ; retraite progressive commencée avant 2027 soumise aux anciennes règles | CNAV 2018-22 et 2025-22 ; Agirc-Arrco, cumul | non chiffré ; s'éteint avec ces assurés |
| EAD-055 | trois doutes sur les trimestres pour enfants (bonification de L. 12, b ter ; naissance avant le recrutement ; quatre par année) | circulaire 2026-29, annexe 4, et doctrine de l'État | au plus deux trimestres, pour des mères fonctionnaires |
| EAD-055 | clause de sauvegarde : compte arrêté au 30/6/2023, proratisation sur 169 ou 170 | CNAV 2023-14 et 2024-28 | un ou deux trimestres sur le dénominateur, effets de 2023 à 2026 |
| EAD-024 | réversions de défunts différents additionnées dans le dépassement, contre la circulaire 2006-37, § 32 | la même, et ses suites | non chiffré ; suppose deux veuvages |
| EAD-029 | réversion rétablie d'elle-même, sur trois mois de ressources | CNAV 2005-17, § 321, et suites | non chiffré |
| EAD-040 | trimestres pour enfants : priorité de R. 173-15 | CNAV, coordination | non chiffré |
| EAD-051 | agent mort sans pension : durée requise avant 60 ans, minimum garanti | doctrine de l'État et de la CNRACL | non chiffré |
| EAD-018, EAD-027 | arrondi des pensions revalorisées ; pension du défunt reprise à 50 % ; plancher de la majoration de 10 % | CNAV, revalorisation et réversion | un centime par an ; décotes de `HasardCale` |

**Confirmé** le 28/12/2026 par la circulaire CNAV n° 2026-29 : deux trimestres pour enfants **en tout** (EAD-055), et l'essentiel des carrières longues ([sources-J4bis.md](sources-J4bis.md), § 11). **Contredit** : l'ASPA est ouverte dès 62 ans au retraité pour carrière longue (EAD-035), ce n'est plus une lecture à vérifier mais une correction à faire.

Restent aussi à lire les décisions 2026-918 DC et 2026-919 DC (404 le 28/12/2026) : article 72 du PLF 2027 sur la RAFP (EAD-045).

## Points laissés à J5

Tout ce que les tâches 1 à 12 ont signalé sans le corriger.

| Point | Fichier | Effet | Proposition |
| :- | :- | :- | :- |
| ASPA à 65 ans pour un retraité pour carrière longue, au lieu de 62 (EAD-035) | `legislation/commun/aspa.catala_fr`, `src/legislation/native_aspa.cpp`, `src/legislation/module_aspa.cpp`, `src/legislation/audit.cpp` | 118 allocataires manquants sur 8 098, 0,5 % de la masse | une entrée par membre (voie du départ), un levier d'âge, un cas type ; golden et contrefactuel à refaire |
| Première pension : jusqu'à quatre trimestres l'année de l'effet (EAD-062) | acquisition de l'année du départ : `include/microsim/legislation/adaptation_rg.hpp`, `src/legislation/module_rg.cpp` | durée surestimée d'au plus trois trimestres, donc surcote et taux ; toutes les pensions | à corriger **avant** le calage, dans une tâche à part ; confirmer d'abord la règle |
| Réversions de défunts différents additionnées (EAD-024) | `src/legislation/reversion_rg.cpp` | réversions trop réduites après deux veuvages | grouper par défunt ; mesurer d'abord le nombre de cas |
| Champ d'une réforme : `reform_scope` ne lit que le scénario de réforme, sauf pour le cumul | `src/output/paired.cpp`, `src/app/compare.cpp` | comparaison inverse (référence réformée) : personnes concernées vides ou fausses | lire les deux scénarios, comme `reforme_cumul` ; indispensable si J5 change la référence |
| L'audit annuel refuse un levier de durée sans date | `src/legislation/audit.cpp` | code 3 à tort : les pensions du rejeu sont recalculées avec la loi réformée | date obligatoire pour ces leviers, comme pour l'âge |
| Mort un 1er du mois : la retenue du mois est comptée, pas la mensualité | `src/output/paired.cpp` | gain net faux d'une mensualité, pour ces personnes | même convention des deux côtés |
| Mort un 1er janvier absente de `deaths` | `src/output/tables.cpp` | décès de l'année sous-estimés d'un jour | compter les décès de [1/1, 31/12] |
| Durée requise d'un agent mort avant 60 ans (EAD-051) | `legislation/fonction_publique/fp_liquidation.catala_fr` | réversions publiques des décès précoces un peu faibles | confirmer, puis Catala et natif ensemble |
| Un départ reculé fait naître une retraite progressive : divergence classée `other` dans `paired/` | `src/output/paired.cpp` | lecture des diagnostics seulement ; décrit dans `docs/scenarios.md` | une catégorie à part, si le besoin s'en fait sentir |
| L'aide de `microsim compare` ne cite pas `legislation.reforme_cumul` | `src/app/cli.cpp` | texte seulement, la clé est acceptée | ajouter `cumul` à la liste |
| Débuts d'activité : 44 % avant 20 ans, aucun avant 16 ; pic de départs en 2020 (EAD-057) | `SyntheticParams`, générateur | part et âge des carrières longues non interprétables | tâches de calage de la population |
| Pension publique suspendue pendant un cumul, faute d'avoir demandé celle du régime général (EAD-039) : 471 anciens agents à 10⁵ personnes avec `TauxPlein`, 1 258 avec `HasardCale` | `src/engine/departure.cpp` | dépend du report de la pension du régime général, hypothèse du modèle | revoir avec le module de départ |
| Emploi des retraités et retraite progressive exogènes (EAD-058, EAD-065) | `include/microsim/engine/transition_params.hpp` | le contrefactuel du cumul est un **effet mécanique** : ni départ ni emploi ne réagit | caler les risques, puis une réaction à la pension |
| `HasardCale` : 20,8 s, au-dessus de 20 s | — | hors du garde-fou, qui ne porte que sur `TauxPlein` | décider au plan de J5 s'il doit le couvrir |

Les points de J4 pour J5 ([plan-J4.md](plan-J4.md), « Clôture du jalon ») restent valables.

## Annexe : textes déjà lus, pour la tâche 1

Lus dans l'archive LEGI du 8/11/2026 et ses mises à jour jusqu'au 25/12/2026. Accès : [sources-J2.md](sources-J2.md), § 1. À relire avant de coder : ce tableau donne les versions, pas les textes.

| Texte | Version (LEGIARTI) | Objet |
| :- | :- | :- |
| L. 351-1-1 CSS | 000053280379 | carrières longues, principe |
| L. 25 bis CPCMR | 000053280372 | même règle, fonction publique |
| D. 351-1-1 CSS | 000054059621 dès le 1/9/2026 ; 000053356023 du 1/1 au 31/8/2026 ; 000047634571 du 1/9/2023 au 31/12/2025 | âges par génération |
| D. 16-1 CPCMR | 000054059616 | âges, fonction publique |
| D. 351-1-2 et D. 351-1-2-1 CSS | 000053356011 et 000054589209 | périodes réputées cotisées ; trimestres pour enfants |
| D. 351-1-3 CSS, D. 16-3 CPCMR | 000053356007, 000047634511 | début d'activité |
| L. 161-22 CSS | 000053279730 ; ancienne : 000047453712 | cumul, réduction |
| L. 161-22-1, -1-1 et -1-2 CSS | 000053279754, 000053279747, 000053279758 ; anciennes : 000047453688, 000051289731 | nouveaux droits, seconde pension |
| D. 161-2-6 à -8 CSS | 000055052854, 000055052843, 000055052831 | rupture du lien, suspension, seuil de 7 000 € |
| D. 161-2-10 CSS | 000055052805 | calcul et imputation de la réduction |
| D. 161-2-19 CSS | 000055052684 | années incomplètes, changement de tranche d'âge |
| D. 161-2-7 à -10 CSS, anciens | 000047961745, 000047961731, 000047961722, 000047961712 | plafond des anciennes règles |
| D. 161-2-22-1 CSS | 000047958952 | 5 % du PASS, abrogé pour les effets dès 2027 |
| L. 84 CPCMR, art. 58 décret CNRACL | 000053279635, 000055052490 | renvoi des régimes publics aux règles du CSS |
| L. 161-22-1-5 CSS, L. 89 bis CPCMR | 000052437156, 000048834938 | retraite progressive |
| D. 161-2-24, -24-3 et -24-7 CSS | 000051944356, 000053355891, 000047959215 | âge, fraction, plancher de la pension définitive |
| R. 161-19-5, -6, -9 et -11 CSS | 000047961040, 000047961034, 000053335391, 000053335393 | 150 trimestres, quotité, décote, suppression |

Âge d'un début avant 20 ans, par date de naissance (pensions dès le 1/9/2026) :

| Naissance | Âge | Naissance | Âge |
| :- | :- | :- | :- |
| 1/9/1961 – 31/8/1963 | 60 ans | 1966 | 60 ans 9 mois |
| 1/9 – 31/12/1963 | 60 ans 3 mois | 1967 | 61 ans |
| 1964 | 60 ans 6 mois | 1968 | 61 ans 3 mois |
| 1/1 – 30/11/1965 | 60 ans 9 mois | 1969 | 61 ans 6 mois |
| décembre 1965 | 60 ans 8 mois | 1970 | 61 ans 9 mois |

Repères d'observation (DREES, *Les retraités et les retraites*, édition 2026, fiches 18, 22 et 23) : cumulants, 10,1 % des retraités de 60 à 64 ans, 6,6 % de 65 à 69 ans, 1,6 % à 70 ans ou plus ; 21,4 % des retraités nés en 1950 ont cumulé avant 67 ans ; 70,5 % des cumulants à temps partiel ; retraite progressive, 62,3 ans en moyenne et 68 % de femmes.
