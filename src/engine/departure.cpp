#include "microsim/engine/departure.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/engine/hazard.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/table/group_index.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace microsim {

using namespace legislation;

namespace {

using V = View<DepartureAccess>;

/// Ce qu'une liquidation d'essai apprend à un module de départ.
struct Issue {
    bool ouvert = false;  ///< droit ouvert à la date essayée ; sinon, le reste vaut 0
    Trimestres decote;
    Trimestres surcote;

    [[nodiscard]] bool taux_plein() const noexcept { return ouvert && decote == Trimestres{0}; }
};

/// Candidats au départ de l'année t + 1, et liquidations d'essai de ceux qui restent
/// en lice : tout ce que les modules de départ ont en commun. Vide la colonne des
/// départs planifiés à la construction.
class Essais {
public:
    Essais(V v, const DepartureParams& params, const ContexteRg& ctx, Year t)
        : v_{v},
          ctx_{&ctx},
          t_{t},
          annee_{t + std::chrono::years{1}},
          debut_{first_day_of(annee_)},
          n_{v.read<persons::BirthDate>().size()},
          birth_{v.read<persons::BirthDate>()},
          ep_{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(), v.read<episodes::Wage>()},
          ep_groups_{GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), n_)},
          restants_{candidats(params)},
          dr_{v.read<droits_rg::Year>(), v.read<droits_rg::SalairePorteAuCompte>(),
              v.read<droits_rg::TrimestresCotises>(), v.read<droits_rg::TrimestresAssimiles>()},
          dr_groups_{GroupIndex<PersonId, DroitsRgId>::from_keys(v.read<droits_rg::Person>(), masque(restants_, n_))},
          familles_{FamillesColumns{v.read<persons::Sex>(), birth_, v.read<persons::DeathDate>(),
                                    v.read<filiations::Parent>(), v.read<filiations::Child>(),
                                    v.read<filiations::Upbringing>()}},
          echec_(n_, 0),
          issue_(n_) {
        auto planned = v.write<persons::PlannedRetirement>();
        for (const PersonId p : v.rows<Persons>()) {
            planned[p] = std::nullopt;
        }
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

    /// La situation en cours a commencé avant d. Une transition tirée le 31 décembre
    /// ouvre un épisode au 1er janvier : partir ce jour-là le laisserait vide.
    [[nodiscard]] bool situation_commencee(PersonId p, Date d) const noexcept {
        return ep_.start[ep_groups_[p].back()] < d;
    }

    /// Liquidation d'essai à la date d pour tous les restants ; issue() en sortie.
    void essayer(Date d) {
        acq_.commencer(*ctx_, annee_);
        projected_.assign(restants_.size(), kNone);
        // Compte arrêté au trimestre civil de d : rien de t+1 pour un effet de
        // janvier à mars.
        const Fenetre retenue{debut_, arret_du_compte(d)};
        if (retenue.fin > debut_) {
            for (std::size_t i = 0; i < restants_.size(); ++i) {
                const PersonId p = restants_[i];
                const BilanAnnuel b = bilan(ep_, episodes_depuis(ep_, ep_groups_[p], debut_), retenue);
                if (b.actif()) {
                    projected_[i] = acq_.size();
                    acq_.ajouter(p, b);
                }
            }
            journaliser(acq_.executer(*ctx_), acq_);
        }
        enfants_.clear();
        for (const PersonId p : restants_) {
            enfants_.ajouter(familles_, p, d);
        }
        journaliser(enfants_.executer(*ctx_), enfants_);
        liq_.clear();
        for (std::size_t i = 0; i < restants_.size(); ++i) {
            const PersonId p = restants_[i];
            issue_[p.value()] = Issue{};
            if (echec_[p.value()] != 0) {
                continue;
            }
            liq_.ouvrir(p, birth_[p], d, enfants_.total(i));
            liq_.carriere(dr_, dr_groups_[p]);
            if (const std::size_t k = projected_[i]; k != kNone) {
                liq_.ligne(annee_, acq_.salaire_porte_au_compte(k), acq_.trimestres_cotises(k),
                           acq_.trimestres_assimiles(k));
            }
            liq_.fermer();
        }
        journaliser(liq_.executer(*ctx_), liq_);
        for (std::size_t i = 0; i < liq_.size(); ++i) {
            const PersonId p = liq_.person(i);
            if (echec_[p.value()] == 0 && liq_.statut(i) == StatutLiquidation::Liquidee) {
                issue_[p.value()] = Issue{true, liq_.trimestres_decote(i), liq_.trimestres_surcote(i)};
            }
        }
    }

private:
    static constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

    /// Vivants, non retraités, avec un historique, et assez âgés dans l'année planifiée.
    [[nodiscard]] std::vector<PersonId> candidats(const DepartureParams& params) const {
        const auto death = v_.read<persons::DeathDate>();
        const Date fin = first_day_of(annee_ + std::chrono::years{1});
        std::vector<PersonId> out;
        for (const PersonId p : v_.rows<Persons>()) {
            const auto eps = ep_groups_[p];
            if (!death[p] && !eps.empty() && ep_.state[eps.back()] != EpisodeState::Retirement &&
                add_years(birth_[p], params.age_examen) < fin) {
                out.push_back(p);
            }
        }
        return out;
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
    Year t_;
    Year annee_;
    Date debut_;
    std::size_t n_;
    ColumnView<const Date, PersonId> birth_;
    EpisodeColumns ep_;
    GroupIndex<PersonId, EpisodeId> ep_groups_;
    std::vector<PersonId> restants_;
    DroitsRgColumns dr_;
    GroupIndex<PersonId, DroitsRgId> dr_groups_;
    FamillesRg familles_;
    std::vector<unsigned char> echec_;  // par personne
    std::vector<Issue> issue_;          // par personne, dernier essai
    std::vector<std::size_t> projected_;  // indice dans le lot d'acquisition, par restant
    LotAcquisitionRg acq_;
    LotEnfantsRg enfants_;
    LotLiquidationRg liq_;
};

}  // namespace

void TauxPlein::run(View<access> v, const YearContext& yctx) const noexcept {
    Essais essais{v, *params_, *ctx_, yctx.year};
    auto planned = v.write<persons::PlannedRetirement>();

    // 1. Décembre : qui n'y a pas le taux plein ne part pas cette année (propriété P).
    const Date december = essais.mois(11);
    essais.essayer(december);
    essais.retirer_si([&](PersonId p) { return !essais.issue(p).taux_plein(); });

    // 2. Janvier à novembre : premier mois qui convient.
    for (int m = 0; m < 11 && !essais.restants().empty(); ++m) {
        const Date d = essais.mois(m);
        essais.essayer(d);
        essais.retirer_si([&](PersonId p) {
            if (!essais.issue(p).taux_plein() || !essais.situation_commencee(p, d)) {
                return false;
            }
            planned[p] = d;
            return true;
        });
    }
    for (const PersonId p : essais.restants()) {
        planned[p] = december;
    }
}

void HasardCale::run(View<access> v, const YearContext& yctx) const noexcept {
    Essais essais{v, *params_, *ctx_, yctx.year};
    auto planned = v.write<persons::PlannedRetirement>();
    const auto birth = v.read<persons::BirthDate>();

    // 1. Décembre : qui n'a pas le droit ouvert ne part pas cette année (propriété O).
    essais.essayer(essais.mois(11));
    essais.retirer_si([&](PersonId p) { return !essais.issue(p).ouvert; });
    std::vector<Issue> decembre(birth.size());
    for (const PersonId p : essais.restants()) {
        decembre[p.value()] = essais.issue(p);
    }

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

    // 3. Mois par mois, le risque du 1er s'ajoute ; départ quand l'horloge sonne.
    const auto sonne = [&](PersonId p, Date d, const Issue& i) {
        if (!i.ouvert || !essais.situation_commencee(p, d)) {
            return false;
        }
        const double risque = params_->hasard.risque_mensuel(age_on(birth[p], d), i.decote, i.surcote);
        if (!horloges[horloge_de[p.value()]].advance(risque)) {
            return false;
        }
        planned[p] = d;
        return true;
    };
    for (int m = 0; m < 11 && !essais.restants().empty(); ++m) {
        const Date d = essais.mois(m);
        essais.essayer(d);
        essais.retirer_si([&](PersonId p) { return sonne(p, d, essais.issue(p)); });
    }
    essais.retirer_si([&](PersonId p) { return sonne(p, essais.mois(11), decembre[p.value()]); });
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
