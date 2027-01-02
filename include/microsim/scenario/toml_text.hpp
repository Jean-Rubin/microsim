#pragma once

// Écriture TOML maîtrisée (tâche 10) : forme canonique d'un scénario, dont le
// SHA-256 est le hash du scénario, et scénario commenté (`microsim schema`).
//
// Forme canonique, écrite noir sur blanc (docs/scenarios.md) :
//   - une ligne par feuille : `a.b.c = valeur`, clés pointées complètes ;
//   - lignes triées par suite de segments (ordre des octets) ;
//   - segment nu s'il ne contient que [A-Za-z0-9_-], sinon chaîne entre guillemets ;
//   - entiers en décimal ; booléens `true` et `false` ; dates locales TOML `AAAA-MM-JJ` (tâche 11) ; flottants au plus court aller-retour (std::to_chars),
//     avec « .0 » s'il le faut pour rester un flottant TOML ;
//   - chaînes entre guillemets, « " », « \ » et caractères de contrôle échappés ;
//   - tableaux en ligne `[a, b]`, tables dans un tableau en ligne `{ k = v }`, clés triées ;
//   - valeurs absentes (facultatif non renseigné) omises ; fin de ligne « \n » ;
//     aucun commentaire.

#include <cstdint>
#include <concepts>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace microsim::scenario::toml_text {

struct Table;
struct Value;
using Array = std::vector<Value>;

/// Date locale TOML (sans heure ni fuseau), écrite `AAAA-MM-JJ`.
struct LocalDate {
    std::int32_t year = 0;   ///< 0 à 9999 (TOML, RFC 3339)
    std::uint32_t month = 0; ///< 1 à 12
    std::uint32_t day = 0;   ///< 1 à 31
};

struct Value {
    std::variant<std::int64_t, double, std::string, LocalDate, std::shared_ptr<Array>, std::shared_ptr<Table>, bool> v;

    explicit Value(std::int64_t x) : v{x} {}
    /// Booléen exact : un pointeur ou un entier ne s'y convertit pas.
    template <std::same_as<bool> B>
    explicit Value(B x) : v{x} {}
    explicit Value(LocalDate x) : v{x} {}
    explicit Value(double x) : v{x} {}
    explicit Value(std::string x) : v{std::move(x)} {}
    explicit Value(std::shared_ptr<Array> x) : v{std::move(x)} {}
    explicit Value(std::shared_ptr<Table> x) : v{std::move(x)} {}
};

struct Entry {
    std::string key;
    std::string doc;       ///< documentation (schéma)
    std::string type;      ///< type attendu (schéma)
    std::optional<Value> value;  ///< absent : facultatif non renseigné, ou obligatoire sans défaut
};

/// Entrées dans l'ordre de déclaration.
struct Table {
    std::vector<Entry> entries;
};

/// Forme canonique (voir en tête).
[[nodiscard]] std::string canonical(const Table& root);

/// Scénario commenté : sections TOML dans l'ordre de déclaration, feuilles
/// avant sous-tables, documentation et type en commentaire ; une valeur absente
/// est écrite en commentaire.
[[nodiscard]] std::string commented(const Table& root);

/// Rendu d'un flottant au plus court aller-retour, toujours lu comme flottant TOML.
[[nodiscard]] std::string format_double(double x);
/// Chaîne TOML de base, échappée.
[[nodiscard]] std::string quote(const std::string& s);

}  // namespace microsim::scenario::toml_text
