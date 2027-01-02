#include "microsim/legislation/coefficient_temporaire.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/carriere_longue.hpp"
#include "microsim/legislation/droits_arretes.hpp"
#include "microsim/legislation/lots_rg.hpp"
#include "microsim/macro/hypotheses.hpp"

#include "tranches.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <span>

namespace microsim::legislation {

namespace {

using std::chrono::years;

constexpr Date jour(int annee, unsigned mois, unsigned j) {
    return std::chrono::sys_days{Year{annee} / std::chrono::month{mois} / std::chrono::day{j}};
}

// Bornes de l'accord (articles 98 à 100) : elles évitent des essais inutiles. La règle les applique elle-même.
constexpr Date kPremiereNaissance = jour(1957, 1, 1);
constexpr Date kPremierEffet = jour(2019, 1, 1);
constexpr Date kFinDeLaSolidarite = jour(2023, 12, 1);
constexpr Date kFinDesMajorants = jour(1961, 9, 1);  ///< naissances
constexpr Taux kTauxPlein{100'000};
/// Âge avant lequel aucune pension du régime général ne s'ouvre au taux plein : carrières longues comprises.
constexpr years kAgeMinimal{56};
constexpr years kReportMax{4};

// Revenu fiscal estimé (EAD-079), en cent-millièmes.
/// Part imposable d'un salaire brut : cotisations et abattement de 10 % déduits.
constexpr std::int64_t kPartImposable = 73'000;
/// Allocation de chômage, en part du salaire qu'elle remplace.
constexpr std::int64_t kAllocationChomage = 57'000;
/// Pensions d'un retraité, en part de ses revenus de la dernière année entière d'avant son départ.
constexpr std::int64_t kPensionApresDepart = 60'000;

Cents part(Cents montant, std::int64_t taux) noexcept {
    return Cents{(montant.value() * taux + 50'000) / 100'000};
}

/// Revenus bruts d'une année, en euros courants de l'année `monnaie`.
Cents revenus_bruts(const FaitsDroitsPropres& faits, PersonId p, Year annee, double indice) {
    const EpisodeColumns& ep = faits.publics.ep;
    const std::span<const EpisodeId> eps = faits.publics.episodes_de[p];
    const Fenetre f = annee_civile(annee);
    Cents total = revenus_d_activite(bilan(ep, eps, f), indice);
    for (const Emploi e : {Emploi::Prive, Emploi::FpSedentaire, Emploi::FpActive}) {
        total += part(macro::en_euros_courants(chomage_apres_emploi(ep, eps, e, f).salaire_reference, indice),
                      kAllocationChomage);
    }
    return total;
}

/// Conjoint marié de `p` à la date `d`.
std::optional<PersonId> conjoint(const FaitsMariages& m, PersonId p, Date d) {
    for (const UnionId u : m.unions_de[p]) {
        const std::optional<Date>& mariage = m.unions.marriage[u];
        const std::optional<Date>& fin = m.unions.end[u];
        if (mariage && *mariage <= d && (!fin || *fin > d)) {
            return m.unions.a[u] == p ? m.unions.b[u] : m.unions.a[u];
        }
    }
    return std::nullopt;
}

struct Demande {
    std::size_t rang;  ///< dans r.pensions
    PersonId person;
    Date naissance;
    Date effet;
};

/// Taux plein à des dates passées, par essais de liquidation au régime général.
class EssaisTauxPlein {
public:
    EssaisTauxPlein(const ContexteRg& ctx, const FaitsDroitsPropres& faits, std::vector<EchecLiquidation>& echecs)
        : ctx_{&ctx}, faits_{&faits}, echecs_{&echecs} {}

    /// Une réponse par demande : la pension du régime général prise ce jour-là serait-elle ouverte et sans
    /// décote ? Personnes distinctes, dates quelconques.
    [[nodiscard]] std::vector<bool> au_taux_plein(std::span<const PersonneDatee> demandes) {
        std::map<Year, std::vector<std::size_t>> par_annee;
        for (std::size_t i = 0; i < demandes.size(); ++i) {
            par_annee[year_of(demandes[i].date)].push_back(i);
        }
        std::vector<bool> plein(demandes.size(), false);
        for (const auto& [annee, rangs] : par_annee) {
            essayer(annee, demandes, rangs, plein);
        }
        return plein;
    }

private:
    void noter(const BatchResult& r) {
        for (const LegislationFailure& f : r ? std::vector<LegislationFailure>{} : r.error()) {
            echecs_->push_back({LegislationCall::Liquidation, f});
        }
    }

    void essayer(Year annee, std::span<const PersonneDatee> demandes, std::span<const std::size_t> rangs,
                 std::vector<bool>& plein) {
        std::vector<PersonneDatee> de_l_annee;
        std::vector<DemandeCarriereLongue> longues_demandees;
        for (const std::size_t i : rangs) {
            de_l_annee.push_back(demandes[i]);
            longues_demandees.push_back({.person = demandes[i].person, .effet = demandes[i].date});
        }
        const DroitsArretes droits{*ctx_, *faits_, annee, de_l_annee};
        echecs_->insert(echecs_->end(), droits.echecs().begin(), droits.echecs().end());
        const FaitsDroitsPropres& arretes = droits.faits();
        CarrieresLongues longues = arretes.carrieres_longues();
        noter(longues.compter_2023(*ctx_, longues_demandees));

        LotCarrieresRg carrieres{arretes.familles, arretes.dr};
        for (const PersonneDatee& x : de_l_annee) {
            carrieres.ouvrir(x.person, x.date, arretes.droits_de[x.person]);
            arretes.publics.verser(x.person, x.date, carrieres);
        }
        noter(carrieres.executer(*ctx_));
        LotLiquidationRg liq;
        for (std::size_t k = 0; k < de_l_annee.size(); ++k) {
            const PersonneDatee& x = de_l_annee[k];
            liq.ouvrir(x.person, arretes.birth[x.person], x.date, carrieres.enfants(k), longues[x.person]);
            carrieres.verser(k, liq);
            liq.fermer();
        }
        noter(liq.executer(*ctx_));
        for (std::size_t k = 0; k < de_l_annee.size(); ++k) {
            plein[rangs[k]] =
                liq.statut(k) != StatutLiquidation::DroitNonOuvert && liq.trimestres_decote(k) == Trimestres{0};
        }
    }

    const ContexteRg* ctx_;
    const FaitsDroitsPropres* faits_;
    std::vector<EchecLiquidation>* echecs_;
};

struct ReportConnu {
    years annees{0};
    TauxPleinRempli rempli = TauxPleinRempli::Ensuite;
};

/// Années de report de chaque demande, et période où le taux plein était déjà rempli.
std::vector<ReportConnu> reports(EssaisTauxPlein& essais, std::span<const Demande> demandes) {
    std::vector<ReportConnu> out(demandes.size());
    // `rempli` à la date `d` : le taux plein l'était avant elle.
    const auto dater = [](ReportConnu& x, Date d) {
        if (d <= kPremierEffet) {
            x.rempli = TauxPleinRempli::AvantJanvier2019;
        } else if (d <= kFinDeLaSolidarite && x.rempli == TauxPleinRempli::Ensuite) {
            x.rempli = TauxPleinRempli::AvantDecembre2023;
        }
    };
    const auto essayer = [&](const std::vector<std::size_t>& rangs, const auto& date_de) {
        std::vector<PersonneDatee> dates;
        for (const std::size_t i : rangs) {
            dates.push_back({demandes[i].person, date_de(i)});
        }
        const std::vector<bool> plein = essais.au_taux_plein(dates);
        std::vector<std::size_t> reussis;
        for (std::size_t k = 0; k < rangs.size(); ++k) {
            if (plein[k]) {
                reussis.push_back(rangs[k]);
                dater(out[rangs[k]], dates[k].date);
            }
        }
        return reussis;
    };
    const auto assez_age = [&](std::size_t i, Date d) { return add_years(demandes[i].naissance, kAgeMinimal) <= d; };

    // Naissances depuis septembre 1961, effets depuis décembre 2023 : rien ne s'applique sans un taux plein
    // rempli avant cette date.
    std::vector<std::size_t> en_lice;
    std::vector<std::size_t> recents;
    for (std::size_t i = 0; i < demandes.size(); ++i) {
        const Demande& x = demandes[i];
        if (x.naissance < kFinDesMajorants || x.effet < kFinDeLaSolidarite) {
            en_lice.push_back(i);
        } else if (assez_age(i, kFinDeLaSolidarite)) {
            recents.push_back(i);
        }
    }
    recents = essayer(recents, [](std::size_t) { return kFinDeLaSolidarite; });
    en_lice.insert(en_lice.end(), recents.begin(), recents.end());
    std::ranges::sort(en_lice);

    // Un an plus tôt, puis deux, trois et quatre, tant que l'essai donne le taux plein.
    std::vector<std::size_t> premier_echec;
    for (years k{1}; k <= kReportMax && !en_lice.empty(); k += years{1}) {
        std::erase_if(en_lice, [&](std::size_t i) { return !assez_age(i, add_years(demandes[i].effet, -k)); });
        const std::vector<std::size_t> avant = en_lice;
        en_lice = essayer(en_lice, [&](std::size_t i) { return add_years(demandes[i].effet, -k); });
        for (const std::size_t i : en_lice) {
            out[i].annees = k;
        }
        if (k == years{1}) {
            std::ranges::set_difference(avant, en_lice, std::back_inserter(premier_echec));
        }
    }
    // Moins d'un an de report, effet de 2019 : le taux plein a pu être rempli avant janvier.
    std::erase_if(premier_echec, [&](std::size_t i) {
        return year_of(demandes[i].effet) != year_of(kPremierEffet) || !assez_age(i, kPremierEffet);
    });
    [[maybe_unused]] const std::vector<std::size_t> des_2019 =
        essayer(premier_echec, [](std::size_t) { return kPremierEffet; });
    return out;
}

/// Colonnes d'un lot de coefficients temporaires.
struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<Taux> anticipation;
    std::vector<years> report;
    std::vector<TauxPleinRempli> rempli;
    std::vector<Cents> dernier;
    std::vector<Cents> avant_dernier;
    std::vector<DemiParts> demi_parts;
    std::vector<Taux> coefficient;
    std::vector<Date> fin;

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx) {
        const std::size_t n = person.size();
        coefficient.assign(n, kTauxPlein);
        fin = effet;
        return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t terme) {
            const auto t = [&](const auto& c) { return std::span{c}.subspan(debut, terme - debut); };
            const auto s = [&](auto& c) { return std::span{c}.subspan(debut, terme - debut); };
            return ctx.backend.coefficient_temporaire(
                CoefficientTemporaireIn{t(person), t(naissance), t(effet), t(anticipation), t(report), t(rempli),
                                        t(dernier), t(avant_dernier), t(demi_parts)},
                CoefficientTemporaireOut{s(coefficient), s(fin)});
        });
    }
};

}  // namespace

RevenuFiscal revenu_fiscal(const ContexteRg& ctx, const FaitsDroitsPropres& faits, PersonId p, Date effet,
                           Year annee) {
    const double indice = ctx.indices->salaire(annee);
    const auto de = [&](PersonId q) {
        // Année du départ ou suivante : ses pensions remplacent les revenus de la dernière année entière.
        const std::optional<Date>& depart = faits.publics.depart[q];
        if (depart && year_of(*depart) <= annee) {
            return part(revenus_bruts(faits, q, year_of(*depart) - years{1}, indice), kPensionApresDepart);
        }
        return revenus_bruts(faits, q, annee, indice);
    };
    Cents total = de(p);
    const std::optional<PersonId> epoux = conjoint(faits.mariages, p, effet);
    if (epoux) {
        total += de(*epoux);
    }
    return {part(total, kPartImposable), DemiParts{epoux ? 2 : 0}};
}

void appliquer_coefficients_temporaires(const ContexteRg& ctx, const FaitsDroitsPropres& faits,
                                        ResultatLiquidations& r) {
    std::vector<Demande> demandes;
    for (std::size_t i = 0; i < r.pensions.size(); ++i) {
        const PensionsLiquidees& x = r.pensions[i];
        // Trop jeune en décembre 2023 : aucun des deux coefficients ne peut plus s'appliquer.
        if (add_years(faits.birth[x.person], kAgeMinimal) > kFinDeLaSolidarite) {
            continue;
        }
        if (x.valide && x.agirc_arrco && !x.servies && x.agirc_arrco->pension.coefficient == kTauxPlein &&
            *x.effet_rg >= kPremierEffet && faits.birth[x.person] >= kPremiereNaissance) {
            demandes.push_back({i, x.person, faits.birth[x.person], *x.effet_rg});
        }
    }
    if (demandes.empty()) {
        return;
    }
    const std::size_t echecs_d_avant = r.echecs.size();
    EssaisTauxPlein essais{ctx, faits, r.echecs};
    const std::vector<ReportConnu> report = reports(essais, demandes);
    Lot lot;
    for (std::size_t k = 0; k < demandes.size(); ++k) {
        const Demande& d = demandes[k];
        const Year t = year_of(d.effet);
        if (!ctx.indices->couvre(t - years{2}) || !ctx.indices->couvre(t - years{3})) {
            r.echecs.push_back({LegislationCall::LiquidationAgircArrco, {d.person, LegislationError::MissingBareme}});
            continue;
        }
        const RevenuFiscal dernier = revenu_fiscal(ctx, faits, d.person, d.effet, t - years{2});
        const RevenuFiscal avant_dernier = revenu_fiscal(ctx, faits, d.person, d.effet, t - years{3});
        lot.person.push_back(d.person);
        lot.naissance.push_back(d.naissance);
        lot.effet.push_back(d.effet);
        lot.anticipation.push_back(kTauxPlein);
        lot.report.push_back(report[k].annees);
        lot.rempli.push_back(report[k].rempli);
        lot.dernier.push_back(dernier.revenu);
        lot.avant_dernier.push_back(avant_dernier.revenu);
        lot.demi_parts.push_back(dernier.demi_parts_en_plus);
    }
    if (const BatchResult e = lot.executer(ctx); !e) {
        for (const LegislationFailure& f : e.error()) {
            r.echecs.push_back({LegislationCall::LiquidationAgircArrco, f});
        }
    }
    // Une personne en échec perd sa liquidation ; un échec sans personne les perd toutes.
    std::vector<PersonId> en_echec;  // peu nombreuses
    bool tous = false;
    for (std::size_t k = echecs_d_avant; k < r.echecs.size(); ++k) {
        const PersonId p = r.echecs[k].echec.person;
        if (p.is_valid() && p.value() < faits.birth.size()) {
            en_echec.push_back(p);
        } else {
            tous = true;
        }
    }
    std::vector<PensionDatee> pensions;
    std::vector<std::size_t> rangs;
    std::size_t k = 0;
    for (const Demande& d : demandes) {
        PensionsLiquidees& x = r.pensions[d.rang];
        const bool dans_le_lot = k < lot.person.size() && lot.person[k] == d.person;
        const std::size_t ligne = dans_le_lot ? k++ : k;
        if (tous || std::ranges::find(en_echec, d.person) != en_echec.end()) {
            x.valide = false;
        } else if (dans_le_lot && lot.coefficient[ligne] != kTauxPlein) {
            PensionAgircArrco& pension = x.agirc_arrco->pension;
            pension.temporaire = {.valeur = lot.coefficient[ligne], .debut = d.effet, .fin = lot.fin[ligne]};
            pensions.push_back({d.person, year_of(d.effet), pension});
            rangs.push_back(d.rang);
        }
    }
    std::vector<MontantsAgircArrco> montants;
    if (const BatchResult e = montants_agirc_arrco(ctx, pensions, montants); !e) {
        for (const LegislationFailure& f : e.error()) {
            r.echecs.push_back({LegislationCall::ServiceAgircArrco, f});
        }
        for (const std::size_t i : rangs) {
            r.pensions[i].valide = false;
        }
        return;
    }
    for (std::size_t j = 0; j < rangs.size(); ++j) {
        r.pensions[rangs[j]].agirc_arrco->montants = montants[j];
    }
}

}  // namespace microsim::legislation
