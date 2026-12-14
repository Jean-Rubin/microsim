#pragma once

// Dossier temporaire propre à un test, supprimé à la destruction.

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unistd.h>

namespace microsim::testing {

class TempDir {
public:
    TempDir() {
        static std::atomic<unsigned> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("microsim-test-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

    /// Écrit `content` dans `relative` (dossiers créés) ; renvoie le chemin complet.
    std::filesystem::path write(std::string_view relative, std::string_view content) const {
        const std::filesystem::path file = path_ / relative;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream os{file, std::ios::binary};
        os << content;
        return file;
    }

private:
    std::filesystem::path path_;
};

/// Contenu d'un fichier, octet pour octet.
inline std::string read_bytes(const std::filesystem::path& file) {
    std::ifstream in{file, std::ios::binary};
    std::string s;
    for (char c; in.get(c);) {
        s.push_back(c);
    }
    return s;
}

}  // namespace microsim::testing
