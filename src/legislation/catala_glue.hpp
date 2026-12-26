#pragma once

// Code commun aux adaptateurs Catala (en-tête privé de src/legislation/) :
// exécution d'un lot sous le runtime C, reprise après erreur, conversions entre
// types du modèle et types Catala. Seul endroit, avec les adaptateurs, où les
// types du runtime Catala apparaissent (.claude/rules/legislation.md).

#include "microsim/legislation/backend.hpp"
#include "microsim/types.hpp"

// <gmp.h> déclare des surcharges C++ quand __cplusplus est défini : il doit
// être inclus hors du bloc extern "C" (sa garde d'inclusion évite ensuite
// qu'il le soit une seconde fois depuis catala_runtime.h).
#include <gmp.h>

// Les en-têtes générés supposent catala_runtime.h déjà inclus (comme le font
// les .c générés) : l'ordre compte.
extern "C" {
#include <catala_runtime.h>
}

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim::legislation::detail {

static_assert(sizeof(long) == sizeof(std::int64_t),
              "le runtime Catala construit entiers et montants à partir d'un long");

// --- Exécution d'un lot ---------------------------------------------------------

/// Calcul d'une ligne du lot. Appelée sous catala_do : une erreur Catala la quitte
/// par longjmp, elle ne doit donc créer aucun objet C++ non trivialement
/// destructible. Renvoie l'erreur détectée par l'adaptateur lui-même (barème
/// absent, résultat non représentable…), ou rien si la ligne est calculée.
using RowFunction = std::optional<LegislationError> (*)(const void* context, std::size_t row);

struct RowFailure {
    std::size_t row;
    LegislationError error;
};

/// Exécute row(context, i) pour chaque i de [0, n), dans l'ordre.
///
/// - Une erreur sur la ligne i est notée, puis l'exécution reprend à la ligne
///   i + 1 dans un nouveau catala_do : le lot n'est pas interrompu.
/// - Le runtime Catala 1.3.2 a un état global (constante `zconst_100`,
///   gestionnaire d'erreurs) : tous les appels passent par un verrou de
///   processus. Appeler depuis plusieurs threads est sûr, mais sérialisé
///   (docs/mesures-catala-J1.md). Avec le runtime corrigé
///   (MICROSIM_CATALA_RUNTIME_PATCH), les appels sont concurrents.
/// - La mémoire allouée par Catala est libérée toutes les `rows_per_free` lignes
///   (kRowsPerFree par défaut ; d'autres valeurs servent aux bancs d'essai) :
///   toute valeur Catala construite pour une ligne ne vit que le temps de la ligne.
///   Le runtime alloue son tas par blocs de 16 Ko mis à zéro (calloc) :
///   - ligne lourde (liquidation, ~79 Ko) : une libération par ligne garde son tas
///     dans le cache L2, −17 % contre 1 024 lignes (kRowsPerFree) ;
///   - ligne légère (acquisition, service : une fraction de bloc) : libérer à
///     chaque ligne paierait un calloc de 16 Ko par ligne, +24 % ; 64 lignes
///     partagent un bloc, −3 % contre 1 024 (kRowsPerFreeLight).
///   Mesures : docs/mesures-catala-J1.md § 12 et § 20.
inline constexpr std::size_t kRowsPerFree = 1;
inline constexpr std::size_t kRowsPerFreeLight = 64;

[[nodiscard]] std::vector<RowFailure> run_rows(std::size_t n, RowFunction row, const void* context,
                                               std::size_t rows_per_free = kRowsPerFree);

/// Traduit les échecs par ligne en résultat de lot.
[[nodiscard]] BatchResult to_batch_result(const std::vector<RowFailure>& failures,
                                          std::span<const PersonId> person);

// --- Conversions vers Catala (à appeler sous run_rows) -----------------------------

/// Position source attachée aux valeurs `contexte` fournies par l'adaptateur.
/// Catala ne s'en sert que dans ses messages d'erreur.
extern const catala_code_position kAdapterPosition;

[[nodiscard]] inline CATALA_INT to_catala_int(std::int64_t v) { return catala_new_int(static_cast<long>(v)); }
[[nodiscard]] inline CATALA_INT to_catala(Trimestres t) { return to_catala_int(t.value()); }
[[nodiscard]] inline CATALA_INT to_catala(Jours j) { return to_catala_int(j.value()); }
[[nodiscard]] inline CATALA_INT to_catala(NombreEnfants n) { return to_catala_int(n.value()); }
[[nodiscard]] inline CATALA_MONEY to_catala(Cents c) { return catala_new_money(static_cast<long>(c.value())); }
[[nodiscard]] CATALA_DATE to_catala(Date d);
/// Taux en cent-millièmes → décimal exact.
[[nodiscard]] inline CATALA_DEC to_catala(Taux t) { return catala_new_frac(static_cast<long>(t.value()), 100'000UL); }
/// Un pourcentage entier.
[[nodiscard]] inline CATALA_DEC to_catala(Quotite q) { return catala_new_frac(static_cast<long>(q.value()), 100UL); }
/// Coefficient en millièmes → décimal exact.
[[nodiscard]] inline CATALA_DEC to_catala(Coefficient c) { return catala_new_frac(static_cast<long>(c.value()), 1'000UL); }
/// Valeur d'un point, en dix-millièmes d'euro → nombre décimal d'euros, exact.
[[nodiscard]] inline CATALA_DEC to_catala(ValeurPoint v) { return catala_new_frac(static_cast<long>(v.value()), 10'000UL); }
/// Valeur d'un point de la RAFP, en cent-millièmes d'euro → nombre décimal d'euros, exact.
[[nodiscard]] inline CATALA_DEC to_catala(ValeurPointRafp v) {
    return catala_new_frac(static_cast<long>(v.value()), 100'000UL);
}
/// Centièmes de point → décimal exact.
[[nodiscard]] inline CATALA_DEC to_catala(CentiPoints p) { return catala_new_frac(static_cast<long>(p.value()), 100UL); }
[[nodiscard]] inline CATALA_DURATION to_catala(std::chrono::months m) {
    return catala_new_duration(0, static_cast<long>(m.count()), 0);
}

/// Nombre d'heures, dans une variable Catala entière.
[[nodiscard]] inline CATALA_INT to_catala(std::chrono::hours h) { return to_catala_int(h.count()); }

/// Valeur d'une variable `contexte` : présente, elle remplace la définition par défaut.
[[nodiscard]] inline const catala_option* some_contexte(const void* value) {
    return catala_some(catala_new_tuple(2, value, &kAdapterPosition));
}

template <class T>
[[nodiscard]] const catala_option* contexte(const std::optional<T>& v) {
    return v ? some_contexte(to_catala(*v)) : CATALA_NONE;
}

/// Nombre d'années, dans une variable Catala entière.
[[nodiscard]] inline const catala_option* contexte_annees(const std::optional<std::chrono::years>& y) {
    return y ? some_contexte(to_catala_int(y->count())) : CATALA_NONE;
}

// --- Conversions depuis Catala ------------------------------------------------------

[[nodiscard]] std::optional<std::int64_t> to_int64(CATALA_INT v);
/// Entier facultatif ; absent aussi s'il ne tient pas sur 64 bits.
[[nodiscard]] std::optional<std::int64_t> to_optional_int64(const CATALA_OPTION(CATALA_INT) v);
[[nodiscard]] std::optional<Trimestres> to_trimestres(CATALA_INT v);
[[nodiscard]] std::optional<Cents> to_cents(CATALA_MONEY v);
[[nodiscard]] Date to_date(CATALA_DATE d);
[[nodiscard]] std::optional<Date> to_optional_date(const CATALA_OPTION(CATALA_DATE) d);
/// Décimal exact → cent-millièmes ; absent si le décimal n'est pas un multiple
/// exact de 1/100 000 ou ne tient pas dans Taux.
[[nodiscard]] std::optional<Taux> to_taux(CATALA_DEC v);
/// Décimal exact → centièmes de point ; absent si le décimal n'est pas un multiple
/// exact de 1/100 (l'arrondi relève de la règle) ou ne tient pas dans CentiPoints.
[[nodiscard]] std::optional<CentiPoints> to_centipoints(CATALA_DEC v);
/// Décimal exact d'euros → dix-millièmes ; absent si le décimal n'est pas un multiple
/// exact de 1/10 000 ou ne tient pas dans ValeurPoint.
[[nodiscard]] std::optional<ValeurPoint> to_valeur_point(CATALA_DEC v);

}  // namespace microsim::legislation::detail
