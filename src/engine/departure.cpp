#include "microsim/engine/departure.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/table/group_index.hpp"

#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace microsim {

using namespace legislation;

namespace {

using V = View<TauxPlein::access>;

/// Journalise les échecs d'un lot et retire les personnes concernées.
template <class Lot>
void record(V v, Year year, const BatchResult& r, const Lot& lot, std::vector<unsigned char>& removed) {
    if (r) {
        return;
    }
    for (const LegislationFailure& f : r.error()) {
        if (f.person.is_valid() && f.person.value() < removed.size()) {
            removed[f.person.value()] = 1;
        } else {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                removed[lot.person(i).value()] = 1;
            }
        }
        v.append<LegislationLog>(Field<legislation_log::Year>{year}, Field<legislation_log::Person>{f.person},
                                 Field<legislation_log::Call>{LegislationCall::Planification},
                                 Field<legislation_log::Error>{f.error});
    }
}

}  // namespace

void TauxPlein::run(View<access> v, const YearContext& yctx) const noexcept {
    const ContexteRg& ctx = *ctx_;
    const Year t = yctx.year;
    const Year annee = t + std::chrono::years{1};
    const Date debut = first_day_of(annee);
    const Date fin = first_day_of(annee + std::chrono::years{1});
    const std::size_t n = v.read<persons::BirthDate>().size();

    auto planned = v.write<persons::PlannedRetirement>();
    for (const PersonId p : v.rows<Persons>()) {
        planned[p] = std::nullopt;
    }

    // Candidats.
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const auto ep_groups = GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), n);
    const EpisodeColumns ep{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(),
                            v.read<episodes::Wage>()};
    std::vector<PersonId> remaining;
    for (const PersonId p : v.rows<Persons>()) {
        const auto eps = ep_groups[p];
        if (!death[p] && !eps.empty() && ep.state[eps.back()] != EpisodeState::Retirement &&
            add_years(birth[p], params_->age_examen) < fin) {
            remaining.push_back(p);
        }
    }
    if (remaining.empty()) {
        return;
    }

    std::vector<unsigned char> candidats(n, 0);
    for (const PersonId p : remaining) {
        candidats[p.value()] = 1;
    }
    const auto dr_groups =
        GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), std::move(candidats));
    const DroitsRgColumns dr{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
                             v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>()};

    constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
    std::vector<unsigned char> removed(n, 0);
    std::vector<std::size_t> projected;  // indice dans le lot d'acquisition, par candidat restant
    LotAcquisitionRg acq;
    const FamillesRg familles{FamillesColumns{v.read<persons::Sex>(), birth, death, v.read<filiations::Parent>(),
                                               v.read<filiations::Child>(), v.read<filiations::Upbringing>()}};
    LotEnfantsRg enfants;
    LotLiquidationRg liq;
    // Essai à la date d pour tous les candidats restants ; `taux_plein[i]` en sortie.
    std::vector<unsigned char> taux_plein;
    const auto essai = [&](Date d) {
        acq.commencer(ctx, annee);
        projected.assign(remaining.size(), kNone);
        // Compte arrêté au trimestre civil de d : rien de t+1 pour un effet de
        // janvier à mars.
        const Fenetre retenue{debut, arret_du_compte(d)};
        if (retenue.fin > debut) {
            for (std::size_t i = 0; i < remaining.size(); ++i) {
                const PersonId p = remaining[i];
                const BilanAnnuel b = bilan(ep, episodes_depuis(ep, ep_groups[p], debut), retenue);
                if (b.actif()) {
                    projected[i] = acq.size();
                    acq.ajouter(p, b);
                }
            }
            record(v, t, acq.executer(ctx), acq, removed);
        }
        enfants.clear();
        for (const PersonId p : remaining) {
            enfants.ajouter(familles, p, d);
        }
        record(v, t, enfants.executer(ctx), enfants, removed);
        liq.clear();
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            const PersonId p = remaining[i];
            if (removed[p.value()] != 0) {
                continue;
            }
            liq.ouvrir(p, birth[p], d, enfants.total(i));
            liq.carriere(dr, dr_groups[p]);
            if (const std::size_t k = projected[i]; k != kNone) {
                liq.ligne(annee, acq.salaire_porte_au_compte(k), acq.trimestres_cotises(k),
                          acq.trimestres_assimiles(k));
            }
            liq.fermer();
        }
        record(v, t, liq.executer(ctx), liq, removed);
        taux_plein.assign(n, 0);
        for (std::size_t i = 0; i < liq.size(); ++i) {
            const PersonId p = liq.person(i);
            taux_plein[p.value()] = removed[p.value()] == 0 && liq.statut(i) == StatutLiquidation::Liquidee &&
                                            liq.trimestres_decote(i) == Trimestres{0}
                                        ? 1
                                        : 0;
        }
    };

    // 1. Décembre : qui n'y a pas le taux plein ne part pas cette année (propriété P).
    const Date december = first_of_month_plus(debut, std::chrono::months{11});
    essai(december);
    std::erase_if(remaining, [&](PersonId p) { return removed[p.value()] != 0 || taux_plein[p.value()] == 0; });

    // 2. Janvier à novembre : premier mois qui convient.
    for (int m = 0; m < 11 && !remaining.empty(); ++m) {
        const Date d = first_of_month_plus(debut, std::chrono::months{m});
        essai(d);
        for (const PersonId p : remaining) {
            // Une transition tirée le 31 décembre ouvre un épisode au 1er janvier :
            // partir ce jour-là le laisserait vide.
            const bool situation_commencee = ep.start[ep_groups[p].back()] < d;
            if (removed[p.value()] == 0 && taux_plein[p.value()] != 0 && situation_commencee) {
                planned[p] = d;
                removed[p.value()] = 1;
            }
        }
        std::erase_if(remaining, [&](PersonId p) { return removed[p.value()] != 0; });
    }
    for (const PersonId p : remaining) {
        planned[p] = december;
    }
}

DepartureSlot make_departure(const DepartureParams& params, const ContexteRg& ctx) noexcept {
    // Sans default : une nouvelle valeur de DepartureModule sans variante ne compile pas.
    switch (params.module) {
        case DepartureModule::TauxPlein: return DepartureSlot{TauxPlein{params, ctx}};
    }
    std::unreachable();
}

}  // namespace microsim
