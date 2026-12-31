#include "microsim/legislation/pension_publique.hpp"

#include "tranches.hpp"

#include "microsim/calendar.hpp"

#include <cassert>
#include <span>

namespace microsim::legislation {

void LotLiquidationFp::clear() noexcept {
    person_.clear();
    naissance_.clear();
    effet_.clear();
    deces_.clear();
    debut_activite_.clear();
    annee_2023_.clear();
    provisoire_.clear();
    cessation_.clear();
    services_.clear();
    actifs_.clear();
    quinze_ans_actifs_.clear();
    bonification_.clear();
    majoration_.clear();
    enfants_rg_.clear();
    eleves_.clear();
    traitement_.clear();
    jours_derniere_annee_.clear();
    offsets_.assign(1, 0);
    lignes_.clear();
    offsets_services_.assign(1, 0);
    annee_services_.clear();
    traitement_services_.clear();
    jours_services_.clear();
}

void LotLiquidationFp::ajouter(const LotCarrieresRg& carrieres, std::size_t i, Date naissance, Date effet,
                               Date cessation, const FaitsCarriereLongue& carriere_longue,
                               std::optional<Date> deces, std::optional<Quotite> provisoire) {
    assert(carrieres.sort_des_services(i) == SortDesServices::PensionPublique);
    const LotCarrieresRg::FaitsPublics& f = carrieres.faits_publics(i);
    provisoire_.noter(person_.size(), provisoire);
    person_.push_back(carrieres.person(i));
    naissance_.push_back(naissance);
    effet_.push_back(effet);
    deces_.push_back(deces);
    debut_activite_.push_back(carriere_longue.debut);
    annee_2023_.push_back(carriere_longue.annee_2023);
    cessation_.push_back(cessation);
    services_.push_back(f.liquidables);
    actifs_.push_back(f.actifs);
    quinze_ans_actifs_.push_back(f.quinze_ans_actifs);
    bonification_.push_back(f.bonification);
    majoration_.push_back(f.majoration);
    enfants_rg_.push_back(carrieres.enfants(i).trimestres);
    eleves_.push_back(f.eleves);
    traitement_.push_back(f.traitement_derniere_annee);
    jours_derniere_annee_.push_back(f.jours_derniere_annee);
    carrieres.pour_chaque_ligne(
        i, [&](Year annee, Cents spc, Trimestres cotises, Trimestres assimiles, Trimestres publics, Trimestres avpf) {
            lignes_.ajouter(annee, spc, cotises, assimiles, publics, avpf);
        });
    offsets_.push_back(static_cast<std::uint32_t>(lignes_.size()));
    carrieres.pour_chaque_annee_de_services(i, [&](Year annee, Cents traitement, Jours jours) {
        annee_services_.push_back(annee);
        traitement_services_.push_back(traitement);
        jours_services_.push_back(jours);
    });
    offsets_services_.push_back(static_cast<std::uint32_t>(annee_services_.size()));
}

void LotLiquidationFp::ajouter_sans_carriere(PersonId p, Date naissance, Date effet, Jours actifs,
                                             std::optional<Date> quinze_ans_actifs) {
    person_.push_back(p);
    naissance_.push_back(naissance);
    effet_.push_back(effet);
    deces_.push_back(std::nullopt);
    debut_activite_.push_back(std::nullopt);
    annee_2023_.push_back(std::nullopt);
    cessation_.push_back(effet);
    services_.push_back(actifs);
    actifs_.push_back(actifs);
    quinze_ans_actifs_.push_back(quinze_ans_actifs);
    bonification_.push_back(Trimestres{0});
    majoration_.push_back(Trimestres{0});
    enfants_rg_.push_back(Trimestres{0});
    eleves_.push_back(NombreEnfants{0});
    traitement_.push_back(Cents{0});
    jours_derniere_annee_.push_back(Jours{1});
    offsets_.push_back(static_cast<std::uint32_t>(lignes_.size()));
    annee_services_.push_back(year_of(effet));
    traitement_services_.push_back(Cents{0});
    jours_services_.push_back(Jours{1});
    offsets_services_.push_back(static_cast<std::uint32_t>(annee_services_.size()));
}

BatchResult LotLiquidationFp::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    statut_.assign(n, StatutLiquidation::DroitNonOuvert);
    ouverture_.assign(n, Date{});
    for (std::vector<Trimestres>* c : {&duree_requise_, &liquidables_, &duree_assurance_, &decote_, &surcote_}) {
        c->assign(n, Trimestres{0});
    }
    for (std::vector<Cents>* c : {&pension_, &base_, &montant_surcote_, &base_sans_decote_, &minimum_garanti_,
                                  &traitement_mensuel_}) {
        c->assign(n, Cents{0});
    }
    if (n == 0) {
        return {};
    }
    constexpr std::size_t kTaille = kTrancheCatala;
    offsets_par_tranche(offsets_, kTaille, offsets_tranches_);
    offsets_par_tranche(offsets_services_, kTaille, offsets_services_tranches_);
    const QuotitesProgressives provisoire = provisoire_.vue(n);
    return par_tranches(n, kTaille, [&](std::size_t debut, std::size_t fin) {
        const std::size_t m = fin - debut;
        const auto in = [&](const auto& v) { return std::span{v}.subspan(debut, m); };
        const auto out = [&](auto& v) { return std::span{v}.subspan(debut, m); };
        const std::size_t premiere = offsets_[debut];
        const std::size_t lignes = offsets_[fin] - premiere;
        const auto offsets = [&](const std::vector<std::uint32_t>& o) {
            return std::span<const std::uint32_t>{o}.subspan(debut + debut / kTaille, m + 1);
        };
        const auto services = [&](const auto& v) {
            return std::span{v}.subspan(offsets_services_[debut], offsets_services_[fin] - offsets_services_[debut]);
        };
        return ctx.backend.liquidation_fp(
            LiquidationFpIn{in(person_), in(naissance_), in(effet_), in(deces_), in(cessation_), in(services_),
                            in(actifs_), in(bonification_), in(majoration_), in(enfants_rg_), in(eleves_), in(traitement_),
                            in(jours_derniere_annee_), CarriereLongueIn{in(debut_activite_), in(annee_2023_)},
                            lignes_.vue(offsets(offsets_tranches_), premiere, lignes),
                            TraitementsFp{offsets(offsets_services_tranches_), services(annee_services_),
                                          services(traitement_services_), services(jours_services_)},
                            provisoire.empty() ? provisoire : provisoire.subspan(debut, m), in(quinze_ans_actifs_)},
            LiquidationFpOut{out(statut_), out(ouverture_), out(duree_requise_), out(liquidables_),
                             out(duree_assurance_), out(decote_), out(surcote_), out(pension_), out(base_),
                             out(montant_surcote_), out(base_sans_decote_), out(minimum_garanti_),
                             out(traitement_mensuel_)});
    });
}

}  // namespace microsim::legislation
