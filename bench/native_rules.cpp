#include "native_rules.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

namespace microsim::bench {

using legislation::BatchResult;
using legislation::LegislationError;
using legislation::LegislationFailure;

namespace {

struct Decote {
    Trimestres trimestres;
    Taux taux;
};

/// Une ligne de DecoteRg (legislation/regime_general/rg_liquidation.catala_fr).
std::optional<LegislationError> decote_ligne(Date effet, Date annulation, Trimestres duree, Trimestres requise,
                                             Taux taux_plein, Taux coefficient, Decote& out) {
    const std::chrono::year_month_day e{effet};
    const std::chrono::year_month_day a{annulation};
    // assertion (Date.accès_jour de date_effet) = 1
    if (e.day() != std::chrono::day{1}) {
        return LegislationError::AssertionFailed;
    }
    const bool par_la_duree = duree.value() >= requise.value();
    const bool par_l_age = effet >= annulation;

    std::int64_t decote = 0;
    if (!par_la_duree && !par_l_age) {
        const std::int64_t manque_duree = std::int64_t{requise.value()} - std::int64_t{duree.value()};  // > 0
        // Mois entamés jusqu'à l'annulation : écart en mois, plus un si l'âge
        // n'est pas atteint un 1er du mois. Positif ici (effet < annulation).
        const std::int64_t mois =
            (std::int64_t{static_cast<int>(a.year())} - std::int64_t{static_cast<int>(e.year())}) * 12 +
            std::int64_t{static_cast<unsigned>(a.month())} - std::int64_t{static_cast<unsigned>(e.month())} +
            (a.day() > std::chrono::day{1} ? 1 : 0);
        const std::int64_t manque_age = (mois + 2) / 3;  // arrondi par excès (mois ≥ 1)
        decote = std::min(manque_duree, manque_age);
    }
    if (decote > std::numeric_limits<std::int32_t>::max()) {
        return LegislationError::Overflow;
    }

    // taux = taux_plein × (1 − coefficient × décote), en cent-millièmes :
    // tp/1e5 × (1 − c/1e5 × d) = tp × (1e5 − c × d) / 1e10, à rendre en 1/1e5.
    // Catala calcule en précision arbitraire : un dépassement d'int64 est signalé
    // (Overflow), jamais tronqué. Il n'arrive pas avec des valeurs légales.
    std::int64_t produit = 0;
    std::int64_t facteur = 0;
    std::int64_t numerateur = 0;
    if (__builtin_mul_overflow(std::int64_t{coefficient.value()}, decote, &produit) ||
        __builtin_sub_overflow(std::int64_t{100'000}, produit, &facteur) ||
        __builtin_mul_overflow(std::int64_t{taux_plein.value()}, facteur, &numerateur)) {
        return LegislationError::Overflow;
    }
    if (numerateur % 100'000 != 0) {
        return LegislationError::NonRepresentable;
    }
    const std::int64_t taux = numerateur / 100'000;
    if (taux < std::numeric_limits<std::int32_t>::min() || taux > std::numeric_limits<std::int32_t>::max()) {
        return LegislationError::NonRepresentable;
    }
    out = Decote{Trimestres{static_cast<std::int32_t>(decote)}, Taux{static_cast<std::int32_t>(taux)}};
    return std::nullopt;
}

/// Une ligne de SamRg (legislation/regime_general/rg_liquidation.catala_fr).
///
/// Salaire revalorisé = salaire (centimes) × coefficient (millièmes), exact en
/// unités de 1e-5 € ; SAM = somme des n meilleurs / n, puis 1 € × SAM arrondi au
/// centime, égalité loin de zéro : centimes = arrondi(somme / (n × 1000)).
/// L'ordre de départage de Catala (l'année la plus ancienne d'abord) ne change
/// pas la somme des n plus grandes valeurs : un tri partiel suffit.
std::optional<LegislationError> sam_ligne(const legislation::SamRgIn& in, std::size_t i,
                                          std::vector<std::int64_t>& montants, Cents& out) {
    const legislation::CarriereRg& c = in.carriere;
    const Date date_effet = in.date_effet[i];
    const Year annee_effet = std::chrono::year_month_day{date_effet}.year();
    const legislation::TableCoefficientsRg* table = in.baremes->table(date_effet);
    if (table == nullptr) {
        return LegislationError::MissingBareme;
    }
    // Comme l'adaptateur : coefficients vérifiés sur toutes les lignes antérieures
    // à l'année d'effet avant tout calcul (MissingBareme prime sur Overflow).
    for (std::size_t k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
        if (c.annee[k] < annee_effet && !legislation::coefficient(*table, c.annee[k])) {
            return LegislationError::MissingBareme;
        }
    }
    montants.clear();
    for (std::size_t k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
        // R. 351-29, I, C, 2° : année d'effet et suivantes exclues ; R. 351-29 : au moins un
        // trimestre cotisé, années postérieures au 31 décembre 1947.
        if (c.annee[k] >= annee_effet || (c.trimestres_cotises[k] + c.avpf(k)).value() < 1 || c.annee[k] < Year{1948}) {
            continue;
        }
        const auto coef = legislation::coefficient(*table, c.annee[k]);
        std::int64_t m = 0;
        if (__builtin_mul_overflow(c.salaire_porte_au_compte[k].value(), std::int64_t{coef->value()}, &m)) {
            return LegislationError::Overflow;
        }
        montants.push_back(m);
    }
    const std::int64_t nombre = std::min<std::int64_t>(in.nombre_annees_sam.count(),
                                                       static_cast<std::int64_t>(montants.size()));
    if (nombre <= 0) {
        out = Cents{0};
        return std::nullopt;
    }
    const auto milieu = montants.begin() + nombre;
    std::nth_element(montants.begin(), milieu - 1, montants.end(), std::greater<>{});
    std::int64_t somme = 0;
    for (auto it = montants.begin(); it != milieu; ++it) {
        if (__builtin_add_overflow(somme, *it, &somme)) {
            return LegislationError::Overflow;
        }
    }
    std::int64_t diviseur = 0;
    if (__builtin_mul_overflow(nombre, std::int64_t{1000}, &diviseur)) {
        return LegislationError::Overflow;
    }
    std::int64_t q = somme / diviseur;
    const std::int64_t r = somme % diviseur;  // même signe que somme
    if (2 * (r < 0 ? -r : r) >= diviseur) {
        q += somme < 0 ? -1 : 1;
    }
    out = Cents{q};
    return std::nullopt;
}

}  // namespace

BatchResult sam_rg_natif(const legislation::SamRgIn& in, const legislation::SamRgOut& out) {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.carriere.offsets.size() != n + 1 || out.sam.size() != n ||
        in.baremes == nullptr) {
        return std::unexpected(std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
    std::vector<LegislationFailure> failures;
    std::vector<std::int64_t> montants;
    montants.reserve(64);
    for (std::size_t i = 0; i < n; ++i) {
        Cents sam{0};
        if (const auto e = sam_ligne(in, i, montants, sam)) {
            failures.push_back(LegislationFailure{in.person[i], *e});
            continue;
        }
        out.sam[i] = sam;
    }
    if (!failures.empty()) {
        return std::unexpected(std::move(failures));
    }
    return {};
}

BatchResult decote_rg_natif(const legislation::DecoteRgIn& in, const legislation::DecoteRgOut& out) {
    const std::size_t n = in.person.size();
    if (in.date_effet.size() != n || in.date_annulation_decote.size() != n || in.duree_assurance.size() != n ||
        in.duree_requise.size() != n || out.trimestres_decote.size() != n || out.taux.size() != n) {
        return std::unexpected(std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
    }
    std::vector<LegislationFailure> failures;
    for (std::size_t i = 0; i < n; ++i) {
        Decote d{};
        if (const auto e = decote_ligne(in.date_effet[i], in.date_annulation_decote[i], in.duree_assurance[i],
                                        in.duree_requise[i], in.taux_plein,
                                        in.coefficient_minoration_par_trimestre, d)) {
            failures.push_back(LegislationFailure{in.person[i], *e});
            continue;
        }
        out.trimestres_decote[i] = d.trimestres;
        out.taux[i] = d.taux;
    }
    if (!failures.empty()) {
        return std::unexpected(std::move(failures));
    }
    return {};
}

}  // namespace microsim::bench
