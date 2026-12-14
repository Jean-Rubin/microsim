#pragma once

// Lecture minimale des fichiers de données à séparateur `;` (barèmes, hypothèses
// macro), en attendant toml++ (tâche 10) : lignes vides et lignes commençant par
// `#` ignorées, pas de guillemets, le dernier champ est la source et ne peut être
// vide. En-tête privé, partagé par microsim_core et microsim_legislation.

#include <charconv>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace microsim::csv {

struct Error {
    std::size_t ligne = 0;  ///< 1-indexée, 0 si l'erreur concerne le fichier entier
    std::string message;
};

/// Ligne de données, avec son numéro (1-indexé).
struct Ligne {
    std::size_t numero;
    std::vector<std::string_view> champs;
};

inline std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = line.find(';', start);
        out.push_back(line.substr(start, pos - start));
        if (pos == std::string_view::npos) {
            return out;
        }
        start = pos + 1;
    }
}

template <class Int>
std::optional<Int> parse_int(std::string_view s) {
    Int v{};
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || ptr != s.data() + s.size() || s.empty()) {
        return std::nullopt;
    }
    return v;
}

inline std::expected<std::string, Error> lire(const std::filesystem::path& fichier) {
    std::ifstream in(fichier, std::ios::binary);
    if (!in) {
        return std::unexpected(Error{0, "fichier illisible"});
    }
    // Lecture ligne à ligne : std::istreambuf_iterator déclenche, à -O2 avec GCC 13,
    // un faux positif de -Wnull-dereference dans <streambuf>.
    std::string texte;
    for (std::string ligne; std::getline(in, ligne);) {
        texte += ligne;
        texte += '\n';
    }
    return texte;
}

/// Lignes de données de `texte`. Une ligne dont le nombre de champs n'est pas dans
/// `nb_champs` est une erreur ; les vues pointent dans `texte`.
inline std::expected<std::vector<Ligne>, Error> lignes(std::string_view texte,
                                                       std::initializer_list<std::size_t> nb_champs) {
    std::vector<Ligne> out;
    std::size_t numero = 0;
    while (!texte.empty()) {
        ++numero;
        const std::size_t fin = texte.find('\n');
        std::string_view ligne = texte.substr(0, fin);
        texte = fin == std::string_view::npos ? std::string_view{} : texte.substr(fin + 1);
        if (!ligne.empty() && ligne.back() == '\r') {
            ligne.remove_suffix(1);
        }
        if (ligne.empty() || ligne.front() == '#') {
            continue;
        }
        auto champs = split(ligne);
        bool accepte = false;
        for (const std::size_t n : nb_champs) {
            accepte = accepte || champs.size() == n;
        }
        if (!accepte) {
            return std::unexpected(
                Error{numero, "nombre de champs inattendu : " + std::to_string(champs.size())});
        }
        if (champs.back().empty()) {
            return std::unexpected(Error{numero, "source absente"});
        }
        out.push_back(Ligne{numero, std::move(champs)});
    }
    return out;
}

}  // namespace microsim::csv
