#include "microsim/legislation/droits_propres.hpp"

#include "microsim/legislation/coefficient_temporaire.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/pension_publique.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace microsim::legislation {

namespace {

[[nodiscard]] constexpr Trimestres manquants(Trimestres requise, Trimestres atteinte) noexcept {
    return std::max(requise - atteinte, Trimestres{0});
}

/// Une retraite progressive a une seule date d'effet, commune aux régimes de base, et aucune autre
/// pension personnelle n'est servie.
[[nodiscard]] bool demande_coherente(const DepartEnRetraite& d) noexcept {
    return !d.progressive || (d.effet_rg && (!d.effet_public || d.effet_public == d.effet_rg) && !d.publique_servie &&
                              d.rente_rafp == Cents{0} && !d.plancher_rg);
}

/// Pensions encore valides, retrouvées par personne.
class Suivi {
public:
    /// Coût : l'étendue des identifiants des personnes de `r`, non la population.
    explicit Suivi(ResultatLiquidations& r) : r_{r} {
        if (r.pensions.empty()) {
            return;
        }
        const auto [premiere, derniere] = std::ranges::minmax(r.pensions, {}, &PensionsLiquidees::person);
        premiere_ = premiere.person.value();
        rang_.assign(std::size_t{derniere.person.value()} - premiere_ + 1, kAbsent);
        for (std::size_t i = 0; i < r.pensions.size(); ++i) {
            rang_[place(r.pensions[i].person)] = static_cast<std::uint32_t>(i);
        }
    }

    /// Rang du départ de la personne.
    [[nodiscard]] std::size_t rang(PersonId p) const { return rang_[place(p)]; }
    [[nodiscard]] PensionsLiquidees& de(PersonId p) { return r_.pensions[rang(p)]; }

    void echec(LegislationCall appel, LegislationFailure f) {
        r_.echecs.push_back({appel, f});
        if (f.person.is_valid() && place(f.person) < rang_.size() && rang_[place(f.person)] != kAbsent) {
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
    /// Hors de rang_ pour une personne qui précède la première.
    [[nodiscard]] std::size_t place(PersonId p) const noexcept { return std::size_t{p.value()} - premiere_; }
    ResultatLiquidations& r_;
    std::size_t premiere_ = 0;
    std::vector<std::uint32_t> rang_;  // à partir de premiere_
};

/// Pensions publiques demandées, à leur date d'effet. La durée tous régimes compte les
/// lignes DroitsRg de la personne, année du départ comprise.
void liquider_pensions_publiques(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                 const CarrieresLongues& longues, std::span<const DepartEnRetraite> departs,
                                 ResultatLiquidations& r, Suivi& suivi) {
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
                    faits.publics.cessation(x.person, *x.effet_public), longues[x.person], std::nullopt,
                    departs[suivi.rang(x.person)].progressive);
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

/// Montants à la date d'effet : ceux de l'année de cet effet. Avant 2019, la liquidation les a déjà donnés.
void montants_a_l_effet(const ContexteRg& ctx, ResultatLiquidations& r, Suivi& suivi) {
    std::vector<std::size_t> rangs;
    std::vector<PensionDatee> pensions;
    for (std::size_t i = 0; i < r.pensions.size(); ++i) {
        const PensionsLiquidees& x = r.pensions[i];
        if (x.valide && x.agirc_arrco && year_of(*x.effet_rg) >= kPremiereAnneeUnifiee) {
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

/// Parts versées des liquidations provisoires, sur les montants entiers de chaque régime.
void fractions_servies(const ContexteRg& ctx, std::span<const DepartEnRetraite> departs, ResultatLiquidations& r,
                       Suivi& suivi) {
    LotFractionProgressive lot;
    std::vector<Cents*> parts;
    for (std::size_t i = 0; i < departs.size(); ++i) {
        PensionsLiquidees& x = r.pensions[i];
        const std::optional<Quotite>& quotite = departs[i].progressive;
        if (!quotite || !x.valide) {
            continue;
        }
        FractionsServies& s = x.servies.emplace();
        const auto verser = [&](Cents entier, Cents& part) {
            lot.ajouter(x.person, entier, *quotite);
            parts.push_back(&part);
        };
        if (x.publique) {
            verser(x.publique->montants.total, s.publique);
        }
        verser(x.rg.total, s.rg);
        if (x.agirc_arrco) {
            verser(x.agirc_arrco->montants.total, s.agirc_arrco);
        }
    }
    suivi.echecs(LegislationCall::Progressive, lot.executer(ctx));
    for (std::size_t k = 0; k < parts.size(); ++k) {
        *parts[k] = lot.servi(k);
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
                                               .agirc_arrco = std::nullopt,
                                               .servies = std::nullopt});
    }
    Suivi suivi{r};
    for (const DepartEnRetraite& d : departs) {
        if (!demande_coherente(d)) {
            suivi.echec(LegislationCall::Progressive, {d.person, LegislationError::InvalidInput});
        }
    }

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
    liquider_pensions_publiques(ctx, faits, longues, departs, r, suivi);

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
        const DepartEnRetraite& d = departs[demandes[j]];
        // Une même fraction dans tous les régimes : la pension publique ne peut pas être oubliée.
        if (d.progressive && !d.effet_public && carrieres.sort_des_services(j) == SortDesServices::PensionPublique) {
            suivi.echec(LegislationCall::Progressive, {x.person, LegislationError::InvalidInput});
            continue;
        }
        liq.ouvrir(x.person, faits.birth[x.person], *x.effet_rg, carrieres.enfants(j), longues[x.person], std::nullopt,
                   {.quotite = d.progressive, .plancher = d.plancher_rg});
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
        x.rg_decote = liq.trimestres_decote(k);
        x.rg_manquants = manquants(liq.duree_requise(k), liq.duree_tous_regimes(k));
        const bool provisoire = departs[rangs[k]].progressive.has_value();
        if (provisoire) {
            x.rg_sans_majoration = liq.pension_sans_majoration(k);
        }
        const PointsAcquis points = points_acquis(faits.aa, faits.points_de[x.person]);
        if (points.total() > CentiPoints{0}) {
            aa.ajouter(x.person, faits.birth[x.person], *x.effet_rg, points, liq.trimestres_decote(k),
                       carrieres.enfants(carriere[k]).eus,
                       provisoire ? NatureLiquidation::Provisoire : NatureLiquidation::Definitive);
        }
    }
    suivi.echecs(LegislationCall::LiquidationAgircArrco, aa.executer(ctx));
    for (std::size_t k = 0; k < aa.size(); ++k) {
        suivi.de(aa.person(k)).agirc_arrco = PensionAgircArrcoLiquidee{
            aa.pension(k), aa.montants_avant_2019(k).value_or(MontantsAgircArrco{})};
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
                                       .surcote = x.rg.surcote,
                                       .pension_complementaire = x.agirc_arrco ? x.agirc_arrco->montants.total : Cents{0},
                                       .publique = publique,
                                       .rente_rafp = d.rente_rafp,
                                       .decote = liq.trimestres_decote(k),
                                       .duree_assurance = liq.duree_assurance(k),
                                       .duree_tous_regimes = liq.duree_tous_regimes(k),
                                       .duree_proratisation = liq.duree_proratisation(k),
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

    // 5. Retraite progressive : part versée de chaque pension entière.
    fractions_servies(ctx, departs, r, suivi);

    // 6. Agirc-Arrco : coefficients de solidarité et majorants.
    appliquer_coefficients_temporaires(ctx, faits, r);
    return r;
}

std::vector<Cents> majorations_exceptionnelles(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                               std::span<const PensionsDe2023> pensions,
                                               std::vector<EchecLiquidation>& echecs) {
    std::vector<Cents> out(pensions.size(), Cents{0});
    std::vector<std::uint32_t> rang(faits.birth.size(), 0);  // dans `pensions`
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        rang[pensions[i].person.value()] = static_cast<std::uint32_t>(i);
    }
    const auto noter = [&](LegislationCall appel, const BatchResult& r) {
        for (const LegislationFailure& f : r ? std::vector<LegislationFailure>{} : r.error()) {
            echecs.push_back({appel, f});
        }
        return r.has_value();
    };
    struct Durees {
        Trimestres decote, assurance, proratisation, cotises, cotises_tous_regimes;
    };
    const auto calculer = [&](std::span<const std::size_t> lignes, std::span<const Durees> durees) {
        LotMinimumRg lot;
        for (std::size_t k = 0; k < lignes.size(); ++k) {
            const PensionsDe2023& x = pensions[lignes[k]];
            const Durees& d = durees[k];
            lot.ajouter(x.person, FaitsMinimumRg{.effet = x.effet_rg,
                                                 .pension_base = x.rg.base,
                                                 .surcote = x.rg.surcote,
                                                 .pension_complementaire = x.agirc_arrco,
                                                 .publique = x.publique,
                                                 .rente_rafp = x.rente_rafp,
                                                 .decote = d.decote,
                                                 .duree_assurance = d.assurance,
                                                 .duree_tous_regimes = d.assurance,
                                                 .duree_proratisation = d.proratisation,
                                                 .cotises = d.cotises,
                                                 .cotises_tous_regimes = d.cotises_tous_regimes,
                                                 .enfants_eus = NombreEnfants{0}});
        }
        std::vector<Cents> servies;
        std::vector<Cents> complements;
        for (const std::size_t i : lignes) {
            servies.push_back(pensions[i].rg.total);
            complements.push_back(pensions[i].rg.minimum);
        }
        std::vector<Cents> r(lignes.size(), Cents{0});
        return noter(LegislationCall::MinimumRg, lot.majorer(ctx, servies, complements, r)) ? r : std::vector<Cents>{};
    };

    // 1. Avec la durée la plus favorable : la majoration croît avec toutes les durées, et la plupart des
    // pensions sont déjà au-dessus d'un des plafonds. Inutile de relire leur carrière.
    std::vector<std::size_t> possibles;
    for (std::size_t i = 0; i < pensions.size(); ++i) {
        if (pensions[i].rg.base == pensions[i].rg.base_taux_plein) {
            possibles.push_back(i);
        }
    }
    constexpr Trimestres kLongue{200};
    const std::vector<Durees> favorables(possibles.size(), Durees{Trimestres{0}, kLongue, kLongue, kLongue, kLongue});
    const std::vector<Cents> bornes = calculer(possibles, favorables);
    LotCarrieresRg carrieres{faits.familles, faits.dr};
    CarrieresLongues longues = faits.carrieres_longues();
    std::vector<DemandeCarriereLongue> demandes;
    for (std::size_t k = 0; k < bornes.size(); ++k) {
        if (bornes[k] > Cents{0}) {
            const PensionsDe2023& x = pensions[possibles[k]];
            carrieres.ouvrir(x.person, x.effet_rg, faits.droits_de[x.person]);
            faits.publics.verser(x.person, x.effet_rg, carrieres);
            demandes.push_back({.person = x.person, .effet = x.effet_rg});
        }
    }
    if (demandes.empty() || !noter(LegislationCall::Liquidation, longues.compter_2023(ctx, demandes)) ||
        !noter(LegislationCall::Liquidation, carrieres.executer(ctx))) {
        return out;
    }

    // 2. Durées de la liquidation.
    LotLiquidationRg liq;
    for (std::size_t j = 0; j < carrieres.size(); ++j) {
        const PersonId p = carrieres.person(j);
        liq.ouvrir(p, faits.birth[p], pensions[rang[p.value()]].effet_rg, carrieres.enfants(j), longues[p], std::nullopt, {});
        carrieres.verser(j, liq);
        liq.fermer();
    }
    if (!noter(LegislationCall::Liquidation, liq.executer(ctx))) {
        return out;
    }
    std::vector<std::size_t> lignes;
    std::vector<Durees> durees;
    for (std::size_t j = 0; j < liq.size(); ++j) {
        lignes.push_back(rang[liq.person(j).value()]);
        durees.push_back({liq.trimestres_decote(j), liq.duree_assurance(j), liq.duree_proratisation(j),
                          carrieres.cotises_rg(j), liq.trimestres_cotises_tous_regimes(j)});
    }
    const std::vector<Cents> montants = calculer(lignes, durees);
    for (std::size_t j = 0; j < montants.size(); ++j) {
        out[lignes[j]] = montants[j];
    }
    return out;
}

}  // namespace microsim::legislation
