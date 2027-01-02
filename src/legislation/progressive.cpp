#include "microsim/legislation/progressive.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/droits_arretes.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace microsim::legislation {

std::optional<PeriodeProgressive> periode_progressive(const EpisodeColumns& ep, PersonId p,
                                                      std::span<const EpisodeId> eps,
                                                      std::optional<Date> depart) noexcept {
    const std::optional<EpisodeId> e = emploi_progressif(ep, eps, depart);
    if (!e) {
        return std::nullopt;
    }
    return PeriodeProgressive{.person = p, .effet = ep.start[*e], .quotite = ep.quotite[*e], .fin_emploi = ep.end[*e]};
}

std::optional<Date> fin_de_la_fraction(const PeriodeProgressive& x, const std::optional<Date>& deces) noexcept {
    if (!x.fin_emploi) {
        return std::nullopt;
    }
    const Date fin = first_of_month_plus(*x.fin_emploi - std::chrono::days{1}, std::chrono::months{1});
    return vivant_le(deces, fin) ? std::optional{fin} : std::nullopt;
}

ResultatLiquidations liquider_progressives(const ContexteRg& ctx, const FaitsDroitsPropres& faits, Year t,
                                           std::span<const PeriodeProgressive> periodes) {
    if (periodes.empty()) {
        return {};
    }
    // 1 et 2. Droits de l'année jusqu'à l'effet, avec ceux des années passées.
    std::vector<PersonneDatee> effets;
    for (const PeriodeProgressive& x : periodes) {
        effets.push_back({x.person, x.effet});
    }
    const DroitsArretes droits{ctx, faits, t, effets};
    const FaitsDroitsPropres& arretes = droits.faits();
    std::vector<EchecLiquidation> echecs = droits.echecs();

    // 3. Liquidation, à la même date dans tous les régimes.
    std::vector<PersonId> person;
    std::vector<Date> effet;
    // Une personne en échec n'est pas liquidée.
    std::vector<PeriodeProgressive> retenues;
    for (const PeriodeProgressive& x : periodes) {
        if (!droits.en_echec(x.person)) {
            retenues.push_back(x);
            person.push_back(x.person);
            effet.push_back(x.effet);
        }
    }
    std::vector<DroitPensionFp> publique;
    std::vector<unsigned char> en_echec(faits.birth.size(), 0);
    if (const BatchResult r = droits_publics(ctx, arretes.publics, person, effet, publique); !r) {
        for (const LegislationFailure& f : r.error()) {
            echecs.push_back({LegislationCall::LiquidationFp, f});
            if (f.person.is_valid() && f.person.value() < en_echec.size()) {
                en_echec[f.person.value()] = 1;
            } else {
                en_echec.assign(en_echec.size(), 1);
            }
        }
    }
    std::vector<DepartEnRetraite> demandes;
    for (std::size_t i = 0; i < retenues.size(); ++i) {
        const PeriodeProgressive& x = retenues[i];
        if (en_echec[x.person.value()] != 0) {
            continue;
        }
        demandes.push_back({.person = x.person,
                            .effet_public = publique[i] == DroitPensionFp::Ouvert ? std::optional{x.effet} : std::nullopt,
                            .effet_rg = x.effet,
                            .progressive = x.quotite});
    }
    ResultatLiquidations r = liquider_droits_propres(ctx, arretes, demandes);
    for (PensionsLiquidees& x : r.pensions) {
        // Sans droit à une pension publique, les services sont rétablis au régime général.
        if (x.effet_public && !affilie_au_rg(arretes.dr, arretes.droits_de[x.person])) {
            x.effet_rg = std::nullopt;
        }
    }
    r.echecs.insert(r.echecs.begin(), echecs.begin(), echecs.end());
    return r;
}

}  // namespace microsim::legislation
