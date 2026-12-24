#include "microsim/legislation/droits_propres.hpp"

#include "microsim/calendar.hpp"

#include <cstddef>

namespace microsim::legislation {

namespace {

/// Pensions encore valides, retrouvées par personne.
class Suivi {
public:
    Suivi(ResultatLiquidations& r, std::size_t n) : r_{r}, rang_(n, kAbsent) {
        for (std::size_t i = 0; i < r.pensions.size(); ++i) {
            rang_[r.pensions[i].person.value()] = static_cast<std::uint32_t>(i);
        }
    }

    [[nodiscard]] PensionsLiquidees& de(PersonId p) { return r_.pensions[rang_[p.value()]]; }

    void echec(LegislationCall appel, LegislationFailure f) {
        r_.echecs.push_back({appel, f});
        if (f.person.is_valid() && f.person.value() < rang_.size() && rang_[f.person.value()] != kAbsent) {
            de(f.person).valide = false;
        } else {
            for (PensionsLiquidees& x : r_.pensions) {
                x.valide = false;
            }
        }
    }
    void echecs(LegislationCall appel, const BatchResult& b) {
        if (!b) {
            for (const LegislationFailure& f : b.error()) {
                echec(appel, f);
            }
        }
    }

private:
    static constexpr std::uint32_t kAbsent = 0xFFFF'FFFF;
    ResultatLiquidations& r_;
    std::vector<std::uint32_t> rang_;
};

/// Montants à la date d'effet : ceux de l'année de cet effet.
void montants_a_l_effet(const ContexteRg& ctx, ResultatLiquidations& r, Suivi& suivi) {
    std::vector<std::size_t> rangs;
    std::vector<PensionDatee> pensions;
    for (std::size_t i = 0; i < r.pensions.size(); ++i) {
        const PensionsLiquidees& x = r.pensions[i];
        if (x.valide && x.agirc_arrco) {
            rangs.push_back(i);
            pensions.push_back({x.person, year_of(x.effet_rg), x.agirc_arrco->pension});
        }
    }
    std::vector<MontantsAgircArrco> montants;
    suivi.echecs(LegislationCall::ServiceAgircArrco, montants_agirc_arrco(ctx, pensions, montants));
    for (std::size_t k = 0; k < rangs.size(); ++k) {
        r.pensions[rangs[k]].agirc_arrco->montants = montants[k];
    }
}

}  // namespace

ResultatLiquidations liquider_droits_propres(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                             std::span<const DepartEnRetraite> departs) {
    ResultatLiquidations r;
    if (departs.empty()) {
        return r;
    }
    r.pensions.reserve(departs.size());
    for (const DepartEnRetraite& d : departs) {
        r.pensions.push_back(PensionsLiquidees{.person = d.person, .effet_rg = d.effet_rg, .agirc_arrco = std::nullopt});
    }
    Suivi suivi{r, faits.birth.size()};

    // 1. Régime général : trimestres des enfants, puis liquidation.
    LotEnfantsRg enfants;
    for (const DepartEnRetraite& d : departs) {
        enfants.ajouter(faits.familles, d.person, d.effet_rg);
    }
    suivi.echecs(LegislationCall::Liquidation, enfants.executer(ctx));
    LotLiquidationRg liq;
    std::vector<std::size_t> rangs;  // rang du départ de chaque ligne du lot
    for (std::size_t i = 0; i < departs.size(); ++i) {
        if (!r.pensions[i].valide) {
            continue;
        }
        const PersonId p = departs[i].person;
        liq.ouvrir(p, faits.birth[p], departs[i].effet_rg, enfants.total(i));
        liq.carriere(faits.dr, faits.droits_de[p]);
        liq.fermer();
        rangs.push_back(i);
    }
    suivi.echecs(LegislationCall::Liquidation, liq.executer(ctx));

    // 2. Agirc-Arrco : même date d'effet, trimestres de décote du régime général.
    LotLiquidationAgircArrco aa;
    for (std::size_t k = 0; k < liq.size(); ++k) {
        PensionsLiquidees& x = r.pensions[rangs[k]];
        if (!x.valide) {
            continue;
        }
        if (liq.statut(k) == StatutLiquidation::DroitNonOuvert) {
            suivi.echec(LegislationCall::Liquidation, {x.person, LegislationError::DroitNonOuvert});
            continue;
        }
        x.rg = liq.montants(k);
        const CentiPoints points = points_acquis(faits.aa, faits.points_de[x.person]);
        if (points > CentiPoints{0}) {
            aa.ajouter(x.person, faits.birth[x.person], x.effet_rg, points, liq.trimestres_decote(k),
                       enfants.total(rangs[k]).eus);
        }
    }
    suivi.echecs(LegislationCall::LiquidationAgircArrco, aa.executer(ctx));
    for (std::size_t k = 0; k < aa.size(); ++k) {
        suivi.de(aa.person(k)).agirc_arrco = PensionAgircArrcoLiquidee{aa.pension(k), {}};
    }
    montants_a_l_effet(ctx, r, suivi);

    // 3. Minimum contributif : la pension Agirc-Arrco compte dans son plafond.
    LotMinimumRg minimum;
    for (std::size_t k = 0; k < liq.size(); ++k) {
        const PensionsLiquidees& x = r.pensions[rangs[k]];
        if (!x.valide) {
            continue;
        }
        Trimestres cotises{0};
        for (const DroitsRgId d : faits.droits_de[x.person]) {
            cotises += faits.dr.trimestres_cotises[d];
        }
        minimum.ajouter(x.person,
                        FaitsMinimumRg{.effet = x.effet_rg,
                                       .pension_base = x.rg.base,
                                       .pension_complementaire = x.agirc_arrco ? x.agirc_arrco->montants.total : Cents{0},
                                       .decote = liq.trimestres_decote(k),
                                       .duree_assurance = liq.duree_assurance(k),
                                       .duree_requise = liq.duree_requise(k),
                                       .cotises = cotises,
                                       .enfants_eus = enfants.total(rangs[k]).eus});
    }
    suivi.echecs(LegislationCall::MinimumRg, minimum.executer(ctx));
    for (std::size_t k = 0; k < minimum.size(); ++k) {
        MontantsPensionRg& m = suivi.de(minimum.person(k)).rg;
        m.minimum = minimum.complement(k);
        m.total += minimum.complement_servi(k);
    }
    return r;
}

}  // namespace microsim::legislation
