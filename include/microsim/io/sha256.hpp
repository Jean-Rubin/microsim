#pragma once

// SHA-256 (FIPS 180-4), pour le manifeste des exécutions (tâche 10) : hash du
// scénario canonique, des fichiers d'entrée et des sorties. Implémentation du
// projet, sans dépendance ; testée sur les vecteurs de FIPS 180-4.

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace microsim::io {

class Sha256 {
public:
    Sha256() noexcept;

    void update(std::span<const std::byte> data) noexcept;
    void update(std::string_view text) noexcept;

    /// Empreinte de tout ce qui a été ajouté. L'objet ne doit plus servir ensuite.
    [[nodiscard]] std::array<std::uint8_t, 32> finish() noexcept;

private:
    void block(const std::uint8_t* p) noexcept;

    std::array<std::uint32_t, 8> h_;
    std::array<std::uint8_t, 64> buf_{};
    std::size_t used_ = 0;
    std::uint64_t bytes_ = 0;
};

/// Empreinte en hexadécimal minuscule (64 caractères).
[[nodiscard]] std::string to_hex(std::span<const std::uint8_t> digest);

[[nodiscard]] std::string sha256_hex(std::string_view text);

/// Empreinte du contenu d'un fichier, lu par blocs.
[[nodiscard]] std::expected<std::string, std::error_code> sha256_file(const std::filesystem::path& file);

}  // namespace microsim::io
