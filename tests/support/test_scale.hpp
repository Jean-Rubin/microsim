#pragma once

// Taille des populations des tests [slow], selon le build.
//
// - Release : tailles de référence. Ce sont les critères de fin des tâches 5
//   à 9 (10⁵ personnes, 10⁴ pour la simulation complète) et les mesures de
//   docs/plan-J1.md.
// - Sous sanitizers (dev : ASan/UBSan, Debug ; tsan) : le code est 15 à 50 fois
//   plus lent, et ces builds servent à détecter erreurs mémoire, comportements
//   indéfinis et courses de données, ce qui ne demande pas 10⁵ personnes. Les
//   populations sont divisées par kSanitizerDivisor. Les seuils liés à la
//   taille (nombre de personnes, de départs) suivent la même division ; les
//   assertions statistiques s'étalonnent sur leur propre erreur-type.
//
// MICROSIM_TEST_SANITIZED est défini par tests/CMakeLists.txt.

#include <cstdint>

namespace microsim::testing {

inline constexpr bool kSanitizedBuild = MICROSIM_TEST_SANITIZED != 0;
inline constexpr std::uint32_t kSanitizerDivisor = 10;

/// Taille de population (foyers, seuils de comptage) d'un test [slow] pour ce build.
[[nodiscard]] constexpr std::uint32_t slow_test_size(std::uint32_t reference) noexcept {
    return kSanitizedBuild ? reference / kSanitizerDivisor : reference;
}

}  // namespace microsim::testing
