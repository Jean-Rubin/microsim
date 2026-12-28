#include "microsim/macro/hypotheses.hpp"

#include "../core/semicolon_csv.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace microsim::macro {

namespace {

constexpr double kCentMilliemes = 100'000.0;

[[nodiscard]] double facteur(Taux t) noexcept {
    return 1.0 + static_cast<double>(t.value()) / kCentMilliemes;
}

}  // namespace

Palier HypothesesMacro::taux(Year y) const noexcept {
    Palier out{y, Taux{0}, Taux{0}};
    for (const Palier& p : paliers) {
        if (p.debut > y) {
            break;
        }
        out = p;
    }
    return out;
}

HypothesesMacro croissance_nulle(Year annee_base) {
    return HypothesesMacro{annee_base, {}};
}

IndicesMacro::IndicesMacro(const HypothesesMacro& h, Year premiere, Year derniere)
    : premiere_{premiere}, base_{h.annee_base},
      observee_{h.observations.empty() ? std::nullopt : std::optional{h.observations.back().annee}} {
    assert(premiere <= derniere);
    const auto n = static_cast<std::size_t>(static_cast<int>(derniere) - static_cast<int>(premiere) + 1);
    prix_.assign(n, 1.0);
    salaire_.assign(n, 1.0);
    const auto noter = [&](Year y, double p, double w) {
        if (couvre(y)) {
            prix_[at(y)] = p;
            salaire_[at(y)] = w;
        }
    };
    double p = 1.0;
    double w = 1.0;
    if (observee_) {
        const auto& obs = h.observations;
        const auto base = std::ranges::find(obs, base_, &Observation::annee);
        const auto avec_salaire = std::ranges::find_if(obs, [](const Observation& o) { return o.salaire.has_value(); });
        assert(base != obs.end() && base->salaire && avec_salaire != obs.end());
        const auto prix = [&](const Observation& o) {
            return static_cast<double>(o.prix) / static_cast<double>(base->prix);
        };
        const auto salaire = [&](const Observation& o) {
            return static_cast<double>(o.salaire->value()) / static_cast<double>(base->salaire->value());
        };
        const double premier_salaire = salaire(*avec_salaire) / prix(*avec_salaire);
        for (const Observation& o : obs) {
            p = prix(o);
            w = o.salaire ? salaire(o) : premier_salaire * p;
            noter(o.annee, p, w);
        }
        for (Year y = premiere; y < obs.front().annee && y <= derniere; y += std::chrono::years{1}) {
            noter(y, prix(obs.front()), obs.front().salaire ? salaire(obs.front()) : premier_salaire * prix(obs.front()));
        }
    }
    // Les produits partent toujours de la dernière année observée, ou de l'année de base, même si
    // `premiere` est postérieure : les indices ne dépendent pas de la plage demandée.
    for (Year y = observee_.value_or(base_) + std::chrono::years{1}; y <= derniere; y += std::chrono::years{1}) {
        const Palier t = h.taux(y);
        p *= facteur(t.inflation);
        w *= facteur(t.inflation) * facteur(t.croissance_salaire_reel);
        noter(y, p, w);
    }
}

std::size_t IndicesMacro::at(Year y) const noexcept {
    assert(couvre(y));
    return static_cast<std::size_t>(static_cast<int>(y) - static_cast<int>(premiere_));
}

double IndicesMacro::prix(Year y) const noexcept {
    return prix_[at(y)];
}

double IndicesMacro::salaire(Year y) const noexcept {
    return salaire_[at(y)];
}

double IndicesMacro::revalorisation(Year t) const noexcept {
    return prix(t - std::chrono::years{1}) / prix(t - std::chrono::years{2});
}

Cents en_euros_courants(Cents montant_base, double indice) noexcept {
    // std::llround : au plus proche, égalité loin de zéro.
    return Cents{static_cast<Cents::rep>(std::llround(static_cast<double>(montant_base.value()) * indice))};
}

Cents en_euros_constants(Cents montant_courant, double indice) noexcept {
    return Cents{static_cast<Cents::rep>(std::llround(static_cast<double>(montant_courant.value()) / indice))};
}

std::expected<HypothesesMacro, HypothesesLoadError> charger_hypotheses(const std::filesystem::path& fichier) {
    const auto erreur = [&](std::size_t ligne, std::string message) {
        return std::unexpected(HypothesesLoadError{fichier, ligne, std::move(message)});
    };
    const auto texte = csv::lire(fichier);
    if (!texte) {
        return erreur(texte.error().ligne, texte.error().message);
    }
    const auto ls = csv::lignes(*texte, {3, 4, 5});
    if (!ls) {
        return erreur(ls.error().ligne, ls.error().message);
    }
    HypothesesMacro h{};
    bool base_lue = false;
    for (const csv::Ligne& l : *ls) {
        if (l.champs.size() == 3) {
            const auto base = csv::parse_int<int>(l.champs[1]);
            if (l.champs[0] != "annee_base" || !base || base_lue) {
                return erreur(l.numero, "en-tête annee_base invalide ou répété");
            }
            h.annee_base = Year{*base};
            base_lue = true;
            continue;
        }
        if (!base_lue) {
            return erreur(l.numero, "annee_base doit précéder les observations et les paliers");
        }
        if (l.champs.size() == 5) {
            const auto annee = csv::parse_int<int>(l.champs[1]);
            const auto prix = csv::parse_int<std::int64_t>(l.champs[2]);
            const auto salaire = csv::parse_int<std::int64_t>(l.champs[3]);
            const bool vide = l.champs[3].empty();
            if (l.champs[0] != "observe" || !annee || !prix || *prix <= 0 || (!vide && (!salaire || *salaire <= 0))) {
                return erreur(l.numero, "observation invalide");
            }
            const Year y{*annee};
            if (!h.paliers.empty() || (!h.observations.empty() && y != h.observations.back().annee + std::chrono::years{1})) {
                return erreur(l.numero, "observations non consécutives, ou après un palier");
            }
            if (vide && !h.observations.empty() && h.observations.back().salaire) {
                return erreur(l.numero, "salaire moyen interrompu");
            }
            h.observations.push_back(Observation{y, *prix, vide ? std::nullopt : std::optional{Cents{*salaire}}});
            continue;
        }
        const auto debut = csv::parse_int<int>(l.champs[0]);
        const auto inflation = csv::parse_int<std::int32_t>(l.champs[1]);
        const auto croissance = csv::parse_int<std::int32_t>(l.champs[2]);
        // Un taux <= -100 % rendrait un indice nul ou négatif.
        if (!debut || !inflation || !croissance || *inflation <= -100'000 || *croissance <= -100'000) {
            return erreur(l.numero, "valeur invalide");
        }
        const Year y{*debut};
        if (y <= h.annee_base || (!h.paliers.empty() && y <= h.paliers.back().debut)) {
            return erreur(l.numero, "paliers non croissants ou antérieurs à l'année de base");
        }
        if (h.paliers.empty() && !h.observations.empty() && y != h.observations.back().annee + std::chrono::years{1}) {
            return erreur(l.numero, "le premier palier doit suivre la dernière année observée");
        }
        h.paliers.push_back(Palier{y, Taux{*inflation}, Taux{*croissance}});
    }
    if (!base_lue) {
        return erreur(0, "annee_base absente");
    }
    if (!h.observations.empty()) {
        const auto base = std::ranges::find(h.observations, h.annee_base, &Observation::annee);
        if (base == h.observations.end() || !base->salaire) {
            return erreur(0, "prix ou salaire moyen de l'année de base absent des observations");
        }
    }
    return h;
}

}  // namespace microsim::macro
