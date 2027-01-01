# Chaîne de calibration ABC

Elle cherche les valeurs des paramètres de comportement compatibles avec des moments publiés, et l'incertitude qui reste. Elle est séparée du moteur (SPEC.md § 8.2) : elle lance `microsim run` par processus, avec des `--set`, et lit ses fichiers Parquet.

## Installer

Python 3.12 sous Linux x86-64. Aucun paquet système : sans `python3-venv`, pip vient de sa roue officielle, à empreinte vérifiée.

```sh
calibration/installer.sh                                # numpy et pyarrow, épinglés, dans calibration/.venv
cmake --build --preset release --target microsim        # le moteur
```

## Lancer et reprendre

Depuis `calibration/` :

```sh
.venv/bin/python -m microsim_abc verifier configurations/controle-hasard.toml
.venv/bin/python -m microsim_abc lancer configurations/controle-hasard.toml calculs/essai --processus 16
.venv/bin/python -m microsim_abc reprendre calculs/essai
```

`--processus` règle le nombre de tirages simultanés, à 1 thread chacun. Il ne change pas les résultats. Aucun tirage ne part tant que la mémoire libre est sous 1,5 Go (`--memoire-min`).

Un calcul interrompu, même brutalement, se reprend : chaque tirage terminé est dans `tirages.jsonl`, et le résultat est le même, octet pour octet, que sans interruption. La reprise est refusée si le binaire, les cibles, la configuration, le code de la chaîne ou un fichier du scénario a changé. `lancer` n'écrase jamais un dossier.

Un tirage en échec est consigné avec sa raison, et le calcul continue tant que la part d'échecs reste sous `execution.echecs_max`. Il n'est pas rejoué à la reprise. Un processus tué par un signal (manque de mémoire) est relancé une fois.

| Fichier du dossier | Contenu |
| :- | :- |
| `resultats.json` | quantiles de chaque paramètre ; moments simulés par les tirages retenus, face aux cibles ; déroulement ; empreintes |
| `posterieur.csv` | tirages a posteriori, avec leur poids |
| `tirages.jsonl` | un tirage par ligne : paramètres, graine, moments, durée, ou raison de l'échec |
| `cout.json` | temps de calcul |
| `empreintes.json`, `origine.json` | SHA-256 du binaire, des cibles, de la configuration et de la chaîne ; commit du moteur et empreinte de ses fichiers d'entrée |

Codes de retour : 0 ; 2, configuration ou reprise refusée ; 3, trop de tirages en échec ; 130, interrompu.

## Décrire une calibration

Exemple commenté : [configurations/controle-hasard.toml](configurations/controle-hasard.toml).

- `[parametres]` : douze au plus. Lois : `uniforme` et `loguniforme` (`min`, `max`), `normale` (`moyenne`, `ecart_type`), `lognormale` (`mediane`, `ecart_log`).
- `[surcouches]` : clés du scénario, avec `{parametre}` à la place d'une valeur. La graine, la taille, l'horizon et les sorties sont réglés par la chaîne.
- `[[moments]]` : `nom`, et au besoin `sexes`, `annees`, `ages`. Seules les lignes `calage_abc` de `params/cibles/moments.csv` sont admises : **demander une ligne de validation est une erreur**, et le fichier de cibles ne se choisit pas. La chaîne compare des moyennes sur les années, comme le protocole ([sources-J5.md](../docs/sources-J5.md), § 7).
- `[erreur_modele]` : écart du modèle à la réalité, ajouté à chaque moment simulé. Son écart type est un multiple de la tolérance ; une part est commune aux lignes d'un même moment. Il ne peut pas être nul.
- `[abc]` : nombre de tirages (0ᵉ étape, étapes suivantes, maximum), tirages retenus, acceptation en dessous de laquelle on s'arrête.
- `[observation]` : paramètres connus, pour contrôler la chaîne sur des données simulées. Absente : les cibles publiées.

## Méthode

Elle est décrite en tête de [microsim_abc/smc.py](microsim_abc/smc.py) : ABC séquentiel à étapes de taille fixée, statistiques résumées apprises par régression, poids de mélange déterministe, puis ajustement par régression locale.

## Tester

```sh
calibration/tester.sh
```

Lois a posteriori exactes sur des modèles jouets, reprise après un arrêt brutal, refus des cibles de validation, moments calculés à la main. `test_moteur_reel.py` demande `build/release/microsim` ; la CI, qui ne le construit pas pour ce travail, l'ignore.

## Études

`etudes.py` mesure, sans lire de valeur cible, ce qu'il faut savoir avant de calibrer : `cout`, `bruit`, `sensibilite`, et la couverture sur données simulées (`couverture`, `banque`, `bilan`). Résultats : compte rendu de la tâche 13, [plan-J5.md](../docs/plan-J5.md).
