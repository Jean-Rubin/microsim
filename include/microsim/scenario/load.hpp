#pragma once

// Chargement d'un scénario : chaîne `extends`, fusion, `--set`, décodage,
// contrôles, forme canonique et hash (tâche 10). Sémantique : docs/scenarios.md.
//
// Rien ici n'expose toml++ : la bibliothèque n'apparaît que dans src/scenario/.

#include "microsim/engine/transition_params.hpp"
#include "microsim/scenario/scenario.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace microsim::scenario {

enum class ScenarioErrorKind : std::uint8_t {
    Io,            ///< fichier illisible (scénario ou entrée)
    Syntax,        ///< TOML invalide
    UnknownKey,    ///< clé absente du schéma (faute de frappe ?)
    WrongType,     ///< valeur d'un autre type que celui attendu
    OutOfRange,    ///< valeur hors du domaine du type (entier trop grand, longueur de tableau…)
    Cycle,         ///< chaîne `extends` circulaire ou trop longue
    MissingKey,    ///< clé obligatoire absente du scénario résolu
    InvalidValue,  ///< valeur refusée par un contrôle de cohérence
    BadSet,        ///< argument --set mal formé
};

[[nodiscard]] std::string_view error_kind_name(ScenarioErrorKind k) noexcept;

struct ScenarioError {
    ScenarioErrorKind kind;
    std::string source;    ///< fichier, « --set n°k » ou « scénario résolu »
    std::string key;       ///< chemin de la clé : engine.mortality.gompertz_b, x.y[2]
    std::string expected;  ///< type ou domaine attendu
    std::string found;     ///< ce qui a été trouvé
    std::uint32_t line = 0;    ///< 1-indexée ; 0 si inconnue
    std::uint32_t column = 0;
};

/// Message lisible, sur une ligne.
[[nodiscard]] std::string describe(const ScenarioError& e);

using ScenarioErrors = std::vector<ScenarioError>;

struct SourceFile {
    std::string path;    ///< absolu
    std::string sha256;
};

/// Fichier d'entrée lu par la simulation, avec son empreinte.
struct InputDigest {
    std::string key;     ///< clé du scénario : legislation.baremes, legislation.baremes/pass_smic.csv…
    std::string path;    ///< absolu
    std::string sha256;
};

struct ResolvedScenario {
    Scenario scenario;
    std::vector<SourceFile> chain;   ///< de la racine à la feuille
    std::vector<std::string> sets;   ///< --set, tels que saisis
    /// Forme canonique : toutes les clés (défauts compris), triées, une par ligne,
    /// chemins remplacés par l'empreinte du contenu. Son SHA-256 est `sha256`.
    std::string canonical;
    std::string sha256;
    std::vector<InputDigest> inputs;

    [[nodiscard]] std::string short_hash() const { return sha256.substr(0, 12); }
};

/// Charge `file` et sa chaîne, applique les --set (« clé=valeur », valeur en TOML)
/// dans l'ordre, décode, contrôle, et calcule la forme canonique.
[[nodiscard]] std::expected<ResolvedScenario, ScenarioErrors> resolve_scenario(
    const std::filesystem::path& file, std::span<const std::string> sets = {});

/// Scénario par défaut complet, commenté (sortie de `microsim schema`).
[[nodiscard]] std::string schema_text();

/// Paramètres du moteur du scénario : engine, plus les sections [departure] et
/// [alignment] (bornes de θ). Les cibles sont ajoutées par l'appelant.
[[nodiscard]] EngineParams engine_params(const Scenario& s);

/// Nombre maximal de réplications : 24 bits (rng/philox.hpp, ctr[3]).
inline constexpr std::uint32_t kMaxReplications = 1U << 24U;

}  // namespace microsim::scenario
