---
name: new-module
description: Ajouter un module de simulation (comportemental, démographique, alignement, adaptation légale) au moteur. À utiliser dès qu'une tâche crée un nouveau module ou change les colonnes qu'un module lit ou écrit.
---

# Ajouter un module de simulation

1. **Situer le module** dans la boucle annuelle de SPEC.md § 2 (transitions, événements, alignement, bilan, législation, départ) et dans son étape.
2. **Déclarer ses accès** : colonnes lues (`Reads<…>`) et colonnes écrites (`Writes<…>`). Si une colonne écrite n'existe pas encore :
   - l'ajouter au schéma de sa table ;
   - ajouter ses invariants à `validate(Population)`.
3. **Enregistrer le module** dans le registre `constexpr`. La compilation doit échouer si une colonne a deux modules qui l'écrivent dans la même étape, ou si une colonne est lue avant d'avoir été produite. Ne jamais contourner cette vérification.
4. **Aléa** : réserver une clé de flux propre au module, et ne tirer qu'à travers l'API Philox.
5. **Paramètres** : les déclarer dans le schéma des paramètres, avec une valeur dans le jeu de paramètres par défaut. Rien en dur dans le code.
6. **Tests** :
   - un test unitaire `[fast]` sur une petite population construite à la main ;
   - si le module tire de l'aléa, un test statistique à graine fixée (voir `.claude/rules/tests.md`) ;
   - un test de déterminisme : même graine, même résultat, en 1 thread et en N threads.
7. **Écarts au droit** : si le module simplifie ou impute une notion juridique, ajouter l'entrée dans `docs/ecarts-au-droit.md`.
8. **Vérifier** : `cmake --build --preset dev && ctest --preset dev -L fast`. Montrer la sortie.
