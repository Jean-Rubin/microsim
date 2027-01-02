#include "microsim/legislation/debut_activite.hpp"

namespace microsim::legislation {

void LotDebutActivite::clear() noexcept {
    person_.clear();
    naissance_.clear();
    offsets_.assign(1, 0);
    lignes_.clear();
}

void LotDebutActivite::ajouter(PersonId p, Date naissance, const DroitsRgColumns& rg, std::span<const DroitsRgId> droits,
                               const DroitsFpColumns& fp, std::span<const DroitsFpId> services) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    const Year fin = annee_du_debut_d_activite(naissance);
    auto r = droits.begin();
    auto s = services.begin();
    // Fusion des deux tables : une seule ligne par année.
    while (r != droits.end() || s != services.end()) {
        const bool prive = r != droits.end() && (s == services.end() || rg.annee[*r] <= fp.annee[*s]);
        const Year annee = prive ? rg.annee[*r] : fp.annee[*s];
        if (annee > fin) {
            break;
        }
        const bool publique = s != services.end() && fp.annee[*s] == annee;
        lignes_.ajouter(annee, Cents{0}, prive ? rg.trimestres_cotises[*r] : Trimestres{0},
                        prive ? rg.trimestres_assimiles[*r] : Trimestres{0},
                        publique ? fp.trimestres[*s] : Trimestres{0},
                        prive ? rg.trimestres_avpf[*r] : Trimestres{0});
        r += prive ? 1 : 0;
        s += publique ? 1 : 0;
    }
    offsets_.push_back(static_cast<std::uint32_t>(lignes_.size()));
}

BatchResult LotDebutActivite::executer(const ContexteRg& ctx) {
    debut_.assign(person_.size(), std::nullopt);
    if (person_.empty()) {
        return {};
    }
    return ctx.backend.debut_activite(DebutActiviteIn{person_, naissance_, lignes_.vue(offsets_, 0, lignes_.size())},
                                      DebutActiviteOut{debut_});
}

}  // namespace microsim::legislation
