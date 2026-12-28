#include "microsim/calibration/moments.hpp"

#include "../core/semicolon_csv.hpp"

#include <array>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace microsim {

namespace {

constexpr int kAgeMax = 120;

constexpr std::array<std::pair<std::string_view, UsageMoment>, 6> kUsages{{
    {"entree", UsageMoment::Entree},
    {"calage_population", UsageMoment::CalagePopulation},
    {"calage_abc", UsageMoment::CalageAbc},
    {"calage_direct", UsageMoment::CalageDirect},
    {"validation", UsageMoment::Validation},
    {"projection", UsageMoment::Projection},
}};

std::optional<UsageMoment> lire_usage(std::string_view s) {
    for (const auto& [nom, usage] : kUsages) {
        if (nom == s) {
            return usage;
        }
    }
    return std::nullopt;
}

template <class Q>
std::optional<ValeurMoment> lire_quantite(std::string_view s) {
    const auto v = csv::parse_int<typename Q::rep>(s);
    return v ? std::optional<ValeurMoment>{Q{*v}} : std::nullopt;
}

std::optional<ValeurMoment> lire_valeur(std::string_view unite, std::string_view s) {
    if (unite == "part") {
        return lire_quantite<Taux>(s);
    }
    if (unite == "centimes") {
        return lire_quantite<Cents>(s);
    }
    if (unite == "centi_annees") {
        return lire_quantite<CentiAnnees>(s);
    }
    if (unite == "centi_trimestres") {
        return lire_quantite<CentiTrimestres>(s);
    }
    if (unite == "effectif") {
        return lire_quantite<Count>(s);
    }
    return std::nullopt;
}

bool strictement_positive(const ValeurMoment& v) {
    return std::visit([](auto q) { return q > decltype(q){}; }, v);
}

}  // namespace

std::expected<std::vector<Moment>, MomentsLoadError> charger_moments(const std::filesystem::path& fichier) {
    auto texte = csv::lire(fichier);
    if (!texte) {
        return std::unexpected(MomentsLoadError{fichier, 0, texte.error().message});
    }
    auto lignes = csv::lignes(*texte, {10});
    if (!lignes) {
        return std::unexpected(MomentsLoadError{fichier, lignes.error().ligne, lignes.error().message});
    }
    std::vector<Moment> out;
    std::set<std::tuple<std::string_view, int, std::string_view, int, int>> cellules;
    std::map<std::string_view, std::string_view> unites;  // une seule unité par moment
    for (const csv::Ligne& l : *lignes) {
        auto fail = [&](std::string message) {
            return std::unexpected(MomentsLoadError{fichier, l.numero, std::move(message)});
        };
        const auto& c = l.champs;
        const auto usage = lire_usage(c[0]);
        if (!usage) {
            return fail("usage inconnu");
        }
        if (c[1].empty()) {
            return fail("moment absent");
        }
        const auto annee = csv::parse_int<int>(c[2]);
        if (!annee || *annee < 1900 || *annee > 2200) {
            return fail("année attendue dans [1900, 2200]");
        }
        std::optional<Sex> sexe;
        if (c[3] == "homme") {
            sexe = Sex::Male;
        } else if (c[3] == "femme") {
            sexe = Sex::Female;
        } else if (c[3] != "ensemble") {
            return fail("sexe attendu : homme, femme ou ensemble");
        }
        const auto age_min = csv::parse_int<int>(c[4]);
        const auto age_max = csv::parse_int<int>(c[5]);
        if (!age_min || !age_max || *age_min < 0 || *age_max < *age_min || *age_max > kAgeMax) {
            return fail("âges attendus : 0 <= min <= max <= 120");
        }
        const auto valeur = lire_valeur(c[6], c[7]);
        const auto tolerance = lire_valeur(c[6], c[8]);
        if (!valeur || !tolerance) {
            return fail("unité inconnue, ou valeur et tolérance non entières");
        }
        if (!strictement_positive(*tolerance)) {
            return fail("tolérance attendue : strictement positive");
        }
        if (const auto [it, nouveau] = unites.emplace(c[1], c[6]); !nouveau && it->second != c[6]) {
            return fail("moment déjà déclaré dans une autre unité");
        }
        if (!cellules.emplace(c[1], *annee, c[3], *age_min, *age_max).second) {
            return fail("moment déjà déclaré pour cette année, ce sexe et ces âges");
        }
        out.push_back(Moment{*usage, std::string{c[1]}, Year{*annee}, sexe, *age_min, *age_max, *valeur,
                             *tolerance, std::string{c[9]}});
    }
    return out;
}

}  // namespace microsim
