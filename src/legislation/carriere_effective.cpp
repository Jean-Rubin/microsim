#include "microsim/legislation/carriere_effective.hpp"

#include "tranches.hpp"

#include <algorithm>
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

}  // namespace

std::optional<Date> date_de_recrutement(const EpisodeColumns& cols, std::span<const EpisodeId> eps) noexcept {
    for (const EpisodeId e : eps) {
        const EpisodeState s = cols.state[e];
        if (s == EpisodeState::EmploymentFpSedentaire || s == EpisodeState::EmploymentFpActive) {
            return cols.start[e];
        }
    }
    return std::nullopt;
}

void LotCarrieresRg::clear() noexcept {
    enfants_.clear();
    person_.clear();
    droits_.clear();
    premiere_rg_.clear();
    premiere_fp_.clear();
    recrutement_.clear();
    effet_public_.clear();
    annee_rg_.clear();
    spc_rg_.clear();
    cotises_rg_.clear();
    assimiles_rg_.clear();
    annee_fp_.clear();
    traitement_.clear();
    jours_.clear();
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
}

void LotCarrieresRg::ligne_rg(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles) {
    annee_rg_.push_back(annee);
    spc_rg_.push_back(spc);
    cotises_rg_.push_back(cotises);
    assimiles_rg_.push_back(assimiles);
}

void LotCarrieresRg::services(Date recrutement, Date effet, const DroitsFpColumns& cols,
                              std::span<const DroitsFpId> rows) {
    for (const DroitsFpId r : rows) {
        services(recrutement, effet, cols.annee[r], cols[r]);
    }
}

void LotCarrieresRg::services(Date recrutement, Date effet, Year annee, const ServicesFp& s) {
    recrutement_.back() = recrutement;
    effet_public_.back() = effet;
    annee_fp_.push_back(annee);
    traitement_.push_back(s.traitement);
    jours_.push_back(s.sedentaires + s.actifs);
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
    Echecs echecs;
    echecs.noter(r);

    // 1. Droit à une pension publique : durée de tous les services.
    std::vector<std::size_t> agents;
    std::vector<PersonId> person;
    std::vector<Jours> jours;
    for (std::size_t i = 0; i < n; ++i) {
        if (premiere_fp_[i] == fin_fp(i) || echecs.de(person_[i])) {
            continue;
        }
        Jours total{0};
        for (std::size_t k = premiere_fp_[i]; k < fin_fp(i); ++k) {
            total += jours_[k];
        }
        agents.push_back(i);
        person.push_back(person_[i]);
        jours.push_back(total);
    }
    std::vector<DroitPensionFp> droit(agents.size(), DroitPensionFp::NonOuvert);
    {
        const DroitPensionFpIn in{person, jours};
        const std::span<DroitPensionFp> out{droit};
        echecs.noter(par_tranches(agents.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const auto t = [&](auto c) { return c.subspan(debut, fin - debut); };
            return ctx.backend.droit_pension_fp({t(in.person), t(in.jours_services)}, {t(out)});
        }));
    }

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
                Annee rg{annee_fp_[k], Cents{0}, Trimestres{0}, Trimestres{0}, Trimestres{0}};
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
                ret.traitement.push_back(traitement_[k]);
                ret.services.push_back(trimestres_fp_[k]);
            }
        } else {
            sort_[i] = SortDesServices::PensionPublique;
            for (std::size_t j = 0; j < enfants_.nombre_enfants(i); ++j) {
                const LotEnfantsRg::Enfant e = enfants_.enfant(i, j);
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
    {
        const std::size_t m = ret.ligne.size();
        std::vector<Cents> spc(m);
        std::vector<Trimestres> cotises(m);
        std::vector<Trimestres> assimiles(m);
        const RetablissementRgIn in{ret.person,    ret.annee,      ret.spc,     ret.cotises,
                                    ret.assimiles, ret.traitement, ret.services};
        const RetablissementRgOut out{spc, cotises, assimiles};
        echecs.noter(par_tranches(m, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const auto t = [&](auto c) { return c.subspan(debut, fin - debut); };
            return ctx.backend.retablissement_rg(
                {t(in.person), t(in.annee), t(in.salaire_porte_au_compte), t(in.trimestres_cotises),
                 t(in.trimestres_assimiles), t(in.traitement), t(in.trimestres_services)},
                {t(out.salaire_porte_au_compte), t(out.trimestres_cotises), t(out.trimestres_assimiles)});
        }));
        for (std::size_t j = 0; j < m; ++j) {
            spc_retabli_[ret.ligne[j]] = spc[j];
            cotises_retablis_[ret.ligne[j]] = cotises[j];
            assimiles_retablis_[ret.ligne[j]] = assimiles[j];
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
        }
    }
    return std::move(echecs).rendre();
}

}  // namespace microsim::legislation
