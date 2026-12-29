#include "microsim/legislation/reversion_publique.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/pension_publique.hpp"
#include "microsim/legislation/rafp.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <tuple>

namespace microsim::legislation {

namespace {

using std::chrono::months;
using std::chrono::years;

/// Enfants élevés en commun à partir desquels la moitié de la majoration est reversée : ceux qui
/// l'ouvrent (L. 18 CPCMR, L. 38, 2°).
constexpr NombreEnfants kEnfantsMajoration{3};

bool emploi_public(EpisodeState s) noexcept {
    return s == EpisodeState::EmploymentFpSedentaire || s == EpisodeState::EmploymentFpActive;
}

/// Lecture des faits.
class Faits {
public:
    explicit Faits(const FaitsReversionPublique& f) : f_{f} {}

    [[nodiscard]] PersonId autre(UnionId u, PersonId p) const noexcept {
        return f_.mariages.unions.a[u] == p ? f_.mariages.unions.b[u] : f_.mariages.unions.a[u];
    }
    [[nodiscard]] Date deces(PersonId q) const noexcept { return *f_.mariages.death[q]; }
    [[nodiscard]] bool vivant(PersonId x, Date d) const noexcept { return vivant_le(f_.mariages.death[x], d); }

    /// x vit-il en couple à la date d ? Une union qui commence ce jour-là ne compte pas encore.
    [[nodiscard]] bool en_couple(PersonId x, Date d) const noexcept {
        const UnionsColumns& u = f_.mariages.unions;
        return std::ranges::any_of(f_.mariages.unions_de[x], [&](UnionId i) {
            return u.start[i] < d && (!u.end[i] || *u.end[i] > d);
        });
    }

    /// Mariages de q avec x, jusqu'au divorce ou au décès de q.
    template <class G>
    void pour_chaque_mariage(PersonId q, PersonId x, const G& g) const {
        for (const UnionId u : f_.mariages.unions_de[q]) {
            if (f_.mariages.unions.marriage[u] && autre(u, q) == x) {
                g(*f_.mariages.unions.marriage[u], std::min(f_.mariages.unions.end[u].value_or(deces(q)), deces(q)));
            }
        }
    }

    /// Jours de services publics de q depuis `debut`.
    [[nodiscard]] Jours services_depuis(PersonId q, Date debut) const noexcept {
        const EpisodeColumns& ep = f_.droits.publics.ep;
        Jours total{0};
        for (const EpisodeId e : f_.droits.publics.episodes_de[q]) {
            const Date de = std::max(ep.start[e], debut);
            const Date a = std::min(ep.end[e].value_or(deces(q)), deces(q));
            if (emploi_public(ep.state[e]) && de < a) {
                total += Jours{static_cast<Jours::rep>((a - de).count())};
            }
        }
        return total;
    }
    [[nodiscard]] PositionAuDeces position(PersonId q) const noexcept {
        const EpisodeColumns& ep = f_.droits.publics.ep;
        const bool en_activite = std::ranges::any_of(f_.droits.publics.episodes_de[q], [&](EpisodeId e) {
            return emploi_public(ep.state[e]) && ep.start[e] < deces(q) && ep.end[e].value_or(deces(q)) >= deces(q);
        });
        return en_activite ? PositionAuDeces::EnActivite : PositionAuDeces::Radie;
    }

    struct EnfantsCommuns {
        NombreEnfants issus{0};
        NombreEnfants eleves{0};  ///< par les deux
    };
    /// Enfants de q et de x nés avant `d`.
    [[nodiscard]] EnfantsCommuns enfants_communs(PersonId q, PersonId x, Date d) const noexcept {
        const FamillesRg& familles = f_.droits.familles;
        const FamillesColumns& c = familles.colonnes();
        EnfantsCommuns n;
        for (const FiliationId a : familles.enfants(q)) {
            if (c.birth[c.child[a]] >= d) {
                continue;
            }
            for (const FiliationId b : familles.enfants(x)) {
                if (c.child[a] == c.child[b]) {
                    n.issus += NombreEnfants{1};
                    if (c.upbringing[a] == Upbringing::Raised && c.upbringing[b] == Upbringing::Raised) {
                        n.eleves += NombreEnfants{1};
                    }
                }
            }
        }
        return n;
    }

    [[nodiscard]] CentiPoints points_rafp(PersonId q) const noexcept {
        CentiPoints total{0};
        for (const DroitsFpId r : f_.droits.publics.lignes_de[q]) {
            total += f_.points_rafp[r];
        }
        return total;
    }

private:
    const FaitsReversionPublique& f_;
};

struct Mariages {
    std::vector<std::uint32_t> offsets{0};
    std::vector<Date> debut, fin;
    std::vector<AyantDroit> ayant_droit;

    [[nodiscard]] MariagesRg vue() const noexcept { return {offsets, debut, fin, ayant_droit}; }
};

/// Ouverture d'un défunt, dans un régime : tous ses dossiers à la même date.
struct Ouverture {
    PersonId defunt;
    Regime regime;
    Date date;
    std::vector<std::size_t> dossiers;
};

/// Pension d'un défunt, telle que la réversion la partage.
struct PensionReversee {
    Cents pension;
    Cents majoration;
    std::optional<Cents> traitement;  ///< présent : la limite de la CNRACL s'applique
};

class Annee {
public:
    Annee(const ContexteRg& ctx, const FaitsReversionPublique& f, Year t, std::vector<DossierReversionPublique>& dossiers)
        : ctx_{ctx}, f_{f}, h_{f}, t_{t}, debut_{first_day_of(t)}, fin_{first_day_of(t + years{1})}, d_{dossiers} {}

    std::vector<EchecLiquidation> run() {
        const std::size_t anciens = d_.size();
        if (!naissances()) {
            return std::move(echecs_);
        }
        ordonner();
        for (Date d = debut_; d < fin_; d = first_of_month_plus(d, months{1})) {
            ouvrir(d);
            for (const Beneficiaire& b : beneficiaires_) {
                if (h_.vivant(b.person, d)) {
                    suspendre_ou_reprendre(b, d);
                }
            }
        }
        if (!liquider()) {
            return std::move(echecs_);
        }
        for (const Beneficiaire& b : beneficiaires_) {
            const bool suspendues = h_.en_couple(b.person, fin_);  // un décès met fin aux unions
            const std::optional<std::size_t> retenue = suspendues ? std::nullopt : publique_a_servir(b);
            for (std::size_t i = b.debut; i < b.fin; ++i) {
                const std::size_t k = ordre_[i];
                DossierReversionPublique& x = d_[k];
                x.mensualite = x.base + x.majoration;
                x.servi_annee = x.mensualite * static_cast<std::int64_t>(std::popcount(x.mois_servis));
                // Le 1er janvier suivant, reprise comprise, même si elle n'est écrite qu'au cycle
                // suivant.
                if (rente(x) && !suspendues && (rafp(x) || retenue == k)) {
                    x.mois_servis |= std::uint16_t{1U << 12U};
                }
                if (suspendues) {
                    suspendre(x, fin_);
                }
            }
        }
        if (t_ + years{1} != kRevalorisationSelonTotal && !revaloriser({})) {
            return std::move(echecs_);
        }
        // Un droit né dans l'année et aussitôt perdu ne laisse pas de ligne.
        const auto nouveaux = d_.begin() + static_cast<std::ptrdiff_t>(anciens);
        d_.erase(std::remove_if(nouveaux, d_.end(),
                                [](const DossierReversionPublique& x) { return x.etat == EtatDroitReversion::Eteinte; }),
                 d_.end());
        return {};
    }

    std::vector<EchecLiquidation> revaloriser_selon_total(std::span<const Cents> total) {
        static_cast<void>(revaloriser(total));
        return std::move(echecs_);
    }

private:
    /// Dossiers ordre_[debut, fin) d'un bénéficiaire vivant au 1er janvier.
    struct Beneficiaire {
        PersonId person;
        std::size_t debut;
        std::size_t fin;
    };

    [[nodiscard]] bool noter(LegislationCall appel, const BatchResult& r) {
        if (!r) {
            for (const LegislationFailure& e : r.error()) {
                echecs_.push_back({appel, e});
            }
        }
        return r.has_value();
    }

    [[nodiscard]] static bool rafp(const DossierReversionPublique& x) noexcept { return x.regime == Regime::Rafp; }

    // --- Naissance des droits ---------------------------------------------------------

    /// Ajoute les dossiers des décès dont la réversion peut prendre effet dans l'année.
    [[nodiscard]] bool naissances() {
        struct Couple {
            PersonId defunt;
            PersonId survivant;
            Date effet;
        };
        std::vector<Couple> couples;
        const UnionsColumns& unions = f_.mariages.unions;
        for (std::size_t i = 0; i < unions.marriage.size(); ++i) {
            const UnionId u{static_cast<UnionId::rep>(i)};
            if (!unions.marriage[u]) {
                continue;
            }
            for (const auto& [q, x] : {std::pair{unions.a[u], unions.b[u]}, std::pair{unions.b[u], unions.a[u]}}) {
                if (!f_.mariages.death[q]) {
                    continue;
                }
                const Date effet = effet_reversion_publique(h_.deces(q));
                if (effet >= debut_ && effet < fin_ && h_.vivant(x, effet) &&
                    !f_.droits.publics.lignes_de[q].empty()) {
                    couples.push_back({q, x, effet});
                }
            }
        }
        const auto cle = [](const Couple& c) { return std::pair{c.defunt, c.survivant}; };
        std::ranges::sort(couples, {}, cle);
        couples.erase(std::ranges::unique(couples, {}, cle).begin(), couples.end());
        if (couples.empty()) {
            return true;
        }

        // Droit à une pension publique des défunts qui n'en avaient pas.
        std::vector<PersonId> sans_pension;
        std::vector<Date> dates;
        for (const Couple& c : couples) {
            if (f_.pensions.publique(c.defunt) == nullptr && (sans_pension.empty() || sans_pension.back() != c.defunt)) {
                sans_pension.push_back(c.defunt);
                dates.push_back(c.effet);
            }
        }
        std::vector<DroitPensionFp> droit;
        if (!noter(LegislationCall::ReversionFp, droits_publics(ctx_, f_.droits.publics, sans_pension, dates, droit))) {
            return false;
        }
        const auto ouvre_droit = [&](PersonId q) {
            const auto it = std::ranges::lower_bound(sans_pension, q);
            return it == sans_pension.end() || *it != q ||
                   droit[static_cast<std::size_t>(it - sans_pension.begin())] == DroitPensionFp::Ouvert;
        };

        // Condition de mariage, un appel par mariage : un seul suffit.
        std::vector<std::size_t> rang;
        std::vector<PersonId> person;
        std::vector<Date> debut;
        std::vector<Date> fin;
        std::vector<Jours> services;
        std::vector<NombreEnfants> enfants;
        std::vector<PositionAuDeces> position;
        for (std::size_t i = 0; i < couples.size(); ++i) {
            const Couple& c = couples[i];
            if (!ouvre_droit(c.defunt)) {
                continue;
            }
            const NombreEnfants issus = h_.enfants_communs(c.defunt, c.survivant, c.effet).issus;
            h_.pour_chaque_mariage(c.defunt, c.survivant, [&](Date de, Date a) {
                rang.push_back(i);
                person.push_back(c.survivant);
                debut.push_back(de);
                fin.push_back(a);
                services.push_back(h_.services_depuis(c.defunt, de));
                enfants.push_back(issus);
                position.push_back(h_.position(c.defunt));
            });
        }
        std::vector<DroitPensionFp> remplie(rang.size(), DroitPensionFp::NonOuvert);
        if (!rang.empty() &&
            !noter(LegislationCall::ReversionFp,
                   ctx_.backend.condition_mariage_fp(
                       ConditionMariageFpIn{person, debut, fin, services, enfants, position},
                       ConditionMariageFpOut{remplie}))) {
            return false;
        }
        std::vector<unsigned char> marie(couples.size(), 0);
        for (std::size_t k = 0; k < rang.size(); ++k) {
            if (remplie[k] == DroitPensionFp::Ouvert) {
                marie[rang[k]] = 1;
            }
        }

        const auto ajouter = [&](const Couple& c, Regime regime) {
            d_.push_back({.beneficiaire = c.survivant, .defunt = c.defunt, .regime = regime,
                          .date_effet = std::nullopt, .suspendue_le = std::nullopt});
        };
        for (std::size_t i = 0; i < couples.size();) {
            const PersonId q = couples[i].defunt;
            std::size_t j = i;
            const PensionsDefunts::Publique* publique = f_.pensions.publique(q);
            // Une personne qui a des services a un versant (VersantMismatch, sinon).
            const Regime regime =
                publique != nullptr ? publique->regime
                                    : regime_du_versant(f_.droits.publics.versant[q].value_or(VersantFp::TerritorialHospitalier));
            for (; j < couples.size() && couples[j].defunt == q; ++j) {
                if (marie[j] != 0) {
                    ajouter(couples[j], regime);
                }
            }
            const PensionsDefunts::Rafp* r = f_.pensions.rafp(q);
            if (r != nullptr ? r->capital == Cents{0} : h_.points_rafp(q) > CentiPoints{0}) {
                for (std::size_t k = i; k < j; ++k) {
                    ajouter(couples[k], Regime::Rafp);
                }
            }
            i = j;
        }
        return true;
    }

    // --- Calendrier de l'année --------------------------------------------------------

    void ordonner() {
        for (std::size_t k = 0; k < d_.size(); ++k) {
            if (h_.vivant(d_[k].beneficiaire, debut_)) {
                d_[k].servi_annee = Cents{0};
                d_[k].mois_servis = 0;
                ordre_.push_back(k);
                if (d_[k].etat == EtatDroitReversion::EnAttente) {
                    attente_.push_back(k);
                }
            }
        }
        std::ranges::sort(ordre_, {}, [&](std::size_t k) {
            return std::tuple{d_[k].beneficiaire, d_[k].defunt, d_[k].regime};
        });
        beneficiaire_de_.resize(d_.size());
        for (std::size_t i = 0; i < ordre_.size(); ++i) {
            const PersonId p = d_[ordre_[i]].beneficiaire;
            if (i == 0 || beneficiaires_.back().person != p) {
                beneficiaires_.push_back({p, i, i});
            }
            beneficiaires_.back().fin = i + 1;
            beneficiaire_de_[ordre_[i]] = beneficiaires_.size() - 1;
        }
        // Le dernier décès d'abord : c'est sa réversion publique que touche qui en aurait deux.
        std::ranges::sort(attente_, [&](std::size_t a, std::size_t b) {
            const auto effet = [&](std::size_t k) { return effet_reversion_publique(h_.deces(d_[k].defunt)); };
            const auto cle = [&](std::size_t k) { return std::tuple{d_[k].defunt, d_[k].regime, d_[k].beneficiaire}; };
            return effet(a) != effet(b) ? effet(a) > effet(b) : cle(a) < cle(b);
        });
    }

    /// Le bénéficiaire du dossier k touche-t-il déjà une réversion publique ?
    [[nodiscard]] bool publique_servie(std::size_t k) const noexcept {
        const Beneficiaire& b = beneficiaires_[beneficiaire_de_[k]];
        return std::ranges::any_of(ordre_.begin() + static_cast<std::ptrdiff_t>(b.debut),
                                   ordre_.begin() + static_cast<std::ptrdiff_t>(b.fin),
                                   [&](std::size_t i) { return !rafp(d_[i]) && d_[i].servie(); });
    }

    /// Droits en attente qui s'ouvrent à la date d.
    void ouvrir(Date d) {
        for (std::size_t i = 0; i < attente_.size();) {
            const PersonId q = d_[attente_[i]].defunt;
            const Regime regime = d_[attente_[i]].regime;
            std::size_t j = i;
            Ouverture o{q, regime, d, {}};
            for (; j < attente_.size() && d_[attente_[j]].defunt == q && d_[attente_[j]].regime == regime; ++j) {
                const DossierReversionPublique& x = d_[attente_[j]];
                if (x.etat == EtatDroitReversion::EnAttente && effet_reversion_publique(h_.deces(q)) <= d &&
                    h_.vivant(x.beneficiaire, d) && !h_.en_couple(x.beneficiaire, d) &&
                    (rafp(x) || !publique_servie(attente_[j]))) {
                    o.dossiers.push_back(attente_[j]);
                }
            }
            if (!o.dossiers.empty()) {
                for (std::size_t k = i; k < j; ++k) {
                    DossierReversionPublique& x = d_[attente_[k]];
                    if (h_.vivant(x.beneficiaire, d)) {
                        x.etat = EtatDroitReversion::Eteinte;
                    }
                }
                for (const std::size_t k : o.dossiers) {
                    d_[k].etat = EtatDroitReversion::DefinitiveEntiere;
                    d_[k].date_effet = d;
                }
                ouvertures_.push_back(std::move(o));
            }
            i = j;
        }
    }

    /// Un capital est versé une fois pour toutes. L'année de l'ouverture, on ne le connaît
    /// qu'après la liquidation : voir liquider().
    [[nodiscard]] static bool rente(const DossierReversionPublique& x) noexcept {
        return x.ouvert() && x.capital == Cents{0};
    }

    static void suspendre(DossierReversionPublique& x, Date d) noexcept {
        if (rente(x) && x.servie()) {
            x.etat = EtatDroitReversion::Suspendue;
            x.suspendue_le = d;
        }
    }

    /// Réversion publique à servir à qui ne vit pas en couple : celle qui l'est déjà, sinon la
    /// dernière ouverte.
    [[nodiscard]] std::optional<std::size_t> publique_a_servir(const Beneficiaire& b) const noexcept {
        std::optional<std::size_t> retenue;
        for (std::size_t i = b.debut; i < b.fin; ++i) {
            const DossierReversionPublique& x = d_[ordre_[i]];
            if (rafp(x) || !x.ouvert()) {
                continue;
            }
            if (!retenue || (x.servie() && !d_[*retenue].servie()) ||
                (x.servie() == d_[*retenue].servie() && *x.date_effet > *d_[*retenue].date_effet)) {
                retenue = ordre_[i];
            }
        }
        return retenue;
    }

    void suspendre_ou_reprendre(const Beneficiaire& b, Date d) {
        const bool couple = h_.en_couple(b.person, d);
        const std::optional<std::size_t> retenue = couple ? std::nullopt : publique_a_servir(b);
        const unsigned mois = static_cast<unsigned>(std::chrono::year_month_day{d}.month()) - 1U;
        for (std::size_t i = b.debut; i < b.fin; ++i) {
            const std::size_t k = ordre_[i];
            DossierReversionPublique& x = d_[k];
            if (!rente(x)) {
                continue;
            }
            if (couple) {
                suspendre(x, d);
            } else if (rafp(x) || retenue == k) {
                x.etat = EtatDroitReversion::DefinitiveEntiere;
                x.suspendue_le.reset();
                x.mois_servis |= static_cast<std::uint16_t>(1U << mois);
            }
        }
    }

    // --- Montants ---------------------------------------------------------------------

    /// Mariages de tous les ayants droit de `o`, vus par le bénéficiaire du dossier k.
    void verser_mariages(const Ouverture& o, std::size_t k, Mariages& m) const {
        for (const std::size_t i : o.dossiers) {
            h_.pour_chaque_mariage(o.defunt, d_[i].beneficiaire, [&](Date de, Date a) {
                m.debut.push_back(de);
                m.fin.push_back(a);
                m.ayant_droit.push_back(i == k ? AyantDroit::Beneficiaire : AyantDroit::Autre);
            });
        }
        m.offsets.push_back(static_cast<std::uint32_t>(m.debut.size()));
    }

    [[nodiscard]] bool liquider() {
        std::vector<const Ouverture*> publiques;
        std::vector<const Ouverture*> rafps;
        for (const Ouverture& o : ouvertures_) {
            (o.regime == Regime::Rafp ? rafps : publiques).push_back(&o);
        }
        return liquider_publiques(publiques) && liquider_rafp(rafps);
    }

    [[nodiscard]] bool liquider_publiques(std::span<const Ouverture* const> ouvertures) {
        if (ouvertures.empty()) {
            return true;
        }
        std::vector<PensionReversee> pensions;
        if (!pensions_des_defunts(ouvertures, pensions)) {
            return false;
        }
        std::vector<std::size_t> rang;
        std::vector<PersonId> person;
        std::vector<Cents> pension;
        std::vector<Cents> majoration;
        std::vector<std::optional<Cents>> traitement;
        std::vector<Upbringing> enfants;
        Mariages mariages;
        for (std::size_t i = 0; i < ouvertures.size(); ++i) {
            const Ouverture& o = *ouvertures[i];
            for (const std::size_t k : o.dossiers) {
                const PersonId x = d_[k].beneficiaire;
                rang.push_back(k);
                person.push_back(x);
                pension.push_back(pensions[i].pension);
                majoration.push_back(pensions[i].majoration);
                traitement.push_back(pensions[i].traitement);
                const NombreEnfants eleves =
                    h_.enfants_communs(o.defunt, x, effet_reversion_publique(h_.deces(o.defunt))).eleves;
                enfants.push_back(eleves >= kEnfantsMajoration ? Upbringing::Raised : Upbringing::NotRaised);
                verser_mariages(o, k, mariages);
            }
        }
        std::vector<Cents> reversee(rang.size(), Cents{0});
        std::vector<Cents> majoration_reversee(rang.size(), Cents{0});
        if (!noter(LegislationCall::ReversionFp,
                   ctx_.backend.reversion_fp(
                       ReversionFpIn{person, pension, majoration, traitement, enfants, mariages.vue()},
                       ReversionFpOut{reversee, majoration_reversee}))) {
            return false;
        }
        for (std::size_t i = 0; i < rang.size(); ++i) {
            DossierReversionPublique& x = d_[rang[i]];
            x.base = reversee[i];
            x.majoration = majoration_reversee[i];
            x.a_l_effet = x.base + x.majoration;
        }
        return true;
    }

    /// Pension de chaque défunt, au niveau de l'année t : sa pension, ou celle qu'il aurait pu
    /// obtenir au jour du décès, liquidée à la date d'effet de la réversion ; puis revalorisée.
    [[nodiscard]] bool pensions_des_defunts(std::span<const Ouverture* const> ouvertures,
                                            std::vector<PensionReversee>& out) {
        struct Defunt {
            Date effet;
            MontantsPensionRg montants;
            Cents a_l_effet;
            Cents traitement;
            Year niveau;  ///< année des montants
        };
        std::vector<Defunt> defunts;
        LotCarrieresRg carrieres{f_.droits.familles, f_.droits.dr};
        std::vector<std::size_t> a_liquider;
        for (const Ouverture* o : ouvertures) {
            const PersonId q = o->defunt;
            const PensionsDefunts::Publique* p = f_.pensions.publique(q);
            const Date effet = p != nullptr ? p->effet : effet_reversion_publique(h_.deces(q));
            defunts.push_back({.effet = effet,
                               .montants = p != nullptr ? p->montants : MontantsPensionRg{},
                               .a_l_effet = p != nullptr ? p->a_l_effet : Cents{0},
                               .traitement = Cents{0},
                               .niveau = year_of(p != nullptr ? h_.deces(q) : effet)});
            // Le SRE n'a pas de limite au traitement : la pension servie suffit.
            if (p == nullptr || o->regime == Regime::Cnracl) {
                a_liquider.push_back(defunts.size() - 1);
                carrieres.ouvrir(q, effet, f_.droits.droits_de[q]);
                f_.droits.publics.verser(q, effet, carrieres);
            }
        }
        if (!noter(LegislationCall::ReversionFp, carrieres.executer(ctx_))) {
            return false;
        }
        LotLiquidationFp liq;
        for (std::size_t j = 0; j < a_liquider.size(); ++j) {
            const PersonId q = carrieres.person(j);
            const Date effet = defunts[a_liquider[j]].effet;
            if (carrieres.sort_des_services(j) != SortDesServices::PensionPublique) {
                echecs_.push_back({LegislationCall::ReversionFp, {q, LegislationError::DroitNonOuvert}});
                return false;
            }
            liq.ajouter(carrieres, j, f_.droits.birth[q], effet, f_.droits.publics.cessation(q, effet),
                        {}, f_.pensions.publique(q) == nullptr ? std::optional{h_.deces(q)} : std::nullopt);
        }
        if (!noter(LegislationCall::ReversionFp, liq.executer(ctx_))) {
            return false;
        }
        for (std::size_t j = 0; j < a_liquider.size(); ++j) {
            Defunt& x = defunts[a_liquider[j]];
            x.traitement = liq.traitement_mensuel(j);
            if (f_.pensions.publique(liq.person(j)) == nullptr) {
                x.montants = liq.montants(j);
                x.a_l_effet = x.montants.total;
            }
        }
        LotServiceRg service;
        std::vector<std::size_t> rang;
        Year premiere = t_;
        for (const Defunt& x : defunts) {
            premiere = std::min(premiere, x.niveau);
        }
        for (Year y = premiere + years{1}; y <= t_; y += years{1}) {
            service.clear();
            rang.clear();
            for (std::size_t i = 0; i < defunts.size(); ++i) {
                if (defunts[i].niveau < y) {
                    service.ajouter(ouvertures[i]->defunt, defunts[i].montants, defunts[i].effet, Cents{0},
                                    SerieRevalorisation::FonctionPublique);
                    rang.push_back(i);
                }
            }
            if (!noter(LegislationCall::ReversionFp, service.executer(ctx_, y))) {
                return false;
            }
            for (std::size_t k = 0; k < rang.size(); ++k) {
                defunts[rang[k]].montants = service.montants(k);
            }
        }
        for (std::size_t i = 0; i < defunts.size(); ++i) {
            const Defunt& x = defunts[i];
            const Cents pension = x.montants.base + x.montants.surcote + x.montants.minimum;
            // Le traitement suit la revalorisation de la pension depuis l'effet de celle-ci.
            std::optional<Cents> traitement;
            if (ouvertures[i]->regime == Regime::Cnracl) {
                traitement = x.a_l_effet == Cents{0}
                                 ? x.traitement
                                 : Cents{(x.traitement.value() * x.montants.total.value() + x.a_l_effet.value() / 2) /
                                         x.a_l_effet.value()};
            }
            out.push_back({pension, std::max(x.montants.total - pension, Cents{0}), traitement});
        }
        return true;
    }

    [[nodiscard]] bool liquider_rafp(std::span<const Ouverture* const> ouvertures) {
        if (ouvertures.empty()) {
            return true;
        }
        std::vector<std::size_t> rang;
        std::vector<PersonId> person;
        std::vector<Date> naissance;
        std::vector<Date> effet;
        std::vector<Date> naissance_defunt;
        std::vector<Date> deces;
        std::vector<CentiPoints> points;
        std::vector<std::optional<Taux>> majoration;
        Mariages mariages;
        for (const Ouverture* o : ouvertures) {
            const PensionsDefunts::Rafp* r = f_.pensions.rafp(o->defunt);
            for (const std::size_t k : o->dossiers) {
                rang.push_back(k);
                person.push_back(d_[k].beneficiaire);
                naissance.push_back(f_.droits.birth[d_[k].beneficiaire]);
                effet.push_back(o->date);
                naissance_defunt.push_back(f_.droits.birth[o->defunt]);
                deces.push_back(h_.deces(o->defunt));
                points.push_back(r != nullptr ? r->points : h_.points_rafp(o->defunt));
                majoration.push_back(r != nullptr ? std::optional{r->majoration} : std::nullopt);
                verser_mariages(*o, k, mariages);
            }
        }
        const std::size_t n = rang.size();
        std::vector<CentiPoints> reverses(n, CentiPoints{0});
        std::vector<Taux> coefficient(n, Taux{0});
        std::vector<Cents> rente_mensuelle(n, Cents{0});
        std::vector<Cents> capital(n, Cents{0});
        if (!noter(LegislationCall::ReversionRafp,
                   ctx_.backend.reversion_rafp(
                       ReversionRafpIn{person, naissance, effet, naissance_defunt, deces, points, majoration,
                                       mariages.vue()},
                       ReversionRafpOut{reverses, coefficient, rente_mensuelle, capital}))) {
            return false;
        }
        for (std::size_t i = 0; i < n; ++i) {
            DossierReversionPublique& x = d_[rang[i]];
            x.base = rente_mensuelle[i];
            x.a_l_effet = rente_mensuelle[i];
            x.points = reverses[i];
            x.coefficient = coefficient[i];
            x.capital = capital[i];
            if (x.capital > Cents{0}) {
                // Une union de l'année n'y change rien.
                x.etat = EtatDroitReversion::DefinitiveEntiere;
                x.suspendue_le.reset();
            } else if (x.base == Cents{0}) {
                x.etat = EtatDroitReversion::Eteinte;  // moins d'un demi-centime
                x.date_effet.reset();
                x.suspendue_le.reset();
                x.points = CentiPoints{0};
                x.coefficient = Taux{0};
            }
        }
        return true;
    }

    /// Montants du 1er janvier t + 1, servis ou suspendus. `total` : pension totale de décembre, par personne ;
    /// vide si la revalorisation n'en dépend pas.
    [[nodiscard]] bool revaloriser(std::span<const Cents> total) {
        std::vector<std::size_t> publiques;
        LotServiceRg service;
        std::vector<std::size_t> rentes;
        LotServiceRafp service_rafp;
        for (std::size_t k = 0; k < d_.size(); ++k) {
            DossierReversionPublique& x = d_[k];
            if (!rente(x) || !h_.vivant(x.beneficiaire, fin_)) {
                continue;
            }
            if (rafp(x)) {
                rentes.push_back(k);
                service_rafp.ajouter(x.beneficiaire, x.points, x.coefficient);
            } else {
                // Pension et majoration sont revalorisées chacune ; leur somme est la pension servie.
                // Elles sont au niveau du 1er janvier t, ou de l'effet de la pension du défunt s'il
                // est plus récent : seules comptent les revalorisations qui l'ont suivi.
                const PensionsDefunts::Publique* defunt = f_.pensions.publique(x.defunt);
                publiques.push_back(k);
                x.total_en_2019 = total.empty() ? Cents{0} : total[x.beneficiaire.value()];
                service.ajouter(x.beneficiaire,
                                MontantsPensionRg{.total = x.base, .base = x.base, .surcote = x.majoration,
                                                  .base_taux_plein = x.base, .minimum = Cents{0}},
                                defunt != nullptr ? defunt->effet : effet_reversion_publique(h_.deces(x.defunt)), x.total_en_2019,
                                SerieRevalorisation::FonctionPublique);
            }
        }
        const Year suivante = t_ + years{1};
        if (!noter(LegislationCall::ReversionFp, service.executer(ctx_, suivante)) ||
            !noter(LegislationCall::ReversionRafp, service_rafp.executer(ctx_, suivante))) {
            return false;
        }
        for (std::size_t i = 0; i < publiques.size(); ++i) {
            const MontantsPensionRg m = service.montants(i);
            d_[publiques[i]].base = m.base;
            d_[publiques[i]].majoration = m.surcote;
        }
        for (std::size_t i = 0; i < rentes.size(); ++i) {
            d_[rentes[i]].base = service_rafp.rente(i);
        }
        return true;
    }

    const ContexteRg& ctx_;
    const FaitsReversionPublique& f_;
    Faits h_;
    Year t_;
    Date debut_;
    Date fin_;
    std::vector<DossierReversionPublique>& d_;
    std::vector<std::size_t> ordre_;    ///< par bénéficiaire
    std::vector<std::size_t> attente_;  ///< par défunt et régime
    std::vector<Beneficiaire> beneficiaires_;
    std::vector<std::size_t> beneficiaire_de_;  ///< rang dans beneficiaires_, par dossier
    std::vector<Ouverture> ouvertures_;
    std::vector<EchecLiquidation> echecs_;
};

}  // namespace

Date effet_reversion_publique(Date deces) noexcept {
    return std::max(first_of_month_plus(deces, months{1}), kPremiereReversion);
}

void marquer_defunts_publics(const FaitsMariages& mariages, Year t, std::span<unsigned char> marques) {
    for (std::size_t i = 0; i < mariages.unions.marriage.size(); ++i) {
        const UnionId u{static_cast<UnionId::rep>(i)};
        if (!mariages.unions.marriage[u]) {
            continue;
        }
        for (const PersonId q : {mariages.unions.a[u], mariages.unions.b[u]}) {
            if (mariages.death[q] && year_of(effet_reversion_publique(*mariages.death[q])) == t) {
                marques[q.value()] = 1;
            }
        }
    }
}

std::vector<EchecLiquidation> avancer_reversions_publiques(const ContexteRg& ctx, const FaitsReversionPublique& faits,
                                                           Year t, std::vector<DossierReversionPublique>& dossiers) {
    return Annee{ctx, faits, t, dossiers}.run();
}

std::vector<EchecLiquidation> revaloriser_reversions_de_2020(const ContexteRg& ctx, const FaitsReversionPublique& faits,
                                                             std::span<const Cents> total_de_decembre,
                                                             std::vector<DossierReversionPublique>& dossiers) {
    return Annee{ctx, faits, kRevalorisationSelonTotal - years{1}, dossiers}.revaloriser_selon_total(total_de_decembre);
}

RentesReversion rentes_de_reversion(Year t, std::span<const DossierReversionPublique> dossiers) {
    std::vector<RenteReversion> rentes;
    for (const DossierReversionPublique& d : dossiers) {
        if (d.date_effet && d.mensualite > Cents{0}) {
            rentes.push_back({d.beneficiaire, *d.date_effet, d.mensualite, d.mois_servis});
        }
    }
    return {t, std::move(rentes)};
}

}  // namespace microsim::legislation
