---
name: cas-type
description: Écrire un cas type législatif, c'est-à-dire une carrière fictive dont la pension ou les droits sont calculés à la main, testée dans Catala et via l'adaptateur C++. À utiliser pour toute nouvelle règle législative ou toute modification d'une règle existante.
---

# Écrire un cas type législatif

Un cas type est l'oracle de la législation : il doit pouvoir être vérifié par un humain avec un crayon.

1. **Choisir la situation** : une carrière courte et lisible (dates de naissance et de départ, épisodes, salaires), qui exerce **une** règle précise. Prévoir aussi les cas limites : juste avant et juste après un seuil, une date d'effet, un plafond.
2. **Calculer à la main, en commentaire**, étape par étape :
   - les valeurs de barème utilisées, avec leur source (texte et date) ;
   - chaque résultat intermédiaire (trimestres, salaire annuel moyen, taux, décote…) ;
   - les arrondis appliqués, à quelle étape et dans quel sens.
3. **Écrire le test Catala**, exécuté par Clerk, avec ces valeurs attendues exactes.
4. **Écrire le test C++** équivalent, en passant par l'adaptateur du backend : `tests/legislation/`, étiquettes `[fast][legislation]`. Il vérifie que la conversion des types du modèle vers ceux de Catala ne perd rien.
5. **Si la règle est simplifiée** par rapport au droit, le cas type teste la version simplifiée. L'écart est inscrit dans `docs/ecarts-au-droit.md` et le cas type y renvoie.
6. Ne jamais ajuster la valeur attendue pour qu'elle colle au résultat du code. En cas de désaccord, refaire le calcul à la main et dire lequel des deux est faux.
