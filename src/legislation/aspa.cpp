#include "microsim/legislation/aspa.hpp"

#include "microsim/legislation/adaptation_rg.hpp"
#include "tranches.hpp"

#include <cstddef>
#include <vector>

namespace microsim::legislation {

Cents revenus_activite_aspa(const ContexteRg& ctx, const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                            Year annee) {
    const Fenetre f = annee_civile(annee);
    const double indice = ctx.indices->couvre(annee) ? ctx.indices->salaire(annee) : 1.0;
    return revenus_d_activite(bilan(ep, episodes_depuis(ep, eps, f.debut), f), indice);
}

void LotAspa::ajouter(const FoyerAspa& f) {
    person_.push_back(f.person);
    id_partenaire_.push_back(f.partenaire);
    naissance_.push_back(f.naissance);
    naissance_partenaire_.push_back(f.naissance_partenaire);
    carriere_longue_.push_back(f.carriere_longue);
    carriere_longue_partenaire_.push_back(f.carriere_longue_partenaire);
    inaptitude_.push_back(f.inaptitude);
    inaptitude_partenaire_.push_back(f.inaptitude_partenaire);
    pensions_.push_back(f.pensions);
    revenus_.push_back(f.revenus_activite);
    demande_.push_back(1);
    demande_partenaire_.push_back(1);
}

BatchResult LotAspa::executer(const ContexteRg& ctx, const CleNonRecours& cle) {
    BatchResult r = calculer(ctx);
    if (ctx.non_recours_aspa == nullptr) {
        return r;
    }
    const auto niveau = [&](Year y) { return ctx.indices->couvre(y) ? ctx.indices->prix(y) : 1.0; };
    const double prix = niveau(year_of(calcul_)) / niveau(kAnneeTauxNonRecours);
    // Couples où un seul des deux allocataires demande : la loi ne partage plus.
    LotAspa un_seul{calcul_};
    std::vector<std::size_t> rang;
    for (std::size_t i = 0; i < person_.size(); ++i) {
        const bool en_couple = id_partenaire_[i].is_valid();
        const auto renonce = [&](PersonId p, Cents montant) {
            return montant > Cents{0} &&
                   renonce_a_l_aspa(*ctx.non_recours_aspa, cle, p, montant, prix, en_couple);
        };
        const bool premier = renonce(person_[i], allocation_[i]);
        const bool second = renonce(id_partenaire_[i], partenaire_[i]);
        const bool deux_droits = allocation_[i] > Cents{0} && partenaire_[i] > Cents{0};
        if (deux_droits && premier != second) {
            rang.push_back(i);
            un_seul.ajouter({.person = person_[i],
                             .partenaire = id_partenaire_[i],
                             .naissance = naissance_[i],
                             .naissance_partenaire = naissance_partenaire_[i],
                             .carriere_longue = carriere_longue_[i],
                             .carriere_longue_partenaire = carriere_longue_partenaire_[i],
                             .inaptitude = inaptitude_[i],
                             .inaptitude_partenaire = inaptitude_partenaire_[i],
                             .pensions = pensions_[i],
                             .revenus_activite = revenus_[i]});
            un_seul.demande_.back() = premier ? 0 : 1;
            un_seul.demande_partenaire_.back() = second ? 0 : 1;
            continue;
        }
        allocation_[i] = premier ? Cents{0} : allocation_[i];
        partenaire_[i] = second ? Cents{0} : partenaire_[i];
    }
    const BatchResult reste = un_seul.calculer(ctx);
    for (std::size_t k = 0; k < rang.size(); ++k) {
        allocation_[rang[k]] = un_seul.allocation_[k];
        partenaire_[rang[k]] = un_seul.partenaire_[k];
    }
    // Ces foyers viennent d'être calculés sans erreur : un échec ici serait un défaut du backend.
    return r ? reste : r;
}

BatchResult LotAspa::calculer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    allocation_.assign(n, Cents{0});
    partenaire_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    const std::vector<Date> calcul(n, calcul_);
    const std::vector<Cents> autres(n, Cents{0});
    const AspaIn in{person_,          calcul,    naissance_, naissance_partenaire_, carriere_longue_,
                    carriere_longue_partenaire_, pensions_,  revenus_,              autres,
                    demande_,         demande_partenaire_,       inaptitude_, inaptitude_partenaire_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const auto t = [&](auto colonne) { return colonne.subspan(debut, m); };
        return ctx.backend.aspa(AspaIn{t(in.person), t(in.date_calcul), t(in.date_naissance),
                                       t(in.date_naissance_partenaire), t(in.effet_carriere_longue),
                                       t(in.effet_carriere_longue_partenaire), t(in.pensions),
                                       t(in.revenus_activite), t(in.autres_ressources),
                                       t(in.demande), t(in.demande_partenaire), t(in.effet_inaptitude),
                                       t(in.effet_inaptitude_partenaire)},
                                AspaOut{t(std::span<Cents>{allocation_}), t(std::span<Cents>{partenaire_})});
    });
}

}  // namespace microsim::legislation
