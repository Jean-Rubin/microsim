# microsim

Modèle de microsimulation dynamique des retraites, dans l'esprit de Destinie ou de Trajectoire.

- Moteur en C++23 orienté données.
- Législation écrite en [Catala](https://catala-lang.org), derrière une interface à backends interchangeables.
- Population synthétique.
- Évaluation de réformes par contrefactuels appariés.

Projet personnel, sous licence Apache-2.0. Aucune microdonnée confidentielle.

## Documentation

- [Spécification](SPEC.md)
- Plans des jalons clos : [J1](docs/plan-J1.md) (squelette de bout en bout), [J2](docs/plan-J2.md) (ménages, enfants, réversion), [J3](docs/plan-J3.md) (Agirc-Arrco et minima), [J4](docs/plan-J4.md) (fonction publique et polypensionnés), [J4 bis](docs/plan-J4-bis.md) (carrières longues, cumul emploi-retraite, retraite progressive)
- Jalon suivant : J5 (calibration), [SPEC.md](SPEC.md) § 13
- [Registre des écarts au droit](docs/ecarts-au-droit.md)
- [Scénarios, sorties, manifeste](docs/scenarios.md)
- Mesures du backend législatif : [J1](docs/mesures-catala-J1.md), [J2](docs/mesures-catala-J2.md), [J3](docs/mesures-catala-J3.md), [J4](docs/mesures-catala-J4.md), [J4 bis](docs/mesures-catala-J4bis.md)

## Prérequis

- CMake ≥ 3.25, Ninja
- GCC ≥ 13 ou Clang ≥ 19
- ccache (facultatif)
- Catala et Clerk : voir [legislation/README.md](legislation/README.md)

## Construire et tester

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Vérification complète : `scripts/check-full.sh`.

La première configuration construit Arrow C++ depuis les sources (environ 3 minutes), une fois par compilateur, dans `.deps-cache/` (ou `MICROSIM_DEPS_CACHE`).

## Lancer une simulation

```sh
./build/release/microsim run scenarios/reference.toml --threads 4
./build/release/microsim run scenarios/reference.toml --set run.replications=4 --set 'output.panel=["persons"]'
./build/release/microsim resolve scenarios/reference.toml   # scénario résolu et son hash
./build/release/microsim compare scenarios/reference.toml scenarios/reversion_sans_plafond.toml   # écarts appariés
./build/release/microsim compare scenarios/reference.toml scenarios/mico_releve.toml              # idem, minimum contributif
./build/release/microsim compare scenarios/reference.toml scenarios/fp_traitement_reference.toml  # idem, pension publique
./build/release/microsim compare scenarios/reference.toml scenarios/cumul_anciennes_regles.toml   # idem, cumul emploi-retraite
./build/release/microsim schema                             # toutes les clés, avec leurs défauts
```

Les sorties vont dans `runs/<nom>-<hash>/` : tables Parquet et `manifest.json`. Voir [docs/scenarios.md](docs/scenarios.md).
