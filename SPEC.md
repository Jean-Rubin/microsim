# Spécification — modèle de microsimulation dynamique des retraites

*Version 0.2 — 12 décembre 2026 — issue de l'interview de cadrage ; Q1 à Q3 tranchées. Nom du projet à définir.*

Légende des statuts :

- **[D]** décidé lors de l'interview ;
- **[P]** proposé par défaut, à confirmer ;
- **[Q]** question ouverte, à trancher avant le jalon indiqué.

---

## 1. Objectifs et périmètre

### 1.1 Finalités [D]

1. **Évaluation de réformes** : effets redistributifs d'une réforme par rapport à la législation de référence, ventilés par génération, sexe, décile (de salaire de carrière ou de pension), régime.
2. **Outil d'apprentissage** : maîtriser l'ensemble de la chaîne (population, comportements, législation, calibration), sans contrainte de production.

Hors objectif : projections financières à caractère officiel, pilotage automatique du système, bouclage macroéconomique.

### 1.2 Cadre [D]

- Projet **personnel, open source**.
- Population **uniquement synthétique** : aucune microdonnée confidentielle. Le dépôt entier peut être public et tout le code peut être développé avec un assistant.
- Licence **[D] Apache-2.0**, identique à celle de Catala. Conséquence : on ne reprend **aucun code de Destinie 2**, qui est sous GPL-3. S'en inspirer reste possible : documentation, méthodes publiées.

### 1.3 Champ législatif de la première version complète [D]

| Bloc | Contenu |
| :- | :- |
| Salariés du privé | Régime général (CNAV) + Agirc-Arrco |
| Fonction publique | SRE (État) et CNRACL (territoriale, hospitalière), dont catégories actives ; RAFP (retraite additionnelle) |
| Droits dérivés et minima | Réversion (tous régimes du champ), minimum contributif, minimum garanti FP, ASPA |

Conséquence : les **polypensionnés privé/public** entrent dans le champ.

Hors champ en V1 : indépendants, régimes spéciaux.

**[D]** Départ pour carrière longue, cumul emploi-retraite et retraite progressive : faits à J4 bis (§ 13 ; `docs/plan-J4-bis.md`). La retraite n'est plus un état absorbant : un emploi privé peut suivre le départ. Il ne change rien à la première pension ; en cumul intégral, il ouvre une seconde pension. Une retraite progressive peut précéder le départ. `Transitions` tire l'emploi d'un retraité, les modules de départ le recours à la retraite progressive, avec des paramètres exogènes et arbitraires jusqu'à J5 (EAD-007, EAD-058, EAD-065).

---

## 2. Vue d'ensemble de l'architecture

```
 ┌──────────────────────────────────────────────────────────────────────┐
 │ Scénarios (fichiers TOML)  →  CLI  →  sorties Parquet + manifeste    │
 └───────────────────────────────┬──────────────────────────────────────┘
                                 │
 ┌───────────────────────────────▼──────────────────────────────────────┐
 │ Moteur C++23 orienté données (tables en colonnes, typage fort)       │
 │                                                                      │
 │  [1] Population synthétique initiale (génération ; calage dès J5)    │
 │  [2] Boucle annuelle :                                               │
 │        a. transitions en temps continu (épisodes, risques concurrents)│
 │        b. unions (b1, b1 bis), naissances (b2), puis ménages (b3)    │
 │        c. alignement démographique                                   │
 │        d. bilan annuel → couche d'adaptation légale                  │
 │        e. appels législatifs : acquisition / liquidation / service   │
 │           puis allocations de solidarité (e bis : ASPA)              │
│           et arrivées de l'année (e ter : immigration nette)         │
 │        f. décision de départ (module interchangeable)                │
 │  [3] Agrégation, comparaison référence/réforme                       │
 └───────────────────────────────┬──────────────────────────────────────┘
                                 │ interface LegislationBackend (concept C++)
              ┌──────────────────┴───────────────────┐
     ┌────────▼─────────┐                   ┌────────▼─────────┐
     │ Backend Catala   │  (V1)             │ Backend natif C++│ (si nécessaire)
     │ compilé en C     │                   │ optimisé         │
     └──────────────────┘                   └──────────────────┘
```

L'étape c ne tire rien en J1 : l'alignement démographique doit connaître θ avant les dates, il est donc calculé dans les étapes a (décès) et b2 (naissances), a priori (§ 5.1). L'étape c reste réservée à un alignement a posteriori, si un module en demande un.

L'étape b compte quatre étapes du registre : la vie des unions (b1, `MarcheMatrimonial`), leur formation (b1 bis, `PartnerMatching`), les événements démographiques datés (b2, `Births`), qui lisent les unions de l'année, et les ménages (b3, `HouseholdDynamics`), qui lisent tout ce qui précède.

L'étape d n'a pas de module non plus : le bilan annuel est une fonction pure des épisodes d'une personne sur une fenêtre (`engine/bilan.hpp`), appelée avec trois fenêtres (année civile, année jusqu'au départ, projection jusqu'à une date candidate). La couche d'adaptation légale le traduit en entrées du backend au moment de l'appel, à l'étape e ou f.

L'étape e ter (`NetImmigration`, J5) ajoute les personnes arrivées dans l'année, datées du 1er janvier t+1. Elle suit la législation de l'année, qui ne les voit donc pas, et précède l'étape f, qui prépare l'année t+1 pour tous.

Le départ de l'année t est décidé à l'étape f de t−1, avec les droits au 31 décembre t−1 et une projection des trimestres de t, puis programmé : `Transitions` le lit l'année suivante (colonne `PlannedRetirement`, lecture décalée déclarée) et le traite comme un événement daté, en concurrence avec le décès et les transitions. Les tables ne faisant que croître, on ne pourrait pas retirer après coup les épisodes postérieurs à un départ découvert à l'étape e. La date d'effet au régime général et à l'Agirc-Arrco est planifiée à la même étape (colonne `PlannedEffetRg`), et lue à l'étape e de t : c'est le jour du départ, ou plus tard pour qui part avec une pension publique (§ 5.3). Un départ que seule la règle des carrières longues ouvre est marqué (`DepartAnticipe`, J4 bis) : toute transition avant sa date l'annule, parce qu'elle peut refermer le droit.

Principes transverses [D] :

- **C++ intégral pour le simulateur.**
- **Conception orientée données** : tables en colonnes ; les modules sont des fonctions sur des colonnes.
- **Garanties par le typage** : grandeurs et contrats de modules vérifiés à la compilation.
- **Paramètres et scénarios comme données.**
- **Législation derrière une interface à backends interchangeables.**

---

## 3. Modèle temporel [D]

### 3.1 Principe : épisodes en temps continu, bilan annuel

- La simulation avance par **années civiles**.
- À l'intérieur de chaque année [t, t+1), la situation de chaque individu évolue en **temps continu**. Les transitions sont tirées de **modèles de durée à risques concurrents**.
- Une même année peut donc contenir plusieurs épisodes, par exemple emploi puis chômage puis emploi. Un pas annuel strict ne sait pas représenter ce cas.
- En fin d'année, un **bilan annuel** agrège les épisodes de l'année et produit les entrées législatives : salaires soumis à cotisation, périodes assimilées, durées par régime, etc.
- Les événements **datés** (naissance, décès, mise en couple, séparation, départ à la retraite) portent une date précise.

### 3.2 Algorithme de transition [D, tâche 6]

- Les risques sont **constants par morceaux**. Coupures : anniversaires, 1er janvier (fin de l'année simulée) et seuils d'ancienneté dans l'état (par exemple, fin d'indemnisation du chômage). Tirage par inversion du risque cumulé, en parcourant les morceaux (`engine/hazard.hpp`).
- **Risques concurrents : un temps latent par risque, puis le minimum.** Chaque tirage est indexé par (personne, année, risque, k-ième réalisation de ce risque dans l'année) et ne dépend pas des autres risques. Une réforme qui réduit un seul risque ne change donc la trajectoire que des personnes chez qui ce risque se réalise. La méthode équivalente en loi (temps du risque total, puis cause au prorata) ne le garantit pas, et le test des nombres aléatoires communs la rejette.
- **Horloges reprises [D, J3, tâche 1]** : sur le marché du travail, une horloge exponentielle par (personne, année, risque), le risque étant l'état de destination. Quand un autre événement survient, le risque cumulé déjà consommé est ôté, et l'horloge continue dans le nouvel état, au risque de cet état. Un nouveau tirage (k + 1) n'a lieu qu'à la réalisation du risque. C'est exact en loi (absence de mémoire) ; repartir du même tirage sans ôter le risque consommé serait biaisé. Une horloge qui sonne plus tard le jour même où un autre événement prend effet compte comme réalisée, sans effet (au plus un événement par jour).
- **Décès : une seule horloge par personne et par année**, indépendante du marché du travail. Une réforme du marché du travail ne change aucune date de décès.
- Vectorisation **par tours** : tous les individus actifs tirent leur prochain événement. Ceux dont la date reste dans l'année passent au tour suivant. Chaque événement avance d'au moins un jour, d'où au plus 366 tours. Les tours n'écrivent rien dans la population : un journal est appliqué en série à la fin de l'étape.
- **Emploi après le départ [D, J4 bis, tâche 5]** : dans la même étape, une fois les départs placés, un retraité reprend un emploi privé, puis le quitte et revient en retraite, par la même méthode : une horloge par état (flux `CumulEmploi`), risque de reprise selon l'âge, l'ancienneté du départ et le diplôme, risque d'arrêt selon l'âge. L'exposition commence le jour du départ. Le salaire est celui du dernier emploi avant le départ, à la quotité tirée. Ces risques ne changent rien de ce qui précède le départ, ni aucun départ (EAD-058).
- Un épisode en cours au 31 décembre continue l'année suivante. Le calcul reprend avec les tirages de l'année t+1, ce qui est exact en loi (risques markoviens en état, âge et ancienneté). Le découpage par année relève du bilan annuel.
- **Vie des unions** (étape b1, `engine/matrimonial.hpp`) : un seul module ferme les unions, à la première des deux dates, séparation ou décès d'un partenaire (à date égale, le veuvage). Risque de séparation selon l'ancienneté de l'union, multiplié à partir du mariage ; risque de mariage des couples non mariés. Une horloge par risque, par année et par couple, indexée par le plus petit `PersonId` ; le mariage coupe le risque cumulé de l'horloge de séparation sans nouveau tirage.
- **Appariement annuel** (étape b1 bis, `engine/matching.hpp`) : les majeurs sans union entrent en recherche selon un risque par âge, sexe et union passée. Les paires admissibles sont prises par score croissant (écart d'âge, écart de diplôme, bruit propre à la paire ; départage par `PersonId`) : c'est l'unique appariement stable, indépendant de l'ordre de parcours et des threads. Une fenêtre d'écart d'âge borne le coût. L'union commence à la plus tardive des deux entrées en recherche ; elle n'est exposée à la séparation et au mariage qu'à partir du 1er janvier suivant. Rien de ce que la législation peut changer n'est lu. Journal annuel : `MatchingLog`.
- Naissances à l'étape b2, après les décès, les fins et les formations d'union. Les nouveau-nés passent par un tampon, sont ajoutés en fin d'étape dans l'ordre canonique, et leurs risques démarrent l'année suivante.
- **Fécondité** : le risque d'accouchement dépend de l'année, de l'âge atteint, du nombre d'enfants déjà nés et de la vie en couple le jour même (union en cours ou non), coupé aux dates des unions. Les cibles d'alignement ne distinguent pas les couples : elles restent respectées (§ 5.1).
- **Ménages** (étape b3, `engine/households.hpp`) : les événements de l'année sont repris un par un, par date. Un couple fonde son ménage, chacun y venant avec sa descendance ; à la séparation, un parent garde le logement et les enfants communs, et l'éducation par l'autre est tirée ; un enfant part entre 18 et 28 ans ; un mineur dont le parent gardien meurt rejoint son autre parent vivant. L'éducation donnée par un parent ne change plus à partir de ses 55 ans, âge minimal de liquidation du modèle. La table des ménages ne fait que croître : un ménage quitté par tous reste vide.
- Multiplicateurs exogènes de risque par cellule (famille de risque × sexe × âge), égaux à 1 par défaut (`engine/hazard_scales.hpp`) : réformes et variantes d'un risque.
- Alignement démographique (§ 5.1) : un multiplicateur θ par cellule, calculé dans le module qui tire les événements, avant les dates (`engine/alignment.hpp`).
- Les interactions de population (marché matrimonial) ne se règlent pas individu par individu. Les individus entrent dans un état « en recherche » par un risque ; l'appariement se fait ensuite par fenêtre **annuelle [D]** ; les personnes non appariées restent en recherche. L'appariement ne lit que l'âge, le sexe, le diplôme et les liens familiaux, jamais ce que la législation peut changer (état, salaire, pension) : une réforme ne recompose pas les couples (§ 9).

### 3.3 Représentation du temps

- **[P]** Dates internes au jour (`std::chrono::sys_days`), cohérentes avec les dates Catala.
- **[D]** Un événement tiré à l'instant continu τ (en jours depuis le début du jour d'origine) prend effet le jour origine + ⌈τ⌉, borne exclusive comme toutes les fins `[début, fin)`. La date de décès est donc le premier jour où la personne n'est plus en vie. Conséquences : jamais d'épisode vide, au plus un événement par jour, et P(effet > origine + n) = exp(−H(n)) exactement aux jours entiers.
- **[P]** Départs en retraite au **1er du mois**, comme en droit.
- **[D]** Année de départ **T0 = 2020**. **[P]** Horizon **2070**, comme les exercices du COR.

---

## 4. Population et ménages

### 4.1 Entités [D : ménages complets]

| Table | Contenu principal |
| :- | :- |
| `Personnes` | sexe, date de naissance, diplôme, date de décès, ménage courant, date d'entrée en recherche d'un partenaire (`SearchSince`, absente sinon), versant de la fonction publique (J4, absent sans emploi public), début d'activité au sens des carrières longues (J4 bis, fixé l'année des 21 ans), date de départ en retraite (J4 bis : début du premier épisode de retraite, absente avant) ; l'état courant est déduit du dernier épisode, jamais stocké |
| `Unions` | deux personnes, dates de début et de fin, motif de fin (séparation, veuvage), date de mariage (absente : union non mariée) |
| `Filiations` | parent ↔ enfant, enfant élevé ou non (pour les majorations et les durées) |
| `Ménages` | composition courante ; départ des enfants, cohabitation |
| `Épisodes` | personne, début, fin, état, attributs (salaire, régime, catégorie FP, quotité de travail, …). Après le départ, seuls la retraite et l'emploi privé sont permis |
| `Droits` | état des droits, **une table par régime** (`DroitsRg` en J1 et J2, `DroitsAgircArrco` en J3, `DroitsFp` en J4), une ligne par personne et par année : durées, points, salaires portés au compte, … |
| `Pensions` | pensions en cours de service, par régime et par type (droit propre, réversion ; J4 bis : seconde pension acquise en cumul intégral, et sa réversion ; fraction servie pendant une retraite progressive, qui s'éteint à la pension complète et laisse un plancher au régime général) ; montant mensuel courant, revalorisé chaque 1er janvier. Une pension en points (Agirc-Arrco) garde ses points et son coefficient, et son montant est recalculé chaque année ; une réversion éteinte par un remariage (Agirc-Arrco) ou suspendue par une vie en couple (fonction publique, RAFP) garde sa ligne, avec une date de fin et des montants nuls ; la suspension peut cesser, et la date de fin s'efface |
| `Allocations` | ASPA (J3), une ligne par personne et par période de service : début, fin, montant mensuel courant. Réexaminée chaque 1er janvier ; à part des pensions |
| `ReductionsCumul` | cumul d'un emploi et d'une retraite (J4 bis), une ligne par retraité et par année où il travaille : règle, revenu, réduction des pensions de base et des complémentaires, pension de base suspendue. `Pensions` garde le montant dû ; servi = dû − réduction − suspension |
| `DroitsCumul` | droits acquis en cumul intégral (J4 bis), une ligne par personne et par année du seul emploi qui en donne : premier jour, salaire porté au compte, trimestres, durée, points Agirc-Arrco. À part des `Droits` : la première pension ne les lit jamais |

Les personnes portent aussi la date de départ et la date d'effet au régime général planifiées pour l'année à venir (`PlannedRetirement` et `PlannedEffetRg`, écrites par le module de départ, lues l'année suivante), la marque d'un départ, planifié ou fait, que seule la règle des carrières longues ouvre (`DepartAnticipe`), et la date d'effet planifiée d'une retraite progressive (`PlannedProgressive`). Elles portent enfin leur état d'inaptitude ou d'invalidité et son début (`Inaptitude`, `DebutInaptitude`, J5), tirés une fois pour toutes. Le journal `LegislationLog` (année, personne, appel, erreur) recueille les échecs du backend ; il n'est pas un état du monde et la simulation s'arrête sur toute ligne nouvelle.

**[P]** Identifiants stables égaux aux indices :

- jamais de suppression : un décès met à jour un indicateur ;
- les entrées (naissances, migrations) s'ajoutent en fin de table ;
- compactage éventuel hors de la boucle chaude seulement.

**[D]** Une personne décédée reste dans les tables avec ses liens : unions, filiations, épisodes jusqu'au décès, et plus tard droits et pensions. C'est indispensable à la réversion. Son ménage est son **dernier ménage** ; la composition courante d'un ménage est l'ensemble de ses membres vivants.

### 4.2 États des épisodes [P]

Emploi privé, emploi FP (sédentaire / actif), chômage indemnisé, chômage non indemnisé, maladie / invalidité, études, inactivité, retraite.

### 4.3 Population synthétique initiale

La population initiale est construite en deux phases.

#### Phase 1 (J1 à J4) — purement synthétique [D]

On ne demande à la population générée **aucune propriété statistique**. Elle doit seulement respecter les **contraintes de types** et les **invariants** du modèle. Elle sert à faire tourner et à tester la mécanique, pas à produire des résultats interprétables.

- **Générateur** : il tire, à T0 = 2020, des personnes, des ménages, des unions, des filiations et un **historique d'épisodes passés complet**. Les lois de tirage sont arbitraires mais bornées.
  - **[D] Valide par construction** : chaque foyer d'origine est tiré dans un ordre causal (référent, unions successives, enfants, ménages à T0, épisodes). Chaque date est tirée dans un intervalle calculé d'avance ; rien n'est tiré puis rejeté, et `validate` sert de filet.
  - **[D]** Il produit dès la phase 1 des conjoints décédés (veuvage) et quelques enfants décédés.
  - **[D]** Des cas limites sont produits volontairement, avec une petite probabilité : naissances un 29 février ou un 1er janvier, jumeaux, union à l'âge minimal, écarts parent-enfant aux bornes, événements le même jour, départ à l'âge minimal. Un **rapport de couverture** compte, dans la population, combien de fois chaque situation apparaît.
  - Code : `include/microsim/population/synthetic.hpp`, `synthetic_params.hpp`, `coverage.hpp`.
- **[D, J5, tâche 8]** Avec les fichiers de `params/demographie/`, le générateur part de la **situation observée** au 1er janvier 2020 (sexe, âge, situation conjugale, Insee) : chaque foyer reçoit d'abord cet état, puis un passé compatible (union, conjoint décédé, ex-conjoint, enfants). La pyramide et les parts de mariés et de veufs sont donc des entrées, pas des résultats (EAD-084). Un enfant majeur à T0 sort du modèle à ses 18 ans : il compte pour les droits de ses parents, pas dans la population (EAD-085).
- **Droits cohérents par construction [P]** : les droits à T0 sont obtenus en **rejouant l'acquisition** (backend législatif) sur les épisodes passés. Les pensions des retraités présents à T0 sont obtenues en rejouant la **liquidation** à leur date de départ. L'invariant « droits = acquisition(épisodes) » est donc vrai dès le départ, sans imputation.
- Quand une règle n'existe pas encore pour une période passée, la version simplifiée en vigueur est appliquée rétroactivement. C'est une simplification à inscrire au registre (§ 6).
- **Validation** : une fonction `validate(Population)` contrôle tous les invariants. Elle s'applique à la population générée, puis à chaque année simulée dans les builds de débogage (§ 12).
- **[D] Avant le rejeu des droits**, la population a un type distinct, `PopulationBeforeReplay`, que le moteur n'accepte pas. `validate` y contrôle le socle commun **et** exige des tables `Droits`, `Pensions` et `Allocations` vides. La population complète reçoit à la place les invariants de cohérence des droits. Le socle n'est donc jamais affaibli.
- **[D, J5, tâche 6]** Le générateur ne tire aucun départ : sa sortie a le type `PopulationSansDeparts`, et le rejeu tire les départs passés année par année, en demandant le droit à la législation. Aucun âge n'est recopié, et aucun départ tiré n'est refusé à la liquidation (EAD-057).

Invariants minimaux [P] :

- dates de naissance dans un intervalle plausible pour les âges présents ;
- épisodes d'une même personne sans chevauchement, et tous terminés avant T0 ou en cours à T0 ;
- carrières continues : pas de trou entre deux épisodes, et une personne vivante qui a un historique a un épisode en cours ;
- unions entre deux adultes vivants aux dates de l'union ;
- écart d'âge parent-enfant dans des bornes fixées ;
- un retraité a une date de liquidation postérieure à l'âge minimal en vigueur ; un épisode de retraite commence le 1er du mois, après un âge minimal de plausibilité ;
- une date de mariage est comprise dans son union ;
- une personne en recherche d'un partenaire est vivante, majeure et sans union depuis le début de sa recherche ;
- montants monétaires positifs ou nuls ;
- chaque personne appartient à exactement un ménage ;
- un couple en cours partage un ménage ;
- un mineur qui a un parent vivant vit avec un parent vivant.

#### Phase 2 (J5) — réalisme statistique

- **Calage** de la population générée sur des marges publiées (Insee, DREES, COR) : structure par âge, sexe et statut, durées validées par génération, distribution des pensions, etc.
- **Entiérisation par duplication [D]** :
  1. On met les poids de calage à l'échelle de la taille de population voulue (§ 8.3).
  2. Chaque unité est dupliquée selon la partie entière de son poids.
  3. **[P]** La partie fractionnaire est traitée par arrondi aléatoire, ce qui préserve l'espérance.
- **[D, plan de J5]** L'unité dupliquée est le **foyer d'origine** du générateur, pour ne pas casser les liens familiaux. Le ménage ne suffit pas : les ex-conjoints et les enfants partis vivent dans d'autres ménages.
- **[D, plan de J5]** Le passé est rejoué avec les séries (prix, salaires, plafond, SMIC) et les règles de chaque époque, au lieu des règles actuelles en euros de 2020 (EAD-001, EAD-011, EAD-015). Le calage vient après ce rejeu : il peut porter sur les durées et les pensions.
- **[D, J5, tâche 9]** Poids par foyer d'origine, à rapports bornés : méthode logit de Deville et Särndal, en série. Une marge impossible est une erreur. La partie fractionnaire est traitée par arrondi aléatoire **systématique** : un seul tirage, foyers triés par sexe et âge des adultes. Désactivé par défaut (`[calage]`) ; marges et résultats : `docs/sources-J5.md`, § 12.
- **Chaque copie reçoit son propre identifiant.** Comme les tirages aléatoires sont indexés par identifiant (§ 9), les copies partagent leur passé mais leurs trajectoires futures divergent.
- La population calée doit continuer à respecter tous les invariants de la phase 1.

---

## 5. Comportements

### 5.1 Démographie [D : alignée]

- Mortalité, fécondité et solde migratoire **alignés sur les projections de population de l'Insee** (hypothèse centrale et variantes).
- **[D, tâche 7]** Méthode d'alignement : mise à l'échelle du risque (décalage du log-risque) par cellule, θ choisi pour que le total soit **exact** (quantile des temps latents, `engine/alignment.hpp`) :
  - une personne exposée a son tirage habituel Eᵢ = −log uᵢ et un risque cumulé de base Λᵢ sur son exposition de l'année. Avec le risque multiplié par θ, l'événement a lieu dans l'année si et seulement si θ ≥ Eᵢ/Λᵢ, et à la date H⁻¹(Eᵢ/θ). θ est pris dans le palier où le nombre d'événements égale la cible (moyenne géométrique du palier). Mêmes tirages, aucun aléa nouveau : les nombres aléatoires communs sont préservés ;
  - écartées : l'alignement en espérance (Newton sur Σ Pᵢ(θ) = cible), dont les totaux s'écartent de la cible d'un ordre de √cible ; l'alignement par tri sur un score (sidewalk), qui dépend de l'ordre de parcours ou tire la date à part, hors de la loi du risque, et ne fournit pas de θ ;
  - cellule = sexe × **âge atteint dans l'année** (année − année de naissance), comme les projections Insee : chaque personne reste dans une cellule toute l'année. Les cibles sont des bandes d'âges, en compte ou en taux par tête ; une bande de plusieurs âges est un regroupement déclaré. Sans cible, une cellule n'est pas alignée ;
  - ordre : θ des décès à l'étape a (exposition : l'année entière, rien ne censure le décès en J1), θ des naissances à l'étape b2 (exposition des mères jusqu'à leur décès, déjà fixé). Les nés de l'année ne sont exposés à aucun risque l'année de leur naissance ;
  - naissances : seuils d'activation des deux accouchements possibles de l'année, pondérés par les jumeaux. Le total est exact à un jumeau près ;
  - θ est borné à [θmin, θmax] (0,1 et 10 par défaut). Une cellule impossible (aucune exposition, cible hors de portée) est plafonnée et signalée ; le mode strict de `simulate` en fait une erreur ;
  - diagnostic : table `AlignmentLog` (année, événement, sexe, bande, exposés, cible, réalisé, θ, statut). Un θ qui s'éloigne de 1 révèle un risque de base mal calibré ;
  - marges multiples (raking) : prévues dans l'API, pas implémentées en J1.
- **[D, J5, tâche 8]** Taux de base de l'Insee, par année et par âge atteint (`population/demographie.hpp`). L'écart de mortalité entre diplômes, et ceux de fécondité selon le couple et le rang, conservent la moyenne de chaque âge (EAD-083, EAD-085). L'alignement sur fichier (`params/cibles/alignement_insee.csv`) est actif dans `scenarios/base.toml`. Une cible en taux est arrondie, bande par bande, avec un décalage réparti entre les bandes et les années : les petits effectifs ne sont pas toujours arrondis à zéro, et aucune cellule ne dépend de la cible d'une autre.
- **[D, J5, tâche 10]** Solde migratoire : le module `NetImmigration` ajoute chaque année le solde de l'Insee par sexe et par âge, avec diplôme, situation conjugale, enfants et emploi. L'émigration individuelle reste absente ; les soldes négatifs sont compensés dans la même génération (EAD-087). Clé `[immigration]`, active dans `scenarios/base.toml`.
- Unions, séparations, remises en couple : risques tirés de la littérature, puis appariement (§ 3.2).

### 5.2 Marché du travail

- Transitions entre états d'épisode : risques concurrents dépendant de l'âge, du sexe, du diplôme et de la durée dans l'état.
- Salaires **[P]** : effet individuel fixe + composante persistante + croissance générale exogène. Le niveau est fixé à l'entrée dans un épisode d'emploi et évolue ensuite.
- **[P]** Cadrage macro minimal, en séries exogènes par scénario : croissance du salaire moyen, inflation, plafond de la Sécurité sociale. Ces séries sont indispensables pour les revalorisations, même sans bouclage macro.

### 5.3 Départ à la retraite [D : modules interchangeables]

Interface commune : à partir de l'état légal d'un individu, le module renvoie une date de départ ou un risque mensuel de départ.

| Module | Description | Jalon |
| :- | :- | :- |
| `TauxPlein` | Départ dès que le taux plein est atteint (ou à l'âge d'annulation de la décote) | J1 |
| `HasardCale` | Risque mensuel selon l'âge et l'écart au taux plein (décote, taux plein, surcote) | J3 |
| `ValeurOption` | Arbitrage à la Stock-Wise | J5 |

**[D, J5, tâche 13 ter]** Ces modules ne choisissent pas pour tout le monde. Un pensionné d'invalidité sans emploi part d'office au premier mois où le droit s'ouvre (L. 341-15 CSS), et un inapte au travail au terme d'un délai tiré une fois (répartition publiée), au taux plein (EAD-006, EAD-092). L'état est imputé (`persons::Inaptitude`, `engine.labour.inaptitude`), avec un interrupteur.

**[D, J3, tâche 4]** `HasardCale` : chaque 1er du mois où le droit est ouvert, avec ou sans décote, on part avec la probabilité 1 − exp(−λ). λ est nul avant l'ouverture des droits et infini à un âge maximal (70 ans). Une horloge exponentielle par personne et par année de départ (flux `Depart`, § 9) : un risque plus faible chaque mois ne fait jamais partir plus tôt. Paramètres arbitraires jusqu'au calage de J5. Une réforme change aussi l'écart au taux plein à date égale : avec un âge d'ouverture relevé, la surcote commence plus tard, et certaines personnes partent plus tôt parce que le risque est plus élevé au taux plein qu'en surcote. C'est un effet du comportement choisi, à garder en tête lors du calage.

**[D, J4, tâche 4]** Une date d'effet par régime. Le départ ferme la carrière et ouvre au moins une pension de base ; la date du départ (`persons::DateDepart`) ne change plus, et rien de ce qui la suit ne modifie la première pension (J4 bis, tâche 4) ; seul un emploi en cumul intégral ouvre des droits, à une seconde pension (tâche 7). Quand cette pension est publique, celles du régime général et de l'Agirc-Arrco prennent effet plus tard, le premier 1er du mois où le régime général donne le taux plein (67 ans au plus tard) : même règle pour tous les modules, sans tirage. Tant que l'effet n'a pas eu lieu, la personne est réexaminée chaque année. Un décès dans l'intervalle laisse ses droits en attente pour la réversion. Sans pension publique, les deux dates sont confondues (EAD-039).

**[D, J4, tâche 6]** Dès deux ans de services publics (quinze pour qui a quitté la fonction publique avant 2011, J5, tâche 4), le départ se décide sur le droit public seul : âge d'ouverture et taux de la pension publique. En dessous, les services sont rétablis au régime général, et c'est lui qui décide (EAD-044). L'ancien agent actif en emploi privé attend l'âge légal (J4 bis, tâche 3).

Point d'attention : `ValeurOption` doit calculer la pension pour de nombreuses dates de départ possibles. Le nombre d'appels au backend législatif est multiplié d'autant (§ 7.4).

**[D, plan de J5]** `ValeurOption` lit des montants, contrairement aux deux autres modules : une réforme de montant changera des dates de départ, et le champ des personnes concernées (§ 9) devra en tenir compte. Une réforme n'est connue des personnes qu'à partir d'une date d'annonce, donnée par le scénario.

**[D, J5, tâche 11]** `ValeurOption` : à la fin de chaque année, la personne compare la valeur d'un départ aux douze mois de l'année qui vient, puis aux 1ers janvier jusqu'à 70 ans, et part si la meilleure date est dans l'année (la plus tardive à égalité). Valeur : revenus nets jusqu'au départ, puis pensions nettes de tous ses régimes pondérées par sa préférence pour le loisir, actualisés et pondérés par la survie (EAD-089). La préférence est un tirage permanent par personne (flux `ValeurOption`). Les pensions viennent de la législation elle-même, sur les droits acquis à chaque date. Paramètres : points de départ de la littérature, calés à la tâche 14 (EAD-090). Une réforme n'est connue qu'à partir de `legislation.date_annonce` ; sans ce levier, elle l'est depuis toujours. Avec ce module, la pension du régime général d'un agent public prend effet au départ dès que le droit y est ouvert (EAD-039).

---

## 6. Couche d'adaptation légale [D]

Elle traduit l'état simulé en entrées législatives. La législation demande des informations que le modèle ne produit pas toujours de façon crédible : chaque écart de ce type est **déclaré**, jamais implicite.

### 6.1 Registre des écarts au droit

Fichier versionné `docs/ecarts-au-droit.md`, avec une entrée par dispositif :

- dispositif et référence juridique ;
- traitement : **simplification documentée** ou **imputation stochastique** [D] ;
- justification, et source de la distribution d'imputation ;
- sens attendu du biais sur les indicateurs ;
- test associé.

### 6.2 Premières entrées pressenties [P]

| Dispositif | Traitement pressenti |
| :- | :- |
| Enfants élevés (majorations, durées) | Produit par le module ménages ; après une séparation ou un décès : EAD-030 |
| Périodes assimilées (chômage, maladie) | Produites par les épisodes : règles d'assimilation dans le bilan annuel |
| Catégories actives FP | État d'épisode, tiré avec les transitions du marché du travail (EAD-036) ; calage sur des parts publiées au J5 |
| Carrières longues (début de carrière) | Produit par l'historique d'épisodes ; simplification à documenter si nécessaire |
| AVPF, invalidité | À instruire : simplification ou imputation |
| Bonifications FP | Enfants seulement (EAD-040) ; campagne et études rachetées absentes (EAD-038, EAD-050) |

Les imputations utilisent le générateur aléatoire avec une **clé de module dédiée**. Elles sont donc identiques entre référence et réforme.

---

## 7. Interface législative et backends

### 7.1 Découpage de la législation [D]

Le droit est vu comme une **fonction de transition annuelle**, en trois familles :

- **Acquisition** : droits à t−1 + bilan de l'année t → droits à t (durées, salaires portés au compte, points, services FP).
- **Liquidation** : droits + date de départ + situation familiale → pension par régime (taux, décote / surcote, proratisation, minima, majorations).
- **Service** : pension à t−1 + date → pension revalorisée. Revalorisation au 1er janvier par un coefficient donné (indice des prix des hypothèses macroéconomiques), sous-indexation en levier de réforme.

La **réversion** (J2) est une quatrième famille (`reversion_rg`) : pensions du défunt, mariages et ressources du ménage → part, montant après ressources, majorations. Elle se recalcule à chaque réexamen, jusqu'à la date où elle devient définitive (`legislation/reversion_rg.hpp`). Avec l'ASPA, les réversions sont les seuls droits qui dépendent d'autres personnes : une réforme de l'âge change la réversion d'un conjoint non concerné (§ 9). La réversion **Agirc-Arrco** (J3, `reversion_agirc_arrco`) est plus simple : sans condition de ressources, elle est calculée une seule fois, en points, puis servie comme une pension propre jusqu'au décès ou au remariage. Celles de la **fonction publique** et de la **RAFP** (J4, `reversion_fp`, `reversion_rafp`) n'ont pas non plus de condition de ressources, mais une vie en couple les suspend et sa fin les rétablit : leur état passe d'une année à l'autre dans `DroitsReversion`, comme celui du régime général (`legislation/reversion_publique.hpp`).

L'**ASPA** (J3, `aspa`) se calcule en dernier, une ligne par **foyer** : âges des deux membres, toutes les pensions, revenus d'activité après abattement → allocation de chacun. Aucune autre règle ne la lit. Le module `AllocationsAspa` (étape e bis, après toutes les pensions) l'appelle chaque année pour le 1er janvier suivant ; le backend natif écarte lui-même les foyers sans droit évident (âge, plafond) et confie les autres à Catala. **[D, J5, tâche 12]** La loi reçoit qui demande : un couple où un seul demande n'a qu'un allocataire (L. 815-4). Le non-recours lui-même est une imputation (`non_recours_aspa.hpp`, EAD-091) : un rang permanent par personne, flux `NonRecoursAspa`, comparé au taux publié par la DREES pour le montant dû. L'audit refait ces tirages. Levier : `legislation.non_recours_aspa.coefficient`, nul par défaut.

Le **cumul** d'un emploi et d'une retraite (J4 bis, `cumul`) se calcule par personne et par année civile, une fois connues toutes ses pensions propres de l'année et avant les réversions : pensions, salaires mois par mois, âge → réduction de chaque pension, mois de suspension. La première pension de base fixe les règles, d'avant ou d'après 2027, pour la vie (`legislation/cumul.hpp`). En cumul intégral, l'emploi donne des droits à part (`DroitsCumul`) puis une **seconde pension** (`nouvelle_pension_rg`, et des points Agirc-Arrco), avec sa réversion.

Deux règles sont lues **dans** les liquidations de base (J4 bis), parce qu'elles ouvrent le droit plus tôt : la **carrière longue** (`Rg_carriere_longue` : début d'activité, durée cotisée, âge abaissé) et la **retraite progressive** (`Rg_retraite_progressive` : conditions communes). La fraction servie (`fraction_progressive`) s'applique ensuite au montant entier de chaque pension.

La dépendance aux dates (quelle règle s'applique à quelle génération et à quelle date) reste dans la législation, pas dans le moteur.

### 7.2 Contrat C++ [P]

- Un *concept* `LegislationBackend` expose ces familles sous forme **d'appels par lot**, sur des vues de colonnes d'une sous-population. Les trimestres pour enfants sont une famille à part (`enfants_rg`, une ligne par couple parent-enfant) : la liquidation n'en reçoit que les totaux.
- Les types d'entrée et de sortie sont **ceux du modèle** (`Cents`, `Trimestres`, `Date`, …), pas ceux du runtime Catala. La conversion vit dans l'adaptateur du backend.
- Le backend est choisi par le fichier de scénario.

### 7.3 Backends [D : Catala seul d'abord]

- **V1 : Catala compilé en C**, syntaxe française **[P]**, avec le texte de loi en programmation littéraire.
- **Backend natif C++** : écrit **seulement si les mesures l'exigent** (performance, stabilité). S'il voit le jour, il est validé par **test différentiel** contre le backend Catala sur des carrières aléatoires.
- **[D, tâche 12] Backend natif pour `LiquidationRg` seulement.** Mesures et critères (écrits avant les mesures) : `docs/mesures-catala-J1.md`, § 8 à 19.
  - Motif : la législation fait 88 % du temps de la simulation de référence (10⁵ personnes, 2020-2070, 52,8 s à 1 thread), la liquidation 97 % de ce temps ; la réécriture en int64 du SAM est 37 fois plus rapide que Catala (borne prudente), d'où un gain total de 6,9 (Amdahl). `ValeurOption` (J5, hypothèse centrale) coûterait 244 s en Catala. Les leviers moins coûteux (adaptateur, fréquence de `catala_free_all`, parallélisme à 6 threads avec un runtime corrigé) laissent la législation au-dessus de la moitié du temps.
  - **Catala reste la source du droit** : toute règle et toute réforme s'écrit d'abord en Catala, avec ses cas types ; le natif suit. L'acquisition reste en Catala (3 % du temps ; la revalorisation aussi, jusqu'à la tâche 7 du J4), comme les trimestres pour enfants et la réversion (J2 : mêmes critères, `docs/mesures-catala-J2.md`). Le backend se choisit dans le scénario ; Catala reste seul possible pour une réforme structurelle que le natif ne couvre pas.
  - **[D, J3, tâche 6]** `ServicePoints` (montant mensuel des pensions Agirc-Arrco) a aussi un double natif : 1,4 million de lignes par simulation de référence, à rejouer chaque année, alors que la marge sous le garde-fou de 15 s est d'une seconde. Même politique de tolérance ; la valeur du point reste calculée par Catala.
  - **[D, J3, tâche 12]** Pas d'autre double natif : l'acquisition, la liquidation et la réversion Agirc-Arrco et le minimum contributif restent en Catala, comme l'ASPA après le tri natif des foyers (§ 7.1). Mêmes critères, `docs/mesures-catala-J3.md` : la législation fait 49,6 % du temps en natif et un backend entièrement natif gagnerait au mieux un facteur 1,93, juste sous les seuils (50 % et 2).
  - **[D, J4, tâche 1]** `AcquisitionPoints` (points Agirc-Arrco acquis dans l'année) a un double natif, avant l'ajout du régime de la fonction publique : une ligne par personne et par année, 16 % de la simulation en Catala. Simulation de référence : 12,0 s au lieu de 14,1. La valeur d'achat du point, levier compris, reste calculée par Catala, une fois par lot. Même politique de tolérance.
  - **[D, J4, tâche 6]** `LiquidationFp` (pension du SRE et de la CNRACL) a un double natif : le départ l'essaie à chaque date possible, environ 574 000 lignes par simulation de référence. Avec Catala seul, la simulation prenait 23,4 s, au-delà du garde-fou de 15 s ; avec le natif, 14,2 s. Même politique de tolérance.
  - **[D, J4, tâche 7]** `RevalorisationRg` (revalorisation annuelle des pensions de base) a un double natif : 3,1 millions de lignes par simulation de référence, pour un seul produit chacune, 1,0 s en Catala et presque rien en natif. Même politique de tolérance.
  - **[D, J4, tâche 7]** `AcquisitionRafp` et `ServiceRafp` (points d'une année et rentes de la retraite additionnelle) ont un double natif dès leur création : une ligne par agent public et par rente en cours chaque année, pour quelques produits. La liquidation, une ligne par prestation, reste en Catala. Même politique de tolérance.
  - **[D, J4, tâche 12]** Pas d'autre double natif : la coordination, le minimum contributif, les réversions de tous les régimes et la liquidation de la RAFP restent en Catala. Mêmes critères, `docs/mesures-catala-J4.md` : la législation fait 30,8 % du temps en natif, et un backend entièrement natif gagnerait au mieux un facteur 1,43.
  - **[D, J4 bis, tâche 6]** `Cumul` (réduction et suspension d'une année) a un double natif dès sa création : une ligne par retraité qui travaille et par année. Les conditions des **carrières longues** (tâche 2) et de la **retraite progressive** (tâche 8), appelées par les deux liquidations de base, ont le leur, partagé entre elles, comme `DebutActivite`. Même politique de tolérance.
  - **[D, J4 bis, tâche 12]** Pas d'autre double natif : la seconde pension et la fraction de retraite progressive restent en Catala, 0,06 s à elles deux. Mêmes critères, `docs/mesures-catala-J4bis.md` : la législation fait 33,4 % du temps en natif, et un backend entièrement natif gagnerait au mieux un facteur 1,48.
  - **[D, J5, tâche 8 bis]** `ReversionRg` (réversion du régime général) a un double natif : la mortalité par âge détaillée a doublé le nombre de survivants, et la simulation de référence touchait son garde-fou de 20 s. 16,3 s au lieu de 19,6. Même politique de tolérance ; cette décision remplace celle du J2. Les autres réversions, une ligne par ouverture, restent en Catala.
  - **[D, J5, tâche 11]** `AcquisitionAnnuelle` (trimestres et salaire porté au compte d'une année) a un double natif : une ligne par personne et par année, plus une par date de départ essayée, 2,3 s de la simulation de référence en Catala. Avec deux raccourcis de calcul (années sans salaire non triées, mois de parent au foyer filtrés plus tôt), la simulation passe de 19,0 à 16,0 s et le rejeu de 7,4 à 5,3 s (médianes de cinq mesures alternées), à sorties identiques. Même politique de tolérance ; cette décision remplace celle du J1.
  - **[D, J5, tâche 11]** Pas de double natif de la liquidation Agirc-Arrco : avec le vrai module `ValeurOption`, la législation fait 28 % du temps à 1 thread, et un backend entièrement natif gagnerait au mieux un facteur 1,39. Seul ajout, un tri natif avant le minimum contributif : une pension avec décote, ou déjà au montant majoré entier, n'a pas de complément et ne va pas à Catala.
  - **Politique de tolérance (Q7)** : exactitude. Le natif donne exactement les mêmes sorties et les mêmes échecs que Catala, sur des carrières aléatoires et sur une population rejouée complète, pour le droit en vigueur et pour chaque jeu de leviers `contexte`. Un écart est un défaut du natif, jamais une tolérance.
  - **Réexamen** : à J5 avec le vrai module `ValeurOption`, à chaque nouveau champ d'application coûteux (mêmes critères), ou si une version de Catala change nettement les coûts.
  - **Réalisé** (`docs/mesures-catala-J1.md` § 20) : `NativeBackend` (`src/legislation/native_liquidation.cpp`), `legislation.backend = "native"`. Le défaut reste `catala`. Liquidation 48 fois plus rapide ; simulation de référence 8,2 s au lieu de 53,4 s. Test différentiel exact : RapidCheck, ordre des échecs, simulation complète, `microsim run`. Il a révélé un défaut du runtime C de Catala (`dc_add_months`, mois négatifs multiples de 12), où l'interpréteur Catala donnait raison au natif. Le runtime est corrigé à la construction (`cmake/catala_dates_patch.cmake`). Un écart dont l'interpréteur Catala donne raison au natif est un défaut du runtime ; il se corrige aussi, il ne se tolère pas.

### 7.4 Points à mesurer dès J1

- Débit du backend Catala-C : appels par seconde, en mono-thread et en multi-thread.
- Sûreté en parallèle du runtime (état global ?) et nombre d'allocations par appel.
- Coût de l'arithmétique à précision arbitraire par rapport à des int64.
- Exposition des variables `contexte` dans l'interface C, qui conditionne les réformes paramétriques sans recompilation (§ 7.5).
- Ergonomie de la conversion colonnes → structures Catala.

Si le runtime n'est pas sûr en parallèle, on parallélise **par processus** (réplications, tirages ABC) plutôt que par thread.

**[D, tâche 12]** Mesures : `docs/mesures-catala-J1.md`. Le runtime Catala 1.3.2 n'est pas sûr en parallèle (`zconst_100`) ; un correctif local le rend sûr (TSan, sorties identiques) avec la même efficacité que des processus, mais il n'est **pas activé en production** (option CMake `MICROSIM_CATALA_RUNTIME_PATCH`, désactivée) : la liquidation devient native, et le verrou des appels Catala reste. Réplications et ABC : parallélisme par processus.

### 7.5 Réformes

- **Paramétriques** (âge légal, durée requise, taux de décote, revalorisation) : variables `contexte` redéfinies par le scénario.
- **Structurelles** (nouvelle formule, système à points) : module Catala alternatif, compilé séparément, avec le même contrat d'appel.
- **[D, tâche 11]** Champ d'application d'une réforme paramétrique : par des `contexte` de date, eux-mêmes paramètres du scénario. Premier cas, `scenarios/aod_plus_1an.toml` : âge d'ouverture + 12 mois pour les assurés nés à compter du 1/1/1965, sur les pensions prenant effet à compter du 1/1/2028, sans montée en charge ni décalage de l'âge d'annulation de la décote. La date d'effet est obligatoire, au 1er janvier (les leviers restent constants dans l'année civile, condition des propriétés P de `TauxPlein` et O de `HasardCale`) et postérieure à T0 (le rejeu planifie les départs de T0 selon le droit en vigueur).

---

## 8. Paramètres, calibration, incertitude

### 8.1 Sources [D]

- **Littérature** pour les coefficients structurels : Destinie, Trajectoire, Aphrodite, articles.
- **Bayésien / ABC** pour les paramètres incertains, contre des moments publiés : âge moyen de départ par génération, durées validées, distribution des pensions, taux d'emploi des seniors, etc.

### 8.2 Organisation

- Paramètres, barèmes, cibles d'alignement et scénarios sont des **fichiers de données** validés contre un **schéma**.
- **[D, tâche 10]** Une seule source de vérité, dans l'autre sens : les structures C++ portent types et défauts, un descripteur par structure donne clés et documentation, et le schéma en est dérivé (`microsim schema`). Un membre non décrit est une erreur de compilation ; un fichier incompatible (clé inconnue, type, valeur) est rejeté au chargement. Détails : `docs/scenarios.md`.
- La chaîne ABC est **séparée** du moteur. Elle lance le moteur, lit ses sorties et produit des tirages a posteriori versionnés. **[D, plan de J5]** Elle est écrite en Python.
- **[D, J5, tâche 13]** Chaîne `calibration/` ([README](calibration/README.md)) :
  - **Méthode** : ABC séquentiel à étapes de taille fixée, statistiques résumées apprises par régression sur l'étape 0, poids de mélange déterministe, puis régression linéaire locale. Les paramètres sont manipulés comme des normales centrées réduites, donc ne sortent jamais de leur support.
  - **Erreur de modèle** : chaque moment simulé reçoit un écart aléatoire, d'écart type proportionnel à la tolérance du protocole (la moitié par défaut dans les configurations du dépôt). Elle ne peut pas être nulle.
  - **Cibles** : seules les lignes `calage_abc` de `params/cibles/moments.csv` entrent ; demander une ligne d'un autre usage est une erreur.
  - **Aléa** : une graine du modèle par tirage. Le tirage *i* ne dépend que de la graine de la chaîne et de *i* : le nombre de processus et une interruption ne changent aucun résultat.
  - **Traces** : journal des tirages, échecs compris ; empreintes du binaire, du commit, des entrées, des cibles et de la chaîne, contrôlées à la reprise.
- Les projections finales tournent sur un **ensemble de tirages a posteriori**. Les bandes d'incertitude combinent incertitude des paramètres et variance Monte Carlo, et la part de chacune est rapportée séparément.

### 8.3 Taille de population [D : paramétrable]

- Petite (10³–10⁴) pour l'ABC, qui demande des milliers de simulations.
  **[D, J5, tâche 13]** Mesuré : à 10⁴ personnes, le bruit Monte Carlo fait encore 70 à 80 % de la variance des écarts aux cibles (erreur de modèle comprise), contre 25 à 30 % à 10⁵. Un tirage ne simule que 2020-2023 : 10⁵ personnes prennent 11 s. L'ABC peut donc tourner à 10⁵ personnes ; taille proposée pour la tâche 14, à confirmer par l'utilisateur.
- Grande (10⁵–10⁶) pour les projections finales.
- **[P]** Objectifs de performance à fixer après les mesures de J1, à titre indicatif : 10⁵ individus de 2025 à 2070 en moins de 30 s sur un portable.
- **[D, tâche 12]** Objectif confirmé, `ValeurOption` comprise. Mesuré à J1 (portable, 1 thread) : 52,8 s pour 2020-2070 sans `ValeurOption`, dont 46,8 s de législation ; estimé avec la liquidation native : ≈ 7 s, et ≈ 7 s de plus pour `ValeurOption` (hypothèse centrale). Mesuré avec le backend natif : 8,2 s, et ≈ 5,6 s estimées pour `ValeurOption` centrale (§ 7.3, `docs/mesures-catala-J1.md` § 20). Après les appels par tranches : 7,74 s à 1 thread, 6,68 s à 6 threads. À la fin du J3 (réversion, Agirc-Arrco et minima compris) : 13,9 s à 1 thread, 13,1 s à 6 threads (`docs/mesures-catala-J3.md`). À la fin du J4 (fonction publique et RAFP comprises) : 12,8 s à 1 thread, 11,8 s à 6 threads (`docs/mesures-catala-J4.md`). À la fin du J4 bis (carrières longues, cumul et retraite progressive compris) : 16,3 s à 1 thread, 14,7 s à 6 threads (`docs/mesures-catala-J4bis.md`).
- **[D, plan de J5]** Garde-fou de 20 s, au lieu de 15 s, pour la simulation sans `ValeurOption` (`TauxPlein`, 10⁵ personnes, 2020-2070, backend natif, 1 thread) : tant qu'il est tenu, on n'optimise pas. L'objectif de 30 s, `ValeurOption` comprise, est inchangé.
- **[D, J5, tâche 11]** Mesures à 2020-2070, backend natif, portable. La population de référence du banc (43 000 foyers) compte 154 000 personnes depuis J5 : `TauxPlein` 16,2 s à 1 thread ; `ValeurOption` **27,8 s à 4 threads**, mais 36,6 s à 1 thread. Pour 99 852 personnes : 23,4 s à 1 thread. Plus de threads n'aide guère (26 s à 6) : les appels à Catala se font l'un après l'autre (§ 7.3). **Décision du 1er janvier 2027, pour l'instant** : l'objectif de 30 s se lit à 10⁵ personnes simulées en tout, à 1 thread, et non sur les 154 000 du banc. Il est donc tenu.

---

## 9. Aléa et déterminisme [P]

- Générateur à compteur **Philox (Random123)**.
- Clé = (graine, module, année) ; compteur = (identifiant individuel, rang).
  Moteur temporel : indice de tirage = (risque << 8) | sous-indice, le risque d'une transition étant l'état de destination. Rang : k-ième réalisation du risque dans l'année pour le marché du travail, k-ième entrée en emploi de l'année pour le salaire (`engine/draws.hpp`).
  Le compteur porte aussi l'indice du tirage, quand un événement demande plusieurs uniformes, et le type d'entité (personne, ménage, union). Disposition des bits : `include/microsim/rng/philox.hpp`.
- **Nombres aléatoires communs** : référence et réforme reçoivent exactement les mêmes tirages.
- Résultats **identiques au bit près, quel que soit le nombre de threads**. C'est un test de non-régression à part entière.
- Une comparaison référence/réforme fait toujours tourner les deux scénarios **ensemble**, et les écarts sont calculés individu par individu.
- **[D, tâche 11]** `microsim compare` : une population générée et rejouée par réplication, copiée, puis simulée sous chaque scénario dans le même processus ; les deux scénarios ne diffèrent que par `name` et les leviers de réforme (`legislation.reforme_rg.*`, `legislation.reforme_agirc_arrco.*`, `legislation.reforme_aspa.*`, `legislation.reforme_fp.*`, `legislation.reforme_cumul.*`). Les identifiants de lignes des tables d'épisodes, de droits et de pensions se décalent dès qu'une personne diverge : la comparaison se fait **par personne**.
- **[D, J2, tâche 10 ; J3, tâche 11]** Personnes concernées et **personnes liées** (`ReformScope`, `output/paired.hpp`). Une réforme atteint aussi d'autres personnes, par deux voies. La réversion : le conjoint survivant d'une personne concernée, ou celui dont le partenaire l'est. L'ASPA, au second degré : le partenaire d'une personne concernée ou liée par la réversion. Les personnes **ni concernées ni liées** sont identiques au bit près dans les deux scénarios ; pour une personne seulement liée, tout l'est sauf la réversion et l'ASPA, ou l'ASPA seule. Les règles du cumul d'un emploi et d'une retraite (J4 bis, tâche 11) visent qui travaille après son départ, selon sa première entrée en jouissance ; elles lient de même, par la seconde pension et par la pension suspendue. Avec `ValeurOption` (J5, tâche 12), une réforme de la pension propre déplace aussi des départs : est concernée toute personne dont le départ est encore à décider quand la réforme est connue (1er janvier qui suit l'annonce ; dès T0 sans annonce), et elle lie à tout titre. Une réforme de la réversion, de l'ASPA ou du cumul ne déplace aucun départ, puisque la valeur d'une date ne les compte pas (EAD-089). Le lien s'arrête là, parce qu'aucune règle ne lit l'ASPA, et que le calcul d'une réversion ne lit la réversion de personne d'autre.
- **[D, J3, tâche 1]** Tirages du marché du travail indexés par **(risque, k-ième réalisation dans l'année)**, et non plus par le rang de l'événement (choix de J1, tâche 11). Un événement de plus dans une branche ne décale plus les tirages suivants : à risque égal, une horloge sonne le même jour dans les deux branches, et la k-ième embauche a le même salaire (testé). Les horloges repartent chaque 1er janvier : le gain porte sur l'année de la divergence et sur les états dont héritent les suivantes. Mesure, réforme « chômage indemnisé × 0,5 », 2020-2030, 8 réplications de 10⁴ personnes : la part des jours passés dans un état différent après la divergence passe de 21,9 % à 20,1 %, en baisse dans chaque réplication. Le reste mêle les effets réels de la réforme et les horloges qui avancent à des risques différents parce que les états diffèrent. Pour une réforme de l'âge de départ, la divergence commence au départ de référence, qui était alors un état absorbant : rien ne changeait. Depuis J4 bis, l'emploi d'un retraité peut aussi changer avec sa date de départ. La catégorie `divergence_kind` des sorties appariées compte les personnes qui divergent ailleurs, effets réels compris : elle ne mesure pas l'efficacité des tirages communs.
- **[D, tâche 10]** Réplications : l'indice de réplication occupe les bits 31..8 de `ctr[3]`, génération de la population comprise ; la réplication 0 reproduit les tirages d'une exécution sans réplication. Référence et réforme de même graine partagent les tirages réplication par réplication.
- **[D, tâche 10]** Garantie au bit près pour un **même binaire**. Entre niveaux d'optimisation ou entre GCC et Clang, elle n'est pas garantie (fonctions de `libm`), mais les écarts évitables sont fermés : `-ffast-math`, `-Ofast` et apparentés sont refusés, la contraction en FMA est désactivée (`-ffp-contract=off`), pas de `-march=native`.

---

## 10. Scénarios, sorties, interface [D : CLI + web]

- **CLI** : `microsim run scenario.toml`. Un scénario se compose d'une base et de surcouches :
  - paramètres et législation (module, valeurs des variables `contexte`) ;
  - choix des modules comportementaux ;
  - backend législatif ;
  - graine, taille de population, nombre de réplications, horizon.
- **Sorties** en Parquet :
  - agrégats par année et par sous-population ;
  - écarts appariés référence/réforme ;
  - panel individuel (en option) ;
  - **manifeste** : hash git, hash des paramètres, graine, version du compilateur Catala.
- **[D, tâche 10]** Mise en œuvre (`docs/scenarios.md`) :
  - chaîne explicite `extends`, tables fusionnées en profondeur, tableaux remplacés, clé inconnue en erreur ; `--set clé=valeur` en surcouche d'une clé ;
  - hash du scénario : SHA-256 de sa forme canonique résolue, fichiers d'entrée remplacés par le hash de leur contenu ;
  - chaque exécution dans `runs/<nom>-<hash court>/`, jamais écrasé ; manifeste JSON écrit en dernier ;
  - codes de retour : 1 usage, 2 scénario, 3 simulation, 4 écriture ;
  - sorties identiques octet pour octet à réglages d'écriture Parquet épinglés (version d'Arrow, un thread, groupes de lignes, compression).
- **[D, tâche 11]** Écarts appariés (`microsim compare`, `docs/scenarios.md`) dans `paired/` :
  - `individuals` : une ligne par personne et par réplication ; date de départ, pension à la liquidation, montants cumulés par régime et par composante (droit propre, réversion, ASPA) et au total (euros constants), retenues du cumul d'un emploi et d'une retraite à part, total versé (son écart est le gain net), jours d'emploi, dans les deux scénarios, avec l'écart, le début de la divergence et sa catégorie ;
  - `aggregates` : sommes exactes par (génération, sexe, décile de salaire de carrière), le décile étant calculé une fois sur la référence ;
  - `by_generation` : incertitude Monte Carlo par génération, écart-type de l'écart avec nombres aléatoires communs comparé à celui qu'il aurait avec des graines indépendantes.
- **Interface web** (jalon J6) : exploration des sorties Parquet existantes, sans lancer de simulation lourde. **[Q]** Technologie : tableau de bord Quarto + DuckDB-WASM, ou autre.
- Pas de package R ni de module Python en V1. Les sorties Parquet restent lisibles depuis R et Python.

---

## 11. Choix techniques [P]

| Sujet | Choix |
| :- | :- |
| Langage, norme | C++23 (`std::expected`, *concepts*, `std::chrono` calendaire) |
| Construction | CMake + presets, dépendances par `FetchContent` en version épinglée (`cmake/deps.cmake`), ccache ; GCC et Clang |
| Avertissements | `-Wall -Wextra -Wconversion -Werror` ; `-fmax-errors=3` / `-ferror-limit=3` |
| Analyse | builds ASan/UBSan et TSan ; clang-tidy envisagé, pas mis en place |
| Tests | Catch2 ; RapidCheck (propriétés) ; Google Benchmark |
| Parallélisme | OpenMP sur les colonnes ; parallélisme par processus pour réplications et ABC |
| E/S | Arrow C++ / Parquet, construit depuis les sources une fois par compilateur (`cmake/arrow.cmake`) ; TOML pour les scénarios (toml++) |
| Flottants | `-ffp-contract=off -fno-fast-math` ; `-ffast-math`, `-Ofast`, `-march=native` refusés (`cmake/floating_point.cmake`) |
| Législation | Catala (syntaxe française), construction et tests via Clerk |

### Garanties par le typage

- Types forts : `Cents` (int64), `Trimestres`, `Points`, `Annee`, `Date`, `PersonId`. Pas de `double` pour la monnaie.
- Chaque module déclare ses accès : `using access = Access<Reads<…>, Writes<…>, ReadsLagged<…>, Appends<…>>`. Il ne reçoit qu'une vue construite à partir de cette déclaration ; tout accès non déclaré est une erreur de compilation.
- Un registre `constexpr` (`Schedule<Initial<…>, Step<Stage, Modules…>…>`) vérifie :
  - les modules d'une même étape sont indépendants : une colonne n'a qu'un écrivain par étape, aucun module ne lit ce qu'un autre de l'étape écrit, et une table ne reçoit d'ajouts que d'un module qui est seul, dans l'étape, à la déclarer ;
  - aucune colonne n'est lue avant d'avoir été produite dans l'année, sauf lecture **déclarée** de la valeur de l'année précédente (`ReadsLagged`). Les colonnes fournies par la population initiale (`Initial`) comptent comme produites à T0 ;
  - toute colonne lue est produite par un module ou par la population initiale ;
  - aucune colonne en écriture unique (clés, attributs qui définissent la ligne) n'est déclarée en écriture.
- **[D, J3, tâche 3]** Un module choisi par le scénario (§ 5.3, § 10) occupe un **emplacement à variantes** du registre, `OneOf<ModuleA, ModuleB>`, à la place d'un module dans son `Step`. Le registre est vérifié à la compilation pour chaque combinaison de variantes, comme si elle était seule : une variante fautive suffit à refuser le registre, et aucune ne profite de ce qu'une autre produit. La variante est fixée à la construction de l'exécuteur ; `std::visit` lit ce choix une fois par an, jamais par individu. Pour le départ, `departure.module` choisit la variante, et le rejeu à T0 suit le même choix (`make_departure`, `engine/departure.hpp`).
- `enum class` pour tous les états ; `std::expected` pour les erreurs de chargement.

---

## 12. Vérification

Une tâche n'est terminée que si les vérifications applicables passent :

1. **Compilation** sans avertissement, avec GCC et Clang.
2. **Tests unitaires** de chaque module.
3. **Cas types législatifs** : carrières fictives dont la pension est calculée à la main à partir des barèmes publiés, testées dans Catala (Clerk) **et** via l'adaptateur C++.
4. **Invariants**, testés par propriétés : personne ne meurt deux fois, les épisodes d'un individu ne se chevauchent pas, les durées validées ne dépassent pas les durées possibles, une union relie deux personnes vivantes, etc. La même fonction `validate(Population)` s'applique à la population générée (§ 4.3), puis après chaque année simulée dans les builds de débogage.
5. **Déterminisme** : sorties identiques avec 1 et N threads, et d'une exécution à l'autre à graine égale.
6. **Non-régression** : sorties de référence sur une petite population figée (`tests/golden/`, comparées par `tests/app/test_golden.cpp` avec les deux backends ; `docs/scenarios.md`).
7. **Alignement** : totaux démographiques simulés égaux aux cibles : exactement pour les décès, à un jumeau près pour les naissances. Toute cellule qui n'y parvient pas est signalée.
8. **Sanitizers** (en CI) : ASan/UBSan sur toute la suite, TSan sur les sections parallèles.

---

## 13. Jalons

| Jalon | Contenu | Critère de fin |
| :- | :- | :- |
| **J1 — squelette de bout en bout** [D] | Population purement synthétique à T0 = 2020 (invariants seulement, droits rejoués, § 4.3) ; mortalité et naissances alignées ; épisodes emploi/chômage en temps continu ; salaire simple ; bilan annuel ; **régime général simplifié en Catala compilé en C** (durée, salaire annuel moyen, taux, décote / surcote) ; départ `TauxPlein` ; un contrefactuel (âge légal + 1 an) ; CLI + Parquet ; nombres aléatoires communs ; **mesures du § 7.4** | Contrefactuel apparié reproductible ; rapport de mesures du backend |
| J2 — ménages et réversion | Mariages, séparations, appariement annuel, ménages ; droits liés aux enfants au RG (trimestres, SAM sur 24 ou 23 ans, surcote parentale, majoration de 10 %) ; réversion RG. Détail : `docs/plan-J2.md` | Cas types réversion ; contrefactuel apparié sur la réversion |
| J3 — Agirc-Arrco et minima | Points, pension et réversion Agirc-Arrco ; minimum contributif ; ASPA ; module `HasardCale` ; tirages indexés par (risque, k-ième occurrence). Détail : `docs/plan-J3.md` | Cas types ; registre des écarts à jour ; contrefactuel apparié sur le minimum contributif |
| J4 — fonction publique | SRE, CNRACL, catégories actives (imputation), RAFP, minimum garanti, réversion ; durée tous régimes et une date d'effet par régime ; polypensionnés privé/public. Détail : `docs/plan-J4.md` | Cas types polypensionnés ; contrefactuel apparié sur le traitement de référence |
| J4 bis — transitions emploi-retraite [D] (clos) | Carrières longues ; cumul emploi-retraite (règles d'avant et d'après 2027, réduction, seconde pension) ; retraite progressive. Détail : `docs/plan-J4-bis.md` | Cas types des trois dispositifs ; contrefactuel apparié sur les règles de cumul d'avant 2027 ; garde-fou de 20 s |
| J5 — calibration | Passé reconstitué (séries et règles historiques) ; calage de la population initiale et entiérisation par duplication (§ 4.3, phase 2) ; immigration nette ; module `ValeurOption` ; chaîne ABC ; projections sur tirages a posteriori. Détail : `docs/plan-J5.md` | Moments cibles reproduits ; bandes d'incertitude |
| J6 — interface web | Exploration des sorties | Tableau de bord sur un jeu de scénarios |

Décision après J1 (tâche 12) : backend natif pour `LiquidationRg` seulement, validé par test différentiel exact contre Catala, qui reste la source du droit (§ 7.3).

---

## 14. Questions ouvertes (récapitulatif)

| # | Question | À trancher avant |
| :- | :- | :- |
| ~~Q1~~ | ~~Licence~~ → Apache-2.0, sans code Destinie | tranchée |
| ~~Q2~~ | ~~Pondérée ou entiérisée~~ → entiérisation par duplication de ménages | tranchée |
| ~~Q3~~ | ~~Année T0~~ → 2020, population purement synthétique jusqu'à J5 | tranchée |
| ~~Q4~~ | ~~Fenêtre d'appariement matrimonial~~ → annuelle (§ 3.2) | tranchée |
| ~~Q5~~ | ~~Cumul emploi-retraite, retraite progressive~~ → jalon dédié après J4 (J4 bis, § 13) | tranchée |
| ~~Q6~~ | ~~Langage de la chaîne ABC~~ → Python (§ 8.2) | tranchée |
| ~~Q7~~ | ~~Politique de tolérance du test différentiel~~ → exactitude : mêmes sorties et mêmes échecs (§ 7.3) | tranchée |
| Q8 | Technologie de l'interface web | J6 |
