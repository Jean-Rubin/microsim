#include "microsim/engine/valeur_option.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/population/carriere.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace microsim {

namespace {

/// Centile 99 de la loi normale centrée réduite.
constexpr double kCentile99 = 2.3263478740408408;
constexpr double kAgeReference = 60.0;
constexpr double kJoursParAn = 365.25;

/// ∫[0, x] e^(−t u) du.
[[nodiscard]] double somme(double taux, double x) noexcept { return taux == 0.0 ? x : -std::expm1(-taux * x) / taux; }

}  // namespace

double preference_loisir(const ValeurOptionParams& params, rng::Seed seed, rng::Replication replication, PersonId p,
                         Sex sexe) noexcept {
    const std::size_t s = sexe == Sex::Male ? 0U : 1U;
    const double mediane = params.preference_mediane[s];
    const double centile = params.preference_premier_centile[s];
    if (mediane <= 0.0) {
        return 0.0;
    }
    if (centile == mediane) {
        return mediane;
    }
    // Un attribut de la personne, pas un événement d'une année : l'année de la clé est fixe.
    const rng::StreamKey key{seed, rng::StreamId::ValeurOption, Year{0}, replication};
    const double u1 = rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(draws::valeur_option::kLoisir, 0));
    const double u2 = rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(draws::valeur_option::kLoisir, 1));
    return mediane * std::pow(mediane / centile, tirer_normale(u1, u2) / kCentile99);
}

void FluxPensions::ajouter(double debut, double fin, double montant) noexcept {
    if (montant <= 0.0 || fin <= debut) {
        return;
    }
    assert(n_ < kMax);
    montants_[n_++] = {debut, fin, montant};
}

void ValeurDepart::preparer(const ValeurOptionParams& params, const MortalityParams& mortalite, Sex sexe,
                            Diploma diplome, Date naissance, Year origine, double kappa) {
    exposant_ = 1.0 - params.aversion;
    poids_loisir_ = kappa > 0.0 ? std::pow(kappa, exposant_) : 0.0;
    const Date debut = first_day_of(origine);
    const double hausse = exposant_ * std::log1p(params.hausse_preference);
    const double age = static_cast<double>((debut - naissance).count()) / kJoursParAn;
    // Nul ne vit après ω (MortalityParams) : les années suivantes ne comptent pas.
    const int fin = static_cast<int>(year_of(add_years(naissance, mortalite.omega)));
    const std::size_t n = static_cast<std::size_t>(std::max(1, fin - static_cast<int>(origine)));
    taux_.resize(n);
    facteur_.resize(n + 1);
    taux_loisir_.resize(n);
    facteur_loisir_.resize(n + 1);
    rente_.resize(n + 1);
    facteur_[0] = 1.0;
    facteur_loisir_[0] = std::exp(hausse * (age - kAgeReference));
    for (std::size_t i = 0; i < n; ++i) {
        const Date janvier = first_day_of(origine + std::chrono::years{static_cast<int>(i)});
        taux_[i] = mortalite.annual_rate(sexe, diplome, naissance, janvier) + params.escompte;
        taux_loisir_[i] = taux_[i] - hausse;
        facteur_[i + 1] = facteur_[i] * std::exp(-taux_[i]);
        facteur_loisir_[i + 1] = facteur_loisir_[i] * std::exp(-taux_loisir_[i]);
    }
    rente_[n] = 0.0;
    for (std::size_t i = n; i-- > 0;) {
        rente_[i] = rente_[i + 1] + facteur_loisir_[i] * somme(taux_loisir_[i], 1.0);
    }
    utilite_.clear();
    cumul_.assign(1, 0.0);
}

void ValeurDepart::revenu(double mensuel) {
    const std::size_t i = utilite_.size();
    assert(i < taux_.size());
    utilite_.push_back(mensuel > 0.0 ? std::pow(mensuel, exposant_) : 0.0);
    cumul_.push_back(cumul_[i] + utilite_[i] * facteur_[i] * somme(taux_[i], 1.0));
}

double ValeurDepart::avant(double x) const noexcept {
    const auto i = static_cast<std::size_t>(x);
    const double reste = x - static_cast<double>(i);
    assert(i < cumul_.size());
    return reste == 0.0 ? cumul_[i] : cumul_[i] + utilite_[i] * facteur_[i] * somme(taux_[i], reste);
}

double ValeurDepart::rente(double x) const noexcept {
    const auto i = static_cast<std::size_t>(x);
    if (i >= taux_.size()) {
        return 0.0;
    }
    const double reste = x - static_cast<double>(i);
    return reste == 0.0 ? rente_[i] : rente_[i] - facteur_loisir_[i] * somme(taux_loisir_[i], reste);
}

double ValeurDepart::apres(const FluxPensions& pensions) const noexcept {
    if (poids_loisir_ == 0.0) {
        return 0.0;
    }
    // Morceaux où le total est constant : entre deux bornes consécutives.
    std::array<double, 8> bornes{};
    std::size_t n = 0;
    const auto inserer = [&](double x) {  // à sa place : std::sort, sur si peu, trompe -Warray-bounds sous TSan
        std::size_t k = n++;
        for (; k > 0 && bornes[k - 1] > x; --k) {
            bornes[k] = bornes[k - 1];
        }
        bornes[k] = x;
    };
    for (std::size_t k = 0; k < pensions.size(); ++k) {
        inserer(pensions[k].debut);
        inserer(pensions[k].fin);
    }
    double total = 0.0;
    for (std::size_t b = 0; b + 1 < n; ++b) {
        if (bornes[b] == bornes[b + 1]) {
            continue;
        }
        double montant = 0.0;
        for (std::size_t k = 0; k < pensions.size(); ++k) {
            if (pensions[k].debut <= bornes[b] && pensions[k].fin >= bornes[b + 1]) {
                montant += pensions[k].valeur;
            }
        }
        if (montant > 0.0) {
            total += std::pow(montant, exposant_) * (rente(bornes[b]) - rente(bornes[b + 1]));
        }
    }
    return poids_loisir_ * total;
}

}  // namespace microsim
