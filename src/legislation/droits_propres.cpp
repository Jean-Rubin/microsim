#include "microsim/legislation/droits_propres.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/pension_publique.hpp"

#include <algorithm>
#include <cstddef>

namespace microsim::legislation {

namespace {

[[nodiscard]] constexpr Trimestres manquants(Trimestres requise, Trimestres atteinte) noexcept {
    return std::max(requise - atteinte, Trimestres{0});
}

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

/// Pensions publiques demandées, à leur date d'effet. La durée tous régimes compte les
/// lignes DroitsRg de la personne, année du départ comprise.
void liquider_pensions_publiques(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                 const CarrieresLongues& longues, ResultatLiquidations& r, Suivi& suivi) {
    LotCarrieresRg carrieres{faits.familles, faits.dr};
    for (const PensionsLiquidees& x : r.pensions) {
        if (x.effet_public) {
            carrieres.ouvrir(x.person, *x.effet_public, faits.droits_de[x.person]);
            faits.publics.verser(x.person, *x.effet_public, carrieres);
        }
    }
    if (carrieres.size() == 0) {
        return;
    }
    suivi.echecs(LegislationCall::LiquidationFp, carrieres.executer(ctx));
    LotLiquidationFp liq;
    for (std::size_t i = 0; i < carrieres.size(); ++i) {
        const PensionsLiquidees& x = suivi.de(carrieres.person(i));
        if (!x.valide) {
            continue;
        }
        if (carrieres.sort_des_services(i) != SortDesServices::PensionPublique) {
            suivi.echec(LegislationCall::LiquidationFp, {x.person, LegislationError::DroitNonOuvert});
            continue;
        }
        liq.ajouter(carrieres, i, faits.birth[x.person], *x.effet_public,
                    faits.publics.cessation(x.person, *x.effet_public), longues[x.person]);
    }
    suivi.echecs(LegislationCall::LiquidationFp, liq.executer(ctx));
    for (std::size_t i = 0; i < liq.size(); ++i) {
        PensionsLiquidees& x = suivi.de(liq.person(i));
        if (!x.valide) {
            continue;
        }
        if (liq.statut(i) == StatutLiquidation::DroitNonOuvert) {
            suivi.echec(LegislationCall::LiquidationFp, {x.person, LegislationError::DroitNonOuvert});
            continue;
        }
        // Une personne qui a des services a un versant (VersantMismatch, sinon).
        const VersantFp versant = faits.publics.versant[x.person].value_or(VersantFp::TerritorialHospitalier);
        x.publique = PensionPubliqueLiquidee{regime_du_versant(versant), liq.montants(i),
                                             manquants(liq.duree_requise(i), liq.duree_assurance(i))};
    }
}

/// Montants à la date d'effet : ceux de l'année de cet effet.
void montants_a_l_effet(const ContexteRg& ctx, ResultatLiquidations& r, Suivi& suivi) {
    std::vector<std::size_t> rangs;
    std::vector<PensionDatee> pensions;
    for (std::size_t i = 0; i < r.pensions.size(); ++i) {
        const PensionsLiquidees& x = r.pensions[i];
        if (x.valide && x.agirc_arrco) {
            rangs.push_back(i);
            pensions.push_back({x.person, year_of(*x.effet_rg), x.agirc_arrco->pension});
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
        r.pensions.push_back(PensionsLiquidees{.person = d.person,
                                               .effet_public = d.effet_public,
                                               .effet_rg = d.effet_rg,
                                               .publique = std::nullopt,
                                               .agirc_arrco = std::nullopt});
    }
    Suivi suivi{r, faits.birth.size()};

    CarrieresLongues longues = faits.carrieres_longues();
    {
        std::vector<DemandeCarriereLongue> demandes;
        for (const DepartEnRetraite& d : departs) {
            // Au moins une des deux dates ; la plus tardive décide de la clause de sauvegarde.
            demandes.push_back({.person = d.person, .effet = std::max(d.effet_public, d.effet_rg).value_or(Date{})});
        }
        suivi.echecs(LegislationCall::Liquidation, longues.compter_2023(ctx, demandes));
    }

    // 1. Pension publique, le jour du départ.
    liquider_pensions_publiques(ctx, faits, longues, r, suivi);

    // 2. Régime général : carrière effective, puis liquidation.
    LotCarrieresRg carrieres{faits.familles, faits.dr};
    std::vector<std::size_t> demandes;  // rang du départ de chaque personne du lot de carrières
    for (std::size_t i = 0; i < departs.size(); ++i) {
        if (const std::optional<Date> effet = departs[i].effet_rg; effet && r.pensions[i].valide) {
            const PersonId p = departs[i].person;
            carrieres.ouvrir(p, *effet, faits.droits_de[p]);
            faits.publics.verser(p, *effet, carrieres);
            demandes.push_back(i);
        }
    }
    suivi.echecs(LegislationCall::Liquidation, carrieres.executer(ctx));
    LotLiquidationRg liq;
    std::vector<std::size_t> rangs;     // rang du départ de chaque ligne du lot
    std::vector<std::size_t> carriere;  // rang de sa carrière
    for (std::size_t j = 0; j < demandes.size(); ++j) {
        const PensionsLiquidees& x = r.pensions[demandes[j]];
        if (!x.valide) {
            continue;
        }
        liq.ouvrir(x.person, faits.birth[x.person], *x.effet_rg, carrieres.enfants(j), longues[x.person]);
        carrieres.verser(j, liq);
        liq.fermer();
        rangs.push_back(demandes[j]);
        carriere.push_back(j);
    }
    suivi.echecs(LegislationCall::Liquidation, liq.executer(ctx));

    // 3. Agirc-Arrco : même date d'effet, trimestres de décote du régime général.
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
        x.rg_manquants = manquants(liq.duree_requise(k), liq.duree_tous_regimes(k));
        const CentiPoints points = points_acquis(faits.aa, faits.points_de[x.person]);
        if (points > CentiPoints{0}) {
            aa.ajouter(x.person, faits.birth[x.person], *x.effet_rg, points, liq.trimestres_decote(k),
                       carrieres.enfants(carriere[k]).eus);
        }
    }
    suivi.echecs(LegislationCall::LiquidationAgircArrco, aa.executer(ctx));
    for (std::size_t k = 0; k < aa.size(); ++k) {
        suivi.de(aa.person(k)).agirc_arrco = PensionAgircArrcoLiquidee{aa.pension(k), {}};
    }
    montants_a_l_effet(ctx, r, suivi);

    // 4. Minimum contributif : toutes les autres pensions comptent dans son plafond.
    LotMinimumRg minimum;
    for (std::size_t k = 0; k < liq.size(); ++k) {
        const PensionsLiquidees& x = r.pensions[rangs[k]];
        if (!x.valide) {
            continue;
        }
        const DepartEnRetraite& d = departs[rangs[k]];
        const MontantsPensionRg publique =
            d.publique_servie.value_or(x.publique ? x.publique->montants : MontantsPensionRg{});
        minimum.ajouter(x.person,
                        FaitsMinimumRg{.effet = *x.effet_rg,
                                       .pension_base = x.rg.base,
                                       .pension_complementaire = x.agirc_arrco ? x.agirc_arrco->montants.total : Cents{0},
                                       .publique = publique,
                                       .rente_rafp = d.rente_rafp,
                                       .decote = liq.trimestres_decote(k),
                                       .duree_assurance = liq.duree_assurance(k),
                                       .duree_tous_regimes = liq.duree_tous_regimes(k),
                                       .duree_requise = liq.duree_requise(k),
                                       .cotises = carrieres.cotises_rg(carriere[k]),
                                       .cotises_tous_regimes = liq.trimestres_cotises_tous_regimes(k),
                                       .enfants_eus = carrieres.enfants(carriere[k]).eus});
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
