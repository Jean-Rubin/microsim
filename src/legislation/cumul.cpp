#include "microsim/legislation/cumul.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "tranche_cumul.hpp"
#include "tranches.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace microsim::legislation {

namespace {

/// Épisodes commencés après le départ et encore ouverts au 1er janvier de l'année, ou après.
[[nodiscard]] std::span<const EpisodeId> apres_le_depart(const EpisodeColumns& ep, std::span<const EpisodeId> eps,
                                                         Date depart, Year annee) noexcept {
    std::span<const EpisodeId> r = episodes_depuis(ep, eps, first_day_of(annee));
    while (!r.empty() && ep.start[r.front()] < depart) {
        r = r.subspan(1);
    }
    return r;
}

}  // namespace

bool travaille_apres_le_depart(const EpisodeColumns& ep, std::span<const EpisodeId> eps, Date depart,
                               Year annee) noexcept {
    const Date fin = annee_civile(annee).fin;
    return std::ranges::any_of(apres_le_depart(ep, eps, depart, annee),
                               [&](EpisodeId e) { return is_employment(ep.state[e]) && ep.start[e] < fin; });
}

RevenusMensuels revenus_mensuels_du_retraite(const EpisodeColumns& ep, std::span<const EpisodeId> eps, Date depart,
                                             Year annee, double indice_salaire) {
    const std::span<const EpisodeId> suite = apres_le_depart(ep, eps, depart, annee);
    const Date debut = first_day_of(annee);
    RevenusMensuels out{};
    // Différences de cumuls depuis janvier : la somme des mois est le revenu de l'année.
    Cents cumul{0};
    for (std::size_t m = 0; m < out.size(); ++m) {
        const Date fin = first_of_month_plus(debut, std::chrono::months{static_cast<int>(m) + 1});
        const Cents jusque_la = revenus_d_activite(bilan(ep, suite, Fenetre{debut, fin}), indice_salaire);
        out[m] = jusque_la - cumul;
        cumul = jusque_la;
    }
    return out;
}

RetraiteEnEmploi retraite_en_emploi(PersonId p, Date depart, std::optional<Date> deces,
                                    const PensionsPropresRg& propres, const FaitsDroitsPropres& faits) {
    RetraiteEnEmploi r{.person = p,
                       .naissance = faits.birth[p],
                       .deces = deces,
                       .depart = depart,
                       .pensions = {},
                       .trimestres_manquants = Trimestres{0}};
    const PensionPropreFp* publique = propres.publique(p);
    const PensionPropreRg* rg = propres.de(p);
    if (publique != nullptr) {
        r.pensions[PensionPropre::Publique] = {EtatPension::Prise, publique->effet, publique->montants.total};
        r.trimestres_manquants = publique->manquants;
    }
    if (rg != nullptr) {
        r.pensions[PensionPropre::RegimeGeneral] = {EtatPension::Prise, rg->effet, rg->montants.total};
        r.trimestres_manquants =
            publique != nullptr ? std::min(publique->manquants, rg->manquants) : rg->manquants;
        if (rg->agirc_arrco.total > Cents{0}) {
            r.pensions[PensionPropre::AgircArrco] = {EtatPension::Prise, rg->effet, rg->agirc_arrco.total};
        }
    } else if (affilie_au_rg(faits.dr, faits.droits_de[p])) {
        r.pensions[PensionPropre::RegimeGeneral].etat = EtatPension::NonDemandee;
        if (points_acquis(faits.aa, faits.points_de[p]).total() > CentiPoints{0}) {
            r.pensions[PensionPropre::AgircArrco].etat = EtatPension::NonDemandee;
        }
    }
    if (const PrestationPropreRafp* rafp = propres.rafp(p); rafp != nullptr && rafp->rente > Cents{0}) {
        r.pensions[PensionPropre::Rafp] = {EtatPension::Prise, rafp->effet, rafp->rente};
    }
    return r;
}

void LotCumul::commencer(const ContexteRg& ctx, Year annee) {
    *this = LotCumul{};
    annee_ = annee;
    indices_ = ctx.indices;
    couvert_ = ctx.indices->couvre(annee);
    indice_salaire_ = couvert_ ? ctx.indices->salaire(annee) : 1.0;
}

Coefficient LotCumul::revalorisation(Year annee_salaire) {
    // Rapport des prix, au millième : proche des coefficients publiés des salaires portés au compte,
    // sans leur être égal (EAD-015).
    const std::chrono::years un{1};
    if (annee_salaire >= annee_) {
        return Coefficient{1000};
    }
    if (!indices_->couvre(annee_salaire - un) || !indices_->couvre(annee_ - un)) {
        couvert_ = false;
        return Coefficient{1000};
    }
    return Coefficient{static_cast<Coefficient::rep>(
        std::llround(1000.0 * (indices_->prix(annee_ - un) / indices_->prix(annee_salaire - un))))};
}

void LotCumul::ajouter(const RetraiteEnEmploi& r, const EpisodeColumns& ep, std::span<const EpisodeId> eps) {
    const Date fin = annee_civile(annee_).fin;
    const auto prise = [&](PensionPropre p) {
        return r.pensions[p].etat == EtatPension::Prise && r.pensions[p].effet < fin;
    };
    if ((!prise(PensionPropre::Publique) && !prise(PensionPropre::RegimeGeneral)) ||
        !travaille_apres_le_depart(ep, eps, r.depart, annee_)) {
        return;
    }
    person_.push_back(r.person);
    naissance_.push_back(r.naissance);
    deces_.push_back(r.deces);
    manquants_.push_back(r.trimestres_manquants);
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        PensionDuRetraite x = r.pensions.valeurs[p];
        if (x.etat == EtatPension::Prise && x.effet >= fin) {
            x = {p == static_cast<std::size_t>(PensionPropre::Rafp) ? EtatPension::SansDroit
                                                                    : EtatPension::NonDemandee};
        }
        if (x.etat != EtatPension::Prise) {
            x.effet = Date{};
            x.montant = Cents{0};
        }
        pensions_.valeurs[p].etat.push_back(x.etat);
        pensions_.valeurs[p].effet.push_back(x.effet);
        pensions_.valeurs[p].montant.push_back(x.montant);
    }
    for (const EpisodeId e : apres_le_depart(ep, eps, r.depart, annee_)) {
        if (is_employment(ep.state[e]) && ep.start[e] < fin) {
            emploi_debut_.push_back(ep.start[e]);
            emploi_fin_.push_back(ep.end[e]);
        }
    }
    emplois_offsets_.push_back(static_cast<std::uint32_t>(emploi_debut_.size()));
    revenus_.push_back(revenus_mensuels_du_retraite(ep, eps, r.depart, annee_, indice_salaire_));

    Cents dernier{0};
    Coefficient coefficient{1000};
    const auto avant = std::ranges::find_if(eps.rbegin(), eps.rend(), [&](EpisodeId e) {
        return is_employment(ep.state[e]) && ep.start[e] < r.depart;
    });
    if (avant != eps.rend()) {
        const std::optional<Date>& terme = ep.end[*avant];
        const Year annee_salaire = year_of((terme ? std::min(*terme, r.depart) : r.depart) - std::chrono::days{1});
        coefficient = revalorisation(annee_salaire);
        if (indices_->couvre(annee_salaire)) {
            const double temps_complet = static_cast<double>(kTempsPlein.value()) / ep.quotite[*avant].value();
            dernier = macro::en_euros_courants(salaire_annuel(ep, *avant, annee_salaire),
                                               indices_->salaire(annee_salaire) * temps_complet / 12.0);
        } else {
            couvert_ = false;
        }
    }
    dernier_salaire_.push_back(dernier);
    coefficient_.push_back(coefficient);
    const std::optional<EpisodeId> progressive = emploi_progressif(ep, eps, r.depart);
    progressive_.push_back(progressive ? std::optional{ep.start[*progressive]} : std::nullopt);
}

BatchResult LotCumul::executer(const ContexteRg& ctx) {
    const std::size_t n = person_.size();
    regle_.assign(n, RegleCumul::Anciennes);
    integral_.assign(n, std::nullopt);
    suspendus_.assign(n, MoisCivils{});
    for (Colonnes& c : pensions_.valeurs) {
        c.reduction.assign(n, Cents{0});
        c.suspension.assign(n, Cents{0});
    }
    if (n == 0) {
        return {};
    }
    if (!couvert_) {
        return echec_du_lot(person_, LegislationError::MissingBareme);
    }
    CumulIn in{.person = person_,
               .date_naissance = naissance_,
               .date_deces = deces_,
               .pensions = {},
               .emplois = {.offsets = emplois_offsets_, .debut = emploi_debut_, .fin = emploi_fin_},
               .revenus = revenus_,
               .trimestres_manquants = manquants_,
               .dernier_salaire = dernier_salaire_,
               .coefficient_dernier_salaire = coefficient_,
               .effet_retraite_progressive = progressive_};
    CumulOut out{.regle = regle_,
                 .date_cumul_integral = integral_,
                 .reductions = {},
                 .suspensions = {},
                 .mois_suspendus = suspendus_};
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        Colonnes& c = pensions_.valeurs[p];
        in.pensions.valeurs[p] = {c.etat, c.effet, c.montant};
        out.reductions.valeurs[p] = c.reduction;
        out.suspensions.valeurs[p] = c.suspension;
    }
    std::vector<std::uint32_t> offsets;
    offsets_par_tranche(emplois_offsets_, kTrancheCatala, offsets);
    return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
        const auto locaux =
            std::span<const std::uint32_t>{offsets}.subspan(debut + debut / kTrancheCatala, fin - debut + 1);
        return ctx.backend.cumul(annee_, detail::tranche(in, debut, fin, locaux), detail::tranche(out, debut, fin));
    });
}

ResultatCumul LotCumul::resultat(std::size_t i) const {
    ResultatCumul r{.regle = regle_[i],
                    .revenu = Cents{0},
                    .reductions = {},
                    .suspensions = {},
                    .mois_suspendus = suspendus_[i],
                    .cumul_integral = integral_[i]};
    for (const Cents c : revenus_[i]) {
        r.revenu += c;
    }
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        r.reductions.valeurs[p] = pensions_.valeurs[p].reduction[i];
        r.suspensions.valeurs[p] = pensions_.valeurs[p].suspension[i];
    }
    return r;
}

}  // namespace microsim::legislation
