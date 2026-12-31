#include "microsim/legislation/carriere_effective.hpp"

#include "tranches.hpp"

#include "microsim/calendar.hpp"

#include <algorithm>
#include <cassert>
#include <utility>

namespace microsim::legislation {

namespace {

/// Échecs de tous les appels d'un lot, au plus un par personne : le premier.
class Echecs {
public:
    void noter(const BatchResult& r) {
        if (r) {
            return;
        }
        // Les échecs d'une même personne se suivent dans un appel.
        for (const LegislationFailure& f : r.error()) {
            if (!de(f.person) && (echecs_.empty() || echecs_.back().person != f.person)) {
                echecs_.push_back(f);
            }
        }
        personnes_.clear();
        for (const LegislationFailure& f : echecs_) {
            personnes_.push_back(f.person);
        }
        std::ranges::sort(personnes_);
    }
    [[nodiscard]] bool de(PersonId p) const noexcept { return std::ranges::binary_search(personnes_, p); }
    [[nodiscard]] BatchResult rendre() && {
        if (echecs_.empty()) {
            return {};
        }
        return std::unexpected(std::move(echecs_));
    }

private:
    std::vector<LegislationFailure> echecs_;
    std::vector<PersonId> personnes_;  ///< triées
};

/// Années de services d'une personne sans droit à pension publique.
struct Retablissements {
    std::vector<std::size_t> ligne;  ///< rang de l'année dans le lot de carrières
    std::vector<PersonId> person;
    std::vector<Year> annee;
    std::vector<Cents> spc;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> avpf;
    std::vector<Cents> traitement;
    std::vector<Trimestres> services;
};

/// Enfants des personnes qui ont droit à une pension publique.
struct Attributions {
    std::vector<std::size_t> parent;  ///< rang de la personne dans le lot de carrières
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<Date> naissance;
    std::vector<QualiteParent> qualite;
    std::vector<Date> recrutement;
    std::vector<Trimestres> trimestres_rg;
};

bool emploi_public(EpisodeState s) noexcept {
    return s == EpisodeState::EmploymentFpSedentaire || s == EpisodeState::EmploymentFpActive;
}

BatchResult droit_selon_les_jours(const ContexteRg& ctx, std::span<const PersonId> person,
                                  std::span<const Jours> jours, std::span<const Date> radiation,
                                  std::span<DroitPensionFp> droit) {
    return par_tranches(person.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const auto t = [&](auto c) { return c.subspan(debut, fin - debut); };
        return ctx.backend.droit_pension_fp({t(person), t(jours), t(radiation)}, {t(droit)});
    });
}

}  // namespace

std::optional<Date> date_de_recrutement(const EpisodeColumns& cols, std::span<const EpisodeId> eps) noexcept {
    for (const EpisodeId e : eps) {
        if (emploi_public(cols.state[e])) {
            return cols.start[e];
        }
    }
    return std::nullopt;
}

bool affilie_au_rg(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows) noexcept {
    return std::ranges::any_of(rows, [&](DroitsRgId r) {
        return cols.salaire_porte_au_compte[r] > Cents{0} ||
               cols.valides(r) > Trimestres{0};
    });
}

Date ServicesPublics::effet_public(PersonId p, Date effet) const noexcept {
    return std::min(depart[p].value_or(effet), effet);
}

Date ServicesPublics::cessation(PersonId p, Date effet) const noexcept {
    Date fin = effet;
    for (const EpisodeId e : episodes_de[p]) {
        if (emploi_public(ep.state[e]) && ep.start[e] < effet) {
            fin = std::min(ep.end[e].value_or(effet), effet);
        }
    }
    return fin;
}

Jours ServicesPublics::jours_avant(PersonId p, Date fin) const noexcept {
    const Year annee = year_of(fin);
    Jours total = jours_publics(bilan(ep, episodes_de[p], avant_le_depart({first_day_of(annee), fin}, depart[p])));
    for (const DroitsFpId r : lignes_de[p]) {
        if (fp.annee[r] < annee) {
            total += fp.sedentaires[r] + fp.actifs[r];
        }
    }
    return total;
}

void ServicesPublics::verser(PersonId p, Date effet, LotCarrieresRg& lot) const {
    const std::span<const DroitsFpId> rows = lignes_de[p];
    if (rows.empty()) {
        return;
    }
    const std::optional<Date> recrutement = date_de_recrutement(ep, episodes_de[p]);
    assert(recrutement);  // validate_droits : pas de ligne DroitsFp sans emploi public
    lot.services({recrutement.value_or(effet), effet_public(p, effet), radiation(p, effet)}, fp, rows);
}

BatchResult droits_publics(const ContexteRg& ctx, const ServicesPublics& services, std::span<const PersonId> person,
                           std::span<const Date> dates, std::vector<DroitPensionFp>& droit) {
    droit.assign(person.size(), DroitPensionFp::NonOuvert);
    std::vector<std::size_t> rang;
    std::vector<PersonId> agents;
    std::vector<Jours> jours;
    std::vector<Date> radiation;
    for (std::size_t i = 0; i < person.size(); ++i) {
        if (const Jours j = services.jours_avant(person[i], dates[i]); j > Jours{0}) {
            rang.push_back(i);
            agents.push_back(person[i]);
            jours.push_back(j);
            radiation.push_back(services.radiation(person[i], dates[i]));
        }
    }
    std::vector<DroitPensionFp> d(agents.size(), DroitPensionFp::NonOuvert);
    BatchResult r = droit_selon_les_jours(ctx, agents, jours, radiation, d);
    for (std::size_t k = 0; k < rang.size(); ++k) {
        droit[rang[k]] = d[k];
    }
    return r;
}

void LotCarrieresRg::clear() noexcept {
    enfants_.clear();
    person_.clear();
    droits_.clear();
    premiere_rg_.clear();
    premiere_fp_.clear();
    recrutement_.clear();
    effet_public_.clear();
    radiation_.clear();
    annee_rg_.clear();
    spc_rg_.clear();
    cotises_rg_.clear();
    assimiles_rg_.clear();
    avpf_rg_.clear();
    annee_fp_.clear();
    traitement_.clear();
    traitement_temps_plein_.clear();
    liquidables_.clear();
    jours_.clear();
    actifs_.clear();
    trimestres_fp_.clear();
}

void LotCarrieresRg::ouvrir(PersonId p, Date effet, std::span<const DroitsRgId> droits) {
    enfants_.ajouter(*familles_, p, effet);
    person_.push_back(p);
    droits_.push_back(droits);
    premiere_rg_.push_back(annee_rg_.size());
    premiere_fp_.push_back(annee_fp_.size());
    recrutement_.push_back(effet);
    effet_public_.push_back(effet);
    radiation_.push_back(effet);
}

void LotCarrieresRg::ligne_rg(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles, Trimestres avpf) {
    annee_rg_.push_back(annee);
    spc_rg_.push_back(spc);
    cotises_rg_.push_back(cotises);
    assimiles_rg_.push_back(assimiles);
    avpf_rg_.push_back(avpf);
}

void LotCarrieresRg::services(const DatesPubliques& dates, const DroitsFpColumns& cols,
                              std::span<const DroitsFpId> rows) {
    if (rows.empty()) {
        return;
    }
    recrutement_.back() = dates.recrutement;
    effet_public_.back() = dates.effet;
    radiation_.back() = dates.radiation;
    std::size_t k = annee_fp_.size();
    const std::size_t n = k + rows.size();
    annee_fp_.resize(n);
    traitement_.resize(n);
    traitement_temps_plein_.resize(n);
    liquidables_.resize(n);
    jours_.resize(n);
    actifs_.resize(n);
    trimestres_fp_.resize(n);
    for (const DroitsFpId r : rows) {
        annee_fp_[k] = cols.annee[r];
        traitement_[k] = cols.traitement[r];
        traitement_temps_plein_[k] = cols.traitement_temps_plein[r];
        liquidables_[k] = cols.liquidables[r];
        jours_[k] = cols.sedentaires[r] + cols.actifs[r];
        actifs_[k] = cols.actifs[r];
        trimestres_fp_[k] = cols.trimestres[r];
        ++k;
    }
}

void LotCarrieresRg::services(const DatesPubliques& dates, Year annee, const ServicesFp& s) {
    recrutement_.back() = dates.recrutement;
    effet_public_.back() = dates.effet;
    radiation_.back() = dates.radiation;
    annee_fp_.push_back(annee);
    traitement_.push_back(s.traitement);
    traitement_temps_plein_.push_back(s.traitement_temps_plein);
    liquidables_.push_back(s.liquidables);
    jours_.push_back(s.sedentaires + s.actifs);
    actifs_.push_back(s.actifs);
    trimestres_fp_.push_back(s.trimestres);
}

BatchResult LotCarrieresRg::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    BatchResult r = enfants_.executer(ctx);
    sort_.assign(n, SortDesServices::Aucun);
    total_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        total_[i] = enfants_.total(i);
    }
    if (annee_fp_.empty()) {
        return r;
    }
    publics_.assign(n, FaitsPublics{});
    Echecs echecs;
    echecs.noter(r);

    // 1. Droit à une pension publique : durée de tous les services, selon la date de radiation.
    std::vector<std::size_t> agents;
    std::vector<PersonId> person;
    std::vector<Jours> jours;
    std::vector<Date> radiation;
    for (std::size_t i = 0; i < n; ++i) {
        if (premiere_fp_[i] == fin_fp(i) || echecs.de(person_[i])) {
            continue;
        }
        FaitsPublics& f = publics_[i];
        CentiJours ponderes{0};
        CumulActifs actifs;
        for (std::size_t k = premiere_fp_[i]; k < fin_fp(i); ++k) {
            f.services += jours_[k];
            actifs.ajouter(annee_fp_[k], actifs_[k]);
            ponderes += liquidables_[k];
        }
        f.actifs = actifs.total();
        f.quinze_ans_actifs = actifs.quinze_ans();
        f.liquidables = jours_liquidables(ponderes);
        f.traitement_derniere_annee = traitement_temps_plein_[fin_fp(i) - 1];
        f.jours_derniere_annee = jours_[fin_fp(i) - 1];
        agents.push_back(i);
        person.push_back(person_[i]);
        jours.push_back(f.services);
        radiation.push_back(radiation_[i]);
    }
    std::vector<DroitPensionFp> droit(agents.size(), DroitPensionFp::NonOuvert);
    echecs.noter(droit_selon_les_jours(ctx, person, jours, radiation, droit));

    // 2. Sans droit : ses années de services au régime général. Avec droit : le régime de
    //    chaque enfant.
    Retablissements ret;
    Attributions att;
    for (std::size_t a = 0; a < agents.size(); ++a) {
        const std::size_t i = agents[a];
        const PersonId p = person_[i];
        if (echecs.de(p)) {
            continue;
        }
        if (droit[a] == DroitPensionFp::NonOuvert) {
            sort_[i] = SortDesServices::Retablis;
            for (std::size_t k = premiere_fp_[i]; k < fin_fp(i); ++k) {
                Annee rg{annee_fp_[k], Cents{0}, Trimestres{0}, Trimestres{0}, Trimestres{0}, Trimestres{0}};
                pour_chaque_ligne_rg(i, [&](const Annee& l) {
                    if (l.annee == rg.annee) {
                        rg = l;
                    }
                });
                ret.ligne.push_back(k);
                ret.person.push_back(p);
                ret.annee.push_back(rg.annee);
                ret.spc.push_back(rg.spc);
                ret.cotises.push_back(rg.cotises);
                ret.assimiles.push_back(rg.assimiles);
                ret.avpf.push_back(rg.avpf);
                ret.traitement.push_back(traitement_[k]);
                ret.services.push_back(trimestres_fp_[k]);
            }
        } else {
            sort_[i] = SortDesServices::PensionPublique;
            for (std::size_t j = 0; j < enfants_.nombre_enfants(i); ++j) {
                const LotEnfantsRg::Enfant e = enfants_.enfant(i, j);
                if (e.upbringing == Upbringing::Raised && e.naissance < effet_public_[i]) {
                    publics_[i].eleves += NombreEnfants{1};
                }
                att.parent.push_back(i);
                att.person.push_back(p);
                att.effet.push_back(effet_public_[i]);
                att.naissance.push_back(e.naissance);
                att.qualite.push_back(e.qualite);
                att.recrutement.push_back(recrutement_[i]);
                att.trimestres_rg.push_back(e.trimestres);
            }
        }
    }

    // 3. Rétablissement (D. 173-16 CSS).
    spc_retabli_.assign(annee_fp_.size(), Cents{0});
    cotises_retablis_.assign(annee_fp_.size(), Trimestres{0});
    assimiles_retablis_.assign(annee_fp_.size(), Trimestres{0});
    avpf_retablis_.assign(annee_fp_.size(), Trimestres{0});
    {
        const std::size_t m = ret.ligne.size();
        std::vector<Cents> spc(m);
        std::vector<Trimestres> cotises(m);
        std::vector<Trimestres> assimiles(m);
        std::vector<Trimestres> avpf(m);
        const RetablissementRgIn in{ret.person,    ret.annee,      ret.spc,     ret.cotises,
                                    ret.assimiles, ret.traitement, ret.services, ret.avpf};
        const RetablissementRgOut out{spc, cotises, assimiles, avpf};
        echecs.noter(par_tranches(m, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const auto t = [&](auto c) { return c.subspan(debut, fin - debut); };
            return ctx.backend.retablissement_rg(
                {t(in.person), t(in.annee), t(in.salaire_porte_au_compte), t(in.trimestres_cotises),
                 t(in.trimestres_assimiles), t(in.traitement), t(in.trimestres_services), t(in.trimestres_avpf)},
                {t(out.salaire_porte_au_compte), t(out.trimestres_cotises), t(out.trimestres_assimiles),
                 t(out.trimestres_avpf)});
        }));
        for (std::size_t j = 0; j < m; ++j) {
            spc_retabli_[ret.ligne[j]] = spc[j];
            cotises_retablis_[ret.ligne[j]] = cotises[j];
            assimiles_retablis_[ret.ligne[j]] = assimiles[j];
            avpf_retablis_[ret.ligne[j]] = avpf[j];
        }
    }

    // 4. Enfants (R. 173-15 CSS). Le nombre d'enfants eus ne dépend d'aucun régime.
    {
        const std::size_t m = att.parent.size();
        std::vector<Trimestres> bonification(m);
        std::vector<Trimestres> majoration(m);
        std::vector<Trimestres> au_rg(m);
        const EnfantsFpIn in{att.person, att.effet, att.naissance, att.qualite, att.recrutement, att.trimestres_rg};
        const EnfantsFpOut out{bonification, majoration, au_rg};
        echecs.noter(par_tranches(m, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const auto t = [&](auto c) { return c.subspan(debut, fin - debut); };
            return ctx.backend.enfants_fp({t(in.person), t(in.date_effet_publique), t(in.naissance_enfant),
                                           t(in.qualite), t(in.recrutement), t(in.trimestres_rg)},
                                          {t(out.bonification), t(out.majoration), t(out.trimestres_rg)});
        }));
        for (std::size_t i = 0; i < n; ++i) {
            if (sort_[i] == SortDesServices::PensionPublique) {
                total_[i].trimestres = Trimestres{0};
                total_[i].nombre = NombreEnfants{0};
            }
        }
        for (std::size_t j = 0; j < m; ++j) {
            MajorationsEnfantsRg& t = total_[att.parent[j]];
            t.trimestres += au_rg[j];
            t.nombre += NombreEnfants{au_rg[j] > Trimestres{0} ? 1 : 0};
            t.autres_regimes += bonification[j] + majoration[j];
            publics_[att.parent[j]].bonification += bonification[j];
            publics_[att.parent[j]].majoration += majoration[j];
        }
    }
    return std::move(echecs).rendre();
}

}  // namespace microsim::legislation
