#pragma once

// Barèmes d'une ligne de LiquidationFp, choisis par l'adaptateur et non par la règle : en-tête
// privé de src/legislation/.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation::detail {

struct BaremesLiquidationFp {
    ParametresFp sedentaire;
    ParametresFp actif;
    int jours_de_la_derniere_annee;
    Coefficient revalorisation;  ///< du traitement, de la cessation à la date d'effet
    Cents minimum_garanti;       ///< annuel, quarante ans de services, à la date d'effet (L. 17)
};

/// Dernière année de services : celle de la veille de la cessation.
[[nodiscard]] inline Year derniere_annee_de_services(Date cessation) noexcept {
    return std::chrono::year_month_day{cessation - std::chrono::days{1}}.year();
}

/// Le traitement est revalorisé « pendant la période comprise entre la radiation des cadres et
/// la mise en paiement » (L. 25 CPCMR), chaque 1er janvier. Une pension due le premier jour du
/// mois qui suit la cessation (L. 90) porte donc sur le traitement tel quel, même le 1er
/// janvier. Sinon, les revalorisations sont celles des pensions publiques (L. 16) : la valeur du point avant
/// 2004, puis les prix. Depuis 2020, elles sont aussi celles des salaires portés au compte, et le coefficient
/// est lu dans la table de la date d'effet, à la dernière année de services. Celles d'avant sont
/// multipliées une à une, de la cessation comprise à la date d'effet comprise : en 2019, les salaires ont eu
/// 1,015 et les pensions 1,003. Au millième. Absent : barème manquant.
[[nodiscard]] inline std::optional<Coefficient> revalorisation_du_traitement(const BaremesRg& baremes, Date cessation,
                                                                             Date effet) noexcept {
    constexpr Year kSeriesCommunes{2019};  // les salaires de 2019 n'ont que les revalorisations d'après
    const std::chrono::year_month_day c{cessation};
    const Date mois_suivant = c.day() == std::chrono::day{1}
                                  ? cessation
                                  : Date{std::chrono::sys_days{(c.year() / c.month() + std::chrono::months{1}) / 1}};
    const Year annee = derniere_annee_de_services(cessation);
    const Year annee_effet = std::chrono::year_month_day{effet}.year();
    if (effet <= mois_suivant || annee == annee_effet) {
        return Coefficient{1000};
    }
    const TableCoefficientsRg* table = baremes.table(effet);
    const std::optional<Coefficient> commun = annee_effet <= kSeriesCommunes ? std::optional{Coefficient{1000}}
                                              : table == nullptr ? std::nullopt
                                                                 : coefficient(*table, std::max(annee, kSeriesCommunes));
    if (annee >= kSeriesCommunes || !commun) {
        return commun;
    }
    constexpr std::int64_t kUn = 10'000'000'000;
    std::int64_t produit = kUn;
    for (const RevalorisationDatee& r : baremes.revalorisation_pensions_publiques) {
        if (r.effet >= cessation && r.effet <= effet && std::chrono::year_month_day{r.effet}.year() <= kSeriesCommunes) {
            produit = (produit * r.coefficient.value() + 50'000) / 100'000;
        }
    }
    return Coefficient{static_cast<Coefficient::rep>((produit * commun->value() + kUn / 2) / kUn)};
}

/// Réforme du traitement de référence : coefficient des salaires de l'année `annee` au régime
/// général, à la date d'effet ; 1 pour l'année de cette date. `table` : celle de la date
/// d'effet, nulle si elle manque. Absent : barème manquant.
[[nodiscard]] inline std::optional<Coefficient> revalorisation_d_une_annee(const TableCoefficientsRg* table,
                                                                           Year annee, Year annee_effet) noexcept {
    if (annee == annee_effet) {
        return Coefficient{1000};
    }
    return table == nullptr ? std::nullopt : coefficient(*table, annee);
}

[[nodiscard]] inline std::int64_t jours_de_l_annee(Year annee) noexcept { return annee.is_leap() ? 366 : 365; }

[[nodiscard]] inline std::optional<BaremesLiquidationFp> baremes_liquidation_fp(const BaremesRg& baremes,
                                                                                const LiquidationFpIn& in,
                                                                                std::size_t i) noexcept {
    const auto sedentaire = parametres_fp(baremes.fonction_publique, CategorieFp::Sedentaire, in.date_naissance[i],
                                          in.date_effet[i]);
    const auto actif =
        parametres_fp(baremes.fonction_publique, CategorieFp::Active, in.date_naissance[i], in.date_effet[i]);
    const auto revalorisation = revalorisation_du_traitement(baremes, in.date_cessation[i], in.date_effet[i]);
    const auto minimum = montant_en_vigueur(baremes.minimum_garanti, in.date_effet[i]);
    if (!sedentaire || !actif || !revalorisation || !minimum) {
        return std::nullopt;
    }
    return BaremesLiquidationFp{*sedentaire, *actif,
                                derniere_annee_de_services(in.date_cessation[i]).is_leap() ? 366 : 365,
                                *revalorisation, *minimum};
}

}  // namespace microsim::legislation::detail
