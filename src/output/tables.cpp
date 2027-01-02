#include "microsim/output/tables.hpp"

#include "columns.hpp"

#include "microsim/calendar.hpp"
#include "microsim/population/schema.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <optional>
#include <type_traits>

namespace microsim::output {

namespace {

using namespace detail;

// Mesures des agrégats, dans l'ordre des colonnes.
enum Measure : std::size_t {
    AliveStart,
    Births,
    Arrivals,
    Deaths,
    AliveEnd,
    Departures,
    PensionsOpened,
    PensionsInService,
    PensionMonthlySum,
    ReversionsOpened,
    ReversionsInService,
    ReversionMonthlySum,
    DroitsRows,
    TrimestresCotises,
    TrimestresAssimiles,
    TrimestresAvpf,
    SalairePorteAuCompte,
    AaPensionsInService,
    AaPensionMonthlySum,
    AaReversionsOpened,
    AaReversionsInService,
    AaReversionMonthlySum,
    SrePensionsOpened,
    SrePensionsInService,
    SrePensionMonthlySum,
    SreReversionsOpened,
    SreReversionsInService,
    SreReversionMonthlySum,
    CnraclPensionsOpened,
    CnraclPensionsInService,
    CnraclPensionMonthlySum,
    CnraclReversionsOpened,
    CnraclReversionsInService,
    CnraclReversionMonthlySum,
    RafpRentesOpened,
    RafpCapitauxOpened,
    RafpRentesInService,
    RafpRenteMonthlySum,
    RafpCapitalSum,
    RafpReversionRentesOpened,
    RafpReversionCapitauxOpened,
    RafpReversionRentesInService,
    RafpReversionRenteMonthlySum,
    RafpReversionCapitalSum,
    Retraites,
    Polypensionnes,
    TotalPensionMonthlySum,
    TotalReversionMonthlySum,
    AspaInService,
    AspaMonthlySum,
    DeparturesCarriereLongue,
    ProgressivesOpened,
    ProgressivesInService,
    ProgressiveMonthlySum,
    AaProgressiveMonthlySum,
    SreProgressiveMonthlySum,
    CnraclProgressiveMonthlySum,
    NouvellesPensionsOpened,
    NouvellesPensionsInService,
    NouvellePensionMonthlySum,
    AaNouvellesPensionsOpened,
    AaNouvellesPensionsInService,
    AaNouvellePensionMonthlySum,
    ReversionsNouvellesOpened,
    ReversionsNouvellesInService,
    ReversionNouvelleMonthlySum,
    AaReversionsNouvellesOpened,
    AaReversionsNouvellesInService,
    AaReversionNouvelleMonthlySum,
    CumulantsInService,
    CumulantsAnnee,
    CumulantsNouvellesRegles,
    PensionsReduites,
    PensionsSuspendues,
    ReductionBaseSum,
    ReductionComplementaireSum,
    SuspensionBaseSum,
    PensionDueSum,
    PensionServieSum,
    kMeasureCount
};
constexpr std::array<std::string_view, kMeasureCount> kMeasureNames{
    "alive_start",           // vivants au 1er janvier de l'année
    "births",                // nés dans l'année
    "arrivals",              // immigration nette de l'année, datée du 1er janvier suivant et comptée dans alive_end
    "deaths",                // décédés dans l'année
    "alive_end",             // vivants au 1er janvier suivant
    "departures",            // départs en retraite de l'année (persons::DateDepart)
    "pensions_opened",       // pensions de droit propre prenant effet dans l'année : le jour du départ, ou plus tard
    "pensions_in_service",   // droit propre en service au 1er janvier suivant (titulaire vivant)
    "pension_monthly_sum",   // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    "reversions_opened",     // réversions prenant effet dans l'année
    "reversions_in_service",  // réversions servies au 1er janvier suivant (titulaire vivant, montant non nul)
    "reversion_monthly_sum",  // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    "droits_rows",           // lignes de droits RG de l'année (personnes ayant un bilan)
    "trimestres_cotises",    // somme des trimestres cotisés de l'année
    "trimestres_assimiles",  // somme des trimestres assimilés de l'année
    "trimestres_avpf",       // somme des trimestres ajoutés par l'assurance vieillesse des parents au foyer
    "salaire_porte_au_compte",  // somme des salaires portés au compte, centimes courants
    // Agirc-Arrco : sa pension prend effet avec celle du régime général, comptée dans "pensions_opened".
    "aa_pensions_in_service",  // droit propre en service au 1er janvier suivant (titulaire vivant)
    "aa_pension_monthly_sum",  // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    "aa_reversions_opened",      // réversions prenant effet dans l'année
    "aa_reversions_in_service",  // réversions servies au 1er janvier suivant (titulaire vivant, non éteintes)
    "aa_reversion_monthly_sum",  // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    // Régimes de base de la fonction publique, mêmes mesures que le régime général.
    "sre_pensions_opened",
    "sre_pensions_in_service",
    "sre_pension_monthly_sum",
    "sre_reversions_opened",
    "sre_reversions_in_service",  // montant non nul : une réversion suspendue par une vie en couple ne compte pas
    "sre_reversion_monthly_sum",
    "cnracl_pensions_opened",
    "cnracl_pensions_in_service",
    "cnracl_pension_monthly_sum",
    "cnracl_reversions_opened",
    "cnracl_reversions_in_service",
    "cnracl_reversion_monthly_sum",
    // Retraite additionnelle de la fonction publique, droit propre. La part des nouveaux
    // retraités en rente, par année d'effet, est rentes / (rentes + capitaux).
    "rafp_rentes_opened",     // rentes prenant effet dans l'année
    "rafp_capitaux_opened",   // capitaux versés dans l'année
    "rafp_rentes_in_service",  // rentes en service au 1er janvier suivant (titulaire vivant)
    "rafp_rente_monthly_sum",  // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    "rafp_capital_sum",  // somme des capitaux versés dans l'année : un versement unique, dans aucune somme mensuelle
    // Réversion de la RAFP.
    "rafp_reversion_rentes_opened",
    "rafp_reversion_capitaux_opened",
    "rafp_reversion_rentes_in_service",  // montant non nul
    "rafp_reversion_rente_monthly_sum",
    "rafp_reversion_capital_sum",
    // Tous régimes, au 1er janvier suivant. La pension totale moyenne est
    // total_pension_monthly_sum / retraites ; la part des polypensionnés, polypensionnes / retraites.
    "retraites",       // personnes qui ont au moins une pension de droit propre en service
    "polypensionnes",  // celles qui en ont une du régime général et une de base de la fonction publique
    "total_pension_monthly_sum",    // droit propre : somme des cinq régimes, capitaux exclus
    "total_reversion_monthly_sum",  // réversion : de même
    // ASPA : à part, jamais comprise dans une somme de pensions.
    "aspa_in_service",   // allocataires au 1er janvier suivant (vivants)
    "aspa_monthly_sum",  // somme de leurs montants mensuels au 1er janvier suivant, centimes courants
    // Départs de l'année à l'âge anticipé (persons::DepartAnticipe), compris dans "departures".
    "departures_carriere_longue",
    // Retraites progressives : des personnes, et non une ligne par régime. Dans aucun autre effectif de
    // pensions ; leurs montants sont compris dans les sommes de droit propre de chaque régime.
    "progressives_opened",
    "progressives_in_service",     // fraction en cours au 1er janvier suivant (vivants)
    "progressive_monthly_sum",     // régime général
    "aa_progressive_monthly_sum",
    "sre_progressive_monthly_sum",
    "cnracl_progressive_monthly_sum",
    // Secondes pensions, acquises en cumul intégral, puis leurs réversions : de même.
    "nouvelles_pensions_opened",
    "nouvelles_pensions_in_service",
    "nouvelle_pension_monthly_sum",
    "aa_nouvelles_pensions_opened",
    "aa_nouvelles_pensions_in_service",
    "aa_nouvelle_pension_monthly_sum",
    "reversions_nouvelles_opened",
    "reversions_nouvelles_in_service",  // montant non nul
    "reversion_nouvelle_monthly_sum",
    "aa_reversions_nouvelles_opened",
    "aa_reversions_nouvelles_in_service",
    "aa_reversion_nouvelle_monthly_sum",
    // Cumul d'un emploi et d'une retraite. Une personne en retraite progressive n'est jamais un
    // cumulant : elle n'a pas de pension complète.
    "cumulants_in_service",  // au 1er janvier suivant : vivants, une pension propre et un emploi
    "cumulants_annee",       // lignes de ReductionsCumul de l'année, même si rien n'est retenu
    "cumulants_nouvelles_regles",  // celles aux règles de 2027
    "pensions_reduites",     // personnes dont une pension est réduite dans l'année
    "pensions_suspendues",   // personnes dont une pension est suspendue dans l'année
    "reduction_base_sum",    // retenues de l'année, centimes courants
    "reduction_complementaire_sum",
    "suspension_base_sum",
    // Pensions de droit propre de l'année, tous régimes, retraites progressives et secondes pensions
    // comprises, capitaux exclus : mensualités dues, puis versées. Toutes les autres sommes sont dues.
    "pension_due_sum",
    "pension_servie_sum",  // due, moins les réductions et la suspension
};

constexpr std::size_t kDiplomas = 3;

/// Mesures d'un régime de base, droit propre ou réversion.
struct MesuresPension {
    Measure ouvertes;
    Measure en_service;
    Measure somme;
};
constexpr MesuresPension mesures_base(Regime r, bool reversion) {
    if (r == Regime::Sre) {
        return reversion ? MesuresPension{SreReversionsOpened, SreReversionsInService, SreReversionMonthlySum}
                         : MesuresPension{SrePensionsOpened, SrePensionsInService, SrePensionMonthlySum};
    }
    if (r == Regime::Cnracl) {
        return reversion
                   ? MesuresPension{CnraclReversionsOpened, CnraclReversionsInService, CnraclReversionMonthlySum}
                   : MesuresPension{CnraclPensionsOpened, CnraclPensionsInService, CnraclPensionMonthlySum};
    }
    return reversion ? MesuresPension{ReversionsOpened, ReversionsInService, ReversionMonthlySum}
                     : MesuresPension{PensionsOpened, PensionsInService, PensionMonthlySum};
}

/// Mensualités dues en y : mois dont le 1er n'est ni avant `effet`, ni à partir de `fin`, ni après le
/// décès. Celui du décès est dû en entier, comme pour les retenues du cumul (est_due,
/// cumul.catala_fr). `effet` et `fin` sont des 1ers du mois.
std::int64_t mensualites_dues(Year y, Date effet, const std::optional<Date>& fin, const std::optional<Date>& death) {
    const Date jan1 = first_day_of(y);
    if (death && *death < jan1) {
        return 0;
    }
    if (effet <= jan1 && !fin && !death) {
        return 12;
    }
    std::int64_t mois = 0;
    for (unsigned m = 0; m < 12; ++m) {
        const Date premier = first_of_month_plus(jan1, std::chrono::months{m});
        mois += effet <= premier && (!fin || premier < *fin) && (!death || premier <= *death) ? 1 : 0;
    }
    return mois;
}

/// Mesures propres aux secondes pensions ; seuls le régime général et l'Agirc-Arrco en servent.
constexpr std::optional<MesuresPension> mesures_nouvelles(Regime r, bool reversion) {
    switch (r) {
        case Regime::Rg:
            return reversion ? MesuresPension{ReversionsNouvellesOpened, ReversionsNouvellesInService,
                                              ReversionNouvelleMonthlySum}
                             : MesuresPension{NouvellesPensionsOpened, NouvellesPensionsInService,
                                              NouvellePensionMonthlySum};
        case Regime::AgircArrco:
            return reversion ? MesuresPension{AaReversionsNouvellesOpened, AaReversionsNouvellesInService,
                                              AaReversionNouvelleMonthlySum}
                             : MesuresPension{AaNouvellesPensionsOpened, AaNouvellesPensionsInService,
                                              AaNouvellePensionMonthlySum};
        case Regime::Sre:
        case Regime::Cnracl:
        case Regime::Rafp: return std::nullopt;
    }
    return std::nullopt;
}

/// Somme mensuelle des retraites progressives d'un régime ; la RAFP n'en a pas.
constexpr std::optional<Measure> somme_progressive(Regime r) {
    switch (r) {
        case Regime::Rg: return ProgressiveMonthlySum;
        case Regime::AgircArrco: return AaProgressiveMonthlySum;
        case Regime::Sre: return SreProgressiveMonthlySum;
        case Regime::Cnracl: return CnraclProgressiveMonthlySum;
        case Regime::Rafp: return std::nullopt;
    }
    return std::nullopt;
}

/// Pensions propres d'une personne.
enum PensionsPropres : std::uint8_t {
    Une = 1,           ///< dans un régime au moins
    DuRegimeGeneral = 2,
    DeLaFonctionPublique = 4,  ///< de base : SRE ou CNRACL
    ProgressiveOuverte = 8,    ///< dans l'année
    ProgressiveEnCours = 16,
};

}  // namespace

YearlyTables::YearlyTables(RunKeys keys, bool pensions_annual)
    : keys_{std::move(keys)}, with_pensions_annual_{pensions_annual} {
    add_keys(aggregates_, keys_);
    aggregates_.columns.push_back(int32_col("year"));
    aggregates_.columns.push_back(dict_col<Sex>("sex"));
    aggregates_.columns.push_back(int32_col("generation"));
    aggregates_.columns.push_back(dict_col<Diploma>("diploma"));
    for (const auto name : kMeasureNames) {
        aggregates_.columns.push_back(int64_col(std::string{name}));
    }

    add_keys(states_, keys_);
    states_.columns.push_back(int32_col("year"));
    states_.columns.push_back(dict_col<Sex>("sex"));
    states_.columns.push_back(int32_col("generation"));
    states_.columns.push_back(dict_col<Diploma>("diploma"));
    states_.columns.push_back(dict_col<EpisodeState>("state"));
    states_.columns.push_back(int64_col("persons"));

    if (with_pensions_annual_) {
        add_keys(pensions_annual_, keys_);
        pensions_annual_.columns.push_back(int32_col("year"));
        pensions_annual_.columns.push_back(int64_col("pension_id"));
        pensions_annual_.columns.push_back(int64_col("person_id"));
        pensions_annual_.columns.push_back(dict_col<Regime>("regime"));
        pensions_annual_.columns.push_back(dict_col<PensionKind>("kind"));
        pensions_annual_.columns.push_back(int64_col("monthly_amount"));
    }
}

void YearlyTables::update_states(const Population& pop) {
    last_state_.resize(pop.size<Persons>(), 0);
    const auto person = pop.get<episodes::Person>();
    const auto state = pop.get<episodes::State>();
    for (std::size_t r = episodes_seen_; r < pop.size<Episodes>(); ++r) {
        const EpisodeId id{static_cast<EpisodeId::rep>(r)};
        last_state_[person[id].value()] = static_cast<std::uint8_t>(state[id]);
    }
    episodes_seen_ = pop.size<Episodes>();
}

void YearlyTables::before_year(const Population& pop) {
    const auto amount = pop.get<pensions::MonthlyAmount>();
    montants_.assign(amount.begin(), amount.end());
    montants_lus_ = true;
}

void YearlyTables::add_year(const Population& pop, Year y) {
    assert(montants_lus_);
    montants_lus_ = false;
    update_states(pop);
    const Date start = first_day_of(y);
    const Date end = first_day_of(y + std::chrono::years{1});
    const std::size_t n = pop.size<Persons>();
    const auto birth = pop.get<persons::BirthDate>();
    const auto death = pop.get<persons::DeathDate>();
    const auto sex = pop.get<persons::Sex>();
    const auto diploma = pop.get<persons::Diploma>();
    const auto arrivee = pop.get<persons::Arrivee>();

    int gmin = static_cast<int>(y);
    for (std::size_t i = 0; i < n; ++i) {
        gmin = std::min(gmin, static_cast<int>(year_of(birth[PersonId{static_cast<PersonId::rep>(i)}])));
    }
    const auto generations = static_cast<std::size_t>(static_cast<int>(y) - gmin + 1);
    const std::size_t cells = 2 * generations * kDiplomas;
    auto cell_of = [&](PersonId p) {
        const std::size_t s = sex[p] == Sex::Male ? 0U : 1U;
        const auto g = static_cast<std::size_t>(static_cast<int>(year_of(birth[p])) - gmin);
        return (s * generations + g) * kDiplomas + static_cast<std::size_t>(diploma[p]);
    };

    std::vector<std::array<std::int64_t, kMeasureCount>> m(cells, std::array<std::int64_t, kMeasureCount>{});
    std::vector<std::array<std::int64_t, kEpisodeStateCount>> st(cells, std::array<std::int64_t, kEpisodeStateCount>{});
    std::vector<std::uint8_t> alive_end(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const PersonId p{static_cast<PersonId::rep>(i)};
        // Le jour du décès compris : une mort du 1er janvier est de l'année qu'elle ouvre.
        // Une arrivée pendant l'année est datée du 1er janvier suivant : elle ne compte pas au début.
        const bool arrived = arrivee[p] == end;
        const bool a0 = !arrived && birth[p] < start && (!death[p] || *death[p] >= start);
        const bool born = !arrived && birth[p] >= start && birth[p] < end;
        const bool a1 = birth[p] < end && (!death[p] || *death[p] >= end);
        if (!a0 && !born && !arrived) {
            continue;
        }
        auto& c = m[cell_of(p)];
        c[AliveStart] += a0 ? 1 : 0;
        c[Births] += born ? 1 : 0;
        c[Arrivals] += arrived ? 1 : 0;
        c[AliveEnd] += a1 ? 1 : 0;
        c[Deaths] += a1 ? 0 : 1;
        alive_end[i] = a1 ? 1 : 0;
        if (a1 && last_state_[i] != 0) {
            ++st[cell_of(p)][last_state_[i] - 1U];
        }
    }

    const auto depart = pop.get<persons::DateDepart>();
    const auto anticipe = pop.get<persons::DepartAnticipe>();
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        if (depart[p] && *depart[p] >= start && *depart[p] < end) {
            auto& c = m[cell_of(p)];
            ++c[Departures];
            c[DeparturesCarriereLongue] += anticipe[p] == DepartAnticipe::CarriereLongue ? 1 : 0;
        }
    }

    const auto pension_person = pop.get<pensions::Person>();
    const auto pension_regime = pop.get<pensions::Regime>();
    const auto pension_kind = pop.get<pensions::Kind>();
    const auto pension_start = pop.get<pensions::Start>();
    const auto amount = pop.get<pensions::MonthlyAmount>();
    const auto pension_end = pop.get<pensions::End>();
    const auto capital = pop.get<pensions::Capital>();
    const auto a_l_effet = pop.get<pensions::AmountAtStart>();
    std::vector<std::uint8_t> propres(n, 0);  // PensionsPropres
    for (std::size_t r = 0; r < pop.size<Pensions>(); ++r) {
        const PensionId id{static_cast<PensionId::rep>(r)};
        const PersonId p = pension_person[id];
        const bool reversion = is_reversion(pension_kind[id]);
        // Une nouvelle pension s'ajoute aux montants, pas aux effectifs, polypensionnés compris :
        // elle suit toujours une première pension, déjà comptée. Une retraite progressive non plus :
        // la pension complète qui la remplace sera comptée à son ouverture. Leurs propres mesures
        // sont plus bas.
        const std::int64_t une = is_nouvelle(pension_kind[id]) || !is_definitive(pension_kind[id]) ? 0 : 1;
        const bool ouverte = pension_start[id] >= start && pension_start[id] < end;
        const bool vivant = alive_end[p.value()] != 0;
        auto& c = m[cell_of(p)];
        const bool rente = capital[id] == Cents{0};  // un capital n'est pas une pension en service
        // Totaux : toute pension en service, sans regarder son régime.
        if (vivant && rente) {
            c[reversion ? TotalReversionMonthlySum : TotalPensionMonthlySum] += amount[id].value();
            if (pension_kind[id] == PensionKind::DroitPropre) {
                const Regime regime = pension_regime[id];
                propres[p.value()] |= static_cast<std::uint8_t>(Une | (regime == Regime::Rg ? DuRegimeGeneral : 0) |
                                                                (is_public_base(regime) ? DeLaFonctionPublique : 0));
            }
        }
        // Mensualités de l'année, au montant de l'année : celui du 1er janvier, ou de l'effet.
        if (!reversion && rente) {
            const Cents montant = r < montants_.size() ? montants_[r] : a_l_effet[id];
            c[PensionDueSum] += (montant * mensualites_dues(y, pension_start[id], pension_end[id], death[p])).value();
        }
        switch (pension_kind[id]) {
            case PensionKind::DroitPropre:
            case PensionKind::Reversion: break;
            case PensionKind::Progressive:
                propres[p.value()] |= static_cast<std::uint8_t>(
                    (ouverte ? ProgressiveOuverte : 0) | (vivant && !pension_end[id] ? ProgressiveEnCours : 0));
                if (const auto somme = somme_progressive(pension_regime[id]); somme && vivant) {
                    c[*somme] += amount[id].value();
                }
                break;
            case PensionKind::NouvellePension:
            case PensionKind::ReversionNouvelle:
                if (const auto mesures = mesures_nouvelles(pension_regime[id], reversion)) {
                    c[mesures->ouvertes] += ouverte ? 1 : 0;
                    if (vivant) {
                        c[mesures->en_service] += amount[id] > Cents{0} ? 1 : 0;
                        c[mesures->somme] += amount[id].value();
                    }
                }
                break;
        }
        // Mesures séparées par régime ; celles sans préfixe sont du régime général.
        switch (pension_regime[id]) {
            case Regime::Rg:
            case Regime::Sre:
            case Regime::Cnracl: {
                const MesuresPension mesures = mesures_base(pension_regime[id], reversion);
                if (ouverte) {
                    c[mesures.ouvertes] += une;
                }
                if (vivant) {
                    c[mesures.en_service] += !reversion || amount[id] > Cents{0} ? une : 0;  // nulle : suspendue
                    c[mesures.somme] += amount[id].value();
                }
                break;
            }
            case Regime::AgircArrco:
                if (ouverte && reversion) {
                    c[AaReversionsOpened] += une;
                }
                if (vivant && reversion) {
                    c[AaReversionsInService] += pension_end[id] ? 0 : une;
                    c[AaReversionMonthlySum] += amount[id].value();
                } else if (vivant) {
                    c[AaPensionsInService] += une;
                    c[AaPensionMonthlySum] += amount[id].value();
                }
                break;
            case Regime::Rafp:
                if (ouverte && rente) {
                    ++c[reversion ? RafpReversionRentesOpened : RafpRentesOpened];
                } else if (ouverte) {
                    ++c[reversion ? RafpReversionCapitauxOpened : RafpCapitauxOpened];
                    c[reversion ? RafpReversionCapitalSum : RafpCapitalSum] += capital[id].value();
                }
                if (vivant && reversion) {
                    c[RafpReversionRentesInService] += amount[id] > Cents{0} ? 1 : 0;
                    c[RafpReversionRenteMonthlySum] += amount[id].value();
                } else if (vivant && rente) {
                    ++c[RafpRentesInService];
                    c[RafpRenteMonthlySum] += amount[id].value();
                }
                break;
        }
        if (with_pensions_annual_ && vivant && rente) {
            push_keys(pensions_annual_, keys_);
            i32(pensions_annual_.columns[2]).push_back(static_cast<std::int32_t>(static_cast<int>(y)));
            i64(pensions_annual_.columns[3]).push_back(static_cast<std::int64_t>(r));
            i64(pensions_annual_.columns[4]).push_back(static_cast<std::int64_t>(p.value()));
            codes(pensions_annual_.columns[5]).push_back(code(pension_regime[id]));
            codes(pensions_annual_.columns[6]).push_back(code(pension_kind[id]));
            i64(pensions_annual_.columns[7]).push_back(amount[id].value());
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (propres[i] != 0) {
            auto& c = m[cell_of(PersonId{static_cast<PersonId::rep>(i)})];
            const bool retraite = (propres[i] & Une) != 0;
            c[Retraites] += retraite ? 1 : 0;
            c[CumulantsInService] +=
                retraite && last_state_[i] == static_cast<std::uint8_t>(EpisodeState::EmploymentPrivate) ? 1 : 0;
            c[ProgressivesOpened] += (propres[i] & ProgressiveOuverte) != 0 ? 1 : 0;
            c[ProgressivesInService] += (propres[i] & ProgressiveEnCours) != 0 ? 1 : 0;
            c[Polypensionnes] += (propres[i] & DuRegimeGeneral) != 0 && (propres[i] & DeLaFonctionPublique) != 0 ? 1 : 0;
        }
    }

    const auto cumulant = pop.get<reductions_cumul::Person>();
    const auto annee_cumul = pop.get<reductions_cumul::Year>();
    const auto regle = pop.get<reductions_cumul::Regle>();
    const auto reduction_base = pop.get<reductions_cumul::ReductionBase>();
    const auto reduction_complementaire = pop.get<reductions_cumul::ReductionComplementaire>();
    const auto suspension = pop.get<reductions_cumul::SuspensionBase>();
    for (const ReductionCumulId r : pop.table<ReductionsCumul>().row_ids()) {
        if (annee_cumul[r] != y) {
            continue;
        }
        auto& c = m[cell_of(cumulant[r])];
        ++c[CumulantsAnnee];
        c[CumulantsNouvellesRegles] += regle[r] == RegleCumul::Nouvelles ? 1 : 0;
        c[PensionsReduites] += reduction_base[r] + reduction_complementaire[r] > Cents{0} ? 1 : 0;
        c[PensionsSuspendues] += suspension[r] > Cents{0} ? 1 : 0;
        c[ReductionBaseSum] += reduction_base[r].value();
        c[ReductionComplementaireSum] += reduction_complementaire[r].value();
        c[SuspensionBaseSum] += suspension[r].value();
    }
    for (auto& c : m) {
        c[PensionServieSum] =
            c[PensionDueSum] - c[ReductionBaseSum] - c[ReductionComplementaireSum] - c[SuspensionBaseSum];
    }

    const auto allocataire = pop.get<allocations::Person>();
    const auto allocation = pop.get<allocations::MonthlyAmount>();
    for (const AllocationId r : pop.table<Allocations>().row_ids()) {
        const PersonId p = allocataire[r];
        if (alive_end[p.value()] != 0 && allocation[r] > Cents{0}) {  // nulle : période close
            auto& c = m[cell_of(p)];
            ++c[AspaInService];
            c[AspaMonthlySum] += allocation[r].value();
        }
    }

    const auto dr_person = pop.get<droits_rg::Person>();
    const auto dr_year = pop.get<droits_rg::Year>();
    const auto dr_cot = pop.get<droits_rg::TrimestresCotises>();
    const auto dr_ass = pop.get<droits_rg::TrimestresAssimiles>();
    const auto dr_avpf = pop.get<droits_rg::TrimestresAvpf>();
    const auto dr_spc = pop.get<droits_rg::SalairePorteAuCompte>();
    for (std::size_t r = 0; r < pop.size<DroitsRg>(); ++r) {
        const DroitsRgId id{static_cast<DroitsRgId::rep>(r)};
        if (dr_year[id] != y) {
            continue;
        }
        auto& c = m[cell_of(dr_person[id])];
        ++c[DroitsRows];
        c[TrimestresCotises] += dr_cot[id].value();
        c[TrimestresAssimiles] += dr_ass[id].value();
        c[TrimestresAvpf] += dr_avpf[id].value();
        c[SalairePorteAuCompte] += dr_spc[id].value();
    }

    const auto year32 = static_cast<std::int32_t>(static_cast<int>(y));
    for (std::size_t s = 0; s < 2; ++s) {
        for (std::size_t g = 0; g < generations; ++g) {
            for (std::size_t d = 0; d < kDiplomas; ++d) {
                const std::size_t k = (s * generations + g) * kDiplomas + d;
                const auto gen = static_cast<std::int32_t>(gmin + static_cast<int>(g));
                const std::int8_t sex_code = static_cast<std::int8_t>(s);
                const std::int8_t dip_code = code(static_cast<Diploma>(d));
                if (m[k][AliveStart] + m[k][Births] + m[k][Arrivals] > 0) {
                    push_keys(aggregates_, keys_);
                    i32(aggregates_.columns[2]).push_back(year32);
                    codes(aggregates_.columns[3]).push_back(sex_code);
                    i32(aggregates_.columns[4]).push_back(gen);
                    codes(aggregates_.columns[5]).push_back(dip_code);
                    for (std::size_t j = 0; j < kMeasureCount; ++j) {
                        i64(aggregates_.columns[6 + j]).push_back(m[k][j]);
                    }
                }
                for (std::size_t e = 0; e < kEpisodeStateCount; ++e) {
                    if (st[k][e] == 0) {
                        continue;
                    }
                    push_keys(states_, keys_);
                    i32(states_.columns[2]).push_back(year32);
                    codes(states_.columns[3]).push_back(sex_code);
                    i32(states_.columns[4]).push_back(gen);
                    codes(states_.columns[5]).push_back(dip_code);
                    codes(states_.columns[6]).push_back(code(static_cast<EpisodeState>(e + 1)));
                    i64(states_.columns[7]).push_back(st[k][e]);
                }
            }
        }
    }
}

// --- Journal d'alignement ----------------------------------------------------------

namespace {

/// Nom de colonne d'un champ du schéma, pour les tables écrites telles quelles.
/// Pas de définition générale : une colonne sans nom ne compile pas.
template <class C>
inline constexpr std::string_view column_name = C::undefined_column_name;

template <> inline constexpr std::string_view column_name<persons::Sex> = "sex";
template <> inline constexpr std::string_view column_name<persons::Diploma> = "diploma";
template <> inline constexpr std::string_view column_name<persons::BirthDate> = "birth_date";
template <> inline constexpr std::string_view column_name<persons::DeathDate> = "death_date";
template <> inline constexpr std::string_view column_name<persons::Household> = "household_id";
template <> inline constexpr std::string_view column_name<persons::PlannedRetirement> = "planned_retirement";
template <> inline constexpr std::string_view column_name<persons::PlannedEffetRg> = "planned_effet_rg";
template <> inline constexpr std::string_view column_name<persons::SearchSince> = "search_since";
template <> inline constexpr std::string_view column_name<persons::Versant> = "versant";
template <> inline constexpr std::string_view column_name<persons::DebutActivite> = "debut_activite";
template <> inline constexpr std::string_view column_name<persons::DepartAnticipe> = "depart_anticipe";
template <> inline constexpr std::string_view column_name<persons::DateDepart> = "date_depart";
template <> inline constexpr std::string_view column_name<persons::PlannedProgressive> = "planned_progressive";
template <> inline constexpr std::string_view column_name<persons::EffetSalaire> = "effet_salaire";
template <> inline constexpr std::string_view column_name<persons::Arrivee> = "arrivee";
template <> inline constexpr std::string_view column_name<persons::RangAvpf> = "rang_avpf";
template <> inline constexpr std::string_view column_name<persons::Inaptitude> = "inaptitude";
template <> inline constexpr std::string_view column_name<persons::DebutInaptitude> = "debut_inaptitude";
template <> inline constexpr std::string_view column_name<unions::PartnerA> = "partner_a";
template <> inline constexpr std::string_view column_name<unions::PartnerB> = "partner_b";
template <> inline constexpr std::string_view column_name<unions::Start> = "start";
template <> inline constexpr std::string_view column_name<unions::End> = "end";
template <> inline constexpr std::string_view column_name<unions::EndReason> = "end_reason";
template <> inline constexpr std::string_view column_name<unions::MarriageDate> = "marriage_date";
template <> inline constexpr std::string_view column_name<filiations::Parent> = "parent";
template <> inline constexpr std::string_view column_name<filiations::Child> = "child";
template <> inline constexpr std::string_view column_name<filiations::Upbringing> = "upbringing";
template <> inline constexpr std::string_view column_name<episodes::Person> = "person_id";
template <> inline constexpr std::string_view column_name<episodes::Start> = "start";
template <> inline constexpr std::string_view column_name<episodes::End> = "end";
template <> inline constexpr std::string_view column_name<episodes::State> = "state";
template <> inline constexpr std::string_view column_name<episodes::Wage> = "wage";
template <> inline constexpr std::string_view column_name<episodes::Quotite> = "quotite";
template <> inline constexpr std::string_view column_name<droits_rg::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_rg::Year> = "year";
template <> inline constexpr std::string_view column_name<droits_rg::SalairePorteAuCompte> = "salaire_porte_au_compte";
template <> inline constexpr std::string_view column_name<droits_rg::TrimestresCotises> = "trimestres_cotises";
template <> inline constexpr std::string_view column_name<droits_rg::TrimestresAssimiles> = "trimestres_assimiles";
template <> inline constexpr std::string_view column_name<droits_rg::TrimestresAvpf> = "trimestres_avpf";
template <> inline constexpr std::string_view column_name<droits_agirc_arrco::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_agirc_arrco::Year> = "year";
template <> inline constexpr std::string_view column_name<droits_agirc_arrco::PointsTranche1> = "points_tranche_1";
template <> inline constexpr std::string_view column_name<droits_agirc_arrco::PointsTranche2> = "points_tranche_2";
template <> inline constexpr std::string_view column_name<droits_fp::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_fp::Year> = "year";
template <> inline constexpr std::string_view column_name<droits_fp::Traitement> = "traitement";
template <> inline constexpr std::string_view column_name<droits_fp::JoursSedentaires> = "jours_sedentaires";
template <> inline constexpr std::string_view column_name<droits_fp::JoursActifs> = "jours_actifs";
template <> inline constexpr std::string_view column_name<droits_fp::Trimestres> = "trimestres";
template <> inline constexpr std::string_view column_name<droits_fp::PointsRafp> = "points_rafp";
template <> inline constexpr std::string_view column_name<droits_fp::TraitementTempsPlein> = "traitement_temps_plein";
template <> inline constexpr std::string_view column_name<droits_fp::JoursLiquidables> = "jours_liquidables";
template <> inline constexpr std::string_view column_name<pensions::Person> = "person_id";
template <> inline constexpr std::string_view column_name<pensions::Regime> = "regime";
template <> inline constexpr std::string_view column_name<pensions::Kind> = "kind";
template <> inline constexpr std::string_view column_name<pensions::Origin> = "origin_id";
template <> inline constexpr std::string_view column_name<pensions::Start> = "start";
template <> inline constexpr std::string_view column_name<pensions::MonthlyAmount> = "monthly_amount";
template <> inline constexpr std::string_view column_name<pensions::AmountAtStart> = "amount_at_start";
template <> inline constexpr std::string_view column_name<pensions::BaseAmount> = "base_amount";
template <> inline constexpr std::string_view column_name<pensions::SurcoteAmount> = "surcote_amount";
template <> inline constexpr std::string_view column_name<pensions::BaseAmountTauxPlein> = "base_amount_taux_plein";
template <> inline constexpr std::string_view column_name<pensions::MinimumAmount> = "minimum_amount";
template <> inline constexpr std::string_view column_name<pensions::Points> = "points";
template <> inline constexpr std::string_view column_name<pensions::Coefficient> = "coefficient";
template <> inline constexpr std::string_view column_name<pensions::PointsMajoration> = "points_majoration";
template <> inline constexpr std::string_view column_name<pensions::Capital> = "capital";
template <> inline constexpr std::string_view column_name<pensions::TrimestresManquants> = "trimestres_manquants";
template <> inline constexpr std::string_view column_name<pensions::End> = "end";
template <> inline constexpr std::string_view column_name<pensions::MontantEntier> = "montant_entier";
template <> inline constexpr std::string_view column_name<pensions::Plancher> = "plancher";
template <> inline constexpr std::string_view column_name<pensions::TotalEn2019> = "total_en_2019";
template <> inline constexpr std::string_view column_name<pensions::MajorationExceptionnelle> = "majoration_exceptionnelle";
template <> inline constexpr std::string_view column_name<pensions::CoefficientTemporaire> = "coefficient_temporaire";
template <> inline constexpr std::string_view column_name<pensions::FinCoefficientTemporaire> =
    "fin_coefficient_temporaire";
template <> inline constexpr std::string_view column_name<droits_reversion::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_reversion::Origin> = "origin_id";
template <> inline constexpr std::string_view column_name<droits_reversion::Regime> = "regime";
template <> inline constexpr std::string_view column_name<droits_reversion::Kind> = "kind";
template <> inline constexpr std::string_view column_name<droits_reversion::Etat> = "etat";
template <> inline constexpr std::string_view column_name<droits_reversion::DateEffet> = "date_effet";
template <> inline constexpr std::string_view column_name<droits_reversion::DateDefinitive> = "date_definitive";
template <> inline constexpr std::string_view column_name<droits_reversion::EnfantsEus> = "enfants_eus";
template <> inline constexpr std::string_view column_name<droits_reversion::DureeAssurance> = "duree_assurance";
template <> inline constexpr std::string_view column_name<droits_reversion::BaseAmount> = "base_amount";
template <> inline constexpr std::string_view column_name<droits_reversion::SurcoteAmount> = "surcote_amount";
template <> inline constexpr std::string_view column_name<droits_reversion::BaseAmountTauxPlein> = "base_amount_taux_plein";
template <> inline constexpr std::string_view column_name<droits_reversion::MontantReduit> = "montant_reduit";
template <> inline constexpr std::string_view column_name<droits_reversion::ServiAnnee> = "servi_annee";
template <> inline constexpr std::string_view column_name<droits_reversion::MajorationAmount> = "majoration_amount";
template <> inline constexpr std::string_view column_name<allocations::Person> = "person_id";
template <> inline constexpr std::string_view column_name<allocations::Start> = "start";
template <> inline constexpr std::string_view column_name<allocations::End> = "end";
template <> inline constexpr std::string_view column_name<allocations::MonthlyAmount> = "monthly_amount";
template <> inline constexpr std::string_view column_name<reductions_cumul::Person> = "person_id";
template <> inline constexpr std::string_view column_name<reductions_cumul::Year> = "year";
template <> inline constexpr std::string_view column_name<reductions_cumul::Regle> = "regle";
template <> inline constexpr std::string_view column_name<reductions_cumul::Revenu> = "revenu";
template <> inline constexpr std::string_view column_name<reductions_cumul::ReductionBase> = "reduction_base";
template <> inline constexpr std::string_view column_name<reductions_cumul::ReductionComplementaire> = "reduction_complementaire";
template <> inline constexpr std::string_view column_name<reductions_cumul::SuspensionBase> = "suspension_base";
template <> inline constexpr std::string_view column_name<reductions_cumul::MoisSuspendus> = "mois_suspendus";
template <> inline constexpr std::string_view column_name<droits_cumul::Person> = "person_id";
template <> inline constexpr std::string_view column_name<droits_cumul::Year> = "year";
template <> inline constexpr std::string_view column_name<droits_cumul::Debut> = "debut";
template <> inline constexpr std::string_view column_name<droits_cumul::SalairePorteAuCompte> = "salaire_porte_au_compte";
template <> inline constexpr std::string_view column_name<droits_cumul::TrimestresCotises> = "trimestres_cotises";
template <> inline constexpr std::string_view column_name<droits_cumul::Jours> = "jours";
template <> inline constexpr std::string_view column_name<droits_cumul::Points> = "points";
template <> inline constexpr std::string_view column_name<alignment_log::Year> = "year";
template <> inline constexpr std::string_view column_name<alignment_log::Event> = "event";
template <> inline constexpr std::string_view column_name<alignment_log::Sex> = "sex";
template <> inline constexpr std::string_view column_name<alignment_log::AgeMin> = "age_min";
template <> inline constexpr std::string_view column_name<alignment_log::AgeMax> = "age_max";
template <> inline constexpr std::string_view column_name<alignment_log::Exposed> = "exposed";
template <> inline constexpr std::string_view column_name<alignment_log::Target> = "target";
template <> inline constexpr std::string_view column_name<alignment_log::Realized> = "realized";
template <> inline constexpr std::string_view column_name<alignment_log::Theta> = "theta";
template <> inline constexpr std::string_view column_name<alignment_log::Status> = "status";
template <> inline constexpr std::string_view column_name<matching_log::Year> = "year";
template <> inline constexpr std::string_view column_name<matching_log::Pool> = "pool";
template <> inline constexpr std::string_view column_name<matching_log::Sex> = "sex";
template <> inline constexpr std::string_view column_name<matching_log::Searching> = "searching";
template <> inline constexpr std::string_view column_name<matching_log::Entered> = "entered";
template <> inline constexpr std::string_view column_name<matching_log::Matched> = "matched";
template <> inline constexpr std::string_view column_name<matching_log::Deceased> = "deceased";
template <> inline constexpr std::string_view column_name<matching_log::Remaining> = "remaining";

template <class T>
inline constexpr bool kIsId = false;
template <class Tag, class Rep>
inline constexpr bool kIsId<Id<Tag, Rep>> = true;

template <class T>
inline constexpr bool kOptionalEnum = false;
template <class E>
inline constexpr bool kOptionalEnum<std::optional<E>> = std::is_enum_v<E>;

/// Colonne de sortie d'une colonne du schéma, selon le type de ses valeurs.
template <class C>
ColumnData convert_column(const Population& pop) {
    using V = typename C::value_type;
    const auto view = pop.get<C>();
    ColumnData out{std::string{column_name<C>}, Int32Data{}, {}};
    if constexpr (std::is_same_v<V, Date>) {
        Date32Data d;
        for (const Date x : view) {
            d.v.push_back(date32(x));
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, std::optional<Date>>) {
        Date32Data d;
        for (const auto& x : view) {
            d.v.push_back(x ? date32(*x) : 0);
            out.valid.push_back(x ? 1 : 0);
        }
        out.values = std::move(d);
    } else if constexpr (kIsId<V>) {
        Int64Data d;
        for (const V x : view) {
            d.v.push_back(x.is_valid() ? static_cast<std::int64_t>(x.value()) : -1);
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Cents> || std::is_same_v<V, CentiPoints> || std::is_same_v<V, Count> ||
                         std::is_same_v<V, CentiJours>) {
        Int64Data d;
        for (const V x : view) {
            d.v.push_back(x.value());
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Trimestres> || std::is_same_v<V, NombreEnfants> || std::is_same_v<V, Taux> ||
                         std::is_same_v<V, Jours> || std::is_same_v<V, Quotite> ||
                         std::is_same_v<V, MilliLog>) {
        Int32Data d;
        for (const V x : view) {
            d.v.push_back(x.value());
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, Year>) {
        Int32Data d;
        for (const V x : view) {
            d.v.push_back(static_cast<int>(x));
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, MoisCivils>) {  // un bit par mois : janvier = 1, décembre = 2048
        Int32Data d;
        for (const V x : view) {
            d.v.push_back(x.bits());
        }
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, int>) {
        Int32Data d;
        d.v.assign(view.begin(), view.end());
        out.values = std::move(d);
    } else if constexpr (std::is_same_v<V, double>) {
        Float64Data d;
        d.v.assign(view.begin(), view.end());
        out.values = std::move(d);
    } else if constexpr (std::is_enum_v<V>) {
        DictData d{{}, dictionary<V>()};
        for (const V x : view) {
            d.codes.push_back(code(x));
        }
        out.values = std::move(d);
    } else if constexpr (kOptionalEnum<V>) {
        using E = typename V::value_type;
        DictData d{{}, dictionary<E>()};
        for (const V& x : view) {
            d.codes.push_back(x ? code(*x) : std::int8_t{0});
            out.valid.push_back(x ? 1 : 0);
        }
        out.values = std::move(d);
    } else {
        static_assert(sizeof(V) == 0, "type de colonne sans conversion de sortie");
    }
    return out;
}

/// Table du schéma, toutes colonnes : scenario, replication, id, puis les colonnes.
template <class TableT>
TableData dump_table(const Population& pop, const RunKeys& keys) {
    using Tag = typename TableT::tag;
    TableData t;
    add_keys(t, keys);
    const std::size_t rows = pop.size<Tag>();
    t.columns.push_back(int64_col("id"));
    for (std::size_t r = 0; r < rows; ++r) {
        push_keys(t, keys);
        i64(t.columns[2]).push_back(static_cast<std::int64_t>(r));
    }
    [&]<class... Cs>(TypeList<Cs...>) { (t.columns.push_back(convert_column<Cs>(pop)), ...); }(
        typename TableT::columns{});
    return t;
}

}  // namespace

TableData alignment_table(const Population& pop, const RunKeys& keys) {
    return dump_table<AlignmentLogTable>(pop, keys);
}

TableData matching_table(const Population& pop, const RunKeys& keys) {
    return dump_table<MatchingLogTable>(pop, keys);
}

std::string_view panel_table_name(scenario::PanelTable t) noexcept {
    switch (t) {
        case scenario::PanelTable::Persons: return "persons";
        case scenario::PanelTable::Unions: return "unions";
        case scenario::PanelTable::Filiations: return "filiations";
        case scenario::PanelTable::Episodes: return "episodes";
        case scenario::PanelTable::DroitsRg: return "droits_rg";
        case scenario::PanelTable::DroitsAgircArrco: return "droits_agirc_arrco";
        case scenario::PanelTable::DroitsFp: return "droits_fp";
        case scenario::PanelTable::Pensions: return "pensions";
        case scenario::PanelTable::DroitsReversion: return "droits_reversion";
        case scenario::PanelTable::Allocations: return "allocations";
        case scenario::PanelTable::ReductionsCumul: return "reductions_cumul";
        case scenario::PanelTable::DroitsCumul: return "droits_cumul";
    }
    return "?";
}

TableData panel_table(const Population& pop, scenario::PanelTable t, const RunKeys& keys) {
    switch (t) {
        case scenario::PanelTable::Persons: return dump_table<PersonsTable>(pop, keys);
        case scenario::PanelTable::Unions: return dump_table<UnionsTable>(pop, keys);
        case scenario::PanelTable::Filiations: return dump_table<FiliationsTable>(pop, keys);
        case scenario::PanelTable::Episodes: return dump_table<EpisodesTable>(pop, keys);
        case scenario::PanelTable::DroitsRg: return dump_table<DroitsRgTable>(pop, keys);
        case scenario::PanelTable::DroitsAgircArrco: return dump_table<DroitsAgircArrcoTable>(pop, keys);
        case scenario::PanelTable::DroitsFp: return dump_table<DroitsFpTable>(pop, keys);
        case scenario::PanelTable::Pensions: return dump_table<PensionsTable>(pop, keys);
        case scenario::PanelTable::DroitsReversion: return dump_table<DroitsReversionTable>(pop, keys);
        case scenario::PanelTable::Allocations: return dump_table<AllocationsTable>(pop, keys);
        case scenario::PanelTable::ReductionsCumul: return dump_table<ReductionsCumulTable>(pop, keys);
        case scenario::PanelTable::DroitsCumul: return dump_table<DroitsCumulTable>(pop, keys);
    }
    return {};
}

}  // namespace microsim::output
