# Aide-mémoire Catala (syntaxe française)

Résumé dans nos propres mots de ce qui sert au projet, pour Catala 1.3.2. Ce n'est pas un substitut à la documentation officielle (https://book.catala-lang.org/fr/), qui fait foi.

Légende : **[vérifié]** = écrit et compilé dans ce dépôt (`legislation/essais/`) ; **[doc]** = lu dans la documentation, pas encore essayé ici.

## Fichier littéraire

- Extension `.catala_fr`. Le fichier est du Markdown (variante Pandoc) : la prose porte le texte de loi, le code vit dans des blocs délimités. **[vérifié]**
- Bloc de code : une ligne ` ```catala ` en début de ligne, sans espace, puis une ligne ` ``` ` seule pour fermer. Pas de blocs imbriqués. **[vérifié]**
- Bloc ` ```catala-metadata ` : même syntaxe, mais ses déclarations sont **publiques** (visibles des autres modules). Dans un bloc ` ```catala `, elles restent privées au module. **[vérifié]**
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

Mécanisme central de Catala pour suivre la structure « règle générale, puis dérogations » des textes : une définition étiquetée, puis des définitions marquées comme exceptions, chacune sous une condition (`sous condition … conséquence`). Si deux définitions s'appliquent à la fois sans relation d'exception, l'exécution échoue (« conflit »). Si aucune ne s'applique, elle échoue aussi (« aucune valeur »). **[doc]** À détailler à la tâche 8, avec des exemples vérifiés.
