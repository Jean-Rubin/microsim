#include "microsim/engine/departure.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/engine/progressive.hpp"
#include "microsim/legislation/avpf.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/carriere_longue.hpp"
#include "microsim/legislation/fonction_publique.hpp"
#include "microsim/legislation/ouverture.hpp"
#include "microsim/legislation/pension_publique.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/table/group_index.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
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
    bool carriere_longue = false;  ///< seul l'âge abaissé des carrières longues est atteint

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
                                    v.read<filiations::Upbringing>(), v.read<persons::RangAvpf>()}},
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
            const FaitsCarriereLongue longue = carriere_longue_admise(p, essai) ? longues_[p] : FaitsCarriereLongue{};
            if (essai == Essai::Depart && carrieres_.sort_des_services(i) == SortDesServices::PensionPublique) {
                issue_[p.value()].publique = true;
                liq_fp_.ajouter(carrieres_, i, birth_[p], d, services_.cessation(p, d), longue);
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
    }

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
                ouverture_.ajouter_agent(p, birth_[p], d, actifs.total(), actifs.quinze_ans());
            } else {
                ouverture_.ajouter(p, birth_[p], d);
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

    /// Une fois tous les départs planifiés : retraites progressives, puis effets au régime général.
    /// Après cet appel, essais() n'a plus de sens.
    void planifier_effets() {
        planifier_progressives();
        ajouter_departs_planifies(v_, situations_);
        dater_effets(v_, situations_, annee_, [this]() -> Essais& { return *essais_; });
    }

    /// Dates d'effet de l'année `annee` ; `essais` n'est appelée que s'il en faut.
    template <class FournirEssais>
    static void dater_effets(V v, const Situations& s, Year annee, FournirEssais&& fournir) {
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
        essais.droits_publics_des_restants([&](PersonId p) { return *s.depart[p.value()]; },
                                           [&](PersonId p, bool ouvert) {
                                               if (ouvert) {
                                                   en_attente.push_back(p);
                                               } else {
                                                   effet[p] = s.depart[p.value()];
                                               }
                                           });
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
    Planification::dater_effets(v, s, annee, [&]() -> Essais& {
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

void planifier_departs_passes(View<DepartureAccess> v, const YearContext& yctx, const DepartureParams& params,
                              const ContexteRg& ctx) noexcept {
    const auto sexe = v.read<persons::Sex>();
    tirer_departs(v, yctx, params, ctx,
                  [&](PersonId p) -> const HasardCaleParams& { return params.passes.de(sexe[p]); });
}

DepartureSlot make_departure(const DepartureParams& params, const ContexteRg& ctx) noexcept {
    // Sans default : une nouvelle valeur de DepartureModule sans variante ne compile pas.
    switch (params.module) {
        case DepartureModule::TauxPlein: return DepartureSlot{TauxPlein{params, ctx}};
        case DepartureModule::HasardCale: return DepartureSlot{HasardCale{params, ctx}};
    }
    std::unreachable();
}

}  // namespace microsim
