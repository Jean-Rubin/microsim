#include "microsim/legislation/carriere_longue.hpp"

#include "regles_carriere_longue.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/fonction_publique.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>

namespace microsim::legislation {

namespace {

constexpr Date kDernierEffet = detail::jour(2023, 8, 1);

/// Lignes d'avant 2023, qui sont les premières : les lignes suivent les années.
template <class Id>
std::span<const Id> avant_2023(ColumnView<const Year, Id> annee, std::span<const Id> rows) {
    const auto fin = std::ranges::lower_bound(rows, detail::kAnneeReforme2023, {}, [&](Id r) { return annee[r]; });
    return rows.first(static_cast<std::size_t>(std::distance(rows.begin(), fin)));
}

}  // namespace

BatchResult CarrieresLongues::compter_2023(const ContexteRg& ctx, std::span<const DemandeCarriereLongue> demandes) {
    annee_2023_.clear();
    std::vector<DemandeCarriereLongue> retenues;
    for (const DemandeCarriereLongue& d : demandes) {
        if (debut_[d.person] && detail::clause_de_sauvegarde(naissance_[d.person], d.effet)) {
            retenues.push_back(d);
        }
    }
    if (retenues.empty()) {
        return {};
    }
    const auto [premiere, derniere] = std::ranges::minmax(retenues, {}, &DemandeCarriereLongue::person);
    premiere_2023_ = premiere.person.value();
    annee_2023_.resize(std::size_t{derniere.person.value()} - premiere_2023_ + 1);
    const Date debut = first_day_of(detail::kAnneeReforme2023);
    const auto episodes = [&](PersonId p) { return episodes_depuis(publics_->ep, publics_->episodes_de[p], debut); };
    // Rien après le départ : celui que la demande donne, qui peut n'être que planifié, ou celui
    // qui a eu lieu.
    const auto fenetre = [&](const DemandeCarriereLongue& d, Date fin) {
        const Fenetre f = avant_le_depart({debut, publics_->effet_public(d.person, fin)}, d.depart);
        return Fenetre{debut, std::max(debut, f.fin)};
    };
    const auto jusqu_a = [&](const DemandeCarriereLongue& d, Date fin) {
        return bilan(publics_->ep, episodes(d.person), fenetre(d, fin));
    };

    // 1. Acquisition de 2023, dans chaque régime.
    LotAcquisitionRg prives;
    prives.commencer(ctx, detail::kAnneeReforme2023);
    LotAcquisitionFp services;
    services.commencer(ctx, detail::kAnneeReforme2023);
    for (const DemandeCarriereLongue& d : retenues) {
        const Fenetre compte = fenetre(d, arret_du_compte(kDernierEffet));
        prives.ajouter(d.person, bilan(publics_->ep, episodes(d.person), compte), kDernierEffet,
                       mois_avpf(ctx, *familles_, d.person, publics_->ep, publics_->episodes_de[d.person], compte),
                       trimestres_invalidite(*familles_, d.person, publics_->ep, publics_->episodes_de[d.person], compte));
        if (const BilanAnnuel b = jusqu_a(d, kDernierEffet); acquiert_fonction_publique(b)) {
            // Le versant ne change que des montants, que personne ne lit ici.
            const VersantFp versant = publics_->versant[d.person].value_or(VersantFp::Etat);
            services.ajouter(d.person, versant, part_des_primes(ctx, publics_->ep, d.person, versant), b);
        }
    }
    std::vector<LegislationFailure> echecs;
    const auto noter = [&](BatchResult r) {
        if (!r) {
            echecs.insert(echecs.end(), r.error().begin(), r.error().end());
        }
    };
    noter(prives.executer(ctx));
    noter(services.executer(ctx));

    // 2. Carrière effective au 1er août : services rétablis au régime général, ou non.
    LotCarrieresRg carrieres{*familles_, dr_};
    std::size_t k = 0;
    for (std::size_t i = 0; i < retenues.size(); ++i) {
        const PersonId p = retenues[i].person;
        const Date effet = std::min(kDernierEffet, retenues[i].depart.value_or(kDernierEffet));
        carrieres.ouvrir(p, kDernierEffet, avant_2023(dr_.annee, (*droits_de_)[p]));
        carrieres.ligne_rg(detail::kAnneeReforme2023, prives.salaire_porte_au_compte(i), prives.trimestres_cotises(i),
                           prives.trimestres_assimiles(i), prives.trimestres_avpf(i));
        const std::optional<Date> recrutement = date_de_recrutement(publics_->ep, publics_->episodes_de[p]);
        const DatesPubliques dates{recrutement.value_or(effet), publics_->effet_public(p, effet),
                                   publics_->radiation(p, effet)};
        if (recrutement && *recrutement < kDernierEffet) {
            carrieres.services(dates, publics_->fp, avant_2023(publics_->fp.annee, publics_->lignes_de[p]));
        }
        if (k < services.size() && services.person(k) == p) {
            carrieres.services(dates, detail::kAnneeReforme2023, services.services(k));
            ++k;
        }
    }
    noter(carrieres.executer(ctx));
    if (!echecs.empty()) {
        annee_2023_.clear();
        return std::unexpected(std::move(echecs));
    }
    for (std::size_t i = 0; i < retenues.size(); ++i) {
        carrieres.pour_chaque_ligne(
            i, [&](Year annee, Cents, Trimestres cotises, Trimestres assimiles, Trimestres publics, Trimestres avpf) {
                if (annee == detail::kAnneeReforme2023) {
                    annee_2023_[retenues[i].person.value() - premiere_2023_] = TrimestresAnnee{cotises + publics, assimiles, avpf};
                }
            });
    }
    return {};
}

}  // namespace microsim::legislation
