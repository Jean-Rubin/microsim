#include "microsim/legislation/module_rg.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/cumul.hpp"
#include "microsim/legislation/debut_activite.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/nouvelle_pension.hpp"
#include "microsim/legislation/progressive.hpp"
#include "microsim/legislation/rafp.hpp"
#include "microsim/legislation/reversion_agirc_arrco.hpp"
#include "microsim/legislation/reversion_publique.hpp"
#include "microsim/legislation/reversion_rg.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace microsim::legislation {

namespace {

using V = View<LegislationRg::access>;

void log_failure(V v, Year year, PersonId p, LegislationCall call, LegislationError e) {
    v.append<LegislationLog>(Field<legislation_log::Year>{year}, Field<legislation_log::Person>{p},
                             Field<legislation_log::Call>{call}, Field<legislation_log::Error>{e});
}

/// Journalise les échecs d'un lot et les marque dans `failed` (indexé par
/// personne). Un échec sans personne (lot entier) marque tout le lot.
template <class Lot>
void record(V v, Year year, LegislationCall call, const BatchResult& r, const Lot& lot,
            std::vector<unsigned char>& failed) {
    if (r) {
        return;
    }
    for (const LegislationFailure& f : r.error()) {
        if (f.person.is_valid() && f.person.value() < failed.size()) {
            failed[f.person.value()] = 1;
            log_failure(v, year, f.person, call, f.error);
        } else {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                failed[lot.person(i).value()] = 1;
            }
            log_failure(v, year, f.person, call, f.error);
        }
    }
}

/// Personnes dont la réversion de t lit la carrière (`FaitsReversion::droits_de`) : les
/// deux partenaires d'une union quand l'un meurt en t (dossiers à ouvrir), les
/// bénéficiaires des dossiers (droits propres à demander) et, tant que le droit est en
/// attente, leurs défunts (assurés morts sans pension). Un oubli est arrêté par l'assertion de GroupIndex.
std::vector<unsigned char> carrieres_de_la_reversion(V v, Year t) {
    const auto death = v.read<persons::DeathDate>();
    std::vector<unsigned char> lues(death.size(), 0);
    const auto meurt = [&](PersonId p) { return death[p] && year_of(*death[p]) == t; };
    for (const UnionId u : v.rows<Unions>()) {
        const PersonId a = v.read<unions::PartnerA>()[u];
        const PersonId b = v.read<unions::PartnerB>()[u];
        if (meurt(a) || meurt(b)) {
            lues[a.value()] = 1;
            lues[b.value()] = 1;
        }
    }
    for (const DroitsReversionId r : v.rows<DroitsReversion>()) {
        const PersonId p = v.read<droits_reversion::Person>()[r];
        if (vivant_le(death[p], first_day_of(t))) {
            // Les réversions publiques n'examinent aucun droit propre du bénéficiaire.
            if (v.read<droits_reversion::Regime>()[r] == Regime::Rg) {
                lues[p.value()] = 1;
            }
            if (v.read<droits_reversion::Etat>()[r] == EtatDroitReversion::EnAttente) {
                lues[v.read<droits_reversion::Origin>()[r].value()] = 1;
            }
        }
    }
    return lues;
}

DroitsFpColumns colonnes_fp(V v) {
    return {v.read<droits_fp::Year>(), v.read<droits_fp::Traitement>(), v.read<droits_fp::JoursSedentaires>(),
            v.read<droits_fp::JoursActifs>(), v.read<droits_fp::Trimestres>(), v.read<droits_fp::TraitementTempsPlein>(),
                           v.read<droits_fp::JoursLiquidables>()};
}

/// Fraction de retraite progressive close en t, et son montant jusque-là.
struct FractionClose {
    PensionId ligne;
    Cents servie;
};

/// Pensions de droit propre de chaque personne, aux montants de t : celles qui prennent effet en
/// t en font partie.
PensionsPropresRg pensions_propres(V v, Year t, std::size_t n, std::span<const FractionClose> closes) {
    PensionsPropresRg propres{n};
    const Date jan1 = first_day_of(t);
    const auto fin = v.read<pensions::End>();
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto kind = v.read<pensions::Kind>();
    const auto start = v.read<pensions::Start>();
    const auto amount = v.read<pensions::MonthlyAmount>();
    const auto base = v.read<pensions::BaseAmount>();
    const auto surcote = v.read<pensions::SurcoteAmount>();
    const auto base_taux_plein = v.read<pensions::BaseAmountTauxPlein>();
    const auto minimum = v.read<pensions::MinimumAmount>();
    const auto manquants = v.read<pensions::TrimestresManquants>();
    for (const PensionId r : v.rows<Pensions>()) {
        switch (kind[r]) {
            case PensionKind::DroitPropre: break;
            case PensionKind::Reversion:
            case PensionKind::ReversionNouvelle: continue;
            case PensionKind::NouvellePension:
                if (regime[r] == Regime::Rg) {
                    propres.ajouter_nouvelle(person[r], {start[r], amount[r]});
                } else {
                    propres.ajouter_nouvelle_agirc_arrco(person[r], {start[r], amount[r]});
                }
                continue;
            case PensionKind::Progressive:
                propres.ajouter_fraction(person[r], {start[r], fin[r], amount[r]});
                continue;
        }
        switch (regime[r]) {
            case Regime::Rg:
                propres.ajouter(person[r], PensionPropreRg{.effet = start[r],
                                                           .montants = {amount[r], base[r], surcote[r],
                                                                        base_taux_plein[r], minimum[r]},
                                                           .manquants = manquants[r]});
                break;
            case Regime::AgircArrco:
                // Sa ligne suit celle du régime général, à la même date d'effet.
                propres.ajouter_agirc_arrco(person[r], MontantsAgircArrco{amount[r], base[r], base_taux_plein[r]});
                break;
            case Regime::Sre:
            case Regime::Cnracl:
                propres.ajouter_publique(person[r],
                                         {start[r],
                                          {amount[r], base[r], surcote[r], base_taux_plein[r], minimum[r]},
                                          manquants[r]});
                break;
            case Regime::Rafp: propres.ajouter_rafp(person[r], {start[r], amount[r]}); break;
        }
    }
    for (const FractionClose& x : closes) {
        if (*fin[x.ligne] > jan1) {
            propres.ajouter_fraction(person[x.ligne], {start[x.ligne], fin[x.ligne], x.servie});
        }
    }
    return propres;
}

/// Majoration exceptionnelle de septembre 2023, ajoutée aux pensions du régime général servies à la
/// fin de l'année (EAD-070).
void majorer_pensions_de_2023(V v, const ContexteRg& ctx, Year t, const FaitsDroitsPropres& faits,
                              const PensionsPropresRg& propres) {
    const auto person = v.read<pensions::Person>();
    const auto death = v.read<persons::DeathDate>();
    std::vector<PensionId> lignes;
    std::vector<PensionsDe2023> demandes;
    for (const PensionId r : v.rows<Pensions>()) {
        const PersonId p = person[r];
        if (v.read<pensions::Regime>()[r] == Regime::Rg && v.read<pensions::Kind>()[r] == PensionKind::DroitPropre &&
            vivant_le(death[p], first_day_of(t + std::chrono::years{1}))) {
            lignes.push_back(r);
            demandes.push_back(pensions_de_2023(p, propres));
        }
    }
    std::vector<EchecLiquidation> echecs;
    const std::vector<Cents> majorations = majorations_exceptionnelles(ctx, faits, demandes, echecs);
    for (const EchecLiquidation& e : echecs) {
        log_failure(v, t, e.echec.person, e.appel, e.echec.error);
    }
    for (std::size_t i = 0; i < lignes.size(); ++i) {
        v.write<pensions::MajorationExceptionnelle>()[lignes[i]] = majorations[i];
        v.write<pensions::MonthlyAmount>()[lignes[i]] += majorations[i];
        v.write<pensions::MinimumAmount>()[lignes[i]] += majorations[i];
    }
}

/// Mois de suspension d'un cumul, en t et en décembre t−1.
void ajouter_suspensions(V v, Year t, PensionsPropresRg& propres) {
    const auto person = v.read<reductions_cumul::Person>();
    const auto annee = v.read<reductions_cumul::Year>();
    const auto mois = v.read<reductions_cumul::MoisSuspendus>();
    std::map<PersonId, std::pair<MoisCivils, bool>> suspendues;
    for (const ReductionCumulId r : v.rows<ReductionsCumul>()) {
        if (mois[r].vide()) {
            continue;
        }
        if (annee[r] == t) {
            suspendues[person[r]].first = mois[r];
        } else if (annee[r] == t - std::chrono::years{1}) {
            suspendues[person[r]].second = mois[r].contient(std::chrono::December);
        }
    }
    for (const auto& [p, x] : suspendues) {
        propres.suspendre(p, x.first, x.second);
    }
}

/// Personne en cumul intégral, et le jour où il commence.
using CumulIntegral = std::pair<PersonId, Date>;

/// Réduction des pensions de t des retraités qui y travaillent (3), aux montants de t. Un échec
/// est journalisé et n'ajoute aucune ligne. Rend ceux d'entre eux qui sont, ou seront, en cumul
/// intégral.
std::vector<CumulIntegral> reduction_du_cumul(V v, const ContexteRg& ctx, Year t, std::span<const PersonId> en_emploi,
                        const EpisodeColumns& ep, const GroupIndex<PersonId, EpisodeId>& ep_groups,
                        const FaitsDroitsPropres& droits, const PensionsPropresRg& propres) {
    std::vector<CumulIntegral> integral;
    if (en_emploi.empty()) {
        return integral;
    }
    const auto death = v.read<persons::DeathDate>();
    const auto depart = v.read<persons::DateDepart>();
    LotCumul lot;
    lot.commencer(ctx, t);
    for (const PersonId p : en_emploi) {
        lot.ajouter(retraite_en_emploi(p, *depart[p], death[p], propres, droits), ep, ep_groups[p]);
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::Cumul, lot.executer(ctx), lot, failed);
    for (std::size_t i = 0; i < lot.size(); ++i) {
        if (failed[lot.person(i).value()] != 0) {
            continue;
        }
        const ResultatCumul r = lot.resultat(i);
        v.append<ReductionsCumul>(
            Field<reductions_cumul::Person>{lot.person(i)}, Field<reductions_cumul::Year>{t},
            Field<reductions_cumul::Regle>{r.regle}, Field<reductions_cumul::Revenu>{r.revenu},
            Field<reductions_cumul::ReductionBase>{r.reduction_base()},
            Field<reductions_cumul::ReductionComplementaire>{r.reduction_complementaire()},
            Field<reductions_cumul::SuspensionBase>{r.suspension_base()},
            Field<reductions_cumul::MoisSuspendus>{r.mois_suspendus});
        if (r.cumul_integral) {
            integral.emplace_back(lot.person(i), *r.cumul_integral);
        }
    }
    return integral;
}

/// Droits que l'emploi de t donne en cumul intégral (4) : une ligne DroitsCumul chacun. Un échec
/// est journalisé et n'ajoute aucune ligne.
void droits_en_cumul_integral(V v, const ContexteRg& ctx, Year t, std::span<const CumulIntegral> integral,
                              const EpisodeColumns& ep, const GroupIndex<PersonId, EpisodeId>& ep_groups) {
    if (integral.empty()) {
        return;
    }
    const auto death = v.read<persons::DeathDate>();
    const auto depart = v.read<persons::DateDepart>();
    const auto cumul_de = GroupIndex<PersonId, DroitsCumulId>::from_keys(v.read<droits_cumul::Person>(), death.size());
    LotDroitsCumul lot;
    lot.commencer(ctx, t);
    for (const auto& [p, date] : integral) {
        // Le premier jour des droits désigne l'emploi pour toujours, même si une pension prise
        // depuis (rente de la RAFP) recule la date du cumul intégral.
        const std::span<const DroitsCumulId> acquis = cumul_de[p];
        const Date ouverture = acquis.empty() ? std::max(date, kOuvertureDroitsCumul)
                                              : v.read<droits_cumul::Debut>()[acquis.front()];
        if (const std::optional<EmploiDeCumul> e = emploi_de_cumul(ep, ep_groups[p], *depart[p], ouverture)) {
            lot.ajouter(p, *e, death[p], ep, ep_groups[p]);
        }
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::NouvellePension, lot.executer(ctx), lot, failed);
    for (std::size_t i = 0; i < lot.size(); ++i) {
        if (failed[lot.person(i).value()] != 0) {
            continue;
        }
        const DroitsDeCumul d = lot.droits(i);
        v.append<DroitsCumul>(Field<droits_cumul::Person>{lot.person(i)}, Field<droits_cumul::Year>{t},
                              Field<droits_cumul::Debut>{d.debut},
                              Field<droits_cumul::SalairePorteAuCompte>{d.salaire_porte_au_compte},
                              Field<droits_cumul::TrimestresCotises>{d.trimestres},
                              Field<droits_cumul::Jours>{d.jours}, Field<droits_cumul::Points>{d.points});
    }
}

DroitsCumulColumns colonnes_cumul(V v) {
    return {v.read<droits_cumul::Year>(), v.read<droits_cumul::SalairePorteAuCompte>(),
            v.read<droits_cumul::TrimestresCotises>(), v.read<droits_cumul::Jours>(), v.read<droits_cumul::Points>()};
}

/// Réversion du régime général de l'année t (5) : dossiers lus dans DroitsReversion, avancés d'un an, puis
/// réécrits. Un échec est journalisé et laisse les tables inchangées.
void reversion(V v, const ContexteRg& ctx, Year t, const EpisodeColumns& ep,
               const GroupIndex<PersonId, EpisodeId>& ep_groups,
               const FaitsDroitsPropres& droits, const UnionsColumns& unions,
               const GroupIndex<PersonId, UnionId>& unions_de, const PensionsPropresRg& propres,
               const AutresReversions& autres, std::span<Cents> de_decembre) {
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const std::size_t n = birth.size();

    const FaitsReversion faits{
        .birth = birth,
        .death = death,
        .unions = unions,
        .unions_de = unions_de,
        .ep = ep,
        .episodes_de = ep_groups,
        .dr = droits.dr,
        .droits_de = droits.droits_de,
        .familles = droits.familles,
        .publics = droits.publics,
        .points_rafp = v.read<droits_fp::PointsRafp>()};

    // Dossiers des bénéficiaires vivants au 1er janvier t, avec la ligne de leur pension.
    std::vector<DossierReversion> dossiers;
    std::vector<DroitsReversionId> lignes;
    std::vector<PensionId> servies;
    {
        const auto person = v.read<droits_reversion::Person>();
        const auto origin = v.read<droits_reversion::Origin>();
        const auto pn_de = GroupIndex<PersonId, PensionId>::from_keys(v.read<pensions::Person>(), n);
        const auto pn_regime = v.read<pensions::Regime>();
        const auto pn_kind = v.read<pensions::Kind>();
        const auto pn_origin = v.read<pensions::Origin>();
        const auto regime = v.read<droits_reversion::Regime>();
        const auto nature = v.read<droits_reversion::Kind>();
        for (const DroitsReversionId r : v.rows<DroitsReversion>()) {
            if (regime[r] != Regime::Rg || !vivant_le(death[person[r]], first_day_of(t))) {
                continue;
            }
            DossierReversion d{.beneficiaire = person[r],
                               .defunt = origin[r],
                               .nature = nature[r],
                               .etat = v.read<droits_reversion::Etat>()[r],
                               .date_effet = v.read<droits_reversion::DateEffet>()[r],
                               .date_definitive = v.read<droits_reversion::DateDefinitive>()[r],
                               .enfants_eus = v.read<droits_reversion::EnfantsEus>()[r],
                               .duree_assurance = v.read<droits_reversion::DureeAssurance>()[r],
                               .base = v.read<droits_reversion::BaseAmount>()[r],
                               .surcote = v.read<droits_reversion::SurcoteAmount>()[r],
                               .base_taux_plein = v.read<droits_reversion::BaseAmountTauxPlein>()[r],
                               .montant_reduit = v.read<droits_reversion::MontantReduit>()[r]};
            PensionId pension = PensionId::invalid();
            for (const PensionId q : pn_de[person[r]]) {
                if (pn_regime[q] == Regime::Rg && pn_kind[q] == nature[r] && pn_origin[q] == origin[r]) {
                    pension = q;
                    d.pension = v.read<pensions::MonthlyAmount>()[q];
                    d.montant = v.read<pensions::BaseAmount>()[q];
                }
            }
            dossiers.push_back(d);
            lignes.push_back(r);
            servies.push_back(pension);
        }
    }

    EchecsReversion echecs = ouvrir_dossiers(ctx, faits, propres, t, {}, dossiers);
    if (echecs.empty()) {
        echecs = avancer_dossiers(ctx, faits, propres, autres, t, dossiers);
    }
    if (!echecs.empty()) {
        for (const LegislationFailure& f : echecs) {
            log_failure(v, t, f.person, LegislationCall::Reversion, f.error);
        }
        return;
    }

    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        const DossierReversion& d = dossiers[k];
        de_decembre[d.beneficiaire.value()] += d.pension_de_decembre;
        if (k < lignes.size()) {
            const DroitsReversionId r = lignes[k];
            v.write<droits_reversion::Etat>()[r] = d.etat;
            v.write<droits_reversion::DateEffet>()[r] = d.date_effet;
            v.write<droits_reversion::DateDefinitive>()[r] = d.date_definitive;
            v.write<droits_reversion::EnfantsEus>()[r] = d.enfants_eus;
            v.write<droits_reversion::DureeAssurance>()[r] = d.duree_assurance;
            v.write<droits_reversion::BaseAmount>()[r] = d.base;
            v.write<droits_reversion::SurcoteAmount>()[r] = d.surcote;
            v.write<droits_reversion::BaseAmountTauxPlein>()[r] = d.base_taux_plein;
            v.write<droits_reversion::MontantReduit>()[r] = d.montant_reduit;
            v.write<droits_reversion::ServiAnnee>()[r] = d.servi_annee;
        } else {
            v.append<DroitsReversion>(
                Field<droits_reversion::Person>{d.beneficiaire}, Field<droits_reversion::Origin>{d.defunt},
                Field<droits_reversion::Regime>{Regime::Rg}, Field<droits_reversion::Kind>{d.nature},
                Field<droits_reversion::Etat>{d.etat},
                Field<droits_reversion::DateEffet>{d.date_effet},
                Field<droits_reversion::DateDefinitive>{d.date_definitive},
                Field<droits_reversion::EnfantsEus>{d.enfants_eus},
                Field<droits_reversion::DureeAssurance>{d.duree_assurance}, Field<droits_reversion::BaseAmount>{d.base},
                Field<droits_reversion::SurcoteAmount>{d.surcote},
                Field<droits_reversion::BaseAmountTauxPlein>{d.base_taux_plein},
                Field<droits_reversion::MontantReduit>{d.montant_reduit},
                Field<droits_reversion::ServiAnnee>{d.servi_annee},
                Field<droits_reversion::MajorationAmount>{Cents{0}});
        }
        if (k < servies.size() && servies[k].is_valid()) {
            v.write<pensions::MonthlyAmount>()[servies[k]] = d.pension;
            v.write<pensions::BaseAmount>()[servies[k]] = d.montant;
            v.write<pensions::BaseAmountTauxPlein>()[servies[k]] = d.montant;
        } else if (d.date_effet) {
            v.append<Pensions>(Field<pensions::Person>{d.beneficiaire}, Field<pensions::Regime>{Regime::Rg},
                               Field<pensions::Kind>{d.nature}, Field<pensions::Origin>{d.defunt},
                               Field<pensions::Start>{*d.date_effet}, Field<pensions::MonthlyAmount>{d.pension},
                               Field<pensions::AmountAtStart>{d.pension_a_l_effet},
                               Field<pensions::BaseAmount>{d.montant}, Field<pensions::SurcoteAmount>{Cents{0}},
                               Field<pensions::BaseAmountTauxPlein>{d.montant},
                               Field<pensions::MinimumAmount>{Cents{0}},
                               Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
                               Field<pensions::PointsMajoration>{CentiPoints{0}},
                               Field<pensions::Capital>{Cents{0}}, Field<pensions::TrimestresManquants>{Trimestres{0}},
                               Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{*d.date_effet});
        }
    }
}

/// Réversions de la fonction publique et de la RAFP d'une année, avant leur écriture.
struct ReversionsPubliques {
    PensionsDefunts defunts;
    std::vector<DossierReversionPublique> dossiers;
    std::vector<DroitsReversionId> lignes;  ///< des premiers dossiers ; les autres sont nouveaux
    std::vector<PensionId> servies;         ///< invalide : droit en attente ou perdu
    RentesReversion rentes{};               ///< de l'année, ressources de la réversion du régime général
    bool echec = false;                     ///< journalisé : rien à écrire, et l'exécution s'arrête
};

bool journaliser(V v, Year t, std::span<const EchecLiquidation> echecs) {
    for (const EchecLiquidation& e : echecs) {
        log_failure(v, t, e.echec.person, e.appel, e.echec.error);
    }
    return !echecs.empty();
}

/// Réversions de la fonction publique et de la RAFP de l'année t (5) : dossiers lus dans
/// DroitsReversion et Pensions, puis avancés d'un an.
ReversionsPubliques reversion_publique(V v, const ContexteRg& ctx, Year t, const FaitsMariages& mariages,
                                   const FaitsDroitsPropres& droits) {
    const Date jan1 = first_day_of(t);
    ReversionsPubliques resultat{.defunts = PensionsDefunts{mariages.birth.size()}, .dossiers = {}, .lignes = {}, .servies = {}};
    PensionsDefunts& defunts = resultat.defunts;
    std::vector<PensionId> reversions;
    {
        const auto person = v.read<pensions::Person>();
        const auto regime = v.read<pensions::Regime>();
        const auto kind = v.read<pensions::Kind>();
        const auto amount = v.read<pensions::MonthlyAmount>();
        const auto start = v.read<pensions::Start>();
        for (const PensionId r : v.rows<Pensions>()) {
            if (regime[r] != Regime::Rafp && !is_public_base(regime[r])) {
                continue;
            }
            if (kind[r] == PensionKind::Reversion) {
                reversions.push_back(r);
            } else if (kind[r] != PensionKind::DroitPropre || !mariages.death[person[r]]) {
                // Mort pendant une retraite progressive : sa réversion est celle d'un actif.
                continue;
            } else if (regime[r] == Regime::Rafp) {
                defunts.ajouter(person[r], PensionsDefunts::Rafp{v.read<pensions::Points>()[r],
                                                                 v.read<pensions::Coefficient>()[r],
                                                                 v.read<pensions::Capital>()[r]});
            } else {
                defunts.ajouter(person[r],
                                PensionsDefunts::Publique{
                                    .regime = regime[r],
                                    .effet = start[r],
                                    .montants = {amount[r], v.read<pensions::BaseAmount>()[r],
                                                 v.read<pensions::SurcoteAmount>()[r],
                                                 v.read<pensions::BaseAmountTauxPlein>()[r],
                                                 v.read<pensions::MinimumAmount>()[r]},
                                    .a_l_effet = v.read<pensions::AmountAtStart>()[r]});
            }
        }
    }
    const auto cle = [&](PensionId r) {
        return std::tuple{v.read<pensions::Person>()[r], v.read<pensions::Origin>()[r], v.read<pensions::Regime>()[r]};
    };
    std::ranges::sort(reversions, {}, cle);

    std::vector<DossierReversionPublique>& dossiers = resultat.dossiers;
    for (const DroitsReversionId r : v.rows<DroitsReversion>()) {
        const PersonId x = v.read<droits_reversion::Person>()[r];
        const Regime regime = v.read<droits_reversion::Regime>()[r];
        if (regime == Regime::Rg || !vivant_le(mariages.death[x], jan1)) {
            continue;
        }
        DossierReversionPublique d{.beneficiaire = x,
                                   .defunt = v.read<droits_reversion::Origin>()[r],
                                   .regime = regime,
                                   .etat = v.read<droits_reversion::Etat>()[r],
                                   .date_effet = v.read<droits_reversion::DateEffet>()[r],
                                   .base = v.read<droits_reversion::BaseAmount>()[r],
                                   .majoration = v.read<droits_reversion::MajorationAmount>()[r],
                                   .suspendue_le = std::nullopt};
        PensionId pension = PensionId::invalid();
        const auto it = std::ranges::lower_bound(reversions, std::tuple{x, d.defunt, regime}, {}, cle);
        if (it != reversions.end() && cle(*it) == std::tuple{x, d.defunt, regime}) {
            pension = *it;
            d.points = v.read<pensions::Points>()[pension];
            d.coefficient = v.read<pensions::Coefficient>()[pension];
            d.capital = v.read<pensions::Capital>()[pension];
            d.a_l_effet = v.read<pensions::AmountAtStart>()[pension];
            d.suspendue_le = v.read<pensions::End>()[pension];
        }
        dossiers.push_back(d);
        resultat.lignes.push_back(r);
        resultat.servies.push_back(pension);
    }

    const FaitsReversionPublique faits{mariages, droits, v.read<droits_fp::PointsRafp>(), defunts};
    resultat.echec = journaliser(v, t, avancer_reversions_publiques(ctx, faits, t, dossiers));
    if (!resultat.echec) {
        resultat.rentes = rentes_de_reversion(t, dossiers);
    }
    return resultat;
}

void ecrire_reversions_publiques(V v, const ReversionsPubliques& x) {
    const auto& [defunts, dossiers, lignes, servies, rentes, echec] = x;
    if (echec) {
        return;
    }
    for (std::size_t k = 0; k < dossiers.size(); ++k) {
        const DossierReversionPublique& d = dossiers[k];
        if (k < lignes.size()) {
            const DroitsReversionId r = lignes[k];
            v.write<droits_reversion::Etat>()[r] = d.etat;
            v.write<droits_reversion::DateEffet>()[r] = d.date_effet;
            v.write<droits_reversion::DateDefinitive>()[r] = d.date_effet;
            v.write<droits_reversion::BaseAmount>()[r] = d.base;
            v.write<droits_reversion::MajorationAmount>()[r] = d.majoration;
            v.write<droits_reversion::ServiAnnee>()[r] = d.servi_annee;
        } else {
            v.append<DroitsReversion>(
                Field<droits_reversion::Person>{d.beneficiaire}, Field<droits_reversion::Origin>{d.defunt},
                Field<droits_reversion::Regime>{d.regime}, Field<droits_reversion::Kind>{PensionKind::Reversion},
                Field<droits_reversion::Etat>{d.etat},
                Field<droits_reversion::DateEffet>{d.date_effet},
                Field<droits_reversion::DateDefinitive>{d.date_effet},
                Field<droits_reversion::EnfantsEus>{NombreEnfants{0}},
                Field<droits_reversion::DureeAssurance>{Trimestres{0}}, Field<droits_reversion::BaseAmount>{d.base},
                Field<droits_reversion::SurcoteAmount>{Cents{0}},
                Field<droits_reversion::BaseAmountTauxPlein>{Cents{0}},
                Field<droits_reversion::MontantReduit>{Cents{0}},
                Field<droits_reversion::ServiAnnee>{d.servi_annee},
                Field<droits_reversion::MajorationAmount>{d.majoration});
        }
        if (k < servies.size() && servies[k].is_valid()) {
            const PensionId q = servies[k];
            v.write<pensions::MonthlyAmount>()[q] = d.pension_servie();
            v.write<pensions::BaseAmount>()[q] = d.base_servie();
            v.write<pensions::BaseAmountTauxPlein>()[q] = d.base_servie();
            v.write<pensions::End>()[q] = d.suspendue_le;
            if (d.total_en_2019 > Cents{0}) {
                v.write<pensions::TotalEn2019>()[q] = d.total_en_2019;
            }
        } else if (d.ouvert()) {
            v.append<Pensions>(Field<pensions::Person>{d.beneficiaire}, Field<pensions::Regime>{d.regime},
                               Field<pensions::Kind>{PensionKind::Reversion}, Field<pensions::Origin>{d.defunt},
                               Field<pensions::Start>{*d.date_effet},
                               Field<pensions::MonthlyAmount>{d.pension_servie()},
                               Field<pensions::AmountAtStart>{d.a_l_effet},
                               Field<pensions::BaseAmount>{d.base_servie()}, Field<pensions::SurcoteAmount>{Cents{0}},
                               Field<pensions::BaseAmountTauxPlein>{d.base_servie()},
                               Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{d.points},
                               Field<pensions::Coefficient>{d.coefficient},
                               Field<pensions::PointsMajoration>{CentiPoints{0}},
                               Field<pensions::Capital>{d.capital}, Field<pensions::TrimestresManquants>{Trimestres{0}},
                               Field<pensions::End>{d.suspendue_le},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{d.total_en_2019}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{*d.date_effet});
        }
    }
}

/// Pension Agirc-Arrco de la ligne r.
PensionAgircArrco pension_lue(V v, PensionId r) {
    return {v.read<pensions::Points>()[r],
            v.read<pensions::Coefficient>()[r],
            v.read<pensions::PointsMajoration>()[r],
            {.valeur = v.read<pensions::CoefficientTemporaire>()[r],
             .debut = v.read<pensions::Start>()[r],
             .fin = v.read<pensions::FinCoefficientTemporaire>()[r]}};
}

/// Pension d'un assuré dans un régime de base, première ou nouvelle, à sa date d'effet.
void ajouter_pension_de_base(V v, PersonId p, Regime regime, PensionKind kind, Date effet, const MontantsPensionRg& m,
                             Trimestres manquants) {
    v.append<Pensions>(Field<pensions::Person>{p}, Field<pensions::Regime>{regime},
                       Field<pensions::Kind>{kind}, Field<pensions::Origin>{p},
                       Field<pensions::Start>{effet}, Field<pensions::MonthlyAmount>{m.total},
                       Field<pensions::AmountAtStart>{m.total}, Field<pensions::BaseAmount>{m.base},
                       Field<pensions::SurcoteAmount>{m.surcote},
                       Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein},
                       Field<pensions::MinimumAmount>{m.minimum},
                       Field<pensions::Points>{CentiPoints{0}}, Field<pensions::Coefficient>{Taux{0}},
                       Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{Cents{0}},
                       Field<pensions::TrimestresManquants>{manquants},
                       Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{effet});
}

/// De même à l'Agirc-Arrco.
void ajouter_pension_agirc_arrco(V v, PersonId p, PensionKind kind, Date effet, const PensionAgircArrco& x,
                                 const MontantsAgircArrco& m) {
    v.append<Pensions>(Field<pensions::Person>{p}, Field<pensions::Regime>{Regime::AgircArrco},
                       Field<pensions::Kind>{kind}, Field<pensions::Origin>{p}, Field<pensions::Start>{effet},
                       Field<pensions::MonthlyAmount>{m.total}, Field<pensions::AmountAtStart>{m.total},
                       Field<pensions::BaseAmount>{m.base}, Field<pensions::SurcoteAmount>{Cents{0}},
                       Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein},
                       Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{x.points},
                       Field<pensions::Coefficient>{x.coefficient}, Field<pensions::PointsMajoration>{x.majoration},
                       Field<pensions::Capital>{Cents{0}}, Field<pensions::TrimestresManquants>{Trimestres{0}},
                       Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{x.temporaire.valeur}, Field<pensions::FinCoefficientTemporaire>{x.temporaire.neutre() ? effet : x.temporaire.fin});
}

/// Pensions de droit propre d'une personne : publique, régime général, puis Agirc-Arrco. La
/// réversion compte sur l'ordre des deux dernières.
void ajouter_pensions(V v, const PensionsLiquidees& x) {
    assert(!x.servies);  // définitives : voir ajouter_progressives
    if (x.publique) {
        ajouter_pension_de_base(v, x.person, x.publique->regime, PensionKind::DroitPropre, *x.effet_public,
                                x.publique->montants, x.publique->manquants);
    }
    if (x.effet_rg) {
        ajouter_pension_de_base(v, x.person, Regime::Rg, PensionKind::DroitPropre, *x.effet_rg, x.rg, x.rg_manquants);
    }
    if (x.agirc_arrco) {
        ajouter_pension_agirc_arrco(v, x.person, PensionKind::DroitPropre, *x.effet_rg, x.agirc_arrco->pension,
                                    x.agirc_arrco->montants);
    }
}

/// Retraites progressives (2) : une ligne par régime, à la fraction servie, à côté du montant entier
/// et, au régime général, du plancher de la pension complète.
void ajouter_progressives(V v, const PensionsLiquidees& x) {
    const auto ajouter = [&](Regime regime, Cents fraction, Cents entier, Cents plancher, const PensionAgircArrco& points) {
        v.append<Pensions>(
            Field<pensions::Person>{x.person}, Field<pensions::Regime>{regime},
            Field<pensions::Kind>{PensionKind::Progressive}, Field<pensions::Origin>{x.person},
            Field<pensions::Start>{x.effet_public ? *x.effet_public : *x.effet_rg},
            Field<pensions::MonthlyAmount>{fraction}, Field<pensions::AmountAtStart>{fraction},
            Field<pensions::BaseAmount>{fraction}, Field<pensions::SurcoteAmount>{Cents{0}},
            Field<pensions::BaseAmountTauxPlein>{fraction}, Field<pensions::MinimumAmount>{Cents{0}},
            Field<pensions::Points>{points.points}, Field<pensions::Coefficient>{points.coefficient},
            Field<pensions::PointsMajoration>{points.majoration}, Field<pensions::Capital>{Cents{0}},
            Field<pensions::TrimestresManquants>{Trimestres{0}}, Field<pensions::End>{std::nullopt},
            Field<pensions::MontantEntier>{entier}, Field<pensions::Plancher>{plancher},
            Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{x.effet_public ? *x.effet_public : *x.effet_rg});
    };
    constexpr PensionAgircArrco kSansPoints{CentiPoints{0}, Taux{0}, CentiPoints{0}};
    if (x.publique) {
        ajouter(x.publique->regime, x.servies->publique, x.publique->montants.total, Cents{0}, kSansPoints);
    }
    if (x.effet_rg) {
        ajouter(Regime::Rg, x.servies->rg, x.rg.total, x.rg_sans_majoration, kSansPoints);
    }
    if (x.agirc_arrco) {
        ajouter(Regime::AgircArrco, x.servies->agirc_arrco, x.agirc_arrco->montants.total, Cents{0},
                x.agirc_arrco->pension);
    }
}

/// Fractions dont l'emploi a pris fin en t : plus rien n'est servi à partir de leur date de fin.
/// `en_cours` : lignes qui n'en ont pas encore. Rend leurs montants d'avant.
std::vector<FractionClose> clore_progressives(V v, Year t, std::span<const PensionId> en_cours, const EpisodeColumns& ep,
                        const GroupIndex<PersonId, EpisodeId>& ep_groups) {
    const auto death = v.read<persons::DeathDate>();
    const auto depart = v.read<persons::DateDepart>();
    std::vector<FractionClose> closes;
    for (const PensionId r : en_cours) {
        const PersonId p = v.read<pensions::Person>()[r];
        const std::optional<PeriodeProgressive> x = periode_progressive(ep, p, ep_groups[p], depart[p]);
        const std::optional<Date> fin = x ? fin_de_la_fraction(*x, death[p]) : std::nullopt;
        // Le rejeu connaît déjà les fins d'emploi des années suivantes.
        if (!fin || *fin > first_day_of(t + std::chrono::years{1})) {
            continue;
        }
        closes.push_back({r, v.read<pensions::MonthlyAmount>()[r]});
        v.write<pensions::End>()[r] = fin;
        v.write<pensions::MonthlyAmount>()[r] = Cents{0};
        v.write<pensions::BaseAmount>()[r] = Cents{0};
        v.write<pensions::BaseAmountTauxPlein>()[r] = Cents{0};
        v.write<pensions::MontantEntier>()[r] = Cents{0};
    }
    return closes;
}

/// Nouvelles pensions qui prennent effet en t (4). Celles de l'année, et celles que la réversion
/// liquide fictivement après un décès de t, rejoignent `propres`. Un échec est journalisé et
/// n'ajoute rien.
void nouvelles_pensions(V v, const ContexteRg& ctx, Year t, const EpisodeColumns& ep,
                        const GroupIndex<PersonId, EpisodeId>& ep_groups, const FaitsDroitsPropres& droits,
                        const GroupIndex<PersonId, DroitsCumulId>& cumul_de, PensionsPropresRg& propres) {
    // L'effet suit d'un an au plus la dernière année de droits.
    std::vector<PersonId> candidats;
    for (const DroitsCumulId r : v.rows<DroitsCumul>()) {
        if (v.read<droits_cumul::Year>()[r] >= t - std::chrono::years{1}) {
            candidats.push_back(v.read<droits_cumul::Person>()[r]);
        }
    }
    std::ranges::sort(candidats);
    candidats.erase(std::ranges::unique(candidats).begin(), candidats.end());
    if (candidats.empty()) {
        return;
    }
    const auto death = v.read<persons::DeathDate>();
    const FaitsNouvellePension faits{.birth = droits.birth,
                                     .cumul = colonnes_cumul(v),
                                     .cumul_de = cumul_de,
                                     .dr = droits.dr,
                                     .droits_de = droits.droits_de};
    std::vector<DemandeNouvellePension> demandes;
    std::vector<PensionDatee> datees;
    std::vector<Date> effets_aa;
    for (const PersonId p : candidats) {
        const std::optional<EmploiDeCumul> e = emploi_de_cumul(ep, ep_groups[p], *v.read<persons::DateDepart>()[p],
                                                               v.read<droits_cumul::Debut>()[cumul_de[p].front()]);
        if (!e) {
            continue;  // impossible : ses droits viennent de cet emploi
        }
        const EffetsNouvellePension effets = effets_nouvelle_pension(*e, death[p]);
        const std::optional<Date> premiere = propres.de(p) != nullptr ? std::optional{propres.de(p)->effet} : std::nullopt;
        if (effets.rg) {
            if (year_of(*effets.rg) == t) {
                demandes.push_back({p, *effets.rg, std::nullopt, premiere});
            }
        } else if (death[p] && year_of(*death[p]) == t) {
            if (const std::optional<Date> x = effet_apres_deces(*death[p], kPremiereNouvellePensionRg)) {
                demandes.push_back({p, *x, death[p], premiere});
            }
        }
        const CentiPoints points = points_de_cumul(faits.cumul, cumul_de[p]);
        if (effets.agirc_arrco && year_of(*effets.agirc_arrco) == t && points > CentiPoints{0}) {
            datees.push_back({p, t, nouvelle_pension_agirc_arrco(points)});
            effets_aa.push_back(*effets.agirc_arrco);
        }
    }
    const auto journaliser = [&](const BatchResult& r) {
        if (!r) {
            for (const LegislationFailure& f : r.error()) {
                log_failure(v, t, f.person, LegislationCall::NouvellePension, f.error);
            }
        }
        return r.has_value();
    };
    std::vector<NouvellePensionLiquidee> rg;
    std::vector<MontantsAgircArrco> aa;
    if (!journaliser(liquider_nouvelles_pensions(ctx, faits, demandes, rg)) ||
        !journaliser(montants_agirc_arrco(ctx, datees, aa))) {
        return;
    }
    for (std::size_t i = 0; i < demandes.size(); ++i) {
        const DemandeNouvellePension& d = demandes[i];
        if (rg[i].trimestres == Trimestres{0}) {
            continue;
        }
        propres.ajouter_nouvelle(d.person, {d.effet, rg[i].pension});
        if (!d.deces) {
            ajouter_pension_de_base(v, d.person, Regime::Rg, PensionKind::NouvellePension, d.effet,
                                    montants_nouvelle_pension(rg[i].pension), Trimestres{0});
        }
    }
    for (std::size_t i = 0; i < datees.size(); ++i) {
        ajouter_pension_agirc_arrco(v, datees[i].person, PensionKind::NouvellePension, effets_aa[i], datees[i].pension,
                                    aa[i]);
        propres.ajouter_nouvelle_agirc_arrco(datees[i].person, {effets_aa[i], aa[i].total});
    }
}

/// Prestations de la RAFP qui prennent effet en t.
OuverturesRafp ouvertures_rafp(V v, const ContexteRg& ctx, Year t, std::vector<AttenteRafp> attente) {
    if (attente.empty()) {
        return {};
    }
    const auto birth = v.read<persons::BirthDate>();
    const std::vector<CentiPoints> points =
        totaliser_points_rafp(v.read<droits_fp::Person>(), v.read<droits_fp::PointsRafp>(), birth.size());
    return ouvrir_rafp(ctx, birth, v.read<persons::DeathDate>(), std::move(attente), points, t);
}

/// Une ligne Pensions chacune : rente, ou capital sans aucun montant mensuel. Un échec est
/// journalisé et n'ajoute rien.
void ajouter_rafp(V v, Year t, const OuverturesRafp& r) {
    for (const LegislationFailure& f : r.echecs) {
        log_failure(v, t, f.person, LegislationCall::LiquidationRafp, f.error);
    }
    for (const OuvertureRafp& x : r.ouvertes) {
        const PrestationRafp& m = x.prestation;
        v.append<Pensions>(Field<pensions::Person>{x.person}, Field<pensions::Regime>{Regime::Rafp},
                           Field<pensions::Kind>{PensionKind::DroitPropre}, Field<pensions::Origin>{x.person},
                           Field<pensions::Start>{x.effet}, Field<pensions::MonthlyAmount>{m.rente},
                           Field<pensions::AmountAtStart>{m.rente}, Field<pensions::BaseAmount>{m.rente},
                           Field<pensions::SurcoteAmount>{Cents{0}}, Field<pensions::BaseAmountTauxPlein>{m.rente},
                           Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{m.points},
                           Field<pensions::Coefficient>{m.majoration},
                           Field<pensions::PointsMajoration>{CentiPoints{0}}, Field<pensions::Capital>{m.capital},
                           Field<pensions::TrimestresManquants>{Trimestres{0}},
                           Field<pensions::End>{std::nullopt},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{x.effet});
    }
}

/// Autres pensions des personnes dont celle du régime général prend effet en t, pour le plafond
/// du minimum contributif. Les lignes de Pensions sont aux montants de t. La pension publique
/// qui prend effet en t n'en a pas encore : la liquidation la calcule elle-même.
void pensions_deja_servies(V v, std::span<const PensionId> publique_de, std::span<const PensionId> rafp_de,
                           const OuverturesRafp& rafp, std::vector<DepartEnRetraite>& departs) {
    const auto amount = v.read<pensions::MonthlyAmount>();
    std::vector<std::tuple<PersonId, Date, Cents>> nouvelles;  // rentes RAFP de t, une par personne
    for (const OuvertureRafp& x : rafp.ouvertes) {
        nouvelles.emplace_back(x.person, x.effet, x.prestation.rente);
    }
    std::ranges::sort(nouvelles);
    const auto personne = [](const auto& x) { return std::get<PersonId>(x); };
    for (DepartEnRetraite& d : departs) {
        if (!d.effet_rg) {
            continue;
        }
        if (const PensionId r = publique_de[d.person.value()]; r.is_valid()) {
            d.publique_servie = MontantsPensionRg{amount[r], v.read<pensions::BaseAmount>()[r],
                                                  v.read<pensions::SurcoteAmount>()[r],
                                                  v.read<pensions::BaseAmountTauxPlein>()[r],
                                                  v.read<pensions::MinimumAmount>()[r]};
        }
        // Un capital a une rente nulle. La RAFP attend l'âge légal : après un départ pour carrière
        // longue, elle prend effet plus tard que le régime général, peut-être la même année, et n'est
        // pas comptée (EAD-033).
        if (const PensionId r = rafp_de[d.person.value()]; r.is_valid()) {
            d.rente_rafp = amount[r];
        } else if (const auto it = std::ranges::lower_bound(nouvelles, d.person, {}, personne);
                   it != nouvelles.end() && personne(*it) == d.person && std::get<Date>(*it) <= *d.effet_rg) {
            d.rente_rafp = std::get<Cents>(*it);
        }
    }
}

/// Rentes RAFP de l'année t + 1, pour celles en cours au 1er janvier. Un capital n'est servi
/// qu'une fois : sa ligne ne change plus.
void service_rafp(V v, const ContexteRg& ctx, Year t) {
    const Year suivante = t + std::chrono::years{1};
    const Date jan1 = first_day_of(suivante);
    const auto death = v.read<persons::DeathDate>();
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto start = v.read<pensions::Start>();
    const auto kind = v.read<pensions::Kind>();
    const auto capital = v.read<pensions::Capital>();
    const auto points = v.read<pensions::Points>();
    const auto majoration = v.read<pensions::Coefficient>();
    std::vector<PensionId> rows;
    LotServiceRafp lot;
    for (const PensionId r : v.rows<Pensions>()) {
        if (regime[r] == Regime::Rafp && kind[r] == PensionKind::DroitPropre && capital[r] == Cents{0} &&
            start[r] < jan1 && vivant_le(death[person[r]], jan1)) {
            rows.push_back(r);
            lot.ajouter(person[r], points[r], majoration[r]);
        }
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::ServiceRafp, lot.executer(ctx, suivante), lot, failed);
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (failed[lot.person(i).value()] == 0) {
            amount[rows[i]] = lot.rente(i);
            base[rows[i]] = lot.rente(i);
            base_taux_plein[rows[i]] = lot.rente(i);
        }
    }
}

/// Réversions Agirc-Arrco de l'année t : une ligne par ouverture, et la fin de celles dont
/// le bénéficiaire se remarie. Un échec est journalisé et laisse les tables inchangées. Rend
/// toutes celles servies en t, aux montants de t.
RentesReversion reversion_agirc_arrco(V v, const ContexteRg& ctx, Year t, const FaitsMariages& faits,
                                      const FaitsDroitsPropres& droits,
                                      const GroupIndex<PersonId, DroitsCumulId>& cumul_de,
                                      std::span<const DatesReversionAgircArrco> dates) {
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto kind = v.read<pensions::Kind>();
    std::vector<RenteReversion> rentes;
    PensionsPropresAgircArrco propres{faits.birth.size()};
    std::vector<PensionId> servies;
    for (const PensionId r : v.rows<Pensions>()) {
        if (regime[r] != Regime::AgircArrco) {
            continue;
        }
        if (kind[r] == PensionKind::DroitPropre) {
            propres.ajouter(person[r],
                            {v.read<pensions::Start>()[r],
                             pension_lue(v, r)});
        } else if (is_reversion(kind[r])) {
            servies.push_back(r);  // rentes[i] est celle de servies[i] ; nulle après une extinction
            rentes.push_back({person[r], v.read<pensions::Start>()[r], v.read<pensions::MonthlyAmount>()[r],
                              mois_dus(t, Date::min(), std::nullopt)});
        }
    }
    if (dates.empty()) {
        return {t, std::move(rentes)};
    }
    const ResultatReversionsAgircArrco r = liquider_reversions_agirc_arrco(
        ctx, faits, droits, propres, PointsDeCumul{.cumul = colonnes_cumul(v), .cumul_de = cumul_de}, dates);
    for (const LegislationFailure& f : r.echecs) {
        log_failure(v, t, f.person, LegislationCall::ReversionAgircArrco, f.error);
    }
    // Extinctions des pensions déjà servies, avant tout ajout : ajouter une ligne peut
    // déplacer les colonnes, donc invalider les vues prises plus haut.
    {
        const auto origin = v.read<pensions::Origin>();
        auto fin = v.write<pensions::End>();
        auto amount = v.write<pensions::MonthlyAmount>();
        auto base = v.write<pensions::BaseAmount>();
        auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
        for (const ReversionAgircArrco& x : r.reversions) {
            if (!x.extinction || year_of(x.dates.effet) == t) {
                continue;
            }
            for (std::size_t i = 0; i < servies.size(); ++i) {
                const PensionId q = servies[i];
                if (person[q] == x.dates.beneficiaire && origin[q] == x.dates.defunt && kind[q] == x.nature) {
                    fin[q] = x.extinction;
                    rentes[i].mois_servis = mois_dus(t, Date::min(), x.extinction);
                    amount[q] = Cents{0};
                    base[q] = Cents{0};
                    base_taux_plein[q] = Cents{0};
                }
            }
        }
    }
    // Ouvertures de t, éteintes aussitôt après un remariage dans l'année.
    for (const ReversionAgircArrco& x : r.reversions) {
        if (year_of(x.dates.effet) != t) {
            continue;
        }
        const MontantsAgircArrco m = x.extinction ? MontantsAgircArrco{} : x.a_l_effet;
        rentes.push_back({x.dates.beneficiaire, x.dates.effet, x.a_l_effet.total,
                          mois_dus(t, x.dates.effet, x.extinction)});
        v.append<Pensions>(
            Field<pensions::Person>{x.dates.beneficiaire}, Field<pensions::Regime>{Regime::AgircArrco},
            Field<pensions::Kind>{x.nature}, Field<pensions::Origin>{x.dates.defunt},
            Field<pensions::Start>{x.dates.effet}, Field<pensions::MonthlyAmount>{m.total},
            Field<pensions::AmountAtStart>{x.a_l_effet.total}, Field<pensions::BaseAmount>{m.base},
            Field<pensions::SurcoteAmount>{Cents{0}}, Field<pensions::BaseAmountTauxPlein>{m.base_taux_plein},
            Field<pensions::MinimumAmount>{Cents{0}}, Field<pensions::Points>{x.pension.points},
            Field<pensions::Coefficient>{x.pension.coefficient}, Field<pensions::PointsMajoration>{x.pension.majoration},
            Field<pensions::Capital>{Cents{0}},
            Field<pensions::TrimestresManquants>{Trimestres{0}},
            Field<pensions::End>{x.extinction},
        Field<pensions::MontantEntier>{Cents{0}}, Field<pensions::Plancher>{Cents{0}},
        Field<pensions::TotalEn2019>{Cents{0}}, Field<pensions::MajorationExceptionnelle>{Cents{0}},
        Field<pensions::CoefficientTemporaire>{Taux{100'000}}, Field<pensions::FinCoefficientTemporaire>{x.dates.effet});
    }
    return {t, std::move(rentes)};
}

/// Montants Agirc-Arrco de l'année t + 1, pour les pensions en cours au 1er janvier.
void service_agirc_arrco(V v, const ContexteRg& ctx, Year t) {
    const Year suivante = t + std::chrono::years{1};
    const Date jan1 = first_day_of(suivante);
    const auto death = v.read<persons::DeathDate>();
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto kind = v.read<pensions::Kind>();
    const auto start = v.read<pensions::Start>();
    const auto fin = v.read<pensions::End>();
    std::vector<PensionId> rows;
    LotServiceAgircArrco lot;
    for (const PensionId r : v.rows<Pensions>()) {
        // Une retraite progressive ne sert qu'une fraction : service_progressif.
        if (regime[r] == Regime::AgircArrco && is_definitive(kind[r]) && !fin[r] && start[r] < jan1 &&
            vivant_le(death[person[r]], jan1)) {
            rows.push_back(r);
            lot.ajouter(person[r], pension_lue(v, r));
        }
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::ServiceAgircArrco, lot.executer(ctx, suivante), lot, failed);
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (failed[lot.person(i).value()] == 0) {
            const MontantsAgircArrco m = lot.montants(i);
            amount[rows[i]] = m.total;
            base[rows[i]] = m.base;
            base_taux_plein[rows[i]] = m.base_taux_plein;
        }
    }
}

/// Retraites progressives au 1er janvier t + 1 : les montants entiers et les planchers sont
/// revalorisés, ou recalculés à la valeur du point, puis la fraction s'applique au montant entier.
void service_progressif(V v, const ContexteRg& ctx, Year t, const EpisodeColumns& ep,
                        const GroupIndex<PersonId, EpisodeId>& ep_groups) {
    const Year suivante = t + std::chrono::years{1};
    const Date jan1 = first_day_of(suivante);
    const auto death = v.read<persons::DeathDate>();
    const auto depart = v.read<persons::DateDepart>();
    const auto person = v.read<pensions::Person>();
    const auto regime = v.read<pensions::Regime>();
    const auto kind = v.read<pensions::Kind>();
    const auto start = v.read<pensions::Start>();
    const auto fin = v.read<pensions::End>();
    auto entier = v.write<pensions::MontantEntier>();
    auto plancher = v.write<pensions::Plancher>();
    std::vector<PensionId> servies;
    std::vector<Quotite> quotites;
    std::vector<PensionId> entiers;
    std::vector<PensionId> planchers;
    std::vector<PensionId> en_points;
    LotServiceRg annuites;  // montants entiers, puis planchers
    LotServiceAgircArrco points;
    for (const PensionId r : v.rows<Pensions>()) {
        const PersonId p = person[r];
        if (kind[r] != PensionKind::Progressive || start[r] >= jan1 || !vivant_le(death[p], jan1)) {
            continue;
        }
        if (plancher[r] > Cents{0}) {
            planchers.push_back(r);
        }
        const std::optional<PeriodeProgressive> x =
            fin[r] ? std::nullopt : periode_progressive(ep, p, ep_groups[p], depart[p]);
        if (!x) {
            continue;
        }
        servies.push_back(r);
        quotites.push_back(x->quotite);
        if (regime[r] == Regime::AgircArrco) {
            en_points.push_back(r);
            points.ajouter(p, pension_lue(v, r));
        } else {
            entiers.push_back(r);
            annuites.ajouter(p, montant_seul(entier[r]), start[r]);
        }
    }
    for (const PensionId r : planchers) {
        annuites.ajouter(person[r], montant_seul(plancher[r]), start[r]);
    }
    std::vector<unsigned char> failed(death.size(), 0);
    record(v, t, LegislationCall::Service, annuites.executer(ctx, suivante), annuites, failed);
    record(v, t, LegislationCall::ServiceAgircArrco, points.executer(ctx, suivante), points, failed);
    const auto reussi = [&](PensionId r) { return failed[person[r].value()] == 0; };
    for (std::size_t i = 0; i < entiers.size(); ++i) {
        if (reussi(entiers[i])) {
            entier[entiers[i]] = annuites.montants(i).total;
        }
    }
    for (std::size_t i = 0; i < planchers.size(); ++i) {
        if (reussi(planchers[i])) {
            plancher[planchers[i]] = annuites.montants(entiers.size() + i).total;
        }
    }
    for (std::size_t i = 0; i < en_points.size(); ++i) {
        if (reussi(en_points[i])) {
            entier[en_points[i]] = points.montants(i).total;
        }
    }
    LotFractionProgressive fractions;
    for (std::size_t i = 0; i < servies.size(); ++i) {
        fractions.ajouter(person[servies[i]], entier[servies[i]], quotites[i]);
    }
    record(v, t, LegislationCall::Progressive, fractions.executer(ctx), fractions, failed);
    for (std::size_t i = 0; i < servies.size(); ++i) {
        if (reussi(servies[i])) {
            v.write<pensions::MonthlyAmount>()[servies[i]] = fractions.servi(i);
            v.write<pensions::BaseAmount>()[servies[i]] = fractions.servi(i);
            v.write<pensions::BaseAmountTauxPlein>()[servies[i]] = fractions.servi(i);
        }
    }
}

/// Personnes qui partent en t avec droit à une pension publique, d'après leurs services
/// jusqu'à la veille du départ : ceux des années passées, et les épisodes de t. Un échec est
/// journalisé et marque la personne.
std::vector<unsigned char> pensions_publiques_de(V v, const ContexteRg& ctx, Year t, const EpisodeColumns& ep,
                                                 const GroupIndex<PersonId, EpisodeId>& ep_groups,
                                                 std::vector<unsigned char>& failed) {
    std::vector<unsigned char> publique(failed.size(), 0);
    std::vector<unsigned char> partants(failed.size(), 0);
    std::vector<PersonId> person;
    std::vector<Date> depart;
    const auto date_depart = v.read<persons::DateDepart>();
    for (const PersonId p : v.rows<Persons>()) {
        if (const std::optional<Date>& d = date_depart[p]; d && year_of(*d) == t) {
            person.push_back(p);
            depart.push_back(*d);
            partants[p.value()] = 1;
        }
    }
    if (person.empty()) {
        return publique;
    }
    const auto services_de = GroupIndex<PersonId, DroitsFpId>::from_keys(v.read<droits_fp::Person>(), std::move(partants));
    const ServicesPublics services{.fp = colonnes_fp(v),
                                   .lignes_de = services_de,
                                   .ep = ep,
                                   .episodes_de = ep_groups,
                                   .versant = v.read<persons::Versant>(),
                                   .depart = date_depart};
    std::vector<DroitPensionFp> droit;
    if (const BatchResult r = droits_publics(ctx, services, person, depart, droit); !r) {
        for (const LegislationFailure& f : r.error()) {
            failed[f.person.value()] = 1;
            log_failure(v, t, f.person, LegislationCall::LiquidationFp, f.error);
        }
    }
    for (std::size_t i = 0; i < person.size(); ++i) {
        publique[person[i].value()] = droit[i] == DroitPensionFp::Ouvert ? 1 : 0;
    }
    return publique;
}

}  // namespace

void LegislationRg::run(View<access> v, const YearContext& yctx) const noexcept {
    const ContexteRg& ctx = *ctx_;
    const Year t = yctx.year;
    const Fenetre annee = annee_civile(t);
    const std::size_t n = v.read<persons::BirthDate>().size();
    std::vector<unsigned char> failed(n, 0);

    // 1. Acquisition de t.
    const auto ep_groups = GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), n);
    const EpisodeColumns ep{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(),
                            v.read<episodes::Wage>(), v.read<episodes::Quotite>(),
                            SalarieColumns{ctx.salaires, v.read<episodes::Person>(), v.read<persons::BirthDate>(),
                                          v.read<persons::Diploma>(), v.read<persons::EffetSalaire>()}};
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    // Pension publique au départ, d'après les faits de t.
    const std::vector<unsigned char> publique = pensions_publiques_de(v, ctx, t, ep, ep_groups, failed);
    // Effet au régime général dans l'année : le départ, sans pension publique ce jour-là ;
    // sinon, la date planifiée à la fin de t - 1, au départ ou après. Un décès, survenu depuis,
    // empêche l'effet.
    const auto planned = v.read<persons::PlannedEffetRg>();
    const auto effet_rg = [&](PersonId p, const std::optional<Date>& depart) -> std::optional<Date> {
        const bool sans_autre_pension = depart && year_of(*depart) == t && publique[p.value()] == 0;
        const std::optional<Date> d = sans_autre_pension ? depart : planned[p];
        return d && year_of(*d) == t && depart && *depart <= *d && (!death[p] || *death[p] > *d) ? d : std::nullopt;
    };
    std::vector<DepartEnRetraite> departs;
    // Retraites progressives qui commencent en t.
    std::vector<PeriodeProgressive> ouvertures;
    // Personnes parties qui ont eu un emploi public, et n'ont pas encore leur RAFP.
    std::vector<AttenteRafp> attente_rafp;
    // Pension publique et RAFP déjà servies : au plus une ligne de chacune par personne.
    std::vector<PensionId> publique_de(n, PensionId::invalid());
    std::vector<PensionId> rafp_de(n, PensionId::invalid());
    // Retraites progressives : lignes sans date de fin, et celles du régime général, qui portent le
    // plancher de la pension complète.
    std::vector<PensionId> progressives;
    std::vector<std::pair<PersonId, PensionId>> planchers;
    for (const PensionId r : v.rows<Pensions>()) {
        const Regime regime = v.read<pensions::Regime>()[r];
        if (v.read<pensions::Kind>()[r] == PensionKind::Progressive) {
            if (!v.read<pensions::End>()[r]) {
                progressives.push_back(r);
            }
            if (regime == Regime::Rg) {
                planchers.emplace_back(v.read<pensions::Person>()[r], r);
            }
        }
        if (v.read<pensions::Kind>()[r] != PensionKind::DroitPropre) {
            continue;
        }
        if (regime == Regime::Rafp) {
            rafp_de[v.read<pensions::Person>()[r].value()] = r;
        } else if (is_public_base(regime)) {
            publique_de[v.read<pensions::Person>()[r].value()] = r;
        }
    }
    LotAcquisitionRg acq;
    acq.commencer(ctx, t);
    const FamillesRg familles{FamillesColumns{v.read<persons::Sex>(), birth, death, v.read<filiations::Parent>(),
                                               v.read<filiations::Child>(), v.read<filiations::Upbringing>(),
                                               v.read<persons::RangAvpf>(), v.read<persons::Inaptitude>(),
                                    v.read<persons::DebutInaptitude>()}};
    LotAcquisitionAgircArrco points;
    points.commencer(ctx, t);
    LotAcquisitionFp services;
    services.commencer(ctx, t);
    auto versant = v.write<persons::Versant>();
    const auto date_depart = v.read<persons::DateDepart>();
    for (const PersonId p : v.rows<Persons>()) {
        const auto eps = episodes_depuis(ep, ep_groups[p], annee.debut);
        if (eps.empty() || ep.start[eps.front()] >= annee.fin) {
            continue;
        }
        const std::optional<Date>& depart = date_depart[p];
        const std::optional<Date> effet = effet_rg(p, depart);
        // Rien de ce qui suit le départ ne donne de droit. La ligne existe dès qu'un jour de
        // l'année le précède (validate_droits), même si l'arrêt du compte n'en retient aucun.
        const Fenetre carriere = avant_le_depart(annee, depart);
        const BilanAnnuel b = bilan(ep, eps, carriere);
        if (b.actif()) {
            const std::optional<Date> cloture = cloture_du_compte(effet, death[p]);
            const Fenetre compte = fenetre_acquisition(t, cloture, depart);
            acq.ajouter(p, bilan(ep, eps, compte), cloture, mois_avpf(ctx, familles, p, ep, ep_groups[p], compte),
                        trimestres_invalidite(familles, p, ep, ep_groups[p], compte));
        }
        // Le dernier emploi peut être antérieur à l'année : toute la carrière est passée.
        const ChomageIndemnise chomage = b.jours_en(EpisodeState::UnemploymentCompensated) > Jours{0}
                                             ? chomage_apres_emploi(ep, ep_groups[p], Emploi::Prive, carriere)
                                             : ChomageIndemnise{};
        if (acquiert_agirc_arrco(b, chomage)) {
            points.ajouter(p, b, chomage);
        }
        if (acquiert_fonction_publique(b)) {
            const std::optional<VersantFp> connu = versant[p];
            const VersantFp fp = connu ? *connu
                                       : tirer_versant(yctx.seed, yctx.replication, p, ctx.parts_fp,
                                                       ep.salarie.diploma[p],
                                                       static_cast<int>(year_of(ep.salarie.birth[p])));
            services.ajouter(p, fp, part_des_primes(ctx, ep, p, fp), b);
        }
        if (depart && *depart < annee.fin && !rafp_de[p.value()].is_valid() &&
            (versant[p] || acquiert_fonction_publique(b))) {
            attente_rafp.push_back({.person = p, .admission = *depart});
        }
        if (const std::optional<PeriodeProgressive> x = periode_progressive(ep, p, eps, depart); x && year_of(x->effet) == t) {
            ouvertures.push_back(*x);
        }
        const std::optional<Date> effet_public = publique[p.value()] != 0 ? depart : std::nullopt;
        if (effet || effet_public) {
            departs.push_back({.person = p, .effet_public = effet_public, .effet_rg = effet});
        }
    }
    record(v, t, LegislationCall::Acquisition, acq.executer(ctx), acq, failed);
    for (std::size_t i = 0; i < acq.size(); ++i) {
        const PersonId p = acq.person(i);
        if (failed[p.value()] == 0) {
            v.append<DroitsRg>(Field<droits_rg::Person>{p}, Field<droits_rg::Year>{t},
                               Field<droits_rg::SalairePorteAuCompte>{acq.salaire_porte_au_compte(i)},
                               Field<droits_rg::TrimestresCotises>{acq.trimestres_cotises(i)},
                               Field<droits_rg::TrimestresAssimiles>{acq.trimestres_assimiles(i)},
                               Field<droits_rg::TrimestresAvpf>{acq.trimestres_avpf(i)});
        }
    }

    std::vector<unsigned char> points_failed(n, 0);
    record(v, t, LegislationCall::AcquisitionAgircArrco, points.executer(ctx), points, points_failed);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const PersonId p = points.person(i);
        if (points_failed[p.value()] == 0) {
            const PointsAgircArrco a = points.points(i);
            v.append<DroitsAgircArrco>(Field<droits_agirc_arrco::Person>{p}, Field<droits_agirc_arrco::Year>{t},
                                       Field<droits_agirc_arrco::PointsTranche1>{a.tranche_1},
                                       Field<droits_agirc_arrco::PointsTranche2>{a.tranche_2});
        }
    }

    std::vector<unsigned char> services_failed(n, 0);
    record(v, t, LegislationCall::AcquisitionFp, services.executer(ctx), services, services_failed);
    for (std::size_t i = 0; i < services.size(); ++i) {
        const PersonId p = services.person(i);
        if (services_failed[p.value()] == 0) {
            const ServicesFp a = services.services(i);
            versant[p] = services.versant(i);
            v.append<DroitsFp>(Field<droits_fp::Person>{p}, Field<droits_fp::Year>{t},
                               Field<droits_fp::Traitement>{a.traitement},
                               Field<droits_fp::JoursSedentaires>{a.sedentaires},
                               Field<droits_fp::JoursActifs>{a.actifs}, Field<droits_fp::Trimestres>{a.trimestres},
                               Field<droits_fp::PointsRafp>{a.points_rafp},
                               Field<droits_fp::TraitementTempsPlein>{a.traitement_temps_plein},
                               Field<droits_fp::JoursLiquidables>{a.liquidables});
        }
    }

    // 2. Liquidation des pensions prenant effet en t, sur toutes les lignes de droits (après l'ajout).
    // Carrières lues : celles des départs, et des défunts dont une réversion s'ouvre.
    const UnionsColumns unions{v.read<unions::PartnerA>(), v.read<unions::PartnerB>(), v.read<unions::Start>(),
                               v.read<unions::End>(), v.read<unions::MarriageDate>()};
    const auto unions_de = GroupIndex<PersonId, UnionId>::from_keys(unions.a, unions.b, n);
    const FaitsMariages mariages{.birth = birth, .death = death, .unions = unions, .unions_de = unions_de};
    const std::vector<DatesReversionAgircArrco> reversions_aa =
        dater_reversions_agirc_arrco(mariages, annee.debut, annee.fin);
    std::vector<unsigned char> carrieres = carrieres_de_la_reversion(v, t);
    marquer_defunts_publics(mariages, t, carrieres);
    std::vector<unsigned char> avec_points(n, 0);
    for (const DepartEnRetraite& d : departs) {
        carrieres[d.person.value()] = 1;
        avec_points[d.person.value()] = 1;
    }
    for (const PeriodeProgressive& x : ouvertures) {
        carrieres[x.person.value()] = 1;
        avec_points[x.person.value()] = 1;
    }
    for (const DatesReversionAgircArrco& d : reversions_aa) {
        carrieres[d.defunt.value()] = 1;
        avec_points[d.defunt.value()] = 1;
    }
    // Celles des retraités qui travaillent : sans pension du régime général, l'ont-ils demandée ?
    std::vector<PersonId> en_emploi;
    for (const PersonId p : v.rows<Persons>()) {
        const std::optional<Date>& depart = date_depart[p];
        if (depart && *depart < annee.fin && travaille_apres_le_depart(ep, ep_groups[p], *depart, t)) {
            en_emploi.push_back(p);
            carrieres[p.value()] = 1;
            avec_points[p.value()] = 1;
        }
    }
    // Celles des retraités dont l'emploi a pris fin l'an dernier : une nouvelle pension peut prendre
    // effet cette année (4), et lit les trimestres de l'année de la première.
    for (const DroitsCumulId r : v.rows<DroitsCumul>()) {
        if (v.read<droits_cumul::Year>()[r] >= t - std::chrono::years{1}) {
            carrieres[v.read<droits_cumul::Person>()[r].value()] = 1;
        }
    }
    // En 2023, celles de tous les retraités du régime général : durées de la majoration exceptionnelle.
    if (t == kMajorationExceptionnelle) {
        for (const PensionId r : v.rows<Pensions>()) {
            if (v.read<pensions::Regime>()[r] == Regime::Rg && v.read<pensions::Kind>()[r] == PensionKind::DroitPropre) {
                carrieres[v.read<pensions::Person>()[r].value()] = 1;
            }
        }
    }
    // Et celles de la génération dont le début d'activité se fixe cette année.
    std::vector<PersonId> generation;
    for (const PersonId p : v.rows<Persons>()) {
        if (annee_du_debut_d_activite(birth[p]) == t) {
            generation.push_back(p);
            carrieres[p.value()] = 1;
        }
    }
    const auto fp_groups = GroupIndex<PersonId, DroitsFpId>::from_keys(v.read<droits_fp::Person>(), carrieres);
    const auto dr_groups =
        GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), std::move(carrieres));
    const auto points_de = GroupIndex<PersonId, DroitsAgircArrcoId>::from_keys(v.read<droits_agirc_arrco::Person>(),
                                                                               std::move(avec_points));
    const FaitsDroitsPropres faits{
        .birth = birth,
        .debut_activite = v.read<persons::DebutActivite>(),
        .dr = DroitsRgColumns{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
                              v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>(),
              v.read<droits_rg::TrimestresAvpf>()},
        .droits_de = dr_groups,
        .aa = DroitsAgircArrcoColumns{v.read<droits_agirc_arrco::Year>(),
                                      v.read<droits_agirc_arrco::PointsTranche1>(),
                                      v.read<droits_agirc_arrco::PointsTranche2>()},
        .points_de = points_de,
        .familles = familles,
        .publics = ServicesPublics{.fp = colonnes_fp(v),
                                   .lignes_de = fp_groups,
                                   .ep = ep,
                                   .episodes_de = ep_groups,
                                   .versant = v.read<persons::Versant>(),
                                   .depart = date_depart},
        .mariages = mariages};
    // Début d'activité : tous les trimestres qui comptent sont acquis. Les morts en ont un aussi :
    // la colonne ne dépend que des droits.
    LotDebutActivite debuts;
    for (const PersonId p : generation) {
        if (failed[p.value()] == 0 && services_failed[p.value()] == 0) {
            debuts.ajouter(p, birth[p], faits.dr, dr_groups[p], faits.publics.fp, fp_groups[p]);
        }
    }
    std::vector<unsigned char> debut_failed(n, 0);
    record(v, t, LegislationCall::DebutActivite, debuts.executer(ctx), debuts, debut_failed);
    for (std::size_t i = 0; i < debuts.size(); ++i) {
        if (debut_failed[debuts.person(i).value()] == 0) {
            v.write<persons::DebutActivite>()[debuts.person(i)] = debuts.debut(i);
        }
    }
    // RAFP : sa date d'effet dépend du départ et de l'âge, pas des pensions ci-dessous. Elle est
    // calculée avant elles, parce que sa rente compte dans le plafond du minimum contributif.
    std::erase_if(attente_rafp, [&](const AttenteRafp& a) { return services_failed[a.person.value()] != 0; });
    const OuverturesRafp rafp = ouvertures_rafp(v, ctx, t, std::move(attente_rafp));
    // Acquisition de t en échec : carrière incomplète, pas de liquidation.
    const auto carriere_incomplete = [&](const auto& d) {
        const std::size_t i = d.person.value();
        return failed[i] != 0 || points_failed[i] != 0 || services_failed[i] != 0;
    };
    if (!ouvertures.empty()) {
        std::erase_if(ouvertures, carriere_incomplete);
        const ResultatLiquidations r =
            liquider_progressives(ctx, faits, t, ouvertures);
        for (const EchecLiquidation& e : r.echecs) {
            log_failure(v, t, e.echec.person, e.appel, e.echec.error);
        }
        const auto premiere = static_cast<PensionId::rep>(v.rows<Pensions>().size());
        for (const PensionsLiquidees& x : r.pensions) {
            if (x.valide) {
                ajouter_progressives(v, x);
            }
        }
        for (PensionId::rep k = premiere; k < v.rows<Pensions>().size(); ++k) {
            const PensionId ligne{k};
            progressives.push_back(ligne);
            if (v.read<pensions::Regime>()[ligne] == Regime::Rg) {
                planchers.emplace_back(v.read<pensions::Person>()[ligne], ligne);
            }
        }
    }
    const std::vector<FractionClose> closes = clore_progressives(v, t, progressives, ep, ep_groups);
    if (!departs.empty()) {
        std::erase_if(departs, carriere_incomplete);
        // Pension complète après une retraite progressive : son plancher, qui ne sert plus ensuite.
        std::ranges::sort(planchers);
        for (DepartEnRetraite& d : departs) {
            const auto it = std::ranges::lower_bound(planchers, d.person, {}, &std::pair<PersonId, PensionId>::first);
            if (d.effet_rg && it != planchers.end() && it->first == d.person) {
                Cents& plancher = v.write<pensions::Plancher>()[it->second];
                d.plancher_rg = std::exchange(plancher, Cents{0});
            }
        }
        pensions_deja_servies(v, publique_de, rafp_de, rafp, departs);
        const ResultatLiquidations r = liquider_droits_propres(ctx, faits, departs);
        for (const EchecLiquidation& e : r.echecs) {
            log_failure(v, t, e.echec.person, e.appel, e.echec.error);
        }
        for (const PensionsLiquidees& x : r.pensions) {
            if (x.valide) {
                ajouter_pensions(v, x);
            }
        }
    }

    ajouter_rafp(v, t, rafp);

    // 3. Cumul : ce que retiennent les pensions de t des retraités qui travaillent.
    PensionsPropresRg propres = pensions_propres(v, t, n, closes);
    const std::vector<CumulIntegral> integral =
        reduction_du_cumul(v, ctx, t, en_emploi, ep, ep_groups, faits, propres);
    ajouter_suspensions(v, t, propres);

    // 4. Cumul intégral : droits de t, à part, puis nouvelles pensions. Elles suivent 3, qui date le
    // cumul intégral, et ne sont donc jamais réduites ; elles précèdent leur réversion.
    droits_en_cumul_integral(v, ctx, t, integral, ep, ep_groups);
    const auto cumul_de = GroupIndex<PersonId, DroitsCumulId>::from_keys(v.read<droits_cumul::Person>(), n);
    nouvelles_pensions(v, ctx, t, ep, ep_groups, faits, cumul_de, propres);

    // 5. Réversion : fonction publique et RAFP, puis Agirc-Arrco, sans condition de ressources ;
    // enfin régime général, qui les lit toutes.
    const bool selon_total = t + std::chrono::years{1} == kRevalorisationSelonTotal;
    ReversionsPubliques reversions_publiques = reversion_publique(v, ctx, t, mariages, faits);
    const RentesReversion& publiques = reversions_publiques.rentes;
    if (!selon_total) {
        ecrire_reversions_publiques(v, reversions_publiques);
    }
    const RentesReversion agirc_arrco = reversion_agirc_arrco(v, ctx, t, mariages, faits, cumul_de, reversions_aa);
    std::vector<Cents> reversions_rg(n, Cents{0});  // en décembre
    const AutresReversions autres{.publiques = publiques, .agirc_arrco = agirc_arrco};
    reversion(v, ctx, t, ep, ep_groups, faits, unions, unions_de, propres, autres, reversions_rg);

    if (selon_total && !reversions_publiques.echec) {
        std::vector<Cents> total(n, Cents{0});
        for (const DossierReversionPublique& d : reversions_publiques.dossiers) {
            total[d.beneficiaire.value()] =
                pension_totale_de_decembre(d.beneficiaire, t, propres, autres) + reversions_rg[d.beneficiaire.value()];
        }
        const FaitsReversionPublique faits_publics{mariages, faits, v.read<droits_fp::PointsRafp>(),
                                                   reversions_publiques.defunts};
        reversions_publiques.echec =
            journaliser(v, t, revaloriser_reversions_de_2020(ctx, faits_publics, total, reversions_publiques.dossiers));
        ecrire_reversions_publiques(v, reversions_publiques);
    }

    // 6. Service au 1er janvier t+1. Les pensions publiques suivent le point d'indice jusqu'en 2003, puis
    // le même coefficient que celles du régime général : L. 16 CPCMR et décret CNRACL, art. 19.
    const auto pn_person = v.read<pensions::Person>();
    const auto pn_regime = v.read<pensions::Regime>();
    const auto pn_kind = v.read<pensions::Kind>();
    const auto pn_start = v.read<pensions::Start>();
    auto amount = v.write<pensions::MonthlyAmount>();
    auto base = v.write<pensions::BaseAmount>();
    auto surcote = v.write<pensions::SurcoteAmount>();
    auto base_taux_plein = v.write<pensions::BaseAmountTauxPlein>();
    auto minimum = v.write<pensions::MinimumAmount>();
    auto total_en_2019 = v.write<pensions::TotalEn2019>();
    if (t == kMajorationExceptionnelle) {
        majorer_pensions_de_2023(v, ctx, t, faits, propres);
    }
    std::vector<PensionId> rows;
    LotServiceRg srv;
    for (const PensionId r : v.rows<Pensions>()) {
        const PersonId p = pn_person[r];
        // Les réversions suivent leurs propres règles : 5. Une retraite progressive aussi :
        // service_progressif.
        if (is_base(pn_regime[r]) && !is_reversion(pn_kind[r]) && is_definitive(pn_kind[r]) && pn_start[r] < annee.fin &&
            vivant_le(death[p], annee.fin)) {
            rows.push_back(r);
            if (selon_total && pn_kind[r] == PensionKind::DroitPropre) {
                total_en_2019[r] = pension_totale_de_decembre(p, t, propres, autres) + reversions_rg[p.value()];
            }
            srv.ajouter(p, MontantsPensionRg{amount[r], base[r], surcote[r], base_taux_plein[r], minimum[r]}, pn_start[r],
                        total_en_2019[r], serie_de(pn_regime[r]));
        }
    }
    const Year suivante = t + std::chrono::years{1};
    std::vector<unsigned char> srv_failed(n, 0);
    record(v, t, LegislationCall::Service, srv.executer(ctx, suivante), srv, srv_failed);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (srv_failed[srv.person(i).value()] == 0) {
            const MontantsPensionRg m = srv.montants(i);
            amount[rows[i]] = m.total;
            base[rows[i]] = m.base;
            surcote[rows[i]] = m.surcote;
            base_taux_plein[rows[i]] = m.base_taux_plein;
            minimum[rows[i]] = m.minimum;
        }
    }
    service_agirc_arrco(v, ctx, t);
    service_rafp(v, ctx, t);
    service_progressif(v, ctx, t, ep, ep_groups);
}

}  // namespace microsim::legislation
