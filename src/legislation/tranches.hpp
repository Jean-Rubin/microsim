#pragma once

// Découpage d'un lot en tranches réparties entre les threads OpenMP. En-tête privé de
// src/legislation, partagé par lots_rg.cpp, agirc_arrco.cpp et reversion_rg.cpp.

#include "microsim/legislation/backend.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace microsim::legislation {

// Tailles des tranches (lignes du lot). Elles ne changent aucun résultat :
// chaque ligne est calculée indépendamment des autres. Elles ne dépendent pas du
// nombre de threads.
//   - Liquidation : ~1 µs par ligne en natif, et des lots d'environ 1 400
//     personnes dans la planification (étape f) : des tranches de 64 lignes
//     occupent tous les threads.
//   - Acquisition, enfants, réversion et service, mesurés en Catala : sérialisé par le verrou du
//     runtime (catala_glue.hpp). Le verrou qui passe d'un thread à l'autre coûte : avec
//     des tranches de 2 048 lignes, ces familles étaient 10 à 25 % plus lentes à
//     6 threads qu'à 1 (docs/mesures-catala-J1.md § 20). Avec 16 384, seuls les
//     grands lots (acquisition et service de l'étape e, rejeu) sont découpés.
inline constexpr std::size_t kTrancheLiquidation = 64;
inline constexpr std::size_t kTrancheCatala = 16384;

/// Appelle `appel(debut, fin)` sur les tranches [debut, fin) de [0, n), de
/// `taille` lignes, réparties entre les threads OpenMP (aucune équipe pour une
/// seule tranche). Les échecs sont fusionnés dans l'ordre des tranches, donc
/// dans l'ordre du lot : le résultat est celui d'un appel unique, quels que
/// soient le nombre de threads et l'ordonnancement (SPEC.md § 9).
///
/// Le backend doit accepter des appels simultanés (LegislationBackend). Un lot
/// est toujours bien formé : aucune tranche ne renvoie SizeMismatch.
template <class Appel>
BatchResult par_tranches(std::size_t n, std::size_t taille, const Appel& appel) {
    const std::size_t k = (n + taille - 1) / taille;
    std::vector<BatchResult> resultats(k);
    const auto nk = static_cast<std::int64_t>(k);
#pragma omp parallel for schedule(dynamic, 1) if (nk > 1)
    for (std::int64_t c = 0; c < nk; ++c) {
        const std::size_t debut = static_cast<std::size_t>(c) * taille;
        resultats[static_cast<std::size_t>(c)] = appel(debut, std::min(n, debut + taille));
    }
    std::vector<LegislationFailure> echecs;
    for (const BatchResult& r : resultats) {
        if (!r) {
            echecs.insert(echecs.end(), r.error().begin(), r.error().end());
        }
    }
    if (echecs.empty()) {
        return {};
    }
    return std::unexpected(std::move(echecs));
}

/// Offsets de carrières (CarriereRg) de chaque tranche de `taille` lignes, ramenés à 0 : la
/// tranche qui commence à la ligne `debut` occupe [debut + debut / taille, … + 1] dans `out`.
inline void offsets_par_tranche(std::span<const std::uint32_t> offsets, std::size_t taille,
                                std::vector<std::uint32_t>& out) {
    const std::size_t n = offsets.size() - 1;
    out.clear();
    for (std::size_t debut = 0; debut < n; debut += taille) {
        for (std::size_t j = debut; j <= std::min(n, debut + taille); ++j) {
            out.push_back(offsets[j] - offsets[debut]);
        }
    }
}

/// Échec de toutes les lignes d'un lot, avec la même erreur.
inline BatchResult echec_du_lot(std::span<const PersonId> persons, LegislationError e) {
    std::vector<LegislationFailure> failures;
    failures.reserve(persons.size());
    for (const PersonId p : persons) {
        failures.push_back({p, e});
    }
    return std::unexpected(std::move(failures));
}

}  // namespace microsim::legislation
