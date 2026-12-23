#include "microsim/legislation/agirc_arrco.hpp"

#include "microsim/macro/hypotheses.hpp"

#include "tranches.hpp"

#include <span>

namespace microsim::legislation {

bool acquiert_agirc_arrco(const BilanAnnuel& b, const ChomageIndemnise& c) noexcept {
    return b.jours_en(EpisodeState::EmploymentPrivate) > Jours{0} || c.jours > Jours{0};
}

EntreeAcquisitionAgircArrco entree_acquisition_agirc_arrco(const BilanAnnuel& b, const ChomageIndemnise& c,
                                                           double indice_salaire) noexcept {
    return EntreeAcquisitionAgircArrco{macro::en_euros_courants(b.salaire_de(Emploi::Prive), indice_salaire),
                                       b.jours_en(EpisodeState::EmploymentPrivate),
                                       macro::en_euros_courants(c.salaire_reference, indice_salaire), c.jours};
}

void LotAcquisitionAgircArrco::commencer(const ContexteRg& ctx, Year annee) {
    annee_ = annee;
    couvert_ = ctx.indices->couvre(annee);
    indice_salaire_ = couvert_ ? ctx.indices->salaire(annee) : 1.0;
    person_.clear();
    salaire_.clear();
    jours_emploi_.clear();
    reference_.clear();
    jours_chomage_.clear();
}

void LotAcquisitionAgircArrco::ajouter(PersonId p, const BilanAnnuel& b, const ChomageIndemnise& c) {
    const EntreeAcquisitionAgircArrco e = entree_acquisition_agirc_arrco(b, c, indice_salaire_);
    person_.push_back(p);
    salaire_.push_back(e.salaire_annuel);
    jours_emploi_.push_back(e.jours_emploi);
    reference_.push_back(e.salaire_reference_chomage);
    jours_chomage_.push_back(e.jours_chomage_indemnise);
}

BatchResult LotAcquisitionAgircArrco::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    tranche_1_.assign(n, CentiPoints{0});
    tranche_2_.assign(n, CentiPoints{0});
    if (n == 0) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    const AcquisitionAgircArrcoIn in{person_, salaire_, jours_emploi_, reference_, jours_chomage_};
    const std::span<CentiPoints> t1{tranche_1_};
    const std::span<CentiPoints> t2{tranche_2_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.acquisition_agirc_arrco(
            annee_,
            AcquisitionAgircArrcoIn{in.person.subspan(debut, m), in.salaire_annuel.subspan(debut, m),
                                    in.jours_emploi.subspan(debut, m), in.salaire_reference_chomage.subspan(debut, m),
                                    in.jours_chomage_indemnise.subspan(debut, m)},
            AcquisitionAgircArrcoOut{t1.subspan(debut, m), t2.subspan(debut, m)});
    });
}

}  // namespace microsim::legislation
