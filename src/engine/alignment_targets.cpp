#include "microsim/engine/alignment_targets.hpp"

#include "../core/semicolon_csv.hpp"

#include <charconv>
#include <cmath>

namespace microsim {

std::expected<std::vector<TargetBand>, TargetsLoadError> charger_cibles(const std::filesystem::path& fichier) {
    auto texte = csv::lire(fichier);
    if (!texte) {
        return std::unexpected(TargetsLoadError{fichier, 0, texte.error().message});
    }
    auto lignes = csv::lignes(*texte, {8});
    if (!lignes) {
        return std::unexpected(TargetsLoadError{fichier, lignes.error().ligne, lignes.error().message});
    }
    std::vector<TargetBand> out;
    for (const csv::Ligne& l : *lignes) {
        auto fail = [&](std::string message) {
            return std::unexpected(TargetsLoadError{fichier, l.numero, std::move(message)});
        };
        const auto& c = l.champs;
        const auto annee = csv::parse_int<int>(c[0]);
        if (!annee || *annee < 0 || *annee > 32767) {
            return fail("année invalide");
        }
        DemographicEvent event{};
        if (c[1] == "deces") {
            event = DemographicEvent::Death;
        } else if (c[1] == "naissance") {
            event = DemographicEvent::Birth;
        } else {
            return fail("événement attendu : deces ou naissance");
        }
        Sex sex{};
        if (c[2] == "homme") {
            sex = Sex::Male;
        } else if (c[2] == "femme") {
            sex = Sex::Female;
        } else {
            return fail("sexe attendu : homme ou femme");
        }
        const auto age_min = csv::parse_int<int>(c[3]);
        const auto age_max = csv::parse_int<int>(c[4]);
        if (!age_min || !age_max || *age_min < 0 || *age_max < *age_min || *age_max > kMaxAlignmentAge) {
            return fail("âges attendus : 0 <= min <= max <= 120");
        }
        TargetValue value{Count{0}};
        if (c[5] == "compte") {
            const auto n = csv::parse_int<std::int64_t>(c[6]);
            if (!n || *n < 0) {
                return fail("compte attendu : entier >= 0");
            }
            value = Count{*n};
        } else if (c[5] == "taux") {
            double x = 0.0;
            const auto [ptr, ec] = std::from_chars(c[6].data(), c[6].data() + c[6].size(), x);
            if (ec != std::errc{} || ptr != c[6].data() + c[6].size() || !std::isfinite(x) || x < 0.0) {
                return fail("taux attendu : décimal >= 0");
            }
            value = TargetRate{x};
        } else {
            return fail("type attendu : compte ou taux");
        }
        out.push_back(TargetBand{Year{*annee}, event, sex, *age_min, *age_max, value});
    }
    return out;
}

}  // namespace microsim
