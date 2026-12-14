#include "microsim/legislation/lots_rg.hpp"

#include <utility>

namespace microsim::legislation {

namespace {

/// Échec de toutes les lignes d'un lot, avec la même erreur.
BatchResult echec_du_lot(std::span<const PersonId> persons, LegislationError e) {
    std::vector<LegislationFailure> failures;
    failures.reserve(persons.size());
    for (const PersonId p : persons) {
        failures.push_back({p, e});
    }
    return std::unexpected(std::move(failures));
}

}  // namespace

// --- Acquisition ---------------------------------------------------------------

void LotAcquisitionRg::commencer(const ContexteRg& ctx, Year annee) {
    annee_ = annee;
    couvert_ = ctx.indices->couvre(annee);
    indice_salaire_ = couvert_ ? ctx.indices->salaire(annee) : 1.0;
    person_.clear();
    salaire_.clear();
    chomage_.clear();
}

void LotAcquisitionRg::ajouter(PersonId p, const BilanAnnuel& b) {
    const EntreeAcquisitionRg e = entree_acquisition_rg(b, indice_salaire_);
    person_.push_back(p);
    salaire_.push_back(e.salaire_annuel);
    chomage_.push_back(e.jours_chomage_indemnise);
}

BatchResult LotAcquisitionRg::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    spc_.assign(n, Cents{0});
    cotises_.assign(n, Trimestres{0});
    assimiles_.assign(n, Trimestres{0});
    if (n == 0) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    return ctx.backend.acquisition_rg(annee_, AcquisitionRgIn{person_, salaire_, chomage_},
                                      AcquisitionRgOut{spc_, cotises_, assimiles_});
}

// --- Liquidation ---------------------------------------------------------------

void LotLiquidationRg::clear() noexcept {
    person_.clear();
    naissance_.clear();
    effet_.clear();
    offsets_.assign(1, 0);
    annee_.clear();
    spc_.clear();
    cotises_.clear();
    assimiles_.clear();
}

void LotLiquidationRg::ouvrir(PersonId p, Date naissance, Date effet) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    effet_.push_back(effet);
}

void LotLiquidationRg::ligne(Year annee, Cents spc, Trimestres cotises, Trimestres assimiles) {
    annee_.push_back(annee);
    spc_.push_back(spc);
    cotises_.push_back(cotises);
    assimiles_.push_back(assimiles);
}

void LotLiquidationRg::carriere(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows) {
    for (const DroitsRgId r : rows) {
        ligne(cols.annee[r], cols.salaire_porte_au_compte[r], cols.trimestres_cotises[r],
              cols.trimestres_assimiles[r]);
    }
}

void LotLiquidationRg::fermer() {
    offsets_.push_back(static_cast<std::uint32_t>(annee_.size()));
}

BatchResult LotLiquidationRg::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    statut_.assign(n, StatutLiquidation::DroitNonOuvert);
    ouverture_.assign(n, Date{});
    duree_requise_.assign(n, Trimestres{0});
    duree_assurance_.assign(n, Trimestres{0});
    sam_.assign(n, Cents{0});
    decote_.assign(n, Trimestres{0});
    surcote_.assign(n, Trimestres{0});
    taux_.assign(n, Taux{0});
    pension_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }
    const LiquidationRgIn in{person_, naissance_, effet_,
                             CarriereRg{offsets_, annee_, spc_, cotises_, assimiles_}};
    const LiquidationRgOut out{statut_, ouverture_, duree_requise_, duree_assurance_, sam_,
                               decote_,  surcote_,   taux_,          pension_};
    return ctx.backend.liquidation_rg(in, out);
}

// --- Service -------------------------------------------------------------------

void LotServiceRg::clear() noexcept {
    person_.clear();
    avant_.clear();
    effet_.clear();
}

void LotServiceRg::ajouter(PersonId p, Cents pension_mensuelle, Date effet) {
    person_.push_back(p);
    avant_.push_back(pension_mensuelle);
    effet_.push_back(effet);
}

BatchResult LotServiceRg::executer(const ContexteRg& ctx, Year annee) {
    apres_ = avant_;
    if (person_.empty()) {
        return {};
    }
    return ctx.backend.service_rg(annee, ServiceRgIn{person_, avant_, effet_}, ServiceRgOut{apres_});
}

}  // namespace microsim::legislation
