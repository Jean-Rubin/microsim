#include "microsim/legislation/progressive.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/fonction_publique.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace microsim::legislation {

namespace {

template <class C, class Id>
ColumnView<const C, Id> vue(const std::vector<C>& v) {
    return ColumnView<const C, Id>{std::span<const C>{v}};
}

/// Lignes de droits de quelques personnes, arrêtées à la date d'effet : celles des années passées,
/// recopiées, puis celles de l'année de l'effet. Dans l'ordre des périodes.
struct DroitsArretes {
    // DroitsRg
    std::vector<PersonId> rg_person;
    std::vector<Year> rg_annee;
    std::vector<Cents> spc;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    // DroitsAgircArrco
    std::vector<PersonId> aa_person;
    std::vector<Year> aa_annee;
    std::vector<CentiPoints> tranche_1;
    std::vector<CentiPoints> tranche_2;
    // DroitsFp
    std::vector<PersonId> fp_person;
    std::vector<Year> fp_annee;
    std::vector<Cents> traitement;
    std::vector<Jours> sedentaires;
    std::vector<Jours> actifs;
    std::vector<Trimestres> trimestres;
    std::vector<Cents> traitement_temps_plein;
    std::vector<CentiJours> liquidables;

    void rg(PersonId p, Year y, Cents s, Trimestres c, Trimestres a) {
        rg_person.push_back(p);
        rg_annee.push_back(y);
        spc.push_back(s);
        cotises.push_back(c);
        assimiles.push_back(a);
    }
    void points(PersonId p, Year y, CentiPoints t1, CentiPoints t2) {
        aa_person.push_back(p);
        aa_annee.push_back(y);
        tranche_1.push_back(t1);
        tranche_2.push_back(t2);
    }
    void services(PersonId p, Year y, const ServicesFp& s) {
        fp_person.push_back(p);
        fp_annee.push_back(y);
        traitement.push_back(s.traitement);
        sedentaires.push_back(s.sedentaires);
        actifs.push_back(s.actifs);
        trimestres.push_back(s.trimestres);
        traitement_temps_plein.push_back(s.traitement_temps_plein);
        liquidables.push_back(s.liquidables);
    }
};

}  // namespace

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
    const std::size_t n = faits.birth.size();
    const EpisodeColumns& ep = faits.publics.ep;
    const DroitsFpColumns& fp = faits.publics.fp;
    const auto versant = [&](PersonId p) { return faits.publics.versant[p].value_or(VersantFp::Etat); };

    // 1. Droits de l'année, jusqu'à l'effet.
    LotAcquisitionRg rg;
    rg.commencer(ctx, t);
    LotAcquisitionAgircArrco points;
    points.commencer(ctx, t);
    LotAcquisitionFp services;
    services.commencer(ctx, t);
    for (const PeriodeProgressive& x : periodes) {
        const std::span<const EpisodeId> eps = faits.publics.episodes_de[x.person];
        const Fenetre avant{first_day_of(t), x.effet};
        const BilanAnnuel b = bilan(ep, eps, avant);
        if (b.actif()) {
            rg.ajouter(x.person, bilan(ep, eps, {avant.debut, arret_du_compte(x.effet)}), x.effet);
        }
        const ChomageIndemnise chomage = b.jours_en(EpisodeState::UnemploymentCompensated) > Jours{0}
                                             ? chomage_apres_emploi(ep, eps, Emploi::Prive, avant)
                                             : ChomageIndemnise{};
        if (acquiert_agirc_arrco(b, chomage)) {
            points.ajouter(x.person, b, chomage);
        }
        if (acquiert_fonction_publique(b)) {
            services.ajouter(x.person, versant(x.person), b);
        }
    }
    std::vector<EchecLiquidation> echecs;
    std::vector<unsigned char> en_echec(n, 0);
    const auto noter = [&](LegislationCall appel, const BatchResult& r) {
        if (!r) {
            for (const LegislationFailure& f : r.error()) {
                echecs.push_back({appel, f});
                if (f.person.is_valid() && f.person.value() < n) {
                    en_echec[f.person.value()] = 1;
                } else {
                    en_echec.assign(n, 1);
                }
            }
        }
    };
    noter(LegislationCall::Acquisition, rg.executer(ctx));
    noter(LegislationCall::AcquisitionAgircArrco, points.executer(ctx));
    noter(LegislationCall::AcquisitionFp, services.executer(ctx));

    // 2. Lignes de ces personnes, puis leurs index. Une personne en échec n'est pas liquidée.
    DroitsArretes d;
    std::vector<PeriodeProgressive> retenues;
    {
        std::size_t i_rg = 0;
        std::size_t i_points = 0;
        std::size_t i_services = 0;
        for (const PeriodeProgressive& x : periodes) {
            const PersonId p = x.person;
            for (const DroitsRgId r : faits.droits_de[p]) {
                if (faits.dr.annee[r] < t) {
                    d.rg(p, faits.dr.annee[r], faits.dr.salaire_porte_au_compte[r], faits.dr.trimestres_cotises[r],
                         faits.dr.trimestres_assimiles[r]);
                }
            }
            for (const DroitsAgircArrcoId r : faits.points_de[p]) {
                if (faits.aa.annee[r] < t) {
                    d.points(p, faits.aa.annee[r], faits.aa.tranche_1[r], faits.aa.tranche_2[r]);
                }
            }
            for (const DroitsFpId r : faits.publics.lignes_de[p]) {
                if (fp.annee[r] < t) {
                    d.services(p, fp.annee[r], fp[r]);
                }
            }
            if (i_rg < rg.size() && rg.person(i_rg) == p) {
                d.rg(p, t, rg.salaire_porte_au_compte(i_rg), rg.trimestres_cotises(i_rg), rg.trimestres_assimiles(i_rg));
                ++i_rg;
            }
            if (i_points < points.size() && points.person(i_points) == p) {
                d.points(p, t, points.points(i_points).tranche_1, points.points(i_points).tranche_2);
                ++i_points;
            }
            if (i_services < services.size() && services.person(i_services) == p) {
                d.services(p, t, services.services(i_services));
                ++i_services;
            }
            if (en_echec[p.value()] == 0) {
                retenues.push_back(x);
            }
        }
    }
    const auto droits_de = GroupIndex<PersonId, DroitsRgId>::from_keys(vue<PersonId, DroitsRgId>(d.rg_person), n);
    const auto points_de =
        GroupIndex<PersonId, DroitsAgircArrcoId>::from_keys(vue<PersonId, DroitsAgircArrcoId>(d.aa_person), n);
    const auto lignes_de = GroupIndex<PersonId, DroitsFpId>::from_keys(vue<PersonId, DroitsFpId>(d.fp_person), n);
    const FaitsDroitsPropres arretes{
        .birth = faits.birth,
        .debut_activite = faits.debut_activite,
        .dr = DroitsRgColumns{vue<Year, DroitsRgId>(d.rg_annee), vue<Cents, DroitsRgId>(d.spc),
                              vue<Trimestres, DroitsRgId>(d.cotises), vue<Trimestres, DroitsRgId>(d.assimiles)},
        .droits_de = droits_de,
        .aa = DroitsAgircArrcoColumns{vue<Year, DroitsAgircArrcoId>(d.aa_annee),
                                      vue<CentiPoints, DroitsAgircArrcoId>(d.tranche_1),
                                      vue<CentiPoints, DroitsAgircArrcoId>(d.tranche_2)},
        .points_de = points_de,
        .familles = faits.familles,
        .publics = ServicesPublics{
            .fp = {vue<Year, DroitsFpId>(d.fp_annee), vue<Cents, DroitsFpId>(d.traitement),
                   vue<Jours, DroitsFpId>(d.sedentaires), vue<Jours, DroitsFpId>(d.actifs),
                   vue<Trimestres, DroitsFpId>(d.trimestres), vue<Cents, DroitsFpId>(d.traitement_temps_plein),
                   vue<CentiJours, DroitsFpId>(d.liquidables)},
            .lignes_de = lignes_de,
            .ep = ep,
            .episodes_de = faits.publics.episodes_de,
            .versant = faits.publics.versant,
            .depart = faits.publics.depart}};

    // 3. Liquidation, à la même date dans tous les régimes.
    std::vector<PersonId> person;
    std::vector<Date> effet;
    for (const PeriodeProgressive& x : retenues) {
        person.push_back(x.person);
        effet.push_back(x.effet);
    }
    std::vector<DroitPensionFp> publique;
    noter(LegislationCall::LiquidationFp, droits_publics(ctx, arretes.publics, person, effet, publique));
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
        if (x.effet_public && !affilie_au_rg(arretes.dr, droits_de[x.person])) {
            x.effet_rg = std::nullopt;
        }
    }
    r.echecs.insert(r.echecs.begin(), echecs.begin(), echecs.end());
    return r;
}

}  // namespace microsim::legislation
