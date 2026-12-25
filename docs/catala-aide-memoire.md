# Aide-mémoire Catala (syntaxe française)

Résumé dans nos propres mots de ce qui sert au projet, pour Catala 1.3.2. Ce n'est pas un substitut à la documentation officielle (https://book.catala-lang.org/fr/), qui fait foi.

Légende : **[vérifié]** = écrit et compilé dans ce dépôt (`legislation/essais/`, `legislation/regime_general/`) ; **[doc]** = lu dans la documentation, pas encore essayé ici.

## Fichier littéraire

- Extension `.catala_fr`. Le fichier est du Markdown (variante Pandoc) : la prose porte le texte de loi, le code vit dans des blocs délimités. **[vérifié]**
- Bloc de code : une ligne ` ```catala ` en début de ligne, sans espace, puis une ligne ` ``` ` seule pour fermer. Pas de blocs imbriqués. **[vérifié]**
- Bloc ` ```catala-metadata ` : même syntaxe, mais ses déclarations sont **publiques** (visibles des autres modules). Dans un bloc ` ```catala `, elles restent privées au module. **[vérifié]**
- **Pas de citation Markdown `>`** : une ligne qui commence par `>` est une directive (`> Module`, `> Usage de`), et le texte cité déclenche une erreur d'analyse. Citer un article en bloc indenté de 4 espaces. **[vérifié]**
- Titres Markdown `#`, `##`… pour la structure (livre, article). Dans un bloc de code, `#` commence un commentaire, et `##` une documentation attachée à la déclaration suivante. **[doc]**

## Modules

- `> Module Nom` en tête de fichier, hors bloc de code. Le nom du fichier doit correspondre au nom du module, la casse mise à part (`Essai_c` ↔ `essai_c.catala_fr`). **[vérifié]**
- `> Usage de Nom` pour utiliser un autre module, `> Usage de Nom en tant que N` pour l'abréger. On désigne ensuite ses éléments par `Nom.Element`. **[vérifié]**
- `> Inclusion: fichier.catala_fr` : inclusion textuelle. **[doc]**

## Champs d'application

Un champ d'application est une fonction à variables nommées. Déclaration, puis définitions :

```catala
déclaration champ d'application Proratisation:
  entrée sam contenu argent
  entrée trimestres contenu entier
  contexte duree_requise contenu entier
  contexte taux contenu décimal
  résultat pension contenu argent

champ d'application Proratisation:
  définition duree_requise égal à 172
  définition taux égal à 50 %
  définition pension égal à …
```

Rôle des variables : **[vérifié]**

| Mot-clé | Fourni par l'appelant | Défini dans le champ | Rendu à l'appelant |
| :- | :- | :- | :- |
| `entrée` | obligatoire | non | non |
| `contexte` | facultatif : remplace la définition du champ | oui (valeur par défaut) | non |
| `interne` | non | oui | non |
| `résultat` | non | oui | oui |
| `entrée résultat` | oui | non | oui |

Les variables `contexte` sont le support des réformes paramétriques (SPEC.md § 7.5). Dans le C généré, elles deviennent des entrées optionnelles (voir `docs/mesures-catala-J1.md`).

## Types et valeurs

| Type | Littéral | Remarques |
| :- | :- | :- |
| `entier` | `172` | précision arbitraire, jamais de dépassement |
| `décimal` | `0,5` ou `50 %` | rationnel exact (aucune erreur d'arrondi flottant) |
| `argent` | `20 000 €`, `5 813,95 €` | nombre entier de centimes |
| `booléen` | `vrai`, `faux` | |
| `date` | `|2020-01-01|` | `|2020-01-01| + 3 an` donne `|2023-01-01|` |
| `durée` | `3 an`, `2 mois`, `10 jour` | se cumulent : `2 mois + 10 jour` |

Opérations utiles : **[vérifié]** sauf mention

- `entier` et `décimal` ne se mélangent pas : conversion explicite `décimal de n`, ou `entier de d`, qui **tronque vers zéro** (2,7 → 2 ; −2,7 → −2).
- `argent × décimal` (et `argent / décimal`) : résultat **arrondi au centime le plus proche**, à chaque opération. En cas d'égalité, on **s'éloigne de zéro** : 0,01 € × 0,5 → 0,01 € ; −0,01 € × 0,5 → −0,01 €. La documentation ne le dit pas : constaté avec Catala 1.3.2.
- `argent / argent` donne un `décimal`, sans arrondi. `argent × argent` est interdit. **[doc]**
- `entier / entier` donne un `décimal` (7 / 2 → 3,5).
- `arrondi de m` : arrondi à l'euro le plus proche, égalité loin de zéro (12,50 € → 13,00 € ; −12,50 € → −13,00 €).
- Conditionnelle : `si c alors a sinon b`.

**Attention à l'ordre des opérations** : `sam * taux * ratio` arrondit deux fois au centime (après `sam * taux`, puis après `* ratio`). C'est visible dans le C généré. L'ordre des multiplications doit suivre le texte de loi.

## Tests (Clerk)

Un test est un champ d'application **public** (bloc `catala-metadata`), **sans `entrée`**, marqué `#[test]` sur la ligne qui précède `déclaration`. Il appelle le champ testé et vérifie le résultat par une `assertion` : **[vérifié]**

```catala
#[test]
déclaration champ d'application TestArrondi:
  résultat calcul contenu Essai_c.Proratisation
```

```catala
champ d'application TestArrondi:
  définition calcul égal à
    résultat de Essai_c.Proratisation avec {
      -- sam: 20 000 €
      -- trimestres: 100
    }
  assertion (calcul.pension = 5 813,95 €)
```

- Dans `résultat de X avec { -- v: valeur }`, on fournit toutes les `entrée` et, si on le souhaite, des `contexte`.
- Un test **sans assertion passe toujours** : chaque test du projet doit en avoir au moins une.
- `clerk test` : tous les tests, avec l'interpréteur. `clerk test --backend c` : mêmes tests compilés en C.
- Tests « cram » (bloc ` ```catala-test-cli `, ligne `$ catala …` puis sortie attendue) : pour les messages d'erreur. Ils ne passent pas par les backends. **[doc]**

## Exceptions

Syntaxe minimale **[vérifié]** :

```catala
  étiquette base définition e égal à …
  exception base définition e sous condition x > 5 conséquence égal à 0
```

Mécanisme central de Catala pour suivre la structure « règle générale, puis dérogations » des textes : une définition étiquetée, puis des définitions marquées comme exceptions, chacune sous une condition (`sous condition … conséquence`). Si deux définitions s'appliquent à la fois sans relation d'exception, l'exécution échoue (« conflit »). Si aucune ne s'applique, elle échoue aussi (« aucune valeur »). **[vérifié]**

Une même étiquette peut porter **plusieurs morceaux** de définition, chacun sous sa condition (une tranche de générations par morceau) ; une exception à l'étiquette l'emporte sur tous **[vérifié]** (`rg_parametres.catala_fr`, barème LFRSS 2023 puis exceptions LFSS 2026 pour les dates d'effet à partir du 01/09/2026) :

```catala
  étiquette lfrss_2023 définition age_ouverture_droits
    sous condition date_naissance >= |1964-01-01| et date_naissance < |1965-01-01|
    conséquence égal à 63 an
  # … un morceau par tranche, tous étiquetés lfrss_2023 …
  exception lfrss_2023 définition age_ouverture_droits
    sous condition date_effet >= |2026-09-01|
      et date_naissance >= |1963-01-01| et date_naissance < |1965-04-01|
    conséquence égal à 62 an + 9 mois
```

## Assertions qui échouent dans le C généré **[vérifié]**

Quand une assertion échoue, le C généré écrit sur la sortie d'erreur les variables qu'elle lit, avant de rendre la main à l'appelant. Dans le runtime 1.3.2, cet affichage a un défaut, déjà relevé en J1 ([mesures-catala-J1.md](mesures-catala-J1.md), § 4) :

- **Cause** : `catala_malloc` avance dans son bloc de la taille demandée, sans l'arrondir. Afficher un nombre réserve une chaîne de taille quelconque : l'adresse suivante n'est plus alignée. Afficher ensuite une variable `interne` construit la description de son type (`catala_type_tuple`, ligne 994 de `catala_runtime.c`) à cette adresse.
- **Effet** : aucun sur x86-64 sans sanitizer, l'erreur est rendue normalement. C'est pourtant un comportement indéfini en C, et UBSan arrête le programme (preset `dev`).
- **Condition** : une assertion qui lit au moins deux variables, dont une `interne` affichée après un nombre. Deux `entrée` ne suffisent pas.

Exemple minimal, avec `petit` = 2 et `grand` = 1 :

```catala
champ d'application Deux:
  définition ecart égal à grand - petit      # interne
  définition double égal à 2 * ecart         # interne
  assertion double >= 0 et ecart >= 0        # UBSan : store to misaligned address
  définition total égal à petit + grand
```

**Parade** : une seule variable par assertion. La condition va dans un booléen `interne`, que l'assertion lit seul :

```catala
champ d'application Une:
  définition valide égal à petit <= grand
  assertion valide
```

La valeur de `petit` et de `grand` n'est alors plus affichée. Une règle nouvelle suit cette forme (`annees_de_services_valides`, dans `fp_liquidation.catala_fr`) ou coupe la condition en plusieurs assertions. Dix assertions plus anciennes, sur 99, lisent deux variables ou plus : ce sont toutes des `entrée`, elles ne déclenchent pas le défaut. Le runtime n'est pas corrigé ici : le modèle ne lit pas ces messages, et l'adaptateur vide le tas après chaque échec.

## Listes, fonctions et bibliothèque standard **[vérifié]**

- Filtre : `liste de l parmi carriere tel que l.trimestres_cotises >= 1`.
- Transformation : `transforme chaque x parmi L en x.montant`.
- Tri : `trie tout s parmi L par ordre décroissant de s.montant puis - s.annee` (`puis` départage ; le mot-clé de liaison est `tout`).
- Taille et concaténation : `nombre de L`, `L1 ++ L2`.
- Les fonctions de la bibliothèque standard exigent le **préfixe du module** : `Liste.séquence`, `Liste.nième_élément`, `Entier.min`, `Entier.positif`, `Entier.somme`, `Décimal.somme`, `Décimal.arrondi_par_excès`, `Argent.min`, `Date.accès_jour`, `Date.accès_mois`, `Date.accès_année`, `Date.depuis_année_mois_jour`.
- **`Liste.séquence de a, b` exclut `b`** : intervalle [a, b), contrairement à ce que laisse entendre sa documentation. Écrire `Liste.séquence de debut, (fin + 1)`.
- `Liste.nième_élément` renvoie une option : `selon … sous forme -- Présent contenu x : … -- Absent : impossible`.
- Fonction globale : `déclaration f contenu T dépend de x contenu T1, y contenu T2 égal à …`.
- Liaison locale : `soit x égal à … dans …`.
- Précédence : parenthéser les arguments composés (`Entier.min de 2, (n + 1)`), sinon erreur d'analyse ou sens inattendu.
- Dates : `date arrondi inférieur` se déclare dans le bloc du champ d'application ; `|2026-09-01|` ; `62 an + 9 mois`.
- Arithmétique : `argent × décimal` arrondit au centime le plus proche (égalité loin de zéro) ; `entier de` tronque un décimal.
