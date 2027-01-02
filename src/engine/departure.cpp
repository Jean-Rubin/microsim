#include "microsim/engine/departure.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/progressive.hpp"
#include "microsim/engine/valeur_option.hpp"
#include "microsim/legislation/agirc_arrco.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/carriere_longue.hpp"
#include "microsim/legislation/droits_arretes.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/ouverture.hpp"
#include "microsim/legislation/pension_publique.hpp"
#include "microsim/legislation/rafp.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/population/inaptitude.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace microsim {

using namespace legislation;

namespace {

using V = View<DepartureAccess>;

/// Ce qu'une liquidation d'essai apprend à un module de départ : celle du régime public pour
/// qui y a droit à la date essayée, celle du régime général pour les autres.
struct Issue {
    bool ouvert = false;  ///< droit ouvert à la date essayée ; sinon, decote et surcote valent 0
    Trimestres decote;
    Trimestres surcote;
    bool publique = false;  ///< assez de services pour une pension publique
    bool carriere_longue = false;  ///< seul l'âge abaissé des carrières longues ouvre tous les régimes essayés

    [[nodiscard]] bool taux_plein() const noexcept { return ouvert && decote == Trimestres{0}; }
};

/// Départ et pensions de base, par personne : ce que la planification sait à la fin de t.
struct Situations {
    std::vector<std::optional<Date>> depart;  ///< absent : ni parti, ni départ planifié
    std::vector<unsigned char> historique;    ///< au moins un épisode
    std::vector<unsigned char> services;      ///< au moins un emploi public
    std::vector<unsigned char> rg;            ///< pension propre du régime général ouverte
};

Situations situations(V v) {
    const std::size_t n = v.read<persons::BirthDate>().size();
    const auto depart = v.read<persons::DateDepart>();
    Situations s{std::vector<std::optional<Date>>(depart.begin(), depart.end()), std::vector<unsigned char>(n, 0),
                 std::vector<unsigned char>(n, 0), std::vector<unsigned char>(n, 0)};
    const auto ep_person = v.read<episodes::Person>();
    const auto ep_state = v.read<episodes::State>();
    for (const EpisodeId e : v.rows<Episodes>()) {
        s.historique[ep_person[e].value()] = 1;
        if (ep_state[e] == EpisodeState::EmploymentFpSedentaire ||
            ep_state[e] == EpisodeState::EmploymentFpActive) {
            s.services[ep_person[e].value()] = 1;
        }
    }
    const auto pn_person = v.read<pensions::Person>();
    const auto pn_regime = v.read<pensions::Regime>();
    const auto pn_kind = v.read<pensions::Kind>();
    for (const PensionId r : v.rows<Pensions>()) {
        if (pn_kind[r] == PensionKind::DroitPropre && pn_regime[r] == Regime::Rg) {
            s.rg[pn_person[r].value()] = 1;
        }
    }
    return s;
}

/// Ajoute les départs planifiés, qui n'ont pas encore d'épisode.
void ajouter_departs_planifies(V v, Situations& s) {
    const auto planned = v.read<persons::PlannedRetirement>();
    for (const PersonId p : v.rows<Persons>()) {
        if (planned[p]) {
            s.depart[p.value()] = planned[p];
        }
    }
}

/// Candidats au départ de l'année : vivants au 1er janvier, non retraités, avec un historique, et
/// assez âgés avant la fin de l'année. Le rejeu connaît les décès à venir : Essais::peut_partir
/// écarte une date que le décès précède.
std::vector<PersonId> candidats(V v, const Situations& s, const DepartureParams& params, Year annee) {
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const Date debut = first_day_of(annee);
    const Date fin = first_day_of(annee + std::chrono::years{1});
    std::vector<PersonId> out;
    for (const PersonId p : v.rows<Persons>()) {
        const std::size_t i = p.value();
        const bool vivant = !death[p] || *death[p] > debut;
        if (vivant && s.historique[i] != 0 && !s.depart[i] && add_years(birth[p], params.age_examen) < fin) {
            out.push_back(p);
        }
    }
    return out;
}

/// Personnes parties avant la fin de l'année, sans pension du régime général, et vivantes
/// au départ comme au 1er janvier. Le rejeu connaît les décès à venir : LegislationRg
/// écarte un effet que le décès précède.
std::vector<PersonId> sans_pension_rg(V v, const Situations& s, Year annee) {
    const auto death = v.read<persons::DeathDate>();
    const Date debut = first_day_of(annee);
    const Date fin = first_day_of(annee + std::chrono::years{1});
    std::vector<PersonId> out;
    for (const PersonId p : v.rows<Persons>()) {
        const std::optional<Date>& depart = s.depart[p.value()];
        if (depart && *depart < fin && s.rg[p.value()] == 0 && (!death[p] || *death[p] > std::max(debut, *depart))) {
            out.push_back(p);
        }
    }
    return out;
}

/// Régime dont une liquidation d'essai rend l'issue.
enum class Essai : std::uint8_t {
    Depart,         ///< public pour qui y a droit à cette date, régime général pour les autres
    RegimeGeneral,  ///< régime général, pour tous
    Progressive,    ///< retraite progressive : ouverte si chacun des régimes de base l'accorde
};

/// Effet au régime général de qui part avec une pension publique.
enum class EffetRg : std::uint8_t {
    AuTauxPlein,  ///< il attend le taux plein (EAD-039)
    AuDepart,     ///< le jour du départ si le droit y est ouvert ; sinon, il attend aussi le taux plein
};

/// Liquidations d'essai, dans l'année t + 1, des personnes qui restent en lice : tout ce que les
/// modules de départ et la planification des effets ont en commun.
class Essais {
public:
    /// `personnes` : toutes celles qui seront essayées. `s` doit survivre aux essais.
    Essais(V v, const ContexteRg& ctx, const Situations& s, const YearContext& yctx,
           const std::vector<PersonId>& personnes)
        : v_{v},
          ctx_{&ctx},
          situations_{&s},
          seed_{yctx.seed},
          replication_{yctx.replication},
          t_{yctx.year},
          annee_{yctx.year + std::chrono::years{1}},
          debut_{first_day_of(annee_)},
          n_{v.read<persons::BirthDate>().size()},
          birth_{v.read<persons::BirthDate>()},
          death_{v.read<persons::DeathDate>()},
          anticipe_{v.read<persons::DepartAnticipe>()},
          ep_{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(), v.read<episodes::Wage>(), v.read<episodes::Quotite>(),
              SalarieColumns{ctx.salaires, v.read<episodes::Person>(), v.read<persons::BirthDate>(),
                                          v.read<persons::Diploma>(), v.read<persons::EffetSalaire>()}},
          ep_groups_{GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), n_)},
          dr_{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
              v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>(),
              v.read<droits_rg::TrimestresAvpf>()},
          dr_groups_{GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), masque(personnes, n_))},
          fp_groups_{GroupIndex<PersonId, DroitsFpId>::from_keys(v.read<droits_fp::Person>(), masque(personnes, n_))},
          services_{.fp = {v.read<droits_fp::Year>(), v.read<droits_fp::Traitement>(),
                           v.read<droits_fp::JoursSedentaires>(), v.read<droits_fp::JoursActifs>(),
                           v.read<droits_fp::Trimestres>(), v.read<droits_fp::TraitementTempsPlein>(),
                           v.read<droits_fp::JoursLiquidables>()},
                    .lignes_de = fp_groups_,
                    .ep = ep_,
                    .episodes_de = ep_groups_,
                    .versant = v.read<persons::Versant>(),
                    .depart = v.read<persons::DateDepart>()},
          familles_{FamillesColumns{v.read<persons::Sex>(), birth_, v.read<persons::DeathDate>(),
                                    v.read<filiations::Parent>(), v.read<filiations::Child>(),
                                    v.read<filiations::Upbringing>(), v.read<persons::RangAvpf>(), v.read<persons::Inaptitude>(),
                                    v.read<persons::DebutInaptitude>()}},
          echec_(n_, 0),
          issue_(n_),
          longues_{birth_, v.read<persons::DebutActivite>(), dr_, dr_groups_, familles_, services_},
          carrieres_{familles_, dr_} {}
    Essais(const Essais&) = delete;  // carrieres_ désigne familles_, services_ les index
    Essais& operator=(const Essais&) = delete;

    /// Met en lice `ps`, à la place des personnes qui restaient.
    void mettre_en_lice(std::vector<PersonId> ps) {
        restants_ = std::move(ps);
        // Trimestres de 2023 avant la réforme : les mêmes pour tous les essais de l'année.
        std::vector<DemandeCarriereLongue> demandes;
        demandes.reserve(restants_.size());
        for (const PersonId p : restants_) {
            demandes.push_back({.person = p, .effet = mois(11), .depart = situations_->depart[p.value()]});
        }
        journaliser(longues_.compter_2023(*ctx_, demandes), *this);
    }

    /// Premier jour du mois m (0 à 11) de l'année planifiée.
    [[nodiscard]] Date mois(int m) const noexcept { return first_of_month_plus(debut_, std::chrono::months{m}); }
    [[nodiscard]] Year annee() const noexcept { return annee_; }

    [[nodiscard]] std::span<const PersonId> restants() const noexcept { return restants_; }
    /// Retire de la course les personnes que `sort` désigne, et celles en échec.
    template <class Pred>
    void retirer_si(Pred&& sort) {
        std::erase_if(restants_, [&](PersonId p) { return echec_[p.value()] != 0 || sort(p); });
    }

    /// Issue du dernier essai pour p. Un échec du backend compte comme un droit fermé.
    [[nodiscard]] const Issue& issue(PersonId p) const noexcept { return issue_[p.value()]; }

    /// p, vivant le jour d, est dans une situation commencée avant. Une transition tirée le 31
    /// décembre ouvre un épisode au 1er janvier : partir ce jour-là le laisserait vide.
    [[nodiscard]] bool peut_partir(PersonId p, Date d) const noexcept {
        const std::optional<Date>& deces = death_[p];
        return ep_.start[situation(p, d)] < d && (!deces || *deces > d);
    }

    /// p est inapte ou invalide, et sa situation au 1er janvier fait que son départ ne dépend pas du module
    /// (Planification::planifier_inaptes).
    [[nodiscard]] bool depart_d_inapte(PersonId p) const noexcept {
        const std::optional<Date>& debut = debut_inaptitude(p);
        if (!debut || *debut > debut_) {
            return false;
        }
        const EpisodeState s = ep_.state[situation(p, debut_)];
        return !is_employment(s) || (s == EpisodeState::EmploymentPrivate &&
                                     familles_.colonnes().inaptitude[p] == Inaptitude::Inapte);
    }

    /// Pour chaque restant, par personne : l'inaptitude lui ouvre le droit depuis au moins `delai(p)` à la date d.
    template <class Delai>
    [[nodiscard]] std::vector<unsigned char> inaptitude_ouverte(Date d, Delai&& delai) {
        LotOuverture lot;
        for (const PersonId p : restants_) {
            lot.ajouter(p, birth_[p], first_of_month_plus(d, -delai(p)), debut_inaptitude(p));
        }
        journaliser(lot.executer(*ctx_), lot);
        std::vector<unsigned char> ouvert(n_, 0);
        for (std::size_t i = 0; i < lot.size(); ++i) {
            ouvert[lot.person(i).value()] = lot.atteint(i) ? 1 : 0;
        }
        return ouvert;
    }

    /// La réforme du 1er septembre 2023 peut refermer le droit pour carrière longue de p dans
    /// l'année planifiée, si un levier abaisse la durée requise : la clause de sauvegarde l'ignore.
    /// Décembre n'écarte donc pas p.
    [[nodiscard]] bool reforme_de_2023(PersonId p) const noexcept {
        using namespace std::chrono_literals;
        return annee_ == 2023y && longues_[p].debut && birth_[p] >= Date{std::chrono::sys_days{1961y / 9 / 1}} &&
               birth_[p] <= Date{std::chrono::sys_days{1963y / 12 / 31}};
    }

    /// p, dont `decembre` est l'issue en décembre, n'a pas eu de décote plus faible dans l'année :
    /// l'âge et la durée ne reculent pas. Qui en a une en décembre n'a donc pas eu non plus le droit
    /// pour carrière longue, qui demande au moins la durée requise. Deux exceptions, écartées : une
    /// pension publique, dont les règles diffèrent et que des services de l'année ont pu ouvrir, et
    /// la sauvegarde de 2023.
    [[nodiscard]] bool decote_au_plus_bas(PersonId p, const Issue& decembre) const noexcept {
        return !decembre.publique && !reforme_de_2023(p);
    }

    /// Droit à une pension publique des restants, avec leurs services avant la date que donne
    /// `date` : f(personne, droit ouvert). Un échec est journalisé, et compte comme fermé.
    template <class DateDe, class F>
    void droits_publics_des_restants(DateDe&& date, F&& f) {
        std::vector<Date> dates;
        dates.reserve(restants_.size());
        for (const PersonId p : restants_) {
            dates.push_back(date(p));
        }
        std::vector<DroitPensionFp> droit;
        journaliser(droits_publics(*ctx_, services_, restants_, dates, droit), *this);
        for (std::size_t i = 0; i < restants_.size(); ++i) {
            f(restants_[i], droit[i] == DroitPensionFp::Ouvert);
        }
    }

    /// Relève du régime général : au moins une ligne DroitsRg non nulle.
    [[nodiscard]] bool affilie_au_rg(PersonId p) const noexcept {
        return legislation::affilie_au_rg(dr_, dr_groups_[p]);
    }

    /// Liquidation d'essai à la date d pour tous les restants ; issue() en sortie. Seuls ceux qui
    /// ont l'âge ont leur carrière préparée : pour les autres, le droit est fermé.
    void essayer(Date d, Essai essai) {
        retenir_ceux_qui_ont_l_age(d, essai);
        acq_.commencer(*ctx_, annee_);
        services_projetes_.commencer(*ctx_, annee_);
        projected_.assign(essayes_.size(), kNone);
        projected_fp_.assign(essayes_.size(), kNone);
        // Régime général : compte arrêté au trimestre civil de d, donc rien de t+1 pour un effet
        // de janvier à mars. Services publics : jusqu'à la veille de d. Rien après le départ,
        // quand il précède l'effet : un départ planifié n'a pas encore d'épisode, et la
        // situation en cours se prolongerait.
        const Date arret = arret_du_compte(d);
        for (std::size_t i = 0; i < essayes_.size(); ++i) {
            const PersonId p = essayes_[i];
            const Date fin = std::min(d, situations_->depart[p.value()].value_or(d));
            if (fin <= debut_) {
                continue;
            }
            const auto eps = episodes_depuis(ep_, ep_groups_[p], debut_);
            const BilanAnnuel complet = bilan(ep_, eps, Fenetre{debut_, fin});
            if (arret > debut_) {
                const BilanAnnuel b = fin <= arret ? complet : bilan(ep_, eps, Fenetre{debut_, arret});
                if (b.actif()) {
                    projected_[i] = acq_.size();
                    acq_.ajouter(p, b, d,
                                 legislation::mois_avpf(*ctx_, familles_, p, ep_, ep_groups_[p],
                                                        Fenetre{debut_, std::min(fin, arret)}),
                                 legislation::trimestres_invalidite(familles_, p, ep_, ep_groups_[p],
                                                                    Fenetre{debut_, std::min(fin, arret)}));
                }
            }
            if (acquiert_fonction_publique(complet)) {
                projected_fp_[i] = services_projetes_.size();
                const std::optional<VersantFp> connu = services_.versant[p];
                const VersantFp versant =
                    connu ? *connu
                          : tirer_versant(seed_, replication_, p, ctx_->parts_fp, ep_.salarie.diploma[p],
                                           static_cast<int>(year_of(ep_.salarie.birth[p])));
                services_projetes_.ajouter(p, versant, part_des_primes(*ctx_, ep_, p, versant), complet);
            }
        }
        journaliser(acq_.executer(*ctx_), acq_);
        journaliser(services_projetes_.executer(*ctx_), services_projetes_);
        carrieres_.clear();
        for (std::size_t i = 0; i < essayes_.size(); ++i) {
            const PersonId p = essayes_[i];
            carrieres_.ouvrir(p, d, dr_groups_[p]);
            if (situations_->services[p.value()] != 0) {
                const Date effet_public = std::min(d, situations_->depart[p.value()].value_or(d));
                const DatesPubliques dates{*date_de_recrutement(ep_, ep_groups_[p]), effet_public,
                                           services_.cessation(p, effet_public)};
                carrieres_.services(dates, services_.fp, fp_groups_[p]);
                if (const std::size_t k = projected_fp_[i]; k != kNone) {
                    // Les jours projetés ne comptent pas pour la catégorie active : ses 17 ans
                    // ouvrent un droit dès 57 ans, qu'une transition d'ici là pourrait refermer.
                    ServicesFp s = services_projetes_.services(k);
                    s.sedentaires += std::exchange(s.actifs, Jours{0});
                    carrieres_.services(dates, annee_, s);
                }
            }
            if (const std::size_t k = projected_[i]; k != kNone) {
                carrieres_.ligne_rg(annee_, acq_.salaire_porte_au_compte(k), acq_.trimestres_cotises(k),
                                    acq_.trimestres_assimiles(k), acq_.trimestres_avpf(k));
            }
        }
        journaliser(carrieres_.executer(*ctx_), carrieres_);
        liq_.clear();
        liq_fp_.clear();
        fp_sans_longue_.clear();
        for (std::size_t i = 0; i < essayes_.size(); ++i) {
            const PersonId p = essayes_[i];
            if (echec_[p.value()] != 0) {
                continue;
            }
            if (essai == Essai::Progressive) {
                const Quotite q = quotite_progressive(*progressive_, seed_, replication_, p);
                if (carrieres_.sort_des_services(i) == SortDesServices::PensionPublique) {
                    liq_fp_.ajouter(carrieres_, i, birth_[p], d, services_.cessation(p, d), {}, std::nullopt, q);
                }
                liq_.ouvrir(p, birth_[p], d, carrieres_.enfants(i), {}, std::nullopt,
                            {.quotite = q, .plancher = std::nullopt});
                carrieres_.verser(i, liq_);
                liq_.fermer();
                continue;
            }
            FaitsDepart longue = longues_[p];
            if (!carriere_longue_admise(p, essai)) {
                longue.debut.reset();
                longue.annee_2023.reset();
            }
            if (essai == Essai::Depart && carrieres_.sort_des_services(i) == SortDesServices::PensionPublique) {
                issue_[p.value()].publique = true;
                liq_fp_.ajouter(carrieres_, i, birth_[p], d, services_.cessation(p, d), longue);
                // L'inaptitude ouvre le régime général, pas la pension publique : celle-ci peut ne s'ouvrir que pour
                // carrière longue, et le départ doit alors être marqué ainsi, ou elle serait refusée.
                if (!issue_[p.value()].carriere_longue && longue.debut && debut_inaptitude(p)) {
                    fp_sans_longue_.ajouter(carrieres_, i, birth_[p], d, services_.cessation(p, d), {});
                }
                // L'ancien agent actif en emploi privé peut partir pour carrière longue, pas à l'âge
                // de sa catégorie : le régime général, qui l'ignore, doit aussi l'admettre. Il ne
                // suffit pas : la fonction publique n'a ouvert ce droit que par étapes, de 2005 à
                // 2008, un an après lui (L. 25 bis CPCMR).
                if (!issue_[p.value()].carriere_longue || !en_emploi_prive(p, d)) {
                    continue;
                }
            }
            liq_.ouvrir(p, birth_[p], d, carrieres_.enfants(i), longue);
            carrieres_.verser(i, liq_);
            liq_.fermer();
        }
        journaliser(liq_.executer(*ctx_), liq_);
        journaliser(liq_fp_.executer(*ctx_), liq_fp_);
        journaliser(fp_sans_longue_.executer(*ctx_), fp_sans_longue_);
        const auto relever = [&](const auto& lot) {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                const PersonId p = lot.person(i);
                if (echec_[p.value()] == 0 && lot.statut(i) == StatutLiquidation::Liquidee) {
                    Issue& x = issue_[p.value()];
                    x.ouvert = true;
                    x.decote = lot.trimestres_decote(i);
                    x.surcote = lot.trimestres_surcote(i);
                }
            }
        };
        // Essayé dans les deux régimes : décote et surcote du régime général.
        relever(liq_fp_);
        relever(liq_);
        // Une seule date pour tous les régimes essayés : un refus suffit.
        const auto refuser = [&](const auto& lot) {
            for (std::size_t i = 0; i < lot.size(); ++i) {
                if (lot.statut(i) != StatutLiquidation::Liquidee) {
                    Issue& x = issue_[lot.person(i).value()];
                    x.ouvert = false;
                    x.decote = Trimestres{0};
                    x.surcote = Trimestres{0};
                }
            }
        };
        refuser(liq_fp_);
        refuser(liq_);
        for (std::size_t i = 0; i < fp_sans_longue_.size(); ++i) {
            Issue& x = issue_[fp_sans_longue_.person(i).value()];
            x.carriere_longue = x.ouvert && fp_sans_longue_.statut(i) != StatutLiquidation::Liquidee;
        }
    }

    /// Change le droit des essais suivants ; rappeler ensuite mettre_en_lice.
    void droit(const ContexteRg& ctx) noexcept { ctx_ = &ctx; }

    // Faits lus par les essais, pour une liquidation de tous les régimes. Ils ne survivent pas à l'objet.
    [[nodiscard]] const DroitsRgColumns& droits_rg() const noexcept { return dr_; }
    [[nodiscard]] const GroupIndex<PersonId, DroitsRgId>& lignes_rg() const noexcept { return dr_groups_; }
    [[nodiscard]] const ServicesPublics& services() const noexcept { return services_; }
    [[nodiscard]] const FamillesRg& familles() const noexcept { return familles_; }

    /// Paramètres des essais Essai::Progressive.
    void retraite_progressive(const RetraiteProgressiveParams& params) noexcept { progressive_ = &params; }

    /// Peut commencer une retraite progressive : en emploi, et jamais encore à temps partiel (une
    /// seule période par personne, EAD-065). Pour les non-partis.
    [[nodiscard]] bool emploi_a_temps_plein(PersonId p) const noexcept {
        const std::span<const EpisodeId> eps = ep_groups_[p];
        return is_employment(ep_.state[eps.back()]) && !emploi_progressif(ep_, eps, std::nullopt);
    }

    // Les restants, vus comme un lot : ce que journaliser() lit.
    [[nodiscard]] std::size_t size() const noexcept { return restants_.size(); }
    [[nodiscard]] PersonId person(std::size_t i) const noexcept { return restants_[i]; }

private:
    static constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

    /// Un effet au régime général postérieur au départ ne s'ouvre pas pour carrière longue l'année
    /// du départ, sauf si le départ lui-même se fait ainsi : la carrière de cette année-là est
    /// projetée, et la transition qui fermerait le droit n'annulerait pas le départ (departure.hpp).
    [[nodiscard]] bool carriere_longue_admise(PersonId p, Essai essai) const noexcept {
        const std::optional<Date>& depart = situations_->depart[p.value()];
        return essai == Essai::Depart || (depart && *depart < debut_) || anticipe_[p].has_value();
    }

    /// Dernier épisode de p commencé le jour d au plus tard, ou le premier. Dans la simulation, c'est
    /// l'épisode ouvert, le dernier de tous. Le rejeu connaît déjà les épisodes de toute l'année.
    [[nodiscard]] EpisodeId situation(PersonId p, Date d) const noexcept {
        const std::span<const EpisodeId> eps = ep_groups_[p];
        std::size_t k = eps.size() - 1;
        while (k > 0 && ep_.start[eps[k]] > d) {
            --k;
        }
        return eps[k];
    }

    /// Situation d'un candidat au départ le jour d : un emploi privé. Seul Essai::Depart le demande, et
    /// ses candidats ne sont pas partis : un retraité qui travaille n'est essayé qu'au régime
    /// général, qui ne regarde pas sa situation.
    [[nodiscard]] bool en_emploi_prive(PersonId p, Date d) const noexcept {
        assert(!situations_->depart[p.value()]);
        return ep_.state[situation(p, d)] == EpisodeState::EmploymentPrivate;
    }

    /// Restants dont l'âge d'ouverture est atteint à la date d, dans `essayes_` ; issue des
    /// autres : droit fermé. Un départ regarde aussi l'âge anticipé, même pour qui n'a pas
    /// encore assez de services : le droit est fermé dans les deux régimes ou la personne reste.
    /// Un ancien agent actif passé à l'emploi privé ne demande rien avant l'âge légal (EAD-044).
    void retenir_ceux_qui_ont_l_age(Date d, Essai essai) {
        ouverture_.clear();
        if (essai == Essai::Progressive) {  // son âge ne dépend pas de la génération : la loi répond
            essayes_ = restants_;
            for (const PersonId p : restants_) {
                issue_[p.value()] = Issue{};
            }
            return;
        }
        for (const PersonId p : restants_) {
            issue_[p.value()] = Issue{};
            if (essai == Essai::Depart && situations_->services[p.value()] != 0 && !en_emploi_prive(p, d)) {
                CumulActifs actifs;
                for (const DroitsFpId r : fp_groups_[p]) {
                    actifs.ajouter(services_.fp.annee[r], services_.fp.actifs[r]);
                }
                ouverture_.ajouter_agent(p, birth_[p], d, actifs.total(), actifs.quinze_ans(), debut_inaptitude(p));
            } else {
                ouverture_.ajouter(p, birth_[p], d, debut_inaptitude(p));
            }
            if (const std::optional<DebutAvant> debut = longues_[p].debut; debut && carriere_longue_admise(p, essai)) {
                ouverture_.carriere_longue(*ctx_, birth_[p], d, *debut);
            }
        }
        journaliser(ouverture_.executer(*ctx_), ouverture_);
        essayes_.clear();
        for (std::size_t i = 0; i < restants_.size(); ++i) {
            if (echec_[restants_[i].value()] == 0 && ouverture_.atteint(i)) {
                essayes_.push_back(restants_[i]);
                issue_[restants_[i].value()].carriere_longue = ouverture_.carriere_longue_seule(i);
            }
        }
    }

    [[nodiscard]] const std::optional<Date>& debut_inaptitude(PersonId p) const noexcept {
        return familles_.colonnes().debut_inaptitude[p];
    }

    [[nodiscard]] static std::vector<unsigned char> masque(const std::vector<PersonId>& ps, std::size_t n) {
        std::vector<unsigned char> m(n, 0);
        for (const PersonId p : ps) {
            m[p.value()] = 1;
        }
        return m;
    }

    /// Journalise les échecs d'un lot et marque les personnes concernées.
    template <class Lot>
    void journaliser(const BatchResult& r, const Lot& lot) {
        if (r) {
            return;
        }
        for (const LegislationFailure& f : r.error()) {
            if (f.person.is_valid() && f.person.value() < echec_.size()) {
                echec_[f.person.value()] = 1;
            } else {
                for (std::size_t i = 0; i < lot.size(); ++i) {
                    echec_[lot.person(i).value()] = 1;
                }
            }
            v_.append<LegislationLog>(Field<legislation_log::Year>{t_}, Field<legislation_log::Person>{f.person},
                                      Field<legislation_log::Call>{LegislationCall::Planification},
                                      Field<legislation_log::Error>{f.error});
        }
    }

    V v_;
    const ContexteRg* ctx_;
    const Situations* situations_;
    const RetraiteProgressiveParams* progressive_ = nullptr;
    rng::Seed seed_;
    rng::Replication replication_;
    Year t_;
    Year annee_;
    Date debut_;
    std::size_t n_;
    ColumnView<const Date, PersonId> birth_;
    ColumnView<const std::optional<Date>, PersonId> death_;
    ColumnView<const std::optional<DepartAnticipe>, PersonId> anticipe_;
    EpisodeColumns ep_;
    GroupIndex<PersonId, EpisodeId> ep_groups_;
    std::vector<PersonId> restants_;
    std::vector<PersonId> essayes_;  // restants qui ont l'âge, au dernier essai
    DroitsRgColumns dr_;
    GroupIndex<PersonId, DroitsRgId> dr_groups_;
    GroupIndex<PersonId, DroitsFpId> fp_groups_;
    ServicesPublics services_;
    FamillesRg familles_;
    std::vector<unsigned char> echec_;  // par personne
    std::vector<Issue> issue_;          // par personne, dernier essai
    std::vector<std::size_t> projected_;     // indice dans le lot d'acquisition, par personne essayée
    std::vector<std::size_t> projected_fp_;  // de même pour les services publics
    LotOuverture ouverture_;
    LotAcquisitionRg acq_;
    LotAcquisitionFp services_projetes_;
    CarrieresLongues longues_;
    LotCarrieresRg carrieres_;
    LotLiquidationRg liq_;
    LotLiquidationFp liq_fp_;
    LotLiquidationFp fp_sans_longue_;  ///< inaptes : la pension publique, sans leur carrière longue
};

/// Planification d'une année : les départs, que choisit chaque module, puis les dates d'effet
/// au régime général. Vide les deux colonnes écrites.
class Planification {
public:
    Planification(V v, const DepartureParams& params, const ContexteRg& ctx, const YearContext& yctx)
        : v_{v},
          params_{&params.progressive},
          seed_{yctx.seed},
          replication_{yctx.replication},
          annee_{yctx.year + std::chrono::years{1}},
          situations_{situations(v)} {
        auto planned = v.write<persons::PlannedRetirement>();
        auto progressive = v.write<persons::PlannedProgressive>();
        auto anticipe = v.write<persons::DepartAnticipe>();
        for (const PersonId p : v.rows<Persons>()) {
            planned[p] = std::nullopt;
            progressive[p] = std::nullopt;
            if (!situations_.depart[p.value()]) {  // un départ annulé, ou devancé par le décès
                anticipe[p] = std::nullopt;
            }
        }
        std::vector<PersonId> ps = candidats(v, situations_, params, annee_);
        disposes(ps);
        std::vector<PersonId> tous = sans_pension_rg(v, situations_, annee_);
        tous.insert(tous.end(), ps.begin(), ps.end());
        essais_.emplace(v, ctx, situations_, yctx, tous);
        essais_->mettre_en_lice(std::move(ps));
        planifier_inaptes(params);
    }
    Planification(const Planification&) = delete;  // essais_ désigne situations_
    Planification& operator=(const Planification&) = delete;

    /// Candidats au départ.
    [[nodiscard]] Essais& essais() noexcept { return *essais_; }

    /// Départ de p à la date d, dont l'essai a donné `i`.
    void planifier(PersonId p, Date d, const Issue& i) {
        v_.write<persons::PlannedRetirement>()[p] = d;
        if (i.carriere_longue) {
            v_.write<persons::DepartAnticipe>()[p] = DepartAnticipe::CarriereLongue;
        }
    }

private:
    /// Départs que le module ne choisit pas (EAD-092) : ils ne dépendent ni de sa règle ni de ses paramètres.
    ///   - invalide sans emploi au 1er janvier : sa pension d'invalidité est remplacée d'office au premier mois où le
    ///     droit est ouvert (L. 341-15 CSS) ;
    ///   - inapte, hors de la fonction publique : au terme d'un délai permanent, tiré une fois, depuis ce mois-là
    ///     (DepartureParams::delai_inaptes).
    /// Un invalide qui travaille demande sa retraite quand il le veut (L. 341-16) : le module décide. Avec une pension
    /// publique, le départ attend aussi l'ouverture de celle-ci. Ces personnes ne restent pas en lice.
    void planifier_inaptes(const DepartureParams& params) {
        std::vector<PersonId> autres;
        std::vector<PersonId> inaptes;
        for (const PersonId p : essais_->restants()) {
            (essais_->depart_d_inapte(p) ? inaptes : autres).push_back(p);
        }
        if (inaptes.empty()) {
            return;
        }
        std::vector<std::chrono::months> delai(v_.read<persons::BirthDate>().size(), std::chrono::months{0});
        for (const PersonId p : inaptes) {
            if (v_.read<persons::Inaptitude>()[p] == Inaptitude::Inapte) {
                delai[p.value()] = delai_inapte(params, p);
            }
        }
        const auto delai_de = [&](PersonId p) { return delai[p.value()]; };
        essais_->mettre_en_lice(std::move(inaptes));
        essais_->retirer_si([&, ouvert = essais_->inaptitude_ouverte(essais_->mois(11), delai_de)](PersonId p) {
            return ouvert[p.value()] == 0;
        });
        std::vector<PersonId> attendent{essais_->restants().begin(), essais_->restants().end()};
        for (int m = 0; m < 12 && !attendent.empty(); ++m) {
            const Date d = essais_->mois(m);
            essais_->mettre_en_lice(attendent);
            const std::vector<unsigned char> ouvert = essais_->inaptitude_ouverte(d, delai_de);
            essais_->retirer_si([&](PersonId p) { return ouvert[p.value()] == 0; });
            essais_->essayer(d, Essai::Depart);
            for (const PersonId p : essais_->restants()) {
                if (essais_->issue(p).ouvert && essais_->peut_partir(p, d)) {
                    planifier(p, d, essais_->issue(p));
                    std::erase(attendent, p);
                }
            }
        }
        essais_->mettre_en_lice(std::move(autres));
    }

    /// Mois entre l'âge où l'inaptitude ouvre le droit et le départ : aucun la première année, puis uniforme dans
    /// l'année tirée ; à l'issue de la dernière pour qui n'est parti dans aucune.
    [[nodiscard]] std::chrono::months delai_inapte(const DepartureParams& params, PersonId p) const noexcept {
        const auto u = rng::uniforms<2>(cle_inaptitude(seed_, replication_), p, rng::EventRank{1});
        double reste = u[0];
        int annee = 0;
        for (const double part : params.delai_inaptes) {
            if (reste < part) {
                break;
            }
            reste -= part;
            ++annee;
        }
        const bool dans_une_annee = annee > 0 && annee < static_cast<int>(params.delai_inaptes.size());
        return std::chrono::months{12 * annee + (dans_une_annee ? std::min(11, static_cast<int>(12.0 * u[1])) : 0)};
    }

public:
    /// Une fois tous les départs planifiés : retraites progressives, puis effets au régime général.
    /// Après cet appel, essais() n'a plus de sens.
    void planifier_effets(EffetRg regle = EffetRg::AuTauxPlein) {
        planifier_progressives();
        ajouter_departs_planifies(v_, situations_);
        dater_effets(v_, situations_, annee_, regle, [this]() -> Essais& { return *essais_; });
    }

    /// Dates d'effet de l'année `annee` ; `essais` n'est appelée que s'il en faut.
    template <class FournirEssais>
    static void dater_effets(V v, const Situations& s, Year annee, EffetRg regle, FournirEssais&& fournir) {
        auto effet = v.write<persons::PlannedEffetRg>();
        for (const PersonId p : v.rows<Persons>()) {
            effet[p] = std::nullopt;
        }
        // Sans droit à une pension publique au départ, celle du régime général prend effet ce
        // jour-là : le module de départ l'a voulu ainsi, décote comprise. Avec elle, ou une fois
        // parti, attente.
        std::vector<PersonId> en_attente;
        std::vector<PersonId> agents;  // partent dans l'année, droit public à établir
        for (const PersonId p : sans_pension_rg(v, s, annee)) {
            const std::optional<Date>& depart = s.depart[p.value()];
            if (*depart < first_day_of(annee)) {
                en_attente.push_back(p);
            } else if (s.services[p.value()] != 0) {
                agents.push_back(p);
            } else {
                effet[p] = depart;
            }
        }
        if (en_attente.empty() && agents.empty()) {
            return;
        }
        Essais& essais = fournir();
        essais.mettre_en_lice(std::move(agents));
        std::vector<PersonId> publics;  // partent dans l'année, pension publique ouverte
        essais.droits_publics_des_restants([&](PersonId p) { return *s.depart[p.value()]; },
                                           [&](PersonId p, bool ouvert) {
                                               if (ouvert) {
                                                   publics.push_back(p);
                                               } else {
                                                   effet[p] = s.depart[p.value()];
                                               }
                                           });
        if (regle == EffetRg::AuDepart) {
            for (int m = 0; m < 12; ++m) {
                const Date d = essais.mois(m);
                std::vector<PersonId> du_mois;
                std::ranges::copy_if(publics, std::back_inserter(du_mois), [&](PersonId p) {
                    return *s.depart[p.value()] == d && essais.affilie_au_rg(p);
                });
                if (du_mois.empty()) {
                    continue;
                }
                essais.mettre_en_lice(std::move(du_mois));
                essais.essayer(d, Essai::RegimeGeneral);
                for (const PersonId p : essais.restants()) {
                    if (essais.issue(p).ouvert) {
                        effet[p] = d;
                    }
                }
            }
            std::erase_if(publics, [&](PersonId p) { return effet[p].has_value(); });
        }
        en_attente.insert(en_attente.end(), publics.begin(), publics.end());
        // Attente du taux plein : même recherche que TauxPlein (propriété P). Qui n'a jamais
        // relevé du régime général n'a rien à attendre.
        std::erase_if(en_attente, [&](PersonId p) { return !essais.affilie_au_rg(p); });
        if (en_attente.empty()) {
            return;
        }
        essais.mettre_en_lice(std::move(en_attente));
        const Date december = essais.mois(11);
        essais.essayer(december, Essai::RegimeGeneral);
        std::vector<PersonId> sans_decembre;
        essais.retirer_si([&](PersonId p) {
            if (essais.issue(p).taux_plein()) {
                return false;
            }
            if (essais.reforme_de_2023(p)) {
                sans_decembre.push_back(p);
                return false;
            }
            return true;
        });
        for (int m = 0; m < 11 && !essais.restants().empty(); ++m) {
            const Date d = essais.mois(m);
            essais.essayer(d, Essai::RegimeGeneral);
            essais.retirer_si([&](PersonId p) {
                if (!essais.issue(p).taux_plein() || d < *s.depart[p.value()]) {
                    return false;
                }
                effet[p] = d;
                return true;
            });
        }
        for (const PersonId p : essais.restants()) {
            if (std::ranges::find(sans_decembre, p) == sans_decembre.end()) {
                effet[p] = december;
            }
        }
    }

private:
    /// Candidats au départ qui demanderont une retraite progressive dès qu'ils y auront droit.
    void disposes(const std::vector<PersonId>& candidats) {
        if (annee_ < kPremiereAnneeProgressive) {
            return;
        }
        const auto sexe = v_.read<persons::Sex>();
        for (const PersonId p : candidats) {
            if (dispose_a_la_retraite_progressive(*params_, seed_, replication_, p, sexe[p])) {
                disposes_.push_back(p);
            }
        }
    }

    /// Premier mois de l'année où tous les régimes de base accordent la retraite progressive, pour
    /// qui y est disposé, occupe un emploi à temps plein et ne part pas dans l'année. Les douze mois
    /// sont essayés : aucune propriété de décembre n'est supposée.
    void planifier_progressives() {
        const auto planned = v_.read<persons::PlannedRetirement>();
        std::erase_if(disposes_,
                      [&](PersonId p) { return planned[p] || !essais_->emploi_a_temps_plein(p); });
        if (disposes_.empty()) {
            return;
        }
        essais_->retraite_progressive(*params_);
        essais_->mettre_en_lice(std::move(disposes_));
        for (int m = 0; m < 12 && !essais_->restants().empty(); ++m) {
            const Date d = essais_->mois(m);
            essais_->essayer(d, Essai::Progressive);
            essais_->retirer_si([&](PersonId p) {
                if (!essais_->issue(p).ouvert || !essais_->peut_partir(p, d)) {
                    return false;
                }
                v_.write<persons::PlannedProgressive>()[p] = d;
                return true;
            });
        }
    }

    V v_;
    const RetraiteProgressiveParams* params_;
    rng::Seed seed_;
    rng::Replication replication_;
    Year annee_;
    Situations situations_;
    std::vector<PersonId> disposes_;
    std::optional<Essais> essais_;
};

/// Faits de toute la population que lisent les liquidations d'Arbitrage.
struct FaitsCommuns {
    /// `essais`, qui a donné le droit ouvert à `personnes`, doit survivre à l'objet.
    FaitsCommuns(View<ValeurOptionAccess> v, const ContexteRg& ctx, const Essais& essais, const YearContext& yctx,
                 std::span<const PersonId> personnes)
        : n{v.read<persons::BirthDate>().size()},
          versant{versants(v, ctx, yctx, personnes)},
          depart{v.read<persons::DateDepart>().begin(), v.read<persons::DateDepart>().end()},
          rafp{totaliser_points_rafp(v.read<droits_fp::Person>(), v.read<droits_fp::PointsRafp>(), n)},
          points_de{GroupIndex<PersonId, DroitsAgircArrcoId>::from_keys(v.read<droits_agirc_arrco::Person>(),
                                                                       retenues(n, personnes))},
          unions{v.read<unions::PartnerA>(), v.read<unions::PartnerB>(), v.read<unions::Start>(), v.read<unions::End>(),
                 v.read<unions::MarriageDate>()},
          unions_de{GroupIndex<PersonId, UnionId>::from_keys(unions.a, unions.b, n)},
          mariages{.birth = v.read<persons::BirthDate>(),
                   .death = v.read<persons::DeathDate>(),
                   .unions = unions,
                   .unions_de = unions_de},
          faits{.birth = v.read<persons::BirthDate>(),
                .debut_activite = v.read<persons::DebutActivite>(),
                .dr = essais.droits_rg(),
                .droits_de = essais.lignes_rg(),
                .aa = {v.read<droits_agirc_arrco::Year>(), v.read<droits_agirc_arrco::PointsTranche1>(),
                       v.read<droits_agirc_arrco::PointsTranche2>()},
                .points_de = points_de,
                .familles = essais.familles(),
                .publics = essais.services(),
                .mariages = mariages} {
        faits.publics.versant =
            ColumnView<const std::optional<VersantFp>, PersonId>{std::span<const std::optional<VersantFp>>{versant}};
    }
    FaitsCommuns(const FaitsCommuns&) = delete;  // faits désigne les index
    FaitsCommuns& operator=(const FaitsCommuns&) = delete;

    std::size_t n;
    std::vector<std::optional<VersantFp>> versant;
    /// Départs, celui d'un essai compris : chaque bloc n'écrit et ne lit que ceux de ses personnes.
    std::vector<std::optional<Date>> depart;
    std::vector<CentiPoints> rafp;  ///< points acquis avant l'année planifiée
    GroupIndex<PersonId, DroitsAgircArrcoId> points_de;
    legislation::UnionsColumns unions;
    GroupIndex<PersonId, UnionId> unions_de;
    legislation::FaitsMariages mariages;
    FaitsDroitsPropres faits;

private:
    /// Versant de chacun ; celui que l'année planifiée tirerait, pour un candidat qui n'en a pas encore.
    [[nodiscard]] static std::vector<std::optional<VersantFp>> versants(View<ValeurOptionAccess> v, const ContexteRg& ctx,
                                                                        const YearContext& yctx,
                                                                        std::span<const PersonId> personnes) {
        const auto connus = v.read<persons::Versant>();
        std::vector<std::optional<VersantFp>> out{connus.begin(), connus.end()};
        for (const PersonId p : personnes) {
            if (!out[p.value()]) {
                out[p.value()] = tirer_versant(yctx.seed, yctx.replication, p, ctx.parts_fp, v.read<persons::Diploma>()[p],
                                               static_cast<int>(year_of(v.read<persons::BirthDate>()[p])));
            }
        }
        return out;
    }
    [[nodiscard]] static std::vector<unsigned char> retenues(std::size_t n, std::span<const PersonId> personnes) {
        std::vector<unsigned char> m(n, 0);
        for (const PersonId p : personnes) {
            m[p.value()] = 1;
        }
        return m;
    }
};

/// Départs possibles d'une année et leurs pensions, pour ValeurOption : tous les régimes, à chaque date
/// candidate, sur les droits que donnerait la situation en cours prolongée jusque-là.
class Arbitrage {
public:
    /// Valeur d'un départ possible, et sa pension mensuelle entière, sans coefficient temporaire.
    struct Option {
        double valeur;
        double pension;
        double plafond;  ///< la même au taux plein, et au moins au niveau des minimums
        bool publique;  ///< une pension publique en fait partie
        bool attente;   ///< celle du régime général est ouverte plus tard
    };

    /// `bloc` : personnes distinctes, dans l'ordre de leurs identifiants. `communs`, `params`, `mortalite` et `ctx`,
    /// le droit connu, doivent survivre à l'objet.
    Arbitrage(View<ValeurOptionAccess> v, const ValeurOptionParams& params, const MortalityParams& mortalite,
              const ContexteRg& ctx, FaitsCommuns& communs, const YearContext& yctx, std::span<const PersonId> bloc)
        : params_{&params},
          ctx_{&ctx},
          communs_{&communs},
          origine_{yctx.year + std::chrono::years{1}},
          birth_{v.read<persons::BirthDate>()},
          bloc_{bloc.begin(), bloc.end()},
          premiere_{bloc.front().value()},
          rang_(std::size_t{bloc.back().value()} - premiere_ + 1, 0),
          option_(bloc.size()),
          valeur_(bloc.size()),
          annees_(bloc.size(), 0) {
        for (std::size_t i = 0; i < bloc_.size(); ++i) {
            const PersonId p = bloc_[i];
            const Sex sexe = v.read<persons::Sex>()[p];
            rang_[p.value() - premiere_] = static_cast<std::uint32_t>(i);
            valeur_[i].preparer(params, mortalite, sexe, v.read<persons::Diploma>()[p], birth_[p], origine_,
                                preference_loisir(params, yctx.seed, yctx.replication, p, sexe));
        }
        // Droits acquis avant l'année planifiée : chaque lot de départs les relit, autant les avoir côte à côte.
        acquis_ = std::make_shared<const DroitsArretes>(ctx, communs.faits, origine_,
                                                        demandes(bloc_, first_day_of(origine_)));
        noter(acquis_->echecs());
    }

    /// Échecs à journaliser, dans l'ordre où ils sont survenus : les blocs sont traités par plusieurs threads.
    [[nodiscard]] const std::vector<EchecLiquidation>& echecs() const noexcept { return echecs_; }

    /// Dernière date que p envisage : premier 1er du mois où l'âge limite est atteint.
    [[nodiscard]] Date limite(PersonId p) const noexcept {
        const Date anniversaire = add_years(birth_[p], params_->age_limite);
        const Date mois = first_of_month_plus(anniversaire, std::chrono::months{0});
        return mois == anniversaire ? mois : first_of_month_plus(anniversaire, std::chrono::months{1});
    }
    /// Départ au jour du dernier appel qui portait sur p ; absent si le droit y était fermé.
    [[nodiscard]] const std::optional<Option>& option(PersonId p) const noexcept { return option_[rang(p)]; }
    /// Valeur qu'aurait un départ le jour `d` avec une pension mensuelle `pension` (Option::pension).
    [[nodiscard]] double valeur(PersonId p, Date d, double pension) {
        FluxPensions flux;
        flux.ajouter(instant(d), pension);
        return valeur(p, d, flux);
    }

    /// Départs de personnes distinctes, chacune à une date de l'année planifiée.
    void annee_planifiee(std::span<const PersonneDatee> ps) {
        if (!ps.empty()) {
            const DroitsArretes droits{*ctx_, acquis_->faits(), origine_, ps};
            noter(droits.echecs());
            std::vector<CentiPoints> points;
            for (const auto& [p, d] : ps) {
                points.push_back(communs_->rafp[p.value()] + droits.points_rafp(p));
            }
            liquider(droits, points, origine_, ps);
        }
    }

    /// Droits prolongés d'un 1er janvier à l'autre, à partir de l'année planifiée. Une copie suit son propre cours.
    struct Prolongation {
        std::shared_ptr<const DroitsArretes> droits;
        std::vector<CentiPoints> rafp;  ///< acquis avant le dernier 1er janvier, par rang dans le bloc
    };
    [[nodiscard]] Prolongation prolongation() const {
        Prolongation x{.droits = acquis_, .rafp = {}};
        for (const PersonId p : bloc_) {
            x.rafp.push_back(communs_->rafp[p.value()]);
        }
        return x;
    }
    /// Départs le 1er janvier de l'année `y`. Les appels d'une prolongation suivent les années, sans en sauter, et
    /// `ps` est compris dans celui de l'appel précédent.
    void premier_janvier(Year y, std::span<const PersonId> ps, Prolongation& x) {
        const std::vector<PersonneDatee> departs = demandes(ps, first_day_of(y));
        auto droits = std::make_shared<const DroitsArretes>(*ctx_, x.droits->faits(), y - std::chrono::years{1}, departs);
        noter(droits->echecs());
        std::vector<CentiPoints> points;
        for (const PersonId p : ps) {
            CentiPoints& total = x.rafp[rang(p)];
            total += droits->points_rafp(p);
            points.push_back(total);
        }
        liquider(*droits, points, y, departs);
        x.droits = std::move(droits);
    }
    /// Dernière année que les barèmes couvrent.
    [[nodiscard]] Year derniere_annee() const noexcept { return ctx_->indices->derniere(); }

private:
    /// Rang de p dans le bloc.
    [[nodiscard]] std::size_t rang(PersonId p) const noexcept { return rang_[p.value() - premiere_]; }

    [[nodiscard]] static std::vector<PersonneDatee> demandes(std::span<const PersonId> ps, Date d) {
        std::vector<PersonneDatee> out;
        out.reserve(ps.size());
        for (const PersonId p : ps) {
            out.push_back({.person = p, .date = d});
        }
        return out;
    }

    /// Années écoulées depuis l'origine, un 1er du mois.
    [[nodiscard]] double instant(Date d) const noexcept {
        const std::chrono::year_month_day j{d};
        return static_cast<double>((j.year() - origine_).count()) +
               static_cast<double>(static_cast<unsigned>(j.month()) - 1U) / 12.0;
    }

    [[nodiscard]] double valeur(PersonId p, Date d, const FluxPensions& flux) {
        const std::size_t i = rang(p);
        const double x = instant(d);
        for (; static_cast<double>(annees_[i]) < x; ++annees_[i]) {
            valeur_[i].revenu(revenu_mensuel(p, origine_ + std::chrono::years{annees_[i]}));
        }
        return valeur_[i].valeur(x, flux);
    }

    /// Euros courants de l'année `y` en euros constants, nets de prélèvements.
    [[nodiscard]] double pension_nette(Cents mensuelle, Year y) const noexcept {
        return params_->part_nette_pension * static_cast<double>(mensuelle.value()) / ctx_->indices->prix(y);
    }

    /// Revenu mensuel net de l'année `y` si la situation en cours se prolonge, en euros constants : salaires et
    /// allocation de chômage.
    [[nodiscard]] double revenu_mensuel(PersonId p, Year y) const noexcept {
        const EpisodeColumns& ep = communs_->faits.publics.ep;
        const std::span<const EpisodeId> eps = communs_->faits.publics.episodes_de[p];
        const Fenetre f = annee_civile(y);
        const BilanAnnuel b = bilan(ep, eps, f);
        double brut = 0.0;
        for (const Cents s : b.salaire) {
            brut += params_->part_nette_salaire * static_cast<double>(s.value());
        }
        if (b.jours_en(EpisodeState::UnemploymentCompensated) > Jours{0}) {
            for (const Emploi e : {Emploi::Prive, Emploi::FpSedentaire, Emploi::FpActive}) {
                brut += params_->allocation_chomage *
                        static_cast<double>(chomage_apres_emploi(ep, eps, e, f).salaire_reference.value());
            }
        }
        return brut * ctx_->indices->salaire(y) / ctx_->indices->prix(y) / 12.0;
    }

    void noter(const BatchResult& r) {
        for (const LegislationFailure& f : r ? std::vector<LegislationFailure>{} : r.error()) {
            echecs_.push_back({LegislationCall::Planification, f});
        }
    }
    /// Un droit fermé n'est pas une erreur : la date n'est pas candidate.
    void noter(std::span<const EchecLiquidation> echecs) {
        for (const EchecLiquidation& e : echecs) {
            if (e.echec.error != LegislationError::DroitNonOuvert) {
                echecs_.push_back(e);
            }
        }
    }

    /// Pensions d'un départ : ce qui sera versé, et le total sans coefficient temporaire.
    struct Pensions {
        FluxPensions flux;
        double entiere = 0.0;
        double plafond = 0.0;
        bool publique = false;
        bool attente = false;
    };

    /// Option des personnes de `ps`, pour des départs de l'année `y`. `rafp` : points de chacun à sa date.
    void liquider(const DroitsArretes& droits, const std::vector<CentiPoints>& rafp, Year y,
                  std::span<const PersonneDatee> ps) {
        const FaitsDroitsPropres& faits = droits.faits();
        std::vector<PersonId> personnes;
        std::vector<Date> dates;
        for (const auto& [p, d] : ps) {
            personnes.push_back(p);
            dates.push_back(d);
        }
        std::vector<DroitPensionFp> public_ouvert;
        noter(droits_publics(*ctx_, faits.publics, personnes, dates, public_ouvert));
        const std::vector<RafpAServir> rentes = rentes_rafp(rafp, y, ps);
        pensions_.assign(ps.size(), Pensions{});

        // Toutes les pensions le même jour. Un droit public sans carrière privée ne demande rien d'autre.
        std::vector<DepartEnRetraite> departs;
        departs.reserve(ps.size());
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const auto& [p, d] = ps[i];
            if (droits.en_echec(p)) {
                continue;
            }
            const bool publique = public_ouvert[i] == DroitPensionFp::Ouvert;
            const bool prive = !publique || legislation::affilie_au_rg(faits.dr, faits.droits_de[p]);
            departs.push_back({.person = p,
                               .effet_public = publique ? std::optional{d} : std::nullopt,
                               .effet_rg = prive ? std::optional{d} : std::nullopt,
                               .rente_rafp = prive ? rentes[i].rente : Cents{0}});
        }
        ResultatLiquidations r = liquider_droits_propres(*ctx_, faits, departs);
        noter(r.echecs);
        std::vector<DepartEnRetraite> publics_seuls;  // le régime général n'est pas encore ouvert
        for (std::size_t k = 0; k < departs.size(); ++k) {
            if (!r.pensions[k].valide && departs[k].effet_public && departs[k].effet_rg) {
                publics_seuls.push_back({.person = departs[k].person, .effet_public = departs[k].effet_public, .effet_rg = std::nullopt});
            }
        }
        for (const PersonId p : personnes) {
            option_[rang(p)].reset();
        }
        std::vector<Attente> attendent;
        // Les liquidations suivent l'ordre de `ps`.
        const auto parcourir = [&](std::span<const PensionsLiquidees> ls, auto&& f) {
            std::size_t i = 0;
            for (const PensionsLiquidees& l : ls) {
                for (; personnes[i] != l.person; ++i) {
                }
                if (l.valide) {
                    Pensions& q = pensions_[i];
                    const Cents publique = l.publique ? l.publique->montants.total : Cents{0};
                    q.publique = l.publique.has_value();
                    q.entiere = pension_nette(publique + rentes[i].servie, y);
                    q.plafond = pension_nette(rentes[i].servie, y) + (l.publique ? au_taux_plein(l.publique->montants, y) : 0.0);
                    q.flux.ajouter(instant(dates[i]), q.entiere);
                    option_[rang(l.person)].emplace();
                    f(l, i);
                }
            }
        };
        parcourir(r.pensions, [&](const PensionsLiquidees& l, std::size_t i) {
            if (l.effet_rg) {
                regime_general(l, instant(dates[i]), y, pensions_[i]);
            }
        });
        if (!publics_seuls.empty()) {
            r = liquider_droits_propres(*ctx_, faits, publics_seuls);
            noter(r.echecs);
            parcourir(r.pensions, [&](const PensionsLiquidees& l, std::size_t i) {
                pensions_[i].attente = true;
                attendent.push_back({l.person, i, dates[i], y + std::chrono::years{1}, l.publique->montants});
            });
            attendre_le_regime_general(faits, y, std::move(attendent));
        }
        for (std::size_t i = 0; i < ps.size(); ++i) {
            if (std::optional<Option>& o = option_[rang(personnes[i])]) {
                *o = {.valeur = valeur(personnes[i], dates[i], pensions_[i].flux), .pension = pensions_[i].entiere,
                      .plafond = std::max(pensions_[i].plafond, minimums(y)),
                      .publique = pensions_[i].publique, .attente = pensions_[i].attente};
            }
        }
    }

    /// Une pension publique ouverte avant celle du régime général.
    struct Attente {
        PersonId person;
        std::size_t rang;  ///< dans pensions_
        Date depart;
        Year prochaine;  ///< première année où le taux plein est possible
        MontantsPensionRg publique;
    };

    /// Pensions du régime général et de l'Agirc-Arrco, qui prennent effet à l'instant x de l'année y.
    void regime_general(const PensionsLiquidees& l, double x, Year y, Pensions& q) const noexcept {
        Cents toujours = l.rg.total;
        if (l.agirc_arrco) {
            const Cents servie = l.agirc_arrco->montants.total;
            const CoefficientTemporaireAcquis& c = l.agirc_arrco->pension.temporaire;
            if (c.neutre() || c.valeur <= Taux{0}) {
                toujours += servie;
            } else {  // coefficient de solidarité ou majorant : jusqu'à `fin` seulement
                const double entiere = pension_nette(servie, y) * 100'000.0 / static_cast<double>(c.valeur.value());
                q.flux.ajouter(x, instant(c.fin), pension_nette(servie, y));
                q.flux.ajouter(instant(c.fin), entiere);
                q.entiere += std::max(entiere, pension_nette(servie, y));
                q.plafond += std::max(entiere, pension_nette(servie, y));
            }
        }
        q.flux.ajouter(x, pension_nette(toujours, y));
        q.entiere += pension_nette(toujours, y);
        q.plafond += pension_nette(toujours - l.rg.total, y) + au_taux_plein(l.rg, y);
    }
    /// Pension nette sans sa décote.
    [[nodiscard]] double au_taux_plein(const MontantsPensionRg& m, Year y) const noexcept {
        const double x = pension_nette(m.total, y);
        return m.base > Cents{0} ? x * static_cast<double>(m.base_taux_plein.value()) / static_cast<double>(m.base.value()) : x;
    }
    /// Plus que le plafond du minimum contributif tous régimes et que le minimum garanti (1 394 et 1 335 € par mois en
    /// 2024), nets, en euros constants ; ils suivent au plus les salaires.
    [[nodiscard]] double minimums(Year y) const noexcept {
        return pension_nette(Cents{150'000}, y) * ctx_->indices->salaire(y) / ctx_->indices->salaire(Year{2024});
    }

    /// Le droit public est ouvert au départ, dans l'année `annee`, pas celui du régime général : il l'attend, jusqu'au taux plein
    /// (Planification::dater_effets). Date cherchée parmi les 1ers janvier, sur les droits acquis au départ.
    void attendre_le_regime_general(const FaitsDroitsPropres& au_depart, Year annee,
                                    std::vector<Attente> attendent) {
        if (attendent.empty()) {
            return;
        }
        for (const Attente& a : attendent) {
            communs_->depart[a.person.value()] = a.depart;
        }
        FaitsDroitsPropres faits = au_depart;
        faits.publics.depart = ColumnView<const std::optional<Date>, PersonId>{std::span<const std::optional<Date>>{communs_->depart}};
        const auto partis = attendent;
        for (Year y = annee + std::chrono::years{1}; y <= ctx_->indices->derniere() && !attendent.empty();
             y += std::chrono::years{1}) {
            const Date effet = first_day_of(y);
            std::erase_if(attendent, [&](const Attente& a) { return effet > limite(a.person); });
            LotOuverture age;
            std::vector<std::size_t> essayes;
            for (std::size_t i = 0; i < attendent.size(); ++i) {
                if (attendent[i].prochaine <= y) {
                    const PersonId p = attendent[i].person;
                    age.ajouter(p, birth_[p], effet, faits.familles.colonnes().debut_inaptitude[p]);
                    if (const std::optional<DebutAvant> debut = faits.debut_activite[p]) {
                        age.carriere_longue(*ctx_, birth_[p], effet, *debut);
                    }
                    essayes.push_back(i);
                }
            }
            if (essayes.empty()) {
                continue;
            }
            noter(age.executer(*ctx_));
            std::vector<DepartEnRetraite> departs;
            for (std::size_t k = 0; k < essayes.size(); ++k) {
                const std::size_t i = essayes[k];
                if (age.atteint(k)) {
                    departs.push_back({.person = attendent[i].person,
                                       .effet_public = std::nullopt,
                                       .effet_rg = effet,
                                       .publique_servie = attendent[i].publique});
                }
            }
            const ResultatLiquidations r = liquider_droits_propres(*ctx_, faits, departs);
            noter(r.echecs);
            for (const PensionsLiquidees& l : r.pensions) {
                const bool derniere = first_day_of(y + std::chrono::years{1}) > limite(l.person);
                if (!l.valide) {
                    continue;
                }
                const auto a = std::ranges::find(attendent, l.person, &Attente::person);
                if (l.rg.base != l.rg.base_taux_plein && !derniere) {
                    // Les droits ne changent plus : chaque trimestre d'attente en retire au plus un à la décote.
                    a->prochaine = y + std::chrono::years{std::max(1, (l.rg_decote.value() + 3) / 4)};
                    while (first_day_of(a->prochaine) > limite(l.person)) {
                        a->prochaine -= std::chrono::years{1};
                    }
                    continue;
                }
                regime_general(l, instant(effet), y, pensions_[a->rang]);
                attendent.erase(a);
            }
        }
        for (const Attente& a : partis) {
            communs_->depart[a.person.value()] = std::nullopt;
        }
    }

    /// Retraite additionnelle, prise au départ si l'âge légal est atteint : rente due (elle compte dans le
    /// plafond du minimum contributif), et ce qu'elle vaut par mois, capital compris.
    struct RafpAServir {
        Cents rente{0};
        Cents servie{0};
    };
    [[nodiscard]] std::vector<RafpAServir> rentes_rafp(const std::vector<CentiPoints>& rafp, Year y,
                                                       std::span<const PersonneDatee> ps) {
        std::vector<RafpAServir> out(ps.size());
        LotOuverture age;
        std::vector<std::size_t> rangs;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const auto& [p, d] = ps[i];
            if (rafp[i] > CentiPoints{0}) {
                age.ajouter(p, birth_[p], d);
                rangs.push_back(i);
            }
        }
        if (rangs.empty()) {
            return out;
        }
        noter(age.executer(*ctx_));
        LotLiquidationRafp liquidation;
        std::vector<std::size_t> ouverts;
        for (std::size_t k = 0; k < rangs.size(); ++k) {
            if (age.atteint(k)) {
                const auto& [p, d] = ps[rangs[k]];
                liquidation.ajouter(p, birth_[p], d, d, rafp[rangs[k]]);
                ouverts.push_back(rangs[k]);
            }
        }
        noter(liquidation.executer(*ctx_));
        // Un petit compte donne un capital : il vaut ici la rente que donneraient ses points.
        LotServiceRafp service;
        for (std::size_t k = 0; k < liquidation.size(); ++k) {
            const PrestationRafp x = liquidation.prestation(k);
            service.ajouter(liquidation.person(k), x.points, x.majoration);
        }
        noter(service.executer(*ctx_, y));
        for (std::size_t k = 0; k < ouverts.size(); ++k) {
            out[ouverts[k]] = {.rente = liquidation.prestation(k).rente, .servie = service.rente(k)};
        }
        return out;
    }

    const ValeurOptionParams* params_;
    const ContexteRg* ctx_;
    FaitsCommuns* communs_;
    Year origine_;
    ColumnView<const Date, PersonId> birth_;
    std::vector<PersonId> bloc_;
    std::size_t premiere_;
    std::vector<std::uint32_t> rang_;            // dans bloc_, à partir de premiere_
    std::vector<std::optional<Option>> option_;  // par rang, comme les deux suivants
    std::vector<ValeurDepart> valeur_;
    std::vector<int> annees_;  // dont le revenu est donné à valeur_
    std::vector<EchecLiquidation> echecs_;
    std::shared_ptr<const DroitsArretes> acquis_;  // de bloc_, avant l'année planifiée
    std::vector<Pensions> pensions_;  // du dernier lot, dans son ordre
};

/// Recherche de la meilleure date de départ de chacun, parmi les dates d'Arbitrage : les mois de l'année, puis
/// les 1ers janvier. Partir dans l'année, c'est préférer un de ses mois à tous les 1ers janvier suivants ; à
/// valeur égale, la date la plus tardive l'emporte.
///
/// Coût : presque personne ne part une année donnée, et douze liquidations de tous les régimes le diraient
/// trop cher. La recherche écarte donc sans les examiner les dates dont la valeur, avec une pension majorée, reste
/// sous la meilleure connue. Les majorants ne se démontrent pas ; ils ont été mesurés en examinant toutes les dates
/// (simulation 2020-2070, docs/plan-J5.md, tâche 11) :
///   - d'un mois au suivant d'une même année, la pension ne baisse pas : au plus 0,29 % sur 600 000 mois
///     (kMargeMois). Exceptions : le 1er janvier d'un agent public, dont la pension part du traitement de l'année
///     d'avant ; une pension publique ouverte en cours d'année, ou pendant que celle du régime général attend ; les
///     1ers septembre 2023 et 2026, où la loi change. Ces mois sont examinés, ou la borne ne les franchit pas ;
///   - la pension au taux plein ne croît pas de plus de 32 % la première année ni de 17 % par an ensuite
///     (kSaut, kCroissance).
/// Recherche::Complete examine toutes les dates : les tests y comparent l'autre.
class RechercheDepart {
public:
    static constexpr double kMargeMois = 1.005;
    static constexpr double kSaut = 1.25;
    static constexpr double kCroissance = 1.10;

    /// `essais` et `arbitrage`, propre au bloc `personnes`, doivent survivre à l'objet.
    RechercheDepart(const Essais& essais, Arbitrage& arbitrage, std::span<const PersonId> personnes, bool complete)
        : essais_{&essais},
          arbitrage_{&arbitrage},
          personnes_{personnes.begin(), personnes.end()},
          etats_(personnes.size()),
          complete_{complete},
          rupture_{essais.annee() == Year{2023} || essais.annee() == Year{2026}} {}

    struct Choix {
        PersonId person;
        Date depart;
        Issue issue;
    };

    /// Meilleur mois de l'année pour chacun ; à faire confirmer (confirmer()) avant suite().
    void chercher() {
        // 1. Le 1er janvier suivant.
        const Year suivante = essais_->annee() + std::chrono::years{1};
        avant_ = arbitrage_->prolongation();
        examiner_un_janvier(suivante, avant_, [](std::size_t) { return true; });

        // 2. Le dernier mois envisagé de l'année ; janvier aussi pour un agent public ; les autres mois dès que
        // la borne ne vaut pas entre ces deux-là.
        std::vector<Demande> demandes;
        for (std::size_t i = 0; i < personnes_.size(); ++i) {
            const Date limite = arbitrage_->limite(personnes_[i]);
            int m = 11;
            while (m > 0 && essais_->mois(m) > limite) {
                --m;
            }
            etats_[i].dernier = m;
            demandes.push_back({i, m});
        }
        examiner(demandes);
        demandes.clear();
        for (std::size_t i = 0; i < personnes_.size(); ++i) {
            const Etat& e = etats_[i];
            if (complete_ || !comparable(e, e.dernier)) {
                continue;
            }
            if (e.du(e.dernier).publique && e.dernier > 0) {
                demandes.push_back({i, 0});
            } else if (rupture_ && e.dernier > kAvantRupture) {
                demandes.push_back({i, kAvantRupture});
            }
        }
        examiner(demandes);
        demandes.clear();
        for (std::size_t i = 0; i < personnes_.size(); ++i) {
            const Etat& e = etats_[i];
            const bool publique = e.du(e.dernier).publique;
            if (complete_ || !comparable(e, e.dernier) || (publique && rupture_) ||
                (publique && !(comparable(e, 0) && e.du(0).publique))) {
                for (int m = 0; m < 12; ++m) {
                    if (!e.du(m).examine) {
                        demandes.push_back({i, m});
                    }
                }
            }
        }
        examiner(demandes);
        // Au-delà de la limite d'âge, un mois ne compte que si aucun autre n'est possible : le premier.
        for (Etat& e : etats_) {
            bool deja = false;
            for (int m = 0; m < 12; ++m) {
                Mois& x = e.mois[static_cast<std::size_t>(m)];
                if (m > e.dernier && (deja || !x.ouvert())) {
                    x.ferme = true;
                }
                deja = deja || x.ouvert();
            }
            e.candidat = deja;
        }

        // 3. Ceux qui gagnent à attendre : les 1ers janvier suivants, tant que la valeur monte et qu'un mois de
        // l'année peut encore la dépasser.
        Arbitrage::Prolongation montee = avant_;
        for (Year y = suivante + std::chrono::years{1}; !complete_; y += std::chrono::years{1}) {
            if (!examiner_un_janvier(y, montee, [&](std::size_t i) {
                    const Etat& e = etats_[i];
                    return e.candidat && e.monte && e.annee_suivie == y - std::chrono::years{1} && !part(e) && a_examiner(i);
                })) {
                break;
            }
        }

        // 4. Les mois qui peuvent encore être les meilleurs.
        departager();
    }

    /// Examine les mois qui peuvent encore être les meilleurs, de ceux dont le choix n'est pas confirmé.
    void departager() {
        std::vector<Demande> demandes;
        while (true) {
            demandes.clear();
            for (std::size_t i = 0; i < personnes_.size(); ++i) {
                if (const std::optional<int> m = etats_[i].confirme ? std::nullopt : a_examiner(i)) {
                    demandes.push_back({i, *m});
                }
            }
            if (demandes.empty()) {
                return;
            }
            examiner(demandes);
        }
    }

    /// Ajoute à `out` les départs du mois m que personne n'a encore confirmés.
    void a_confirmer(int m, std::vector<PersonId>& out) const {
        for (std::size_t i = 0; i < etats_.size(); ++i) {
            if (!etats_[i].confirme && part(etats_[i]) && meilleur_mois(etats_[i]) == m) {
                out.push_back(personnes_[i]);
            }
        }
    }
    /// Issue de ces départs, d'après l'essai que `essais` vient de faire. Vrai si l'un d'eux est refusé.
    bool confirmer(int m) {
        bool refus = false;
        for (std::size_t i = 0; i < etats_.size(); ++i) {
            Etat& e = etats_[i];
            if (!e.confirme && part(e) && meilleur_mois(e) == m) {
                e.issue = essais_->issue(personnes_[i]);
                e.confirme = e.issue.ouvert;
                e.mois[static_cast<std::size_t>(m)].ferme = !e.issue.ouvert;
                refus = refus || !e.issue.ouvert;
            }
        }
        return refus;
    }

    /// Les départs de l'année.
    [[nodiscard]] std::vector<Choix> suite() {
        const Year suivante = essais_->annee() + std::chrono::years{1};
        // 5. Ceux qui partiraient, comparés aux 1ers janvier suivants. Le précédent examiné dans ce passage compte
        // seul : l'étape 3 a pu en examiner d'autres.
        for (Etat& e : etats_) {
            e.annee_suivie = e.annee_suivie ? std::optional{suivante} : std::nullopt;
        }
        for (Year y = suivante + std::chrono::years{1};; y += std::chrono::years{1}) {
            if (!examiner_un_janvier(y, avant_, [&](std::size_t i) {
                    const Etat& e = etats_[i];
                    return e.annee_suivie == y - std::chrono::years{1} &&
                           (complete_ ? e.candidat : part(e) && peut_l_emporter(i, y));
                })) {
                break;
            }
        }
        std::vector<Choix> out;
        for (std::size_t i = 0; i < personnes_.size(); ++i) {
            const Etat& e = etats_[i];
            if (part(e)) {
                out.push_back({personnes_[i], essais_->mois(meilleur_mois(e)), e.issue});
            }
        }
        return out;
    }

private:
    static constexpr int kAvantRupture = 7;  // août

    struct Mois {
        bool examine = false;
        bool ferme = false;  ///< droit fermé, ou date écartée
        double valeur = 0.0;
        double pension = 0.0;
        bool publique = false;
        bool attente = false;

        [[nodiscard]] bool ouvert() const noexcept { return examine && !ferme; }
    };
    struct Etat {
        std::array<Mois, 12> mois;
        int dernier = 11;
        std::optional<Year> annee_suivie;  ///< dernier 1er janvier examiné
        bool monte = true;      ///< il valait mieux que ceux d'avant
        double plafond = 0.0;   ///< pension au taux plein, au dernier 1er janvier où le droit était ouvert
        bool candidat = false;
        bool confirme = false;  ///< meilleur mois essayé, droit ouvert
        Issue issue;
        double plus_tard = -std::numeric_limits<double>::infinity();  ///< meilleur 1er janvier

        [[nodiscard]] const Mois& du(int m) const noexcept { return mois[static_cast<std::size_t>(m)]; }
    };
    struct Demande {
        std::size_t i;
        int mois;
    };

    /// Liquide les départs demandés, au plus un mois par personne et par passe.
    void examiner(std::span<const Demande> demandes) {
        std::vector<Demande> reste{demandes.begin(), demandes.end()};
        std::vector<Demande> lot;
        while (!reste.empty()) {
            lot.clear();
            std::vector<PersonneDatee> ps;
            std::size_t n = 0;
            for (const Demande& x : reste) {
                if (!lot.empty() && lot.back().i == x.i) {
                    reste[n++] = x;
                    continue;
                }
                lot.push_back(x);
                etats_[x.i].mois[static_cast<std::size_t>(x.mois)] = {.examine = true, .ferme = true};
                if (essais_->peut_partir(personnes_[x.i], essais_->mois(x.mois))) {
                    ps.push_back({.person = personnes_[x.i], .date = essais_->mois(x.mois)});
                } else {
                    lot.pop_back();
                }
            }
            reste.resize(n);
            arbitrage_->annee_planifiee(ps);
            for (const Demande& x : lot) {
                if (const auto& o = arbitrage_->option(personnes_[x.i])) {
                    etats_[x.i].mois[static_cast<std::size_t>(x.mois)] = {.examine = true,
                                                                          .ferme = false,
                                                                          .valeur = o->valeur,
                                                                          .pension = o->pension,
                                                                          .publique = o->publique,
                                                                          .attente = o->attente};
                }
            }
        }
    }

    /// Le meilleur mois examiné l'emporte sur tous les 1ers janvier.
    [[nodiscard]] static bool part(const Etat& e) noexcept {
        const int m = meilleur_mois(e);
        return e.candidat && m >= 0 && e.du(m).valeur > e.plus_tard;
    }

    [[nodiscard]] static bool comparable(const Etat& e, int m) noexcept { return e.du(m).ouvert() && !e.du(m).attente; }

    [[nodiscard]] static int meilleur_mois(const Etat& e) noexcept {
        int meilleur = -1;
        for (int m = 0; m < 12; ++m) {
            const Mois& x = e.mois[static_cast<std::size_t>(m)];
            if (x.ouvert() && (meilleur < 0 || x.valeur >= e.mois[static_cast<std::size_t>(meilleur)].valeur)) {
                meilleur = m;
            }
        }
        return meilleur;
    }

    /// Mois non examiné dont la valeur peut dépasser celles de tous les départs examinés : celui du milieu, dont
    /// la pension resserre la borne des mois qui le précèdent. Un droit fermé l'était aussi plus tôt (propriété O).
    [[nodiscard]] std::optional<int> a_examiner(std::size_t i) {
        const Etat& e = etats_[i];
        const int m0 = meilleur_mois(e);
        if (!e.candidat || m0 < 0) {
            return std::nullopt;
        }
        const double haute = std::max(e.plus_tard, e.mois[static_cast<std::size_t>(m0)].valeur);
        std::array<int, 12> en_course{};
        std::size_t n = 0;
        for (int m = e.dernier - 1; m >= 0; --m) {
            const Mois& x = e.mois[static_cast<std::size_t>(m)];
            if (x.examine) {
                if (x.ferme && essais_->mois(m) != essais_->mois(0)) {
                    break;
                }
                continue;
            }
            double pension = 0.0;
            const int fin = rupture_ && m <= kAvantRupture ? std::min(kAvantRupture, e.dernier) : e.dernier;
            for (int k = m + 1; k <= fin; ++k) {
                if (e.mois[static_cast<std::size_t>(k)].ouvert()) {
                    pension = e.mois[static_cast<std::size_t>(k)].pension;
                    break;
                }
            }
            const double majorant = arbitrage_->valeur(personnes_[i], essais_->mois(m), kMargeMois * pension);
            // À valeur égale, une date plus tardive l'emporte : un mois antérieur doit dépasser.
            if (majorant >= haute) {
                en_course[n++] = m;
            }
        }
        if (n == 0) {
            return std::nullopt;
        }
        return en_course[n - 1] == 0 ? 0 : en_course[n / 2];  // janvier d'abord, pour qui part au plus tôt
    }

    /// Examine le 1er janvier de `y` pour les personnes, par rang, que `compte` retient et qui l'envisagent. Faux
    /// s'il n'en reste pas.
    template <class Pred>
    bool examiner_un_janvier(Year y, Arbitrage::Prolongation& avant, Pred&& compte) {
        if (y > arbitrage_->derniere_annee()) {
            return false;
        }
        std::vector<PersonId> ps;
        std::vector<std::size_t> rangs;
        for (std::size_t i = 0; i < personnes_.size(); ++i) {
            if (first_day_of(y) <= arbitrage_->limite(personnes_[i]) && compte(i)) {
                ps.push_back(personnes_[i]);
                rangs.push_back(i);
            }
        }
        if (ps.empty()) {
            return false;
        }
        arbitrage_->premier_janvier(y, ps, avant);
        for (const std::size_t i : rangs) {
            Etat& e = etats_[i];
            e.annee_suivie = y;
            if (const auto& o = arbitrage_->option(personnes_[i])) {
                e.monte = o->valeur > e.plus_tard;
                e.plus_tard = std::max(e.plus_tard, o->valeur);
                e.plafond = o->plafond;
            }
        }
        return true;
    }

    /// Un départ le 1er janvier de `y` ou d'une année suivante peut valoir mieux que le meilleur mois. Sans pension
    /// connue, tout est possible.
    [[nodiscard]] bool peut_l_emporter(std::size_t i, Year y) {
        const Etat& e = etats_[i];
        if (e.plafond <= 0.0) {
            return true;
        }
        const double haute = e.du(meilleur_mois(e)).valeur;
        double pension = kSaut * e.plafond;
        for (; first_day_of(y) <= arbitrage_->limite(personnes_[i]); y += std::chrono::years{1}) {
            pension *= kCroissance;
            if (arbitrage_->valeur(personnes_[i], first_day_of(y), pension) >= haute) {
                return true;
            }
        }
        return false;
    }

    const Essais* essais_;
    Arbitrage* arbitrage_;
    std::vector<PersonId> personnes_;
    std::vector<Etat> etats_;  // dans l'ordre de personnes_
    Arbitrage::Prolongation avant_;  // au 1er janvier suivant
    bool complete_;
    bool rupture_;  // la loi change le 1er septembre
};

/// Essai de décembre d'un module de départ, qui écarte ceux que `convient` refuse (propriétés
/// P et O). Restent aussi ceux qui atteignent dans l'année la durée de services d'une pension
/// publique : avant, leur essai était celui d'un autre régime, et décembre n'en dit rien ; et ceux
/// que désigne Essais::reforme_de_2023.
/// En sortie, l'issue de décembre de chaque restant, indexée par personne.
template <class Convient>
std::vector<Issue> essayer_decembre(Essais& essais, std::size_t personnes, Convient&& convient) {
    essais.essayer(essais.mois(11), Essai::Depart);
    std::vector<Issue> decembre(personnes);
    std::vector<PersonId> retenus;
    std::vector<PersonId> refuses;
    for (const PersonId p : essais.restants()) {
        const Issue& i = essais.issue(p);
        decembre[p.value()] = i;
        if (convient(i) || essais.reforme_de_2023(p)) {
            retenus.push_back(p);
        } else if (i.publique) {
            refuses.push_back(p);
        }
    }
    essais.mettre_en_lice(std::move(refuses));
    essais.droits_publics_des_restants([&](PersonId) { return essais.mois(0); },
                                       [&](PersonId p, bool ouvert) {
                                           if (!ouvert) {
                                               retenus.push_back(p);
                                           }
                                       });
    std::ranges::sort(retenus);
    essais.mettre_en_lice(std::move(retenus));
    return decembre;
}

/// Départs tirés mois par mois. `risques` donne les risques d'une personne.
template <class Risques>
void tirer_departs(V v, const YearContext& yctx, const DepartureParams& params, const ContexteRg& ctx,
                   Risques&& risques) {
    Planification planification{v, params, ctx, yctx};
    Essais& essais = planification.essais();
    const auto birth = v.read<persons::BirthDate>();

    // 1. Décembre : qui n'a pas le droit ouvert ne part pas cette année (propriété O).
    const std::vector<Issue> decembre =
        essayer_decembre(essais, birth.size(), [](const Issue& i) { return i.ouvert; });

    // 2. Une horloge par personne, dans la clé de l'année du départ.
    const rng::StreamKey key{yctx.seed, rng::StreamId::Depart, essais.annee(), yctx.replication};
    std::vector<hazard::PeriodClock> horloges;
    std::vector<std::uint32_t> horloge_de(birth.size(), 0);
    horloges.reserve(essais.restants().size());
    for (const PersonId p : essais.restants()) {
        horloge_de[p.value()] = static_cast<std::uint32_t>(horloges.size());
        horloges.emplace_back(
            hazard::unit_exponential(rng::uniform(key, p, rng::EventRank{0}, draws::draw_index(0, 0))));
    }

    // 3. Coût : avec une décote en décembre, elle est au moins aussi forte les autres mois. Qui ne
    //    partirait pas au plus fort risque de l'année n'a pas besoin des onze autres essais.
    essais.retirer_si([&](PersonId p) {
        const Issue& i = decembre[p.value()];
        if (i.decote == Trimestres{0} || !essais.decote_au_plus_bas(p, i)) {
            return false;
        }
        const HasardCaleParams& hc = risques(p);
        double fort = 0.0;
        for (const Date d : {essais.mois(0), essais.mois(11)}) {  // une année couvre deux âges
            const int age = age_on(birth[p], d);
            fort = std::max(fort, hc.risque_mensuel(age, i.decote, Trimestres{0}));
            for (const Trimestres seuil : hc.decote_cuts) {  // les classes de décote plus forte
                fort = std::max(fort, hc.risque_mensuel(age, std::max(i.decote, seuil + Trimestres{1}), Trimestres{0}));
            }
        }
        return horloges[horloge_de[p.value()]].silent(12, fort);
    });

    // 4. Mois par mois, le risque du 1er s'ajoute ; départ quand l'horloge sonne.
    const auto sonne = [&](PersonId p, Date d, const Issue& i) {
        if (!i.ouvert || !essais.peut_partir(p, d)) {
            return false;
        }
        const double risque = risques(p).risque_mensuel(age_on(birth[p], d), i.decote, i.surcote);
        if (!horloges[horloge_de[p.value()]].advance(risque)) {
            return false;
        }
        planification.planifier(p, d, i);
        return true;
    };
    for (int m = 0; m < 11 && !essais.restants().empty(); ++m) {
        const Date d = essais.mois(m);
        essais.essayer(d, Essai::Depart);
        essais.retirer_si([&](PersonId p) { return sonne(p, d, essais.issue(p)); });
    }
    essais.retirer_si([&](PersonId p) { return sonne(p, essais.mois(11), decembre[p.value()]); });
    planification.planifier_effets();
}

}  // namespace

void planifier_effets_rg(View<DepartureAccess> v, const YearContext& yctx, const ContexteRg& ctx) noexcept {
    Situations s = situations(v);
    ajouter_departs_planifies(v, s);
    const Year annee = yctx.year + std::chrono::years{1};
    std::optional<Essais> essais;
    Planification::dater_effets(v, s, annee, EffetRg::AuTauxPlein, [&]() -> Essais& {
        return essais.emplace(v, ctx, s, yctx, sans_pension_rg(v, s, annee));
    });
}

void TauxPlein::run(View<access> v, const YearContext& yctx) const noexcept {
    Planification planification{v, *params_, *ctx_, yctx};
    Essais& essais = planification.essais();

    // 1. Décembre : qui n'y a pas le taux plein ne part pas cette année (propriété P).
    const std::vector<Issue> decembre = essayer_decembre(essais, v.read<persons::BirthDate>().size(),
                                                         [](const Issue& i) { return i.taux_plein(); });

    // 2. Janvier à novembre : premier mois qui convient.
    for (int m = 0; m < 11 && !essais.restants().empty(); ++m) {
        const Date d = essais.mois(m);
        essais.essayer(d, Essai::Depart);
        essais.retirer_si([&](PersonId p) {
            if (!essais.issue(p).taux_plein() || !essais.peut_partir(p, d)) {
                return false;
            }
            planification.planifier(p, d, essais.issue(p));
            return true;
        });
    }
    for (const PersonId p : essais.restants()) {
        if (decembre[p.value()].taux_plein()) {
            planification.planifier(p, essais.mois(11), decembre[p.value()]);
        }
    }
    planification.planifier_effets();
}

void HasardCale::run(View<access> v, const YearContext& yctx) const noexcept {
    tirer_departs(v, yctx, *params_, *ctx_, [&](PersonId) -> const HasardCaleParams& { return params_->hasard; });
}

void ValeurOption::run(View<access> v, const YearContext& yctx) const noexcept {
    const V commune = v.restreindre<DepartureAccess>();
    // Droit connu le 31 décembre : une réforme à venir ne compte qu'une fois annoncée.
    const ContexteRg& connu = ctx_->connu_le(first_day_of(yctx.year + std::chrono::years{1}) - std::chrono::days{1});
    Planification planification{commune, *params_, connu, yctx};
    Essais& essais = planification.essais();

    // 1. Décembre : qui n'a pas le droit ouvert ne part pas cette année (propriété O).
    const std::vector<Issue> decembre =
        essayer_decembre(essais, v.read<persons::BirthDate>().size(), [](const Issue& i) { return i.ouvert; });
    const std::vector<PersonId> personnes{essais.restants().begin(), essais.restants().end()};

    // 2. La meilleure date de chacun, si elle est dans l'année.
    using Choix = RechercheDepart::Choix;
    std::vector<Choix> choix;
    if (!personnes.empty()) {
        // Par blocs : les faits d'un bloc tiennent dans le cache, et chacun est relu jusqu'à douze fois. Un bloc ne
        // dépend pas des autres : leur répartition entre threads ne change rien au résultat.
        constexpr std::size_t kBloc = 768;
        FaitsCommuns communs{v, connu, essais, yctx, personnes};
        struct Bloc {
            std::optional<Arbitrage> arbitrage;
            std::optional<RechercheDepart> recherche;
            std::vector<Choix> choix;
        };
        std::vector<Bloc> blocs((personnes.size() + kBloc - 1) / kBloc);
        const auto pour_chaque_bloc = [&](auto&& f) {
            const auto n = static_cast<std::ptrdiff_t>(blocs.size());
#pragma omp parallel for schedule(dynamic, 1)
            for (std::ptrdiff_t i = 0; i < n; ++i) {
                f(static_cast<std::size_t>(i), blocs[static_cast<std::size_t>(i)]);
            }
        };
        pour_chaque_bloc([&](std::size_t i, Bloc& b) {
            const auto ps = std::span{personnes}.subspan(i * kBloc, std::min(kBloc, personnes.size() - i * kBloc));
            b.arbitrage.emplace(v, params_->valeur, *mortalite_, connu, communs, yctx, ps);
            b.recherche.emplace(essais, *b.arbitrage, ps, recherche_ == Recherche::Complete);
            b.recherche->chercher();
        });
        // L'essai d'un mois dans les régimes de base, plus strict qu'une liquidation (services projetés en catégorie
        // active), peut refuser le mois retenu : on en cherche alors un autre.
        for (bool refus = true; refus;) {
            refus = false;
            for (int m = 0; m < 12; ++m) {
                std::vector<PersonId> ps;
                for (const Bloc& b : blocs) {
                    b.recherche->a_confirmer(m, ps);
                }
                if (!ps.empty()) {
                    essais.mettre_en_lice(std::move(ps));
                    essais.essayer(essais.mois(m), Essai::Depart);
                    for (Bloc& b : blocs) {
                        refus = b.recherche->confirmer(m) || refus;
                    }
                }
            }
            if (refus) {
                pour_chaque_bloc([](std::size_t, Bloc& b) { b.recherche->departager(); });
            }
        }
        pour_chaque_bloc([](std::size_t, Bloc& b) { b.choix = b.recherche->suite(); });
        for (const Bloc& b : blocs) {
            choix.insert(choix.end(), b.choix.begin(), b.choix.end());
            for (const EchecLiquidation& e : b.arbitrage->echecs()) {
                v.append<LegislationLog>(Field<legislation_log::Year>{yctx.year},
                                         Field<legislation_log::Person>{e.echec.person},
                                         Field<legislation_log::Call>{LegislationCall::Planification},
                                         Field<legislation_log::Error>{e.echec.error});
            }
        }
    }

    // 3. Une réforme pas encore annoncée peut fermer le droit d'ici là : le départ attend alors.
    if (&connu != ctx_) {
        essais.droit(*ctx_);
        for (int m = 0; m < 12; ++m) {
            const Date d = essais.mois(m);
            std::vector<PersonId> du_mois;
            for (const Choix& c : choix) {
                if (c.depart == d) {
                    du_mois.push_back(c.person);
                }
            }
            if (du_mois.empty()) {
                continue;
            }
            essais.mettre_en_lice(std::move(du_mois));
            essais.essayer(d, Essai::Depart);
            for (Choix& c : choix) {
                if (c.depart == d) {
                    c.issue = essais.issue(c.person);
                }
            }
        }
        std::erase_if(choix, [](const Choix& c) { return !c.issue.ouvert; });
    }
    for (const Choix& c : choix) {
        planification.planifier(c.person, c.depart, c.issue);
    }
    planification.planifier_effets(EffetRg::AuDepart);
}

void planifier_departs_passes(View<DepartureAccess> v, const YearContext& yctx, const DepartureParams& params,
                              const ContexteRg& ctx) noexcept {
    const auto sexe = v.read<persons::Sex>();
    tirer_departs(v, yctx, params, ctx,
                  [&](PersonId p) -> const HasardCaleParams& { return params.passes.de(sexe[p]); });
}

DepartureSlot make_departure(const EngineParams& params, const ContexteRg& ctx) noexcept {
    // Sans default : une nouvelle valeur de DepartureModule sans variante ne compile pas.
    switch (params.departure.module) {
        case DepartureModule::TauxPlein: return DepartureSlot{TauxPlein{params.departure, ctx}};
        case DepartureModule::HasardCale: return DepartureSlot{HasardCale{params.departure, ctx}};
        case DepartureModule::ValeurOption:
            return DepartureSlot{ValeurOption{params.departure, params.mortality, ctx}};
    }
    std::unreachable();
}

}  // namespace microsim
