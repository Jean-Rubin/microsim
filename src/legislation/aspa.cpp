#include "microsim/legislation/aspa.hpp"

#include "microsim/legislation/adaptation_rg.hpp"
#include "tranches.hpp"

namespace microsim::legislation {

Cents revenus_activite_aspa(const ContexteRg& ctx, const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                            Year annee) {
    const Fenetre f = annee_civile(annee);
    const double indice = ctx.indices->couvre(annee) ? ctx.indices->salaire(annee) : 1.0;
    return revenus_d_activite(bilan(ep, episodes_depuis(ep, eps, f.debut), f), indice);
}

void LotAspa::ajouter(const FoyerAspa& f) {
    person_.push_back(f.person);
    naissance_.push_back(f.naissance);
    naissance_partenaire_.push_back(f.naissance_partenaire);
    carriere_longue_.push_back(f.carriere_longue);
    carriere_longue_partenaire_.push_back(f.carriere_longue_partenaire);
    pensions_.push_back(f.pensions);
    revenus_.push_back(f.revenus_activite);
}

BatchResult LotAspa::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    allocation_.assign(n, Cents{0});
    partenaire_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    const std::vector<Date> calcul(n, calcul_);
    const std::vector<Cents> autres(n, Cents{0});
    const AspaIn in{person_,          calcul,    naissance_, naissance_partenaire_, carriere_longue_,
                    carriere_longue_partenaire_, pensions_,  revenus_,              autres};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const auto t = [&](auto colonne) { return colonne.subspan(debut, m); };
        return ctx.backend.aspa(AspaIn{t(in.person), t(in.date_calcul), t(in.date_naissance),
                                       t(in.date_naissance_partenaire), t(in.effet_carriere_longue),
                                       t(in.effet_carriere_longue_partenaire), t(in.pensions),
                                       t(in.revenus_activite), t(in.autres_ressources)},
                                AspaOut{t(std::span<Cents>{allocation_}), t(std::span<Cents>{partenaire_})});
    });
}

}  // namespace microsim::legislation
