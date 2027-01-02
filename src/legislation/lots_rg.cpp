#include "microsim/legislation/lots_rg.hpp"

#include "tranches.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace microsim::legislation {

namespace {

/// Plusieurs lignes consécutives pour une même personne : un seul échec chacune.
void un_echec_par_personne(BatchResult& r) {
    if (!r) {
        auto& echecs = r.error();
        echecs.erase(std::ranges::unique(echecs, {}, &LegislationFailure::person).begin(), echecs.end());
    }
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
    avant_arret_.clear();
    mois_avpf_.clear();
    invalidite_.clear();
}

void LotAcquisitionRg::ajouter(PersonId p, const BilanAnnuel& b, const std::optional<Date>& cloture,
                               std::chrono::months avpf, Trimestres invalidite) {
    const EntreeAcquisitionRg e = entree_acquisition_rg(b, indice_salaire_);
    person_.push_back(p);
    salaire_.push_back(e.salaire_annuel);
    chomage_.push_back(e.jours_chomage_indemnise);
    avant_arret_.push_back(trimestres_avant_arret(annee_, cloture));
    mois_avpf_.push_back(avpf);
    invalidite_.push_back(invalidite);
}

BatchResult LotAcquisitionRg::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    spc_.assign(n, Cents{0});
    cotises_.assign(n, Trimestres{0});
    assimiles_.assign(n, Trimestres{0});
    avpf_.assign(n, Trimestres{0});
    if (n == 0) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    const std::span<const PersonId> person{person_};
    const std::span<const Cents> salaire{salaire_};
    const std::span<const Jours> chomage{chomage_};
    const std::span<const Trimestres> avant_arret{avant_arret_};
    const std::span<Cents> spc{spc_};
    const std::span<Trimestres> cotises{cotises_};
    const std::span<Trimestres> assimiles{assimiles_};
    const std::span<const std::chrono::months> mois_avpf{mois_avpf_};
    const std::span<const Trimestres> invalidite{invalidite_};
    const std::span<Trimestres> avpf{avpf_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.acquisition_rg(
            annee_,
            AcquisitionRgIn{person.subspan(debut, m), salaire.subspan(debut, m), chomage.subspan(debut, m),
                            avant_arret.subspan(debut, m), mois_avpf.subspan(debut, m),
                            invalidite.subspan(debut, m)},
            AcquisitionRgOut{spc.subspan(debut, m), cotises.subspan(debut, m), assimiles.subspan(debut, m),
                             avpf.subspan(debut, m)});
    });
}

// --- Trimestres pour enfants ------------------------------------------------------

void LotEnfantsRg::clear() noexcept {
    person_.clear();
    offsets_.assign(1, 0);
    parent_.clear();
    effet_.clear();
    naissance_.clear();
    qualite_.clear();
    upbringing_.clear();
    deces_.clear();
}

void LotEnfantsRg::ajouter(const FamillesRg& familles, PersonId p, Date effet) {
    person_.push_back(p);
    for (const FiliationId f : familles.enfants(p)) {
        const EntreeEnfantRg e = familles.entree(f);
        parent_.push_back(p);
        effet_.push_back(effet);
        naissance_.push_back(e.naissance_enfant);
        qualite_.push_back(e.qualite);
        upbringing_.push_back(e.upbringing);
        deces_.push_back(e.deces_autre_parent);
    }
    offsets_.push_back(static_cast<std::uint32_t>(parent_.size()));
}

BatchResult LotEnfantsRg::executer(const ContexteRg& ctx) {
    trimestres_.assign(parent_.size(), Trimestres{0});
    eus_.assign(parent_.size(), NombreEnfants{0});
    BatchResult r;
    if (!parent_.empty()) {
        const EnfantsRgIn in{parent_, effet_, naissance_, qualite_, upbringing_, deces_};
        const std::span<Trimestres> trimestres{trimestres_};
        const std::span<NombreEnfants> eus{eus_};
        r = par_tranches(parent_.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const std::size_t m = fin - debut;
            return ctx.backend.enfants_rg(
                EnfantsRgIn{in.person.subspan(debut, m), in.date_effet.subspan(debut, m),
                            in.naissance_enfant.subspan(debut, m), in.qualite.subspan(debut, m),
                            in.upbringing.subspan(debut, m), in.deces_autre_parent.subspan(debut, m)},
                EnfantsRgOut{trimestres.subspan(debut, m), eus.subspan(debut, m)});
        });
    }
    total_.assign(person_.size(), MajorationsEnfantsRg{});
    for (std::size_t i = 0; i < person_.size(); ++i) {
        for (std::size_t k = offsets_[i]; k < offsets_[i + 1]; ++k) {
            total_[i].trimestres += trimestres_[k];
            total_[i].nombre += NombreEnfants{trimestres_[k] > Trimestres{0} ? 1 : 0};
            total_[i].eus += eus_[k];
        }
    }
    un_echec_par_personne(r);
    return r;
}

// --- Liquidation ---------------------------------------------------------------

void LignesCarriere::agrandir() {
    const std::size_t taille = std::max<std::size_t>(1024, 2 * annee_.size());
    annee_.resize(taille);
    spc_.resize(taille);
    cotises_.resize(taille);
    assimiles_.resize(taille);
    autres_regimes_.resize(taille);
    avpf_.resize(taille);
}

void LotLiquidationRg::clear() noexcept {
    person_.clear();
    naissance_.clear();
    effet_.clear();
    trimestres_enfants_.clear();
    nombre_enfants_.clear();
    enfants_eus_.clear();
    enfants_autres_regimes_.clear();
    deces_.clear();
    debut_activite_.clear();
    annee_2023_.clear();
    inapte_ou_invalide_.clear();
    provisoire_.clear();
    plancher_.clear();
    offsets_.assign(1, 0);
    lignes_.clear();
}

void LotLiquidationRg::ouvrir(PersonId p, Date naissance, Date effet, const MajorationsEnfantsRg& enfants,
                              const FaitsDepart& carriere_longue, const std::optional<Date>& deces,
                              const FaitsRetraiteProgressive& progressive) {
    if (carriere_longue.debut_inaptitude && *carriere_longue.debut_inaptitude <= effet) {
        inapte_ou_invalide_.noter(person_.size(), true);
    }
    provisoire_.noter(person_.size(), progressive.quotite);
    plancher_.noter(person_.size(), progressive.plancher);
    person_.push_back(p);
    naissance_.push_back(naissance);
    effet_.push_back(effet);
    trimestres_enfants_.push_back(enfants.trimestres);
    nombre_enfants_.push_back(enfants.nombre);
    enfants_eus_.push_back(enfants.eus);
    enfants_autres_regimes_.push_back(enfants.autres_regimes);
    deces_.push_back(deces);
    debut_activite_.push_back(carriere_longue.debut);
    annee_2023_.push_back(carriere_longue.annee_2023);
}

void LotLiquidationRg::carriere(const DroitsRgColumns& cols, std::span<const DroitsRgId> rows) {
    for (const DroitsRgId r : rows) {
        ligne(cols.annee[r], cols.salaire_porte_au_compte[r], cols.trimestres_cotises[r],
              cols.trimestres_assimiles[r], Trimestres{0}, cols.trimestres_avpf[r]);
    }
}

void LotLiquidationRg::fermer() {
    offsets_.push_back(static_cast<std::uint32_t>(lignes_.size()));
}

BatchResult LotLiquidationRg::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    statut_.assign(n, StatutLiquidation::DroitNonOuvert);
    ouverture_.assign(n, Date{});
    duree_requise_.assign(n, Trimestres{0});
    duree_proratisation_.assign(n, Trimestres{0});
    duree_assurance_.assign(n, Trimestres{0});
    duree_tous_regimes_.assign(n, Trimestres{0});
    cotises_tous_regimes_.assign(n, Trimestres{0});
    sam_.assign(n, Cents{0});
    decote_.assign(n, Trimestres{0});
    surcote_.assign(n, Trimestres{0});
    taux_.assign(n, Taux{0});
    pension_.assign(n, Cents{0});
    base_.assign(n, Cents{0});
    montant_surcote_.assign(n, Cents{0});
    base_taux_plein_.assign(n, Cents{0});
    sans_majoration_.assign(provisoire_.vide() ? 0 : n, Cents{0});
    if (n == 0) {
        return {};
    }

    // Calculés avant la région parallèle.
    const std::size_t taille = kTrancheLiquidation;
    offsets_par_tranche(offsets_, taille, offsets_tranches_);

    const LiquidationRgIn in{person_, naissance_, effet_, trimestres_enfants_, nombre_enfants_, enfants_eus_,
                             enfants_autres_regimes_, deces_, CarriereLongueIn{debut_activite_, annee_2023_},
                             lignes_.vue(offsets_, 0, lignes_.size()), provisoire_.vue(n), plancher_.vue(n),
                             inapte_ou_invalide_.vue(n)};
    const LiquidationRgOut out{statut_, ouverture_, duree_requise_, duree_assurance_, duree_tous_regimes_,
                               cotises_tous_regimes_, sam_, decote_, surcote_, taux_, pension_,
                               base_,   montant_surcote_, base_taux_plein_, sans_majoration_,
                               duree_proratisation_};
    const std::span<const std::uint32_t> offsets_tranches{offsets_tranches_};
    // Colonnes facultatives : vides, ou une valeur par ligne.
    const auto tranche = [](auto c, std::size_t debut, std::size_t m) { return c.empty() ? c : c.subspan(debut, m); };
    return par_tranches(n, taille, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const std::size_t premiere = in.carriere.offsets[debut];
        const std::size_t lignes = in.carriere.offsets[fin] - premiere;
        const LiquidationRgIn tr_in{
            in.person.subspan(debut, m), in.date_naissance.subspan(debut, m), in.date_effet.subspan(debut, m),
            in.trimestres_enfants.subspan(debut, m), in.nombre_enfants_majoration.subspan(debut, m),
            in.nombre_enfants_eus.subspan(debut, m), in.majorations_enfants_autres_regimes.subspan(debut, m),
            in.date_deces.subspan(debut, m),
            CarriereLongueIn{in.carriere_longue.debut_activite.subspan(debut, m),
                             in.carriere_longue.annee_2023_avant_reforme.subspan(debut, m)},
            lignes_.vue(offsets_tranches.subspan(debut + debut / taille, m + 1), premiere, lignes),
            tranche(in.provisoire, debut, m), tranche(in.plancher, debut, m),
            tranche(in.inapte_ou_invalide, debut, m)};
        const LiquidationRgOut tr_out{out.statut.subspan(debut, m),
                                      out.date_ouverture_droits.subspan(debut, m),
                                      out.duree_requise.subspan(debut, m),
                                      out.duree_assurance.subspan(debut, m),
                                      out.duree_tous_regimes.subspan(debut, m),
                                      out.trimestres_cotises_tous_regimes.subspan(debut, m),
                                      out.sam.subspan(debut, m),
                                      out.trimestres_decote.subspan(debut, m),
                                      out.trimestres_surcote.subspan(debut, m),
                                      out.taux.subspan(debut, m),
                                      out.pension_mensuelle.subspan(debut, m),
                                      out.pension_base.subspan(debut, m),
                                      out.montant_surcote.subspan(debut, m),
                                      out.pension_base_taux_plein.subspan(debut, m),
                                      tranche(out.pension_sans_majoration, debut, m),
                                      out.duree_proratisation.subspan(debut, m)};
        return ctx.backend.liquidation_rg(tr_in, tr_out);
    });
}

// --- Retraite progressive --------------------------------------------------------

void LotFractionProgressive::clear() noexcept {
    person_.clear();
    entier_.clear();
    quotite_.clear();
}

void LotFractionProgressive::ajouter(PersonId p, Cents montant_entier, Quotite quotite) {
    person_.push_back(p);
    entier_.push_back(montant_entier);
    quotite_.push_back(quotite);
}

BatchResult LotFractionProgressive::executer(const ContexteRg& ctx) {
    servi_.assign(person_.size(), Cents{0});
    if (person_.empty()) {
        return {};
    }
    const FractionProgressiveIn in{person_, entier_, quotite_};
    return par_tranches(person_.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const auto t = [&](auto colonne) { return colonne.subspan(debut, fin - debut); };
        return ctx.backend.fraction_progressive({t(in.person), t(in.montant_entier), t(in.quotite)},
                                                {t(std::span<Cents>{servi_})});
    });
}

// --- Minimum contributif ---------------------------------------------------------

void LotMinimumRg::clear() noexcept {
    person_.clear();
    effet_.clear();
    base_.clear();
    complementaire_.clear();
    publique_.clear();
    publique_base_.clear();
    publique_surcote_.clear();
    publique_minimum_.clear();
    rente_rafp_.clear();
    decote_.clear();
    duree_assurance_.clear();
    duree_tous_regimes_.clear();
    duree_proratisation_.clear();
    cotises_.clear();
    cotises_tous_regimes_.clear();
    enfants_eus_.clear();
    surcote_.clear();
}

void LotMinimumRg::ajouter(PersonId p, const FaitsMinimumRg& f) {
    person_.push_back(p);
    effet_.push_back(f.effet);
    base_.push_back(f.pension_base);
    surcote_.push_back(f.surcote);
    complementaire_.push_back(f.pension_complementaire);
    publique_.push_back(f.publique.total);
    publique_base_.push_back(f.publique.base);
    publique_surcote_.push_back(f.publique.surcote);
    publique_minimum_.push_back(f.publique.minimum);
    rente_rafp_.push_back(f.rente_rafp);
    decote_.push_back(f.decote);
    duree_assurance_.push_back(f.duree_assurance);
    duree_tous_regimes_.push_back(f.duree_tous_regimes);
    duree_proratisation_.push_back(f.duree_proratisation);
    cotises_.push_back(f.cotises);
    cotises_tous_regimes_.push_back(f.cotises_tous_regimes);
    enfants_eus_.push_back(f.enfants_eus);
}

MinimumRgIn LotMinimumRg::vue() const noexcept {
    return {person_, effet_, base_, complementaire_, publique_, publique_base_, publique_surcote_,
                         publique_minimum_, rente_rafp_, decote_, duree_assurance_, duree_tous_regimes_,
                         duree_proratisation_, cotises_, cotises_tous_regimes_, enfants_eus_, surcote_};
}

BatchResult LotMinimumRg::majorer(const ContexteRg& ctx, std::span<const Cents> servies,
                                  std::span<const Cents> complements, std::span<Cents> majorations) const {
    if (person_.empty()) {
        return {};
    }
    return ctx.backend.majoration_exceptionnelle_rg(MajorationExceptionnelleIn{vue(), servies, complements}, majorations);
}

BatchResult LotMinimumRg::executer(const ContexteRg& ctx) {
    complement_.assign(person_.size(), Cents{0});
    servi_.assign(person_.size(), Cents{0});
    if (person_.empty()) {
        return {};
    }
    const MinimumRgIn in = vue();
    return par_tranches(person_.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const auto t = [&](auto colonne) { return colonne.subspan(debut, m); };
        return ctx.backend.minimum_rg(
            MinimumRgIn{t(in.person), t(in.date_effet), t(in.pension_base), t(in.pension_complementaire),
                        t(in.pension_publique), t(in.pension_publique_base), t(in.surcote_publique),
                        t(in.complement_minimum_garanti), t(in.rente_additionnelle), t(in.trimestres_decote),
                        t(in.duree_assurance), t(in.duree_tous_regimes), t(in.duree_proratisation),
                        t(in.trimestres_cotises), t(in.trimestres_cotises_tous_regimes), t(in.nombre_enfants_eus),
                        t(in.surcote)},
            MinimumRgOut{t(std::span<Cents>{complement_}), t(std::span<Cents>{servi_})});
    });
}

// --- Service -------------------------------------------------------------------

void LotServiceRg::clear() noexcept {
    person_.clear();
    lignes_.clear();
    titulaire_.clear();
    avant_.clear();
    effet_.clear();
    pension_totale_.clear();
    serie_.clear();
}

std::uint32_t LotServiceRg::ligne(PersonId p, Cents montant, Date effet, Cents pension_totale,
                                  SerieRevalorisation serie) {
    titulaire_.push_back(p);
    avant_.push_back(montant);
    effet_.push_back(effet);
    pension_totale_.push_back(pension_totale);
    serie_.push_back(serie);
    return static_cast<std::uint32_t>(avant_.size() - 1);
}

void LotServiceRg::ajouter(PersonId p, const MontantsPensionRg& m, Date effet, Cents pension_totale,
                           SerieRevalorisation serie) {
    const auto ligne = [&](PersonId q, Cents montant, Date e) { return this->ligne(q, montant, e, pension_totale, serie); };
    Lignes l{};
    l.total = ligne(p, m.total, effet);
    l.base = m.base == m.total ? l.total : ligne(p, m.base, effet);
    l.surcote = m.surcote == Cents{0} ? kNulle : ligne(p, m.surcote, effet);
    l.base_taux_plein = m.base_taux_plein == m.base ? l.base : ligne(p, m.base_taux_plein, effet);
    l.minimum = m.minimum == Cents{0} ? kNulle : ligne(p, m.minimum, effet);
    person_.push_back(p);
    lignes_.push_back(l);
}

BatchResult LotServiceRg::executer(const ContexteRg& ctx, Year annee) {
    apres_ = avant_;
    if (person_.empty()) {
        return {};
    }
    const std::span<const PersonId> person{titulaire_};
    const std::span<const Cents> avant{avant_};
    const std::span<const Date> effet{effet_};
    const std::span<const Cents> pension_totale{pension_totale_};
    const std::span<const SerieRevalorisation> serie{serie_};
    const std::span<Cents> apres{apres_};
    BatchResult r = par_tranches(person.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.service_rg(
            annee,
            ServiceRgIn{person.subspan(debut, m), avant.subspan(debut, m), effet.subspan(debut, m),
                        pension_totale.subspan(debut, m), serie.subspan(debut, m)},
            ServiceRgOut{apres.subspan(debut, m)});
    });
    un_echec_par_personne(r);
    return r;
}

}  // namespace microsim::legislation
