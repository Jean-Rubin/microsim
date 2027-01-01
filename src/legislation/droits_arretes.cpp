#include "microsim/legislation/droits_arretes.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/fonction_publique.hpp"

#include <algorithm>
#include <cstddef>

namespace microsim::legislation {

namespace {

template <class Id, class C>
ColumnView<const C, Id> vue(const std::vector<C>& v) {
    return ColumnView<const C, Id>{std::span<const C>{v}};
}

}  // namespace

void DroitsArretes::rg(PersonId p, Year y, Cents s, Trimestres c, Trimestres a, Trimestres avpf) {
    rg_person_.push_back(p);
    rg_annee_.push_back(y);
    spc_.push_back(s);
    cotises_.push_back(c);
    assimiles_.push_back(a);
    avpf_.push_back(avpf);
}

void DroitsArretes::points(PersonId p, Year y, CentiPoints t1, CentiPoints t2) {
    aa_person_.push_back(p);
    aa_annee_.push_back(y);
    tranche_1_.push_back(t1);
    tranche_2_.push_back(t2);
}

void DroitsArretes::services(PersonId p, Year y, const ServicesFp& s) {
    fp_person_.push_back(p);
    fp_annee_.push_back(y);
    traitement_.push_back(s.traitement);
    sedentaires_.push_back(s.sedentaires);
    actifs_.push_back(s.actifs);
    trimestres_.push_back(s.trimestres);
    traitement_temps_plein_.push_back(s.traitement_temps_plein);
    liquidables_.push_back(s.liquidables);
    rafp_.push_back(s.points_rafp);
}

DroitsArretes::DroitsArretes(const ContexteRg& ctx, const FaitsDroitsPropres& faits, Year t,
                             std::span<const PersonneDatee> demandes) {
    std::size_t n = 0;  // étendue des identifiants demandés
    if (!demandes.empty()) {
        const auto [premiere, derniere] = std::ranges::minmax(demandes, {}, &PersonneDatee::person);
        premiere_ = premiere.person;
        n = std::size_t{derniere.person.value()} - premiere_.value() + 1;
    }
    en_echec_.assign(n, 0);
    const EpisodeColumns& ep = faits.publics.ep;
    const DroitsFpColumns& fp = faits.publics.fp;

    // Droits de l'année, jusqu'à la date.
    LotAcquisitionRg lot_rg;
    lot_rg.commencer(ctx, t);
    LotAcquisitionAgircArrco lot_points;
    lot_points.commencer(ctx, t);
    LotAcquisitionFp lot_services;
    lot_services.commencer(ctx, t);
    for (const PersonneDatee& x : demandes) {
        const std::span<const EpisodeId> eps = faits.publics.episodes_de[x.person];
        // Comme à l'acquisition (module_rg.cpp) : rien de ce qui suit le départ ne donne de droit.
        const std::optional<Date>& depart = faits.publics.depart[x.person];
        const Fenetre avant = avant_le_depart({first_day_of(t), x.date}, depart);
        const BilanAnnuel b = bilan(ep, eps, avant);
        if (b.actif()) {
            const Fenetre compte = fenetre_acquisition(t, x.date, depart);
            lot_rg.ajouter(x.person, bilan(ep, eps, compte), x.date,
                           mois_avpf(ctx, faits.familles, x.person, ep, eps, compte),
                           trimestres_invalidite(faits.familles, x.person, ep, eps, compte));
        }
        const ChomageIndemnise chomage = b.jours_en(EpisodeState::UnemploymentCompensated) > Jours{0}
                                             ? chomage_apres_emploi(ep, eps, Emploi::Prive, avant)
                                             : ChomageIndemnise{};
        if (acquiert_agirc_arrco(b, chomage)) {
            lot_points.ajouter(x.person, b, chomage);
        }
        if (acquiert_fonction_publique(b)) {
            const VersantFp versant = faits.publics.versant[x.person].value_or(VersantFp::Etat);
            lot_services.ajouter(x.person, versant, part_des_primes(ctx, ep, x.person, versant), b);
        }
    }
    const auto noter = [&](LegislationCall appel, const BatchResult& r) {
        if (!r) {
            for (const LegislationFailure& f : r.error()) {
                echecs_.push_back({appel, f});
                if (f.person.is_valid() && std::size_t{f.person.value()} - premiere_.value() < n) {
                    en_echec_[f.person.value() - premiere_.value()] = 1;
                } else {
                    en_echec_.assign(n, 1);
                }
            }
        }
    };
    noter(LegislationCall::Acquisition, lot_rg.executer(ctx));
    noter(LegislationCall::AcquisitionAgircArrco, lot_points.executer(ctx));
    noter(LegislationCall::AcquisitionFp, lot_services.executer(ctx));

    // Lignes de ces personnes, dans l'ordre des périodes, puis leurs index.
    std::size_t i_rg = 0;
    std::size_t i_points = 0;
    std::size_t i_services = 0;
    std::size_t n_rg = demandes.size();
    std::size_t n_points = demandes.size();
    std::size_t n_services = demandes.size();
    for (const PersonneDatee& x : demandes) {
        n_rg += faits.droits_de[x.person].size();
        n_points += faits.points_de[x.person].size();
        n_services += faits.publics.lignes_de[x.person].size();
    }
    const auto reserver = [](std::size_t lignes, auto&... colonnes) { (colonnes.reserve(lignes), ...); };
    reserver(n_rg, rg_person_, rg_annee_, spc_, cotises_, assimiles_, avpf_);
    reserver(n_points, aa_person_, aa_annee_, tranche_1_, tranche_2_);
    reserver(n_services, fp_person_, fp_annee_, traitement_, sedentaires_, actifs_, trimestres_, traitement_temps_plein_,
             liquidables_, rafp_);
    for (const PersonneDatee& x : demandes) {
        const PersonId p = x.person;
        for (const DroitsRgId r : faits.droits_de[p]) {
            if (faits.dr.annee[r] < t) {
                rg(p, faits.dr.annee[r], faits.dr.salaire_porte_au_compte[r], faits.dr.trimestres_cotises[r],
                   faits.dr.trimestres_assimiles[r], faits.dr.trimestres_avpf[r]);
            }
        }
        for (const DroitsAgircArrcoId r : faits.points_de[p]) {
            if (faits.aa.annee[r] < t) {
                points(p, faits.aa.annee[r], faits.aa.tranche_1[r], faits.aa.tranche_2[r]);
            }
        }
        for (const DroitsFpId r : faits.publics.lignes_de[p]) {
            if (fp.annee[r] < t) {
                services(p, fp.annee[r], fp[r]);
            }
        }
        if (i_rg < lot_rg.size() && lot_rg.person(i_rg) == p) {
            rg(p, t, lot_rg.salaire_porte_au_compte(i_rg), lot_rg.trimestres_cotises(i_rg),
               lot_rg.trimestres_assimiles(i_rg), lot_rg.trimestres_avpf(i_rg));
            ++i_rg;
        }
        if (i_points < lot_points.size() && lot_points.person(i_points) == p) {
            points(p, t, lot_points.points(i_points).tranche_1, lot_points.points(i_points).tranche_2);
            ++i_points;
        }
        if (i_services < lot_services.size() && lot_services.person(i_services) == p) {
            services(p, t, lot_services.services(i_services));
            ++i_services;
        }
    }
    droits_de_.emplace(GroupIndex<PersonId, DroitsRgId>::from_keys(vue<DroitsRgId>(rg_person_), premiere_, n));
    points_de_.emplace(GroupIndex<PersonId, DroitsAgircArrcoId>::from_keys(vue<DroitsAgircArrcoId>(aa_person_), premiere_, n));
    lignes_de_.emplace(GroupIndex<PersonId, DroitsFpId>::from_keys(vue<DroitsFpId>(fp_person_), premiere_, n));
    arretes_.emplace(FaitsDroitsPropres{
        .birth = faits.birth,
        .debut_activite = faits.debut_activite,
        .dr = DroitsRgColumns{vue<DroitsRgId>(rg_annee_), vue<DroitsRgId>(spc_), vue<DroitsRgId>(cotises_),
                              vue<DroitsRgId>(assimiles_), vue<DroitsRgId>(avpf_)},
        .droits_de = *droits_de_,
        .aa = DroitsAgircArrcoColumns{vue<DroitsAgircArrcoId>(aa_annee_), vue<DroitsAgircArrcoId>(tranche_1_),
                                      vue<DroitsAgircArrcoId>(tranche_2_)},
        .points_de = *points_de_,
        .familles = faits.familles,
        .publics = ServicesPublics{.fp = {vue<DroitsFpId>(fp_annee_), vue<DroitsFpId>(traitement_),
                                          vue<DroitsFpId>(sedentaires_), vue<DroitsFpId>(actifs_),
                                          vue<DroitsFpId>(trimestres_), vue<DroitsFpId>(traitement_temps_plein_),
                                          vue<DroitsFpId>(liquidables_)},
                                   .lignes_de = *lignes_de_,
                                   .ep = ep,
                                   .episodes_de = faits.publics.episodes_de,
                                   .versant = faits.publics.versant,
                                   .depart = faits.publics.depart},
        .mariages = faits.mariages});
}

}  // namespace microsim::legislation
