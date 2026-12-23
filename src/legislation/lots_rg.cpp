#include "microsim/legislation/lots_rg.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace microsim::legislation {

namespace {

// Tailles des tranches (lignes du lot). Elles ne changent aucun résultat :
// chaque ligne est calculée indépendamment des autres. Elles ne dépendent pas du
// nombre de threads.
//   - Liquidation : ~1 µs par ligne en natif, et des lots d'environ 1 400
//     personnes dans la planification (étape f) : des tranches de 64 lignes
//     occupent tous les threads.
//   - Acquisition, enfants et service : Catala, sérialisé par le verrou du runtime
//     (catala_glue.hpp). Le verrou qui passe d'un thread à l'autre coûte : avec
//     des tranches de 2 048 lignes, ces familles étaient 10 à 25 % plus lentes à
//     6 threads qu'à 1 (docs/mesures-catala-J1.md § 20). Avec 16 384, seuls les
//     grands lots (acquisition et service de l'étape e, rejeu) sont découpés.
constexpr std::size_t kTrancheLiquidation = 64;
constexpr std::size_t kTrancheCatala = 16384;

/// Appelle `appel(debut, fin)` sur les tranches [debut, fin) de [0, n), de
/// `taille` lignes, réparties entre les threads OpenMP (aucune équipe pour une
/// seule tranche). Les échecs sont fusionnés dans l'ordre des tranches, donc
/// dans l'ordre du lot : le résultat est celui d'un appel unique, quels que
/// soient le nombre de threads et l'ordonnancement (SPEC.md § 9).
///
/// Le backend doit accepter des appels simultanés (LegislationBackend). Un lot
/// est toujours bien formé : aucune tranche ne renvoie SizeMismatch.
template <class Appel>
BatchResult par_tranches(std::size_t n, std::size_t taille, const Appel& appel) {
    const std::size_t k = (n + taille - 1) / taille;
    std::vector<BatchResult> resultats(k);
    const auto nk = static_cast<std::int64_t>(k);
#pragma omp parallel for schedule(dynamic, 1) if (nk > 1)
    for (std::int64_t c = 0; c < nk; ++c) {
        const std::size_t debut = static_cast<std::size_t>(c) * taille;
        resultats[static_cast<std::size_t>(c)] = appel(debut, std::min(n, debut + taille));
    }
    std::vector<LegislationFailure> echecs;
    for (const BatchResult& r : resultats) {
        if (!r) {
            echecs.insert(echecs.end(), r.error().begin(), r.error().end());
        }
    }
    if (echecs.empty()) {
        return {};
    }
    return std::unexpected(std::move(echecs));
}

/// Échec de toutes les lignes d'un lot, avec la même erreur.
BatchResult echec_du_lot(std::span<const PersonId> persons, LegislationError e) {
    std::vector<LegislationFailure> failures;
    failures.reserve(persons.size());
    for (const PersonId p : persons) {
        failures.push_back({p, e});
    }
    return std::unexpected(std::move(failures));
}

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
    const std::span<const PersonId> person{person_};
    const std::span<const Cents> salaire{salaire_};
    const std::span<const Jours> chomage{chomage_};
    const std::span<Cents> spc{spc_};
    const std::span<Trimestres> cotises{cotises_};
    const std::span<Trimestres> assimiles{assimiles_};
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.acquisition_rg(
            annee_, AcquisitionRgIn{person.subspan(debut, m), salaire.subspan(debut, m), chomage.subspan(debut, m)},
            AcquisitionRgOut{spc.subspan(debut, m), cotises.subspan(debut, m), assimiles.subspan(debut, m)});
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

void LotLiquidationRg::clear() noexcept {
    person_.clear();
    naissance_.clear();
    effet_.clear();
    trimestres_enfants_.clear();
    nombre_enfants_.clear();
    enfants_eus_.clear();
    deces_.clear();
    offsets_.assign(1, 0);
    annee_.clear();
    spc_.clear();
    cotises_.clear();
    assimiles_.clear();
}

void LotLiquidationRg::ouvrir(PersonId p, Date naissance, Date effet, const MajorationsEnfantsRg& enfants,
                              const std::optional<Date>& deces) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    effet_.push_back(effet);
    trimestres_enfants_.push_back(enfants.trimestres);
    nombre_enfants_.push_back(enfants.nombre);
    enfants_eus_.push_back(enfants.eus);
    deces_.push_back(deces);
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
    base_.assign(n, Cents{0});
    montant_surcote_.assign(n, Cents{0});
    base_taux_plein_.assign(n, Cents{0});
    if (n == 0) {
        return {};
    }

    // Offsets de chaque tranche ramenés à 0 (CarriereRg), calculés avant la
    // région parallèle : la tranche c, lignes [debut, fin), occupe
    // offsets_tranches_[debut + c, fin + c].
    const std::size_t taille = kTrancheLiquidation;
    offsets_tranches_.clear();
    for (std::size_t debut = 0; debut < n; debut += taille) {
        const std::size_t fin = std::min(n, debut + taille);
        for (std::size_t j = debut; j <= fin; ++j) {
            offsets_tranches_.push_back(offsets_[j] - offsets_[debut]);
        }
    }

    const LiquidationRgIn in{person_, naissance_, effet_, trimestres_enfants_, nombre_enfants_, enfants_eus_,
                             deces_, CarriereRg{offsets_, annee_, spc_, cotises_, assimiles_}};
    const LiquidationRgOut out{statut_, ouverture_, duree_requise_, duree_assurance_, sam_,
                               decote_, surcote_,   taux_,          pension_,         base_,
                               montant_surcote_, base_taux_plein_};
    const std::span<const std::uint32_t> offsets_tranches{offsets_tranches_};
    return par_tranches(n, taille, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const std::size_t premiere = in.carriere.offsets[debut];
        const std::size_t lignes = in.carriere.offsets[fin] - premiere;
        const CarriereRg& c = in.carriere;
        const LiquidationRgIn tr_in{
            in.person.subspan(debut, m), in.date_naissance.subspan(debut, m), in.date_effet.subspan(debut, m),
            in.trimestres_enfants.subspan(debut, m), in.nombre_enfants_majoration.subspan(debut, m),
            in.nombre_enfants_eus.subspan(debut, m), in.date_deces.subspan(debut, m),
            CarriereRg{offsets_tranches.subspan(debut + debut / taille, m + 1), c.annee.subspan(premiere, lignes),
                       c.salaire_porte_au_compte.subspan(premiere, lignes),
                       c.trimestres_cotises.subspan(premiere, lignes),
                       c.trimestres_assimiles.subspan(premiere, lignes)}};
        const LiquidationRgOut tr_out{out.statut.subspan(debut, m),
                                      out.date_ouverture_droits.subspan(debut, m),
                                      out.duree_requise.subspan(debut, m),
                                      out.duree_assurance.subspan(debut, m),
                                      out.sam.subspan(debut, m),
                                      out.trimestres_decote.subspan(debut, m),
                                      out.trimestres_surcote.subspan(debut, m),
                                      out.taux.subspan(debut, m),
                                      out.pension_mensuelle.subspan(debut, m),
                                      out.pension_base.subspan(debut, m),
                                      out.montant_surcote.subspan(debut, m),
                                      out.pension_base_taux_plein.subspan(debut, m)};
        return ctx.backend.liquidation_rg(tr_in, tr_out);
    });
}

// --- Service -------------------------------------------------------------------

void LotServiceRg::clear() noexcept {
    person_.clear();
    lignes_.clear();
    titulaire_.clear();
    avant_.clear();
    effet_.clear();
}

std::uint32_t LotServiceRg::ligne(PersonId p, Cents montant, Date effet) {
    titulaire_.push_back(p);
    avant_.push_back(montant);
    effet_.push_back(effet);
    return static_cast<std::uint32_t>(avant_.size() - 1);
}

void LotServiceRg::ajouter(PersonId p, const MontantsPensionRg& m, Date effet) {
    Lignes l{};
    l.total = ligne(p, m.total, effet);
    l.base = m.base == m.total ? l.total : ligne(p, m.base, effet);
    l.surcote = m.surcote == Cents{0} ? kNulle : ligne(p, m.surcote, effet);
    l.base_taux_plein = m.base_taux_plein == m.base ? l.base : ligne(p, m.base_taux_plein, effet);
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
    const std::span<Cents> apres{apres_};
    BatchResult r = par_tranches(person.size(), kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        return ctx.backend.service_rg(
            annee, ServiceRgIn{person.subspan(debut, m), avant.subspan(debut, m), effet.subspan(debut, m)},
            ServiceRgOut{apres.subspan(debut, m)});
    });
    un_echec_par_personne(r);
    return r;
}

}  // namespace microsim::legislation
