#pragma once

// Informations de construction (cmake/build_info.cmake), pour le manifeste.
// L'état git est celui de la construction : il décrit le code du binaire.

#include <string_view>

namespace microsim::app::build_info {

extern const std::string_view kGitCommit;      ///< « unknown » hors d'un dépôt git
extern const bool kGitDirty;                   ///< modifications non commitées des fichiers suivis
extern const std::string_view kGitDiffSha256;  ///< SHA-256 de `git diff HEAD` si kGitDirty, sinon vide
extern const std::string_view kCompilerId;
extern const std::string_view kCompilerVersion;
extern const std::string_view kBuildType;
extern const std::string_view kCompileOptions;  ///< options effectives de compilation

}  // namespace microsim::app::build_info
