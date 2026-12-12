# Registre des écarts au droit

Toute différence entre le modèle et la législation est inscrite ici (SPEC.md § 6.1), dans le même commit que le code qui l'introduit.

## Modèle d'entrée

```markdown
### EAD-NNN — <dispositif>

- **Référence** : <code, article, version>
- **Traitement** : simplification documentée | imputation stochastique
- **Description** : <ce que fait le modèle, ce que prévoit le droit>
- **Justification** : <pourquoi>
- **Source** (imputation seulement) : <distribution publiée utilisée>
- **Biais attendu** : <sens et indicateurs concernés>
- **Tests** : <cas types ou tests qui couvrent l'écart>
- **Depuis** : <jalon / tâche>
```

---

## Entrées

### EAD-001 — Rétroactivité des règles simplifiées (population de phase 1)

- **Référence** : ensemble de la législation du champ.
- **Traitement** : simplification documentée.
- **Description** : pour rejouer les droits acquis avant 2020, le modèle applique à toutes les années passées la version simplifiée des règles en vigueur, au lieu de l'historique complet des barèmes et des règles.
- **Justification** : en phase 1, la population est purement synthétique et ne vise aucun réalisme statistique (SPEC.md § 4.3). L'historique législatif sera reconstitué au fil des jalons.
- **Biais attendu** : sans objet tant que la population est synthétique ; à réévaluer avant J5.
- **Tests** : invariant « droits = acquisition(épisodes) ».
- **Depuis** : J1, tâche 9.
