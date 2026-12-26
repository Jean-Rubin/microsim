#include "microsim/legislation/nouvelle_pension.hpp"

#include "tranches.hpp"

#include "microsim/legislation/adaptation_rg.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace microsim::legislation {

std::optional<EmploiDeCumul> emploi_de_cumul(const EpisodeColumns& ep, std::span<const EpisodeId> eps, Date depart,
                                             Date ouverture) noexcept {
    std::optional<EmploiDeCumul> emploi;
    for (const EpisodeId e : eps) {
        if (ep.start[e] < depart || ep.state[e] != EpisodeState::EmploymentPrivate) {
            continue;
        }
        if (emploi && emploi->fin == ep.start[e]) {
            emploi->fin = ep.end[e];
            continue;
        }
        if (emploi && (!emploi->fin || *emploi->fin > ouverture)) {
            break;
        }
        emploi = EmploiDeCumul{ep.start[e], ep.end[e]};
    }
    if (!emploi || (emploi->fin && *emploi->fin <= ouverture)) {
        return std::nullopt;
    }
    emploi->debut = std::max(emploi->debut, ouverture);
    return emploi;
}

EffetsNouvellePension effets_nouvelle_pension(const EmploiDeCumul& e, const std::optional<Date>& deces) noexcept {
    if (!e.fin) {
        return {};
    }
    const auto effet = [&](Date premier) -> std::optional<Date> {
        const Date x = std::max(first_of_month_on_or_after(*e.fin), premier);
        return !deces || *deces > x ? std::optional{x} : std::nullopt;
    };
    return {.rg = effet(kPremiereNouvellePensionRg), .agirc_arrco = effet(kPremiereNouvellePensionAgircArrco)};
}

Jours trentiemes(Fenetre f) noexcept {
    // Jours écoulés depuis le 1er janvier : 30 par mois entier, et 30 au plus dans le mois en cours.
    const Date janvier = first_day_of(year_of(f.debut));
    const auto ecoules = [&](Date d) {
        const std::chrono::year_month_day a{janvier};
        const std::chrono::year_month_day b{d};
        const auto mois = ((b.year() / b.month()) - (a.year() / a.month())).count();
        return static_cast<std::int32_t>(30 * mois) +
               std::min(static_cast<std::int32_t>(static_cast<unsigned>(b.day())) - 1, 30);
    };
    return Jours{ecoules(f.fin) - ecoules(f.debut)};
}

void LotDroitsCumul::commencer(const ContexteRg& ctx, Year annee) {
    rg_.commencer(ctx, annee);
    aa_.commencer(ctx, annee);
    debut_.clear();
    jours_.clear();
}

void LotDroitsCumul::ajouter(PersonId p, const EmploiDeCumul& e, const std::optional<Date>& deces,
                             const EpisodeColumns& ep, std::span<const EpisodeId> eps) {
    const Fenetre annee = annee_civile(rg_.annee());
    Fenetre f{std::max(e.debut, annee.debut), annee.fin};
    for (const std::optional<Date>& terme : {e.fin, deces}) {
        f.fin = std::min(f.fin, terme.value_or(f.fin));
    }
    if (f.fin <= f.debut) {
        return;
    }
    const std::span<const EpisodeId> suite = episodes_depuis(ep, eps, f.debut);
    aa_.ajouter(p, bilan(ep, suite, f), ChomageIndemnise{});
    // Compte du régime général : arrêté au trimestre civil de la nouvelle pension, ou du décès.
    if (const std::optional<Date> cloture = cloture_du_compte(effets_nouvelle_pension(e, deces).rg, deces)) {
        f.fin = std::clamp(arret_du_compte(*cloture), f.debut, f.fin);
    }
    rg_.ajouter(p, bilan(ep, suite, f));
    debut_.push_back(f.debut);
    jours_.push_back(trentiemes(f));
}

BatchResult LotDroitsCumul::executer(const ContexteRg& ctx) {
    if (size() == 0) {
        return {};
    }
    if (BatchResult r = rg_.executer(ctx); !r) {
        return r;
    }
    return aa_.executer(ctx);
}

BatchResult liquider_nouvelles_pensions(const ContexteRg& ctx, const FaitsNouvellePension& faits,
                                        std::span<const DemandeNouvellePension> demandes,
                                        std::vector<NouvellePensionLiquidee>& out) {
    out.clear();
    const std::size_t n = demandes.size();
    if (n == 0) {
        return {};
    }
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<Date>> premiere;
    std::vector<Trimestres> trimestres_premiere;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises;
    std::vector<Jours> jours;
    for (const DemandeNouvellePension& d : demandes) {
        person.push_back(d.person);
        naissance.push_back(faits.birth[d.person]);
        effet.push_back(d.effet);
        deces.push_back(d.deces);
        premiere.push_back(d.effet_premiere);
        Trimestres deja{0};
        if (d.effet_premiere && year_of(*d.effet_premiere) == year_of(d.effet)) {
            for (const DroitsRgId r : faits.droits_de[d.person]) {
                if (faits.dr.annee[r] == year_of(d.effet)) {
                    deja += faits.dr.trimestres_cotises[r] + faits.dr.trimestres_assimiles[r];
                }
            }
        }
        trimestres_premiere.push_back(std::min(deja, Trimestres{4}));
        for (const DroitsCumulId r : faits.cumul_de[d.person]) {
            annee.push_back(faits.cumul.annee[r]);
            salaire.push_back(faits.cumul.salaire_porte_au_compte[r]);
            cotises.push_back(faits.cumul.trimestres[r]);
            jours.push_back(faits.cumul.jours[r]);
        }
        offsets.push_back(static_cast<std::uint32_t>(annee.size()));
    }
    std::vector<Trimestres> trimestres(n);
    std::vector<Cents> moyen(n);
    std::vector<Cents> pension(n);
    // Quelques lignes par an : une seule tranche.
    if (BatchResult r = ctx.backend.nouvelle_pension_rg(
            {.person = person,
             .date_naissance = naissance,
             .date_effet = effet,
             .date_deces = deces,
             .carriere = {offsets, annee, salaire, cotises, jours},
             .effet_premiere_pension = premiere,
             .trimestres_premiere_pension = trimestres_premiere},
            {trimestres, moyen, pension});
        !r) {
        return r;
    }
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back({trimestres[i], pension[i]});
    }
    return {};
}

CentiPoints points_de_cumul(const DroitsCumulColumns& cols, std::span<const DroitsCumulId> rows) noexcept {
    CentiPoints total{0};
    for (const DroitsCumulId r : rows) {
        total += cols.points[r];
    }
    return total;
}

}  // namespace microsim::legislation
