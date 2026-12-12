# Législation (Catala)

Ce dossier contiendra la législation du modèle, écrite en Catala, en syntaxe française et en programmation littéraire.

Organisation prévue (SPEC.md § 7.1), un sous-dossier par régime :

```
legislation/
  regime_general/
    acquisition.catala_fr
    liquidation.catala_fr
    service.catala_fr
    tests/
  agirc_arrco/          (J3)
  fonction_publique/    (J4)
  commun/               (minima, réversion, dates)
```

## Installation et commandes

*À compléter par la tâche 1 de `docs/plan-J1.md`*, avec les commandes exactes et vérifiées :

- installation de Catala et de Clerk (opam) ;
- compilation vers C ;
- lancement des tests (`clerk test`) ;
- intégration du C généré dans la construction CMake.

## Règles

Voir `.claude/rules/legislation.md` et le skill `cas-type`.
