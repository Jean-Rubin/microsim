#pragma once

// Carrières longues : choix des barèmes, commun aux deux backends, et double natif de
// `DepartAnticipe` (legislation/regime_general/rg_carriere_longue.catala_fr), que partagent les
// liquidations natives du régime général et de la fonction publique. En-tête privé de
// src/legislation/. Les articles et les cas types sont dans le fichier Catala.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"

#include "arithmetique_native.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation::detail {

inline constexpr std::array kDebutsActivite{DebutAvant::Ans16, DebutAvant::Ans17, DebutAvant::Ans18, DebutAvant::Ans20,
                                            DebutAvant::Ans21};

/// Première date d'effet de la réforme de 2023 : durée requise, âges abaissés, clause de
/// sauvegarde.
inline constexpr Date kReforme2023 = jour(2023, 9, 1);
inline constexpr Year kAnneeReforme2023{2023};

/// Clause de sauvegarde (décret n° 2023-436, art. 8) : générations et dates d'effet concernées.
[[nodiscard]] constexpr bool clause_de_sauvegarde(Date naissance, Date effet) noexcept {
    return effet >= kReforme2023 && naissance >= jour(1961, 9, 1) && naissance <= jour(1963, 12, 31);
}

/// Un début d'activité sans barème de carrière longue : MissingBareme.
[[nodiscard]] inline bool bareme_carriere_longue_absent(const BaremesRg& baremes, const CarriereLongueIn& in,
                                                        std::size_t i) noexcept {
    return in.debut_activite[i].has_value() && baremes.carriere_longue.empty();
}

/// Durée requise de la rédaction de 2014 (L. 161-17-3 CSS), si elle s'applique à cette date
/// d'effet et si le barème est attaché.
[[nodiscard]] inline std::optional<Trimestres> duree_requise_de_2014(const BaremesRg& baremes, Date naissance,
                                                                     Date effet) noexcept {
    return effet < kReforme2023 ? duree_requise_avant_2023(baremes.duree_avant_2023, naissance) : std::nullopt;
}

/// Voies ouvertes à une date d'effet : toutes au régime général ; dans la fonction publique, à partir
/// d'une date propre à chaque âge (L. 25 bis, I CPCMR).
struct ToutesLesVoies {
    [[nodiscard]] constexpr bool operator()(Date /*effet*/, std::chrono::months /*age*/) const noexcept { return true; }
};
struct VoiesPubliques {
    [[nodiscard]] constexpr bool operator()(Date effet, std::chrono::months age) const noexcept {
        return effet >= (age < std::chrono::years{58}   ? jour(2008, 1, 1)
                         : age < std::chrono::years{59} ? jour(2006, 7, 1)
                                                        : jour(2005, 1, 1));
    }
};

/// Double natif de `DureeCotisee` : cotisés dans la limite de quatre par an, quatre trimestres
/// réputés cotisés au plus (deux avant avril 2014, aucun avant novembre 2012), quatre de parent au
/// foyer (aucun avant septembre 2023), deux trimestres pour enfants au plus pour un effet dès le
/// 01/09/2026.
class DureeCotisee {
public:
    explicit constexpr DureeCotisee(std::int64_t trimestres_max_par_annee) noexcept
        : max_{trimestres_max_par_annee} {}

    constexpr void ajoute(std::int64_t cotises, std::int64_t avpf, std::int64_t assimiles) noexcept {
        cotises_ += std::min(max_, cotises);
        avpf_ += std::min(avpf, std::max<std::int64_t>(0, max_ - cotises));
        reputes_ += std::min(assimiles, std::max<std::int64_t>(0, max_ - cotises - avpf));
        valides_ += std::min(max_, cotises + avpf + assimiles);
    }

    [[nodiscard]] constexpr std::int64_t duree(std::int64_t trimestres_enfants, Date effet) const noexcept {
        const std::int64_t enfants =
            effet >= jour(2026, 9, 1) ? std::min(kEnfantsMaximum, trimestres_enfants) : std::int64_t{0};
        const std::int64_t chomage = effet >= jour(2014, 4, 1) ? kChomageMaximum : effet >= jour(2012, 11, 1) ? 2 : 0;
        const std::int64_t avpf = effet >= kReforme2023 ? std::min(kAvpfMaximum, avpf_) : std::int64_t{0};
        return cotises_ + std::min(chomage, reputes_) + avpf + enfants;
    }
    /// Durée validée : cotisée, de parent au foyer ou assimilée, avec tous les trimestres pour enfants.
    [[nodiscard]] constexpr std::int64_t validee(std::int64_t trimestres_enfants) const noexcept {
        return valides_ + trimestres_enfants;
    }

private:
    static constexpr std::int64_t kChomageMaximum = 4;
    static constexpr std::int64_t kAvpfMaximum = 4;
    static constexpr std::int64_t kEnfantsMaximum = 2;

    std::int64_t max_;
    std::int64_t cotises_ = 0;
    std::int64_t reputes_ = 0;
    std::int64_t avpf_ = 0;
    std::int64_t valides_ = 0;
};

/// Double natif de `DepartAnticipe` : date à laquelle la personne i atteint son âge abaissé, si
/// elle en remplit les conditions à la date d'effet. `duree_requise` : celle de L. 161-17-3 à la
/// date d'effet, réforme comprise. `trimestres_enfants` : tous régimes. `Voies` : celles du régime.
template <class Voies>
[[nodiscard]] std::optional<Date> depart_anticipe(const BaremesRg& baremes, const CarriereLongueIn& in,
                                                  const CarriereRg& c, std::size_t i, Date naissance,
                                                  Date effet, std::int64_t trimestres_enfants,
                                                  std::int64_t duree_requise,
                                                         std::int64_t trimestres_max_par_annee) noexcept {
    const std::optional<DebutAvant>& debut = in.debut_activite[i];
    if (!debut) {
        return std::nullopt;
    }
    DureeCotisee a_l_effet{trimestres_max_par_annee};
    DureeCotisee avant_reforme{trimestres_max_par_annee};
    for (std::size_t k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
        const std::int64_t cotises = std::int64_t{c.trimestres_cotises[k].value()} + c.trimestres_autres_regimes[k].value();
        const std::int64_t assimiles = c.trimestres_assimiles[k].value();
        const std::int64_t avpf = c.avpf(k).value();
        a_l_effet.ajoute(cotises, avpf, assimiles);
        if (c.annee[k] < kAnneeReforme2023) {
            avant_reforme.ajoute(cotises, avpf, assimiles);
        }
    }
    std::optional<Date> ouverture;
    // Toutes les voies que le début d'activité ouvre, et pas seulement la plus précoce : avant
    // 2023, celle des 16 ans demande huit trimestres de plus.
    const auto essaie = [&](Date redaction, const DureeCotisee& compte, std::int64_t requise) {
        const std::int64_t duree = compte.duree(trimestres_enfants, redaction);
        const std::int64_t validee = compte.validee(trimestres_enfants);
        pour_chaque_voie(baremes.carriere_longue, naissance, redaction, [&](DebutAvant d, const RegleCarriereLongue& regle) {
            const std::int64_t valides = regle.trimestres_valides_en_plus.value();
            if (Voies{}(redaction, regle.age) && d >= *debut && duree >= requise + regle.trimestres_en_plus.value() &&
                (valides == 0 || validee >= requise + valides)) {
                const Date date = ajoute_mois(naissance, regle.age.count());
                ouverture = ouverture ? std::min(*ouverture, date) : date;
            }
        });
    };
    essaie(effet, a_l_effet, duree_requise);
    if (clause_de_sauvegarde(naissance, effet)) {  // l'ancienne règle, à la veille de la réforme
        const auto ancienne = duree_requise_avant_2023(baremes.duree_avant_2023, naissance);
        if (ancienne) {
            if (const std::optional<TrimestresAnnee>& a = in.annee_2023_avant_reforme[i]) {
                avant_reforme.ajoute(a->cotises.value(), a->avpf.value(), a->assimiles.value());
            }
            const Date veille = kReforme2023 - std::chrono::days{1};
            essaie(veille, avant_reforme, ancienne->value());
        }
    }
    return ouverture;
}

}  // namespace microsim::legislation::detail
