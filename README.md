# microsim

Modèle de microsimulation dynamique des retraites, dans l'esprit de Destinie ou de Trajectoire.

- Moteur en C++23 orienté données.
- Législation écrite en [Catala](https://catala-lang.org), derrière une interface à backends interchangeables.
- Population synthétique.
- Évaluation de réformes par contrefactuels appariés.

Projet personnel, sous licence Apache-2.0. Aucune microdonnée confidentielle.

## Documentation

- [Spécification](SPEC.md)
- [Plan du jalon en cours](docs/plan-J1.md)
- [Registre des écarts au droit](docs/ecarts-au-droit.md)

## Prérequis

- CMake ≥ 3.25, Ninja
- GCC ≥ 13 ou Clang ≥ 18
- ccache (facultatif)
- Catala et Clerk : voir [legislation/README.md](legislation/README.md)

## Construire et tester

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Vérification complète : `scripts/check-full.sh`.
