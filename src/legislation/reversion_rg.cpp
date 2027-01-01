#include "microsim/legislation/reversion_rg.hpp"

#include "tranches.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/macro/hypotheses.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <tuple>
#include <utility>

namespace microsim::legislation {

namespace {

using std::chrono::months;

/// Premier jour du mois qui suit le décès : effet possible de la réversion (R. 353-7
/// CSS), et du report de la part d'un ayant droit (L. 353-3).
[[nodiscard]] Date mois_suivant(Date deces) noexcept {
    return first_of_month_plus(deces, months{1});
}

/// Nombre de 1ers du mois dans [from, to), deux 1ers du mois ; 0 si to <= from.
[[nodiscard]] std::int64_t nombre_de_mois(Date from, Date to) noexcept {
    if (to <= from) {
        return 0;
    }
    const std::chrono::year_month_day a{from};
    const std::chrono::year_month_day b{to};
    return ((b.year() / b.month()) - (a.year() / a.month())).count();
}

struct Mariage {
    Date debut;
    Date fin;
    AyantDroit ayant_droit;
};

struct Ressources {
    Cents activite_abattable{0};
    Cents autres{0};
};

/// Une ligne de reversion_rg, avant sa mise en colonnes.
struct Ligne {
    std::size_t dossier;
    Date date_effet;
    Date date_calcul;
    EtatReversion etat = EtatReversion::Revisable;
    SituationFamiliale situation = SituationFamiliale::Seul;
    Ressources trimestre;
    Ressources annee;
    DroitsPersonnels droits_personnels = DroitsPersonnels::EnAttente;
    std::optional<Date> derniere_pension;
    Cents pensions_trimestre{0};
    // Autres réversions du même bénéficiaire, à la même date.
    Cents autres_reversions{0};
    Cents reversions_trimestre{0};   // majorations de 10 % comprises
    Cents majorables_trimestre{0};
    /// Les mariages se lisent à cette date ; sauf pour un report, c'est la date de calcul.
    Date date_mariages;
};

struct Sortie {
    StatutReversion statut;
    Date au_plus_tot;
    Cents avant_ressources;
    Cents apres_ressources;
    Cents montant;
    Cents majoration_enfants;
    Cents pension;
    std::optional<Date> definitive;
};

/// Colonnes d'un lot de reversion_rg.
class Lot {
public:
    void ajouter(const FaitsReversion& faits, const DossierReversion& d, const Ligne& l) {
        person_.push_back(d.beneficiaire);
        naissance_defunt_.push_back(faits.birth[d.defunt]);
        const Date deces = *faits.death[d.defunt];
        deces_.push_back(deces);
        duree_.push_back(d.duree_assurance);
        base_.push_back(d.base);
        base_taux_plein_.push_back(d.base_taux_plein);
        surcote_.push_back(d.surcote);
        nature_.push_back(d.nature);
        for (const UnionId u : faits.unions_de[d.defunt]) {
            const std::optional<Date> mariage = faits.unions.marriage[u];
            if (!mariage) {
                continue;
            }
            const PersonId x = faits.unions.a[u] == d.defunt ? faits.unions.b[u] : faits.unions.a[u];
            const std::optional<Date> mort = faits.death[x];
            if (x != d.beneficiaire && mort && mois_suivant(*mort) <= l.date_mariages) {
                continue;  // sa part est reportée sur les autres
            }
            debut_.push_back(*mariage);
            fin_.push_back(std::min(faits.unions.end[u].value_or(deces), deces));
            ayant_droit_.push_back(x == d.beneficiaire ? AyantDroit::Beneficiaire : AyantDroit::Autre);
        }
        offsets_.push_back(static_cast<std::uint32_t>(debut_.size()));
        naissance_.push_back(faits.birth[d.beneficiaire]);
        effet_.push_back(l.date_effet);
        calcul_.push_back(l.date_calcul);
        situation_.push_back(l.situation);
        t_activite_.push_back(l.trimestre.activite_abattable);
        t_autres_.push_back(l.trimestre.autres);
        a_activite_.push_back(l.annee.activite_abattable);
        a_autres_.push_back(l.annee.autres);
        autres_reversions_.push_back(l.autres_reversions);
        droits_.push_back(l.droits_personnels);
        derniere_.push_back(l.derniere_pension);
        enfants_.push_back(d.enfants_eus);
        etat_.push_back(l.etat);
        reduit_.push_back(d.montant_reduit);
        pensions_.push_back(l.pensions_trimestre + l.reversions_trimestre);
        majorables_.push_back(l.majorables_trimestre);
    }

    [[nodiscard]] BatchResult executer(const ContexteRg& ctx) {
        const std::size_t n = person_.size();
        statut_.assign(n, StatutReversion::EffetTropTot);
        au_plus_tot_.assign(n, Date{});
        definitive_.assign(n, std::nullopt);
        for (std::vector<Cents>* c : {&plafond_, &maximum_, &avant_, &apres_, &montant_, &maj_enfants_,
                                      &maj_reversion_, &pension_}) {
            c->assign(n, Cents{0});
        }
        if (n == 0) {
            return {};
        }
        // Offsets de chaque tranche ramenés à 0, calculés avant la région parallèle.
        std::vector<std::uint32_t> offsets;
        for (std::size_t debut = 0; debut < n; debut += kTrancheCatala) {
            for (std::size_t j = debut; j <= std::min(n, debut + kTrancheCatala); ++j) {
                offsets.push_back(offsets_[j] - offsets_[debut]);
            }
        }
        return par_tranches(n, kTrancheCatala, [&](std::size_t debut, std::size_t fin) {
            const std::size_t m = fin - debut;
            const auto in = [&](const auto& v) { return std::span{v}.subspan(debut, m); };
            const auto out = [&](auto& v) { return std::span{v}.subspan(debut, m); };
            const std::size_t premier = offsets_[debut];
            const std::size_t mariages = offsets_[fin] - premier;
            return ctx.backend.reversion_rg(
                ReversionRgIn{in(person_), in(naissance_defunt_), in(deces_), in(duree_), in(base_),
                              in(base_taux_plein_), in(surcote_), in(nature_),
                              MariagesRg{std::span<const std::uint32_t>{offsets}.subspan(
                                             debut + debut / kTrancheCatala, m + 1),
                                         std::span<const Date>{debut_}.subspan(premier, mariages),
                                         std::span<const Date>{fin_}.subspan(premier, mariages),
                                         std::span<const AyantDroit>{ayant_droit_}.subspan(premier, mariages)},
                              in(naissance_), in(effet_), in(calcul_), in(situation_),
                              RessourcesRg{in(t_activite_), in(t_autres_)},
                              RessourcesRg{in(a_activite_), in(a_autres_)}, in(autres_reversions_), in(droits_),
                              in(derniere_), in(enfants_), in(etat_), in(reduit_), in(pensions_), in(majorables_)},
                ReversionRgOut{out(statut_), out(au_plus_tot_), out(plafond_), out(maximum_), out(avant_),
                               out(apres_), out(montant_), out(maj_enfants_), out(maj_reversion_), out(pension_),
                               out(definitive_)});
        });
    }

    [[nodiscard]] Sortie sortie(std::size_t i) const noexcept {
        return Sortie{statut_[i],  au_plus_tot_[i],  avant_[i],   apres_[i],
                      montant_[i], maj_enfants_[i], pension_[i], definitive_[i]};
    }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_defunt_, deces_;
    std::vector<Trimestres> duree_;
    std::vector<Cents> base_, base_taux_plein_, surcote_;
    std::vector<PensionKind> nature_;
    std::vector<std::uint32_t> offsets_{0};
    std::vector<Date> debut_, fin_;
    std::vector<AyantDroit> ayant_droit_;
    std::vector<Date> naissance_, effet_, calcul_;
    std::vector<SituationFamiliale> situation_;
    std::vector<Cents> t_activite_, t_autres_, a_activite_, a_autres_, autres_reversions_;
    std::vector<DroitsPersonnels> droits_;
    std::vector<std::optional<Date>> derniere_;
    std::vector<NombreEnfants> enfants_;
    std::vector<EtatReversion> etat_;
    std::vector<Cents> reduit_, pensions_, majorables_;

    std::vector<StatutReversion> statut_;
    std::vector<Date> au_plus_tot_;
    std::vector<Cents> plafond_, maximum_, avant_, apres_, montant_, maj_enfants_, maj_reversion_, pension_;
    std::vector<std::optional<Date>> definitive_;
};

/// Droits propres acquis à la fin de t.
///   - assurée au régime général : au moins un trimestre, ou des services publics qui y sont
///     rétablis, faute de droit à une pension publique ;
///   - fonction publique : assez de services (carriere_effective.hpp), sans pension publique encore ;
///   - RAFP : des points.
class Assures {
public:
    enum class Question : std::uint8_t {
        RegimeGeneral,  ///< de() seulement
        TousRegimes,
    };

    /// `person` : celles qui seront demandées.
    Assures(const FaitsReversion& f, const PensionsPropresRg& propres, Year t, Question question,
            std::vector<PersonId> person)
        : f_{f}, t_{t} {
        // Une pension publique suppose assez de services : rien à demander.
        const auto a_demander = [&](PersonId p) {
            return propres.publique(p) == nullptr && (question == Question::TousRegimes || !trimestre_rg(p)) &&
                   std::ranges::any_of(f.publics.lignes_de[p], [&](DroitsFpId r) {
                       return f.publics.fp.annee[r] <= t && f.publics.fp.trimestres[r] > Trimestres{0};
                   });
        };
        std::erase_if(person, [&](PersonId p) { return !a_demander(p); });
        std::ranges::sort(person);
        person.erase(std::ranges::unique(person).begin(), person.end());
        agents_ = std::move(person);
    }
    [[nodiscard]] BatchResult executer(const ContexteRg& ctx) {
        const std::vector<Date> dates(agents_.size(), first_day_of(t_ + std::chrono::years{1}));
        return droits_publics(ctx, f_.publics, agents_, dates, droit_);
    }
    [[nodiscard]] bool de(PersonId p) const noexcept {
        return trimestre_rg(p) || droit_public(p) == DroitPensionFp::NonOuvert;
    }
    /// Question::TousRegimes : a droit à une pension publique, qui n'a pas encore pris effet.
    [[nodiscard]] bool publique(PersonId p) const noexcept { return droit_public(p) == DroitPensionFp::Ouvert; }
    [[nodiscard]] bool rafp(PersonId p) const noexcept {
        return std::ranges::any_of(f_.publics.lignes_de[p], [&](DroitsFpId r) {
            return f_.publics.fp.annee[r] <= t_ && f_.points_rafp[r] > CentiPoints{0};
        });
    }

private:
    /// Absent : sans service public, ou déjà pensionnée.
    [[nodiscard]] std::optional<DroitPensionFp> droit_public(PersonId p) const noexcept {
        const auto it = std::ranges::lower_bound(agents_, p);
        return it != agents_.end() && *it == p
                   ? std::optional{droit_[static_cast<std::size_t>(it - agents_.begin())]}
                   : std::nullopt;
    }
    [[nodiscard]] bool trimestre_rg(PersonId p) const noexcept {
        return std::ranges::any_of(f_.droits_de[p], [&](DroitsRgId r) {
            return f_.dr.annee[r] <= t_ && f_.dr.valides(r) > Trimestres{0};
        });
    }

    const FaitsReversion& f_;
    Year t_;
    std::vector<PersonId> agents_;  ///< services publics dont le sort est à demander, triés
    std::vector<DroitPensionFp> droit_;
};

class Annee {
public:
    Annee(const ContexteRg& ctx, const FaitsReversion& faits, const PensionsPropresRg& propres,
          const AutresReversions& autres, Year t, std::span<DossierReversion> dossiers)
        : ctx_{ctx},
          f_{faits},
          propres_{propres},
          publiques_{autres.publiques},
          agirc_arrco_{autres.agirc_arrco},
          t_{t},
          debut_{first_day_of(t)},
          fin_{first_day_of(t + std::chrono::years{1})},
          d_{dossiers},
          depuis_(dossiers.size(), debut_),
          essai_(dossiers.size()),
          assures_{faits, propres, t, Assures::Question::TousRegimes, personnes_beneficiaires(dossiers)} {
        // Dossiers des bénéficiaires vivants, regroupés par bénéficiaire.
        for (std::size_t k = 0; k < d_.size(); ++k) {
            if (vivant_le(f_.death[d_[k].beneficiaire], debut_)) {
                ordre_.push_back(k);
                d_[k].servi_annee = Cents{0};
                if (d_[k].etat == EtatDroitReversion::EnAttente) {
                    const Date premier = std::max({mois_suivant(*f_.death[d_[k].defunt]), debut_, kPremiereReversion});
                    essai_[k] = premier < fin_ ? std::optional<Date>{premier} : std::nullopt;
                }
            }
        }
        std::ranges::sort(ordre_, [&](std::size_t x, std::size_t y) {
            const auto cle = [&](std::size_t k) { return std::tuple{d_[k].beneficiaire, d_[k].defunt, d_[k].nature}; };
            return cle(x) < cle(y);
        });
        for (std::size_t i = 0; i < ordre_.size();) {
            std::size_t j = i + 1;
            while (j < ordre_.size() && d_[ordre_[j]].beneficiaire == d_[ordre_[i]].beneficiaire) {
                ++j;
            }
            groupes_.push_back({i, j, debut_ - std::chrono::days{1}});
            i = j;
        }
    }

    [[nodiscard]] EchecsReversion run() {
        if (!noter(assures_.executer(ctx_))) {
            return std::move(echecs_);
        }
        // 1. Au fil de l'année : à chaque tour, la prochaine date de chaque bénéficiaire.
        for (;;) {
            lignes_.clear();
            for (Groupe& g : groupes_) {
                if (const std::optional<Date> d = prochaine_date(g)) {
                    g.examine = *d;
                    preparer(g, *d);
                }
            }
            if (lignes_.empty()) {
                break;
            }
            if (!liquider_defunts() || !examiner()) {
                return std::move(echecs_);
            }
        }
        // 2. Mensualités servies jusqu'à la fin de l'année ou au décès.
        for (const std::size_t k : ordre_) {
            verser(k, fin_);
        }
        // 3. Au 1er janvier suivant : revalorisation, puis réexamen des droits ouverts.
        if (!revaloriser()) {
            return std::move(echecs_);
        }
        lignes_.clear();
        for (const Groupe& g : groupes_) {
            if (vivant_le(f_.death[beneficiaire(g)], fin_)) {
                preparer(g, fin_);
            }
        }
        static_cast<void>(examiner());
        return std::move(echecs_);
    }

private:
    /// Dossiers ordre_[debut, fin) d'un bénéficiaire ; dernière date examinée.
    struct Groupe {
        std::size_t debut;
        std::size_t fin;
        Date examine;
    };

    [[nodiscard]] static std::vector<PersonId> personnes_beneficiaires(std::span<const DossierReversion> dossiers) {
        std::vector<PersonId> ps;
        for (const DossierReversion& d : dossiers) {
            ps.push_back(d.beneficiaire);
        }
        return ps;
    }

    [[nodiscard]] PersonId beneficiaire(const Groupe& g) const noexcept { return d_[ordre_[g.debut]].beneficiaire; }

    [[nodiscard]] static bool definitif(const DossierReversion& d) noexcept {
        return d.etat == EtatDroitReversion::DefinitiveEntiere || d.etat == EtatDroitReversion::DefinitiveReduite;
    }

    [[nodiscard]] static bool ouvert(const DossierReversion& d) noexcept {
        return d.etat != EtatDroitReversion::EnAttente && d.etat != EtatDroitReversion::Eteinte;
    }

    /// Prochaine date de l'année où un dossier du groupe doit être calculé.
    [[nodiscard]] std::optional<Date> prochaine_date(const Groupe& g) const {
        const PersonId p = beneficiaire(g);
        std::optional<Date> best;
        const auto proposer = [&](std::optional<Date> x) {
            if (x && *x > g.examine && *x >= debut_ && *x < fin_ && vivant_le(f_.death[p], *x) &&
                (!best || *x < *best)) {
                best = x;
            }
        };
        for (std::size_t i = g.debut; i < g.fin; ++i) {
            const std::size_t k = ordre_[i];
            const DossierReversion& d = d_[k];
            if (d.etat == EtatDroitReversion::EnAttente) {
                proposer(essai_[k]);
                continue;
            }
            if (!ouvert(d)) {
                continue;
            }
            if (d.etat == EtatDroitReversion::Revisable) {
                pour_chaque_pension_nouvelle(p, [&](Date effet) { proposer(mois_suivant(effet)); });
                // Ceux de décembre attendent le 1er janvier : déjà examiné, pour t − 1.
                for (const RenteReversion& r : publiques_.de(p)) {
                    if (year_of(r.effet) == t_) {
                        proposer(mois_suivant(r.effet));
                    }
                }
                proposer(d.date_definitive);
            }
            pour_autres_ayants_droit(d, [&](Date mort) { proposer(mois_suivant(mort)); });
        }
        return best;
    }

    /// Date d'effet de chaque pension personnelle de p.
    template <class F>
    void pour_chaque_effet_propre(PersonId p, const F& f) const {
        if (const PensionPropreRg* rg = propres_.de(p)) {
            f(rg->effet);  // et celui de l'Agirc-Arrco
        }
        if (const PensionPropreFp* publique = propres_.publique(p)) {
            f(publique->effet);
        }
        if (const PrestationPropreRafp* rafp = propres_.rafp(p)) {
            f(rafp->effet);
        }
    }

    /// Effets, dans l'année, des pensions personnelles, des nouvelles pensions et de la fraction de
    /// p, et fin de celle-ci. Ceux de décembre sont examinés au 1er janvier, comme tout.
    template <class F>
    void pour_chaque_pension_nouvelle(PersonId p, const F& f) const {
        const auto de_l_annee = [&](Date effet) {
            if (year_of(effet) == t_) {
                f(effet);
            }
        };
        pour_chaque_effet_propre(p, de_l_annee);
        for (const PensionNouvelle* nouvelle : {propres_.nouvelle(p), propres_.nouvelle_agirc_arrco(p)}) {
            if (nouvelle != nullptr) {
                de_l_annee(nouvelle->effet);
            }
        }
        if (const FractionProgressive* fraction = propres_.fraction(p)) {
            de_l_annee(fraction->effet);
            if (fraction->fin) {
                de_l_annee(*fraction->fin);
            }
        }
    }

    /// p a-t-il un droit propre dont la pension n'a pas pris effet à la date x ?
    [[nodiscard]] bool droit_propre_en_attente(PersonId p, Date x) const noexcept {
        const auto attend = [x](const auto* pension, bool droit) { return pension != nullptr ? pension->effet > x : droit; };
        return attend(propres_.de(p), assures_.de(p)) || attend(propres_.publique(p), assures_.publique(p)) ||
               attend(propres_.rafp(p), assures_.rafp(p));
    }

    /// Décès des autres ayants droit du défunt.
    template <class F>
    void pour_autres_ayants_droit(const DossierReversion& d, const F& f) const {
        for (const UnionId u : f_.unions_de[d.defunt]) {
            const PersonId x = f_.unions.a[u] == d.defunt ? f_.unions.b[u] : f_.unions.a[u];
            if (x != d.beneficiaire && f_.unions.marriage[u] && f_.death[x]) {
                f(*f_.death[x]);
            }
        }
    }

    /// Lignes du groupe à la date x : ses droits ouverts, et les demandes prévues ce jour.
    void preparer(const Groupe& g, Date x) {
        const PersonId p = beneficiaire(g);
        std::optional<Ligne> commun;
        for (std::size_t i = g.debut; i < g.fin; ++i) {
            const std::size_t k = ordre_[i];
            const DossierReversion& d = d_[k];
            const bool demande = d.etat == EtatDroitReversion::EnAttente && essai_[k] == x;
            if (!demande && !ouvert(d)) {
                continue;
            }
            if (!commun) {
                commun = situation(p, x);
            }
            Ligne l = *commun;
            l.dossier = k;
            l.date_effet = demande ? x : *d.date_effet;
            l.etat = d.etat == EtatDroitReversion::DefinitiveEntiere   ? EtatReversion::DefinitiveEntiere
                     : d.etat == EtatDroitReversion::DefinitiveReduite ? EtatReversion::DefinitiveReduite
                                                                       : EtatReversion::Revisable;
            const Cents publiques = publiques_.mensualite(p, x, l.date_effet);
            l.pensions_trimestre += publiques * std::int64_t{3};
            if (!definitif(d)) {
                l.trimestre = ressources(p, x, months{3}, publiques);
                l.annee = demande ? ressources(p, x, months{12}, publiques) : Ressources{};
            }
            lignes_.push_back(l);
        }
    }

    /// Ce qui ne dépend pas du défunt : ménage, droits propres, pensions du trimestre.
    [[nodiscard]] Ligne situation(PersonId p, Date x) const {
        Ligne l{};
        l.date_calcul = x;
        l.date_mariages = x;
        l.situation = conjoint(p, x).is_valid() ? SituationFamiliale::EnMenage : SituationFamiliale::Seul;
        if (!droit_propre_en_attente(p, x)) {
            l.droits_personnels = DroitsPersonnels::Demandes;
            pour_chaque_effet_propre(p, [&](Date effet) {
                l.derniere_pension = std::max(l.derniere_pension.value_or(effet), effet);
            });
        }
        // Pensions de L. 353-6, tous régimes, majorations pour enfants comprises. Les réversions du
        // régime général s'y ajoutent plus loin, et celles de la fonction publique dans `preparer`.
        l.pensions_trimestre = agirc_arrco_.mensualite(p, x, x) * std::int64_t{3} + pension_due(p, x, months{3}).total;
        return l;
    }

    /// Partenaire de p à la date x (marié ou non), ou invalide. Une union qui commence
    /// ce jour-là ne compte pas : elle n'est pas encore connue au 1er janvier t+1.
    [[nodiscard]] PersonId conjoint(PersonId p, Date x) const noexcept {
        for (const UnionId u : f_.unions_de[p]) {
            if (f_.unions.start[u] < x && (!f_.unions.end[u] || *f_.unions.end[u] > x)) {
                return f_.unions.a[u] == p ? f_.unions.b[u] : f_.unions.a[u];
            }
        }
        return PersonId::invalid();
    }

    /// Mensualités, dans les `m` mois qui précèdent x, d'une pension servie depuis `effet`.
    [[nodiscard]] static std::int64_t mois_servis(Date effet, Date x, months m) noexcept {
        return nombre_de_mois(std::max(effet, first_of_month_plus(x, -m)), x);
    }

    /// Salaires de [f.debut, f.fin), en euros courants de chaque année.
    [[nodiscard]] Cents salaires(PersonId p, Fenetre f) const noexcept {
        Cents total{0};
        const auto eps = episodes_depuis(f_.ep, f_.episodes_de[p], f.debut);
        for (Date a = f.debut; a < f.fin;) {
            const Year y = year_of(a);
            const Date b = std::min(f.fin, first_day_of(y + std::chrono::years{1}));
            const double indice = ctx_.indices->couvre(y) ? ctx_.indices->salaire(y) : 1.0;
            total += revenus_d_activite(bilan(f_.ep, eps, Fenetre{a, b}), indice);
            a = b;
        }
        return total;
    }

    /// Pension de base sans sa majoration pour enfants, avec le complément du minimum, contributif
    /// ou garanti.
    [[nodiscard]] static Cents sans_majoration(const MontantsPensionRg& q) noexcept {
        return std::min(q.total, q.base + q.surcote + q.minimum);
    }

    struct PensionDue {
        Cents total{0};
        Cents sans_majoration{0};  ///< pour enfants, des pensions de base
    };

    /// Mensualités des pensions personnelles de p, tous régimes, dans les `m` mois qui précèdent x.
    /// Un montant modifié vaut pour toute la période dès le premier du mois qui suit (R. 815-42,
    /// al. 2 CSS) : c'est l'état du mois d'avant qui compte.
    [[nodiscard]] PensionDue pension_due(PersonId p, Date x, months m) const noexcept {
        PensionDue r;
        const auto compter = [&](Cents total, Cents sans_majoration, Date depuis) {
            const std::int64_t mois = mois_servis(depuis, x, m);
            r.total += total * mois;
            r.sans_majoration += sans_majoration * mois;
        };
        const FractionProgressive* fraction = propres_.fraction(p);
        // Au-delà du 1er janvier t, une fraction finie n'a plus de montant.
        const bool finie = fraction != nullptr && fraction->fin && (*fraction->fin < x || *fraction->fin <= debut_);
        if (fraction != nullptr && !finie) {
            compter(fraction->servie, fraction->servie, fraction->effet);
        }
        // La pension complète qui prend la suite d'une fraction modifie son montant.
        const auto depuis = [&](Date effet) { return finie && *fraction->fin == effet ? fraction->effet : effet; };
        if (const PensionPropreRg* rg = propres_.de(p)) {
            compter(rg->montants.total + rg->agirc_arrco.total, sans_majoration(rg->montants) + rg->agirc_arrco.total,
                    depuis(rg->effet));
        }
        if (const PensionPropreFp* publique = propres_.publique(p); publique != nullptr && !suspendue_avant(*publique, x)) {
            compter(publique->montants.total, sans_majoration(publique->montants), depuis(publique->effet));
        }
        if (const PrestationPropreRafp* rafp = propres_.rafp(p)) {
            compter(rafp->rente, rafp->rente, rafp->effet);
        }
        for (const PensionNouvelle* nouvelle : {propres_.nouvelle(p), propres_.nouvelle_agirc_arrco(p)}) {
            if (nouvelle != nullptr) {
                compter(nouvelle->montant, nouvelle->montant, nouvelle->effet);
            }
        }
        return r;
    }

    /// Service suspendu le mois qui précède x ?
    [[nodiscard]] bool suspendue_avant(const PensionPropreFp& publique, Date x) const noexcept {
        const auto mois = static_cast<unsigned>(nombre_de_mois(debut_, x));
        return mois == 0 ? publique.suspendue_avant : publique.suspendue.contient(std::chrono::month{mois});
    }

    /// Pensions personnelles retenues dans les ressources, tous régimes. La majoration pour enfants
    /// des pensions de base n'est exclue que pour le bénéficiaire ; celle de l'Agirc-Arrco compte
    /// toujours (circulaire CNAV n° 2006-6, § 13).
    [[nodiscard]] Cents pension_retenue(PersonId p, Date x, months m, AyantDroit qui) const noexcept {
        const PensionDue due = pension_due(p, x, m);
        return qui == AyantDroit::Beneficiaire ? due.sans_majoration : due.total;
    }

    /// Ressources de p, et de son ménage, dans les `m` mois qui précèdent x (R. 353-1).
    /// `publiques` : mensualité de ses réversions de la fonction publique et de la RAFP. Celle qui
    /// compte en x vaut pour toute la période, trois ou douze mois (EAD-024).
    [[nodiscard]] Ressources ressources(PersonId p, Date x, months m, Cents publiques) const {
        const Fenetre fenetre{first_of_month_plus(x, -m), x};
        const Date abattement = std::clamp(debut_abattement_activite(f_.birth[p]), fenetre.debut, fenetre.fin);
        Ressources r;
        r.activite_abattable = salaires(p, Fenetre{abattement, fenetre.fin});
        r.autres = salaires(p, Fenetre{fenetre.debut, abattement}) + pension_retenue(p, x, m, AyantDroit::Beneficiaire) +
                   publiques * std::int64_t{m.count()};
        if (const PersonId c = conjoint(p, x); c.is_valid()) {
            r.autres += salaires(c, fenetre) + pension_retenue(c, x, m, AyantDroit::Autre);
        }
        return r;
    }

    bool noter(const BatchResult& r) {
        if (!r) {
            echecs_.insert(echecs_.end(), r.error().begin(), r.error().end());
        }
        return r.has_value();
    }

    /// Demandes du tour : enfants du bénéficiaire, et pension d'un défunt mort sans
    /// l'avoir demandée, liquidée à la date d'effet de la réversion.
    [[nodiscard]] bool liquider_defunts() {
        LotEnfantsRg beneficiaires;
        LotCarrieresRg carrieres{f_.familles, f_.dr};
        std::vector<std::size_t> demandes;
        std::vector<std::size_t> sans_pension;
        for (const Ligne& l : lignes_) {
            const DossierReversion& d = d_[l.dossier];
            if (d.etat != EtatDroitReversion::EnAttente) {
                continue;
            }
            demandes.push_back(l.dossier);
            beneficiaires.ajouter(f_.familles, d.beneficiaire, l.date_calcul);
            // Une nouvelle pension est toujours connue à l'ouverture du dossier.
            if (d.nature == PensionKind::Reversion && propres_.de(d.defunt) == nullptr) {
                sans_pension.push_back(l.dossier);
                carrieres.ouvrir(d.defunt, l.date_calcul, f_.droits_de[d.defunt]);
                f_.publics.verser(d.defunt, l.date_calcul, carrieres);
            }
        }
        if (!noter(beneficiaires.executer(ctx_)) || !noter(carrieres.executer(ctx_))) {
            return false;
        }
        for (std::size_t i = 0; i < demandes.size(); ++i) {
            d_[demandes[i]].enfants_eus = beneficiaires.total(i).eus;
        }
        LotLiquidationRg liq;
        for (std::size_t i = 0; i < sans_pension.size(); ++i) {
            const PersonId q = d_[sans_pension[i]].defunt;
            liq.ouvrir(q, f_.birth[q], *essai_[sans_pension[i]], carrieres.enfants(i), {}, f_.death[q]);
            carrieres.verser(i, liq);
            liq.fermer();
        }
        if (!noter(liq.executer(ctx_))) {
            return false;
        }
        for (std::size_t i = 0; i < sans_pension.size(); ++i) {
            DossierReversion& d = d_[sans_pension[i]];
            const MontantsPensionRg m = liq.montants(i);
            d.duree_assurance = liq.duree_assurance(i);
            d.base = m.base;
            d.surcote = m.surcote;
            d.base_taux_plein = m.base_taux_plein;
        }
        return true;
    }

    /// Calcule les lignes du tour et met à jour leurs dossiers.
    [[nodiscard]] bool examiner() {
        if (!reporter_parts()) {
            return false;
        }
        std::vector<Sortie> s;
        if (!calculer(lignes_, s)) {
            return false;
        }
        // Plusieurs réversions du même bénéficiaire : chacune dépend des autres. Le
        // premier calcul donne les montants avant ressources, le deuxième la réduction,
        // le troisième la majoration de 11,1 %. Une ligne dont les entrées n'ont pas changé
        // depuis le calcul précédent n'est pas recalculée.
        std::vector<std::size_t> multiples;
        for (std::size_t i = 0; i < lignes_.size();) {
            const std::size_t j = fin_du_beneficiaire(i);
            if (j - i > 1) {
                for (std::size_t k = i; k < j; ++k) {
                    multiples.push_back(k);
                }
            }
            i = j;
        }
        for (int passe = 0; passe < 2 && !multiples.empty(); ++passe) {
            std::vector<Ligne> lignes;
            std::vector<std::size_t> rang;
            for (const std::size_t k : multiples) {
                Ligne& l = lignes_[k];
                Cents avant{0};
                Cents sans_majoration{0};
                Cents avec_majoration{0};
                for (std::size_t q = debut_du_beneficiaire(k); q < fin_du_beneficiaire(k); ++q) {
                    if (q != k && (s[q].statut == StatutReversion::Entiere || s[q].statut == StatutReversion::Reduite)) {
                        // Seules celles du même défunt partagent un dépassement : les autres sont
                        // exclues des ressources (circulaire CNAV n° 2006-37, § 31, 32 et 34).
                        if (d_[lignes_[q].dossier].defunt == d_[l.dossier].defunt) {
                            avant += s[q].avant_ressources;
                        }
                        // Celle d'une nouvelle pension n'est pas majorable (L. 161-22-1-1 CSS).
                        if (d_[lignes_[q].dossier].nature == PensionKind::Reversion) {
                            sans_majoration += s[q].montant;
                        }
                        avec_majoration += s[q].montant + s[q].majoration_enfants;
                    }
                }
                if (passe == 0) {
                    // Comme les ressources, les autres réversions ne servent qu'à la réduction :
                    // une réversion définitive n'y est plus soumise.
                    if (avant == l.autres_reversions || definitif(d_[l.dossier])) {
                        continue;
                    }
                    l.autres_reversions = avant;
                } else {
                    const Cents majorables = sans_majoration * std::int64_t{3};
                    const Cents reversions = avec_majoration * std::int64_t{3};
                    if (majorables == l.majorables_trimestre && reversions == l.reversions_trimestre) {
                        continue;
                    }
                    l.majorables_trimestre = majorables;
                    l.reversions_trimestre = reversions;
                }
                lignes.push_back(l);
                rang.push_back(k);
            }
            std::vector<Sortie> r;
            if (!calculer(lignes, r)) {
                return false;
            }
            for (std::size_t i = 0; i < rang.size(); ++i) {
                s[rang[i]] = r[i];
            }
        }
        for (std::size_t i = 0; i < lignes_.size(); ++i) {
            appliquer(lignes_[i], s[i]);
        }
        return true;
    }

    /// Lignes consécutives d'un même bénéficiaire.
    [[nodiscard]] std::size_t fin_du_beneficiaire(std::size_t i) const noexcept {
        const PersonId p = d_[lignes_[i].dossier].beneficiaire;
        while (i < lignes_.size() && d_[lignes_[i].dossier].beneficiaire == p) {
            ++i;
        }
        return i;
    }
    [[nodiscard]] std::size_t debut_du_beneficiaire(std::size_t i) const noexcept {
        const PersonId p = d_[lignes_[i].dossier].beneficiaire;
        while (i > 0 && d_[lignes_[i - 1].dossier].beneficiaire == p) {
            --i;
        }
        return i;
    }

    [[nodiscard]] bool calculer(std::span<const Ligne> lignes, std::vector<Sortie>& s) {
        Lot lot;
        for (const Ligne& l : lignes) {
            lot.ajouter(f_, d_[l.dossier], l);
        }
        if (!noter(lot.executer(ctx_))) {
            return false;
        }
        s.clear();
        for (std::size_t i = 0; i < lignes.size(); ++i) {
            s.push_back(lot.sortie(i));
        }
        return true;
    }

    /// Réversion réduite à titre définitif : la part d'un ayant droit décédé s'ajoute au
    /// montant réduit, sans nouvel examen des ressources (EAD-029). L'accroissement est
    /// l'écart entre deux montants entiers, sans et avec le report.
    [[nodiscard]] bool reporter_parts() {
        std::vector<Ligne> lignes;
        for (const Ligne& l : lignes_) {
            const DossierReversion& d = d_[l.dossier];
            // Au 1er janvier t, le report a été fait à la fin de t−1.
            if (d.etat != EtatDroitReversion::DefinitiveReduite || l.date_calcul == debut_) {
                continue;
            }
            bool report = false;
            pour_autres_ayants_droit(d, [&](Date mort) { report = report || mois_suivant(mort) == l.date_calcul; });
            if (report) {
                Ligne entiere = l;
                entiere.etat = EtatReversion::DefinitiveEntiere;
                entiere.date_mariages = l.date_calcul - std::chrono::days{1};
                lignes.push_back(entiere);
                entiere.date_mariages = l.date_calcul;
                lignes.push_back(entiere);
            }
        }
        std::vector<Sortie> s;
        if (!calculer(lignes, s)) {
            return false;
        }
        for (std::size_t i = 0; i < lignes.size(); i += 2) {
            d_[lignes[i].dossier].montant_reduit += s[i + 1].avant_ressources - s[i].avant_ressources;
        }
        return true;
    }

    void appliquer(const Ligne& l, const Sortie& s) {
        DossierReversion& d = d_[l.dossier];
        const bool demande = d.etat == EtatDroitReversion::EnAttente;
        if (demande) {
            // Trop tôt : nouvel essai à la première date possible. Ressources trop
            // élevées : nouvelle demande au 1er janvier suivant (EAD-029).
            essai_[l.dossier] = s.statut == StatutReversion::EffetTropTot && s.au_plus_tot > l.date_calcul
                                    ? std::optional<Date>{s.au_plus_tot}
                                    : std::nullopt;
            if (s.statut == StatutReversion::EffetTropTot || s.statut == StatutReversion::RessourcesTropElevees) {
                return;
            }
            d.etat = EtatDroitReversion::Revisable;
            d.date_effet = l.date_calcul;
            d.pension_a_l_effet = s.pension;
            depuis_[l.dossier] = l.date_calcul;
        } else {
            verser(l.dossier, l.date_calcul);
        }
        d.montant = s.montant;
        d.pension = s.pension;
        if (d.etat != EtatDroitReversion::Revisable) {
            return;
        }
        d.date_definitive = s.definitive;
        if (s.definitive && *s.definitive <= l.date_calcul) {
            switch (s.statut) {
                case StatutReversion::Entiere: d.etat = EtatDroitReversion::DefinitiveEntiere; break;
                case StatutReversion::Reduite:
                    d.etat = EtatDroitReversion::DefinitiveReduite;
                    d.montant_reduit = s.apres_ressources;
                    break;
                case StatutReversion::EffetTropTot:
                case StatutReversion::RessourcesTropElevees: d.etat = EtatDroitReversion::Eteinte; break;
            }
        }
    }

    /// Ajoute les mensualités dues de la dernière date comptée à `x`, exclue. Une
    /// mensualité est due si le bénéficiaire est vivant le 1er du mois, jour du décès compris.
    void verser(std::size_t k, Date x) {
        DossierReversion& d = d_[k];
        Date fin = x;
        if (const std::optional<Date> mort = f_.death[d.beneficiaire]) {
            fin = std::min(fin, mois_suivant(*mort));
        }
        d.servi_annee += d.pension * nombre_de_mois(depuis_[k], fin);
        depuis_[k] = x;
    }

    /// Date d'effet de la pension dont dérivent les montants du dossier.
    [[nodiscard]] Date niveau_du_defunt(const DossierReversion& d) const noexcept {
        if (d.nature == PensionKind::ReversionNouvelle) {
            const PensionNouvelle* nouvelle = propres_.nouvelle(d.defunt);
            return nouvelle != nullptr ? nouvelle->effet : *f_.death[d.defunt];
        }
        const PensionPropreRg* propre = propres_.de(d.defunt);
        return propre != nullptr ? propre->effet : d.date_effet.value_or(*f_.death[d.defunt]);
    }

    /// Montants du défunt et montant réduit, au 1er janvier t+1.
    [[nodiscard]] bool revaloriser() {
        LotServiceRg srv;
        std::vector<std::size_t> rang;
        std::map<PersonId, Cents> reversions;
        for (const std::size_t k : ordre_) {
            DossierReversion& d = d_[k];
            d.pension_de_decembre = vivant_le(f_.death[d.beneficiaire], fin_) ? d.pension : Cents{0};
            reversions[d.beneficiaire] += d.pension_de_decembre;
        }
        const bool selon_total = t_ + std::chrono::years{1} == kRevalorisationSelonTotal;
        for (const std::size_t k : ordre_) {
            const DossierReversion& d = d_[k];
            if (d.etat != EtatDroitReversion::Eteinte && vivant_le(f_.death[d.beneficiaire], fin_)) {
                rang.push_back(k);
                // Date dont les montants portent le niveau, pour n'y ajouter que les revalorisations
                // qui l'ont suivie : l'effet de la pension du défunt (au niveau du 1er janvier, si
                // elle est plus ancienne), ou celui de la réversion, à laquelle sa pension a été
                // liquidée. Une nouvelle pension liquidée après un décès de décembre prend effet au
                // 1er janvier : elle n'est pas revalorisée.
                srv.ajouter(d.beneficiaire, MontantsPensionRg{d.montant_reduit, d.base, d.surcote, d.base_taux_plein},
                            niveau_du_defunt(d),
                            selon_total ? reversions[d.beneficiaire] + pension_totale_de_decembre(
                                                                          d.beneficiaire, t_, propres_,
                                                                          {.publiques = publiques_, .agirc_arrco = agirc_arrco_})
                                        : Cents{0});
            }
        }
        if (!noter(srv.executer(ctx_, t_ + std::chrono::years{1}))) {
            return false;
        }
        for (std::size_t i = 0; i < rang.size(); ++i) {
            const MontantsPensionRg m = srv.montants(i);
            DossierReversion& d = d_[rang[i]];
            d.montant_reduit = m.total;
            d.base = m.base;
            d.surcote = m.surcote;
            d.base_taux_plein = m.base_taux_plein;
        }
        return true;
    }

    const ContexteRg& ctx_;
    const FaitsReversion& f_;
    const PensionsPropresRg& propres_;
    const RentesReversion& publiques_;
    const RentesReversion& agirc_arrco_;
    Year t_;
    Date debut_;
    Date fin_;
    std::span<DossierReversion> d_;
    std::vector<Date> depuis_;                  ///< mensualités comptées jusqu'à cette date
    std::vector<std::optional<Date>> essai_;    ///< prochaine demande dans l'année
    std::vector<std::size_t> ordre_;
    std::vector<Groupe> groupes_;
    Assures assures_;
    std::vector<Ligne> lignes_;
    EchecsReversion echecs_;
};

}  // namespace

std::uint16_t mois_dus(Year t, Date effet, std::optional<Date> fin) noexcept {
    unsigned bits = 0;
    for (unsigned m = 0; m <= 12; ++m) {
        const Date mois = first_of_month_plus(first_day_of(t), months{m});
        bits |= effet <= mois && (!fin || mois < *fin) ? 1U << m : 0U;
    }
    return static_cast<std::uint16_t>(bits);
}

RentesReversion::RentesReversion(Year t, std::vector<RenteReversion> rentes) : t_{t}, rentes_{std::move(rentes)} {
    std::ranges::stable_sort(rentes_, {}, &RenteReversion::beneficiaire);
}

std::span<const RenteReversion> RentesReversion::de(PersonId p) const noexcept {
    return std::ranges::equal_range(rentes_, p, {}, &RenteReversion::beneficiaire);
}

Cents RentesReversion::mensualite(PersonId p, Date x, Date ouverture) const noexcept {
    const auto mois = static_cast<unsigned>(nombre_de_mois(first_day_of(t_), x));
    Cents total{0};
    for (const RenteReversion& r : de(p)) {
        const bool servie = ((static_cast<unsigned>(r.mois_servis) >> mois) & 1U) != 0;
        if (servie && (r.effet < x || r.effet <= ouverture)) {
            total += r.mensualite;
        }
    }
    return total;
}

Cents pension_totale_de_decembre(PersonId p, Year t, const PensionsPropresRg& propres,
                                 const AutresReversions& autres) noexcept {
    const Date suivant = first_day_of(t + std::chrono::years{1});
    Cents total = autres.publiques.mensualite(p, suivant, suivant) + autres.agirc_arrco.mensualite(p, suivant, suivant);
    if (const PensionPropreRg* rg = propres.de(p)) {
        total += rg->montants.total + rg->agirc_arrco.total;
    }
    if (const PensionPropreFp* publique = propres.publique(p)) {
        total += publique->montants.total;
    }
    if (const PrestationPropreRafp* rafp = propres.rafp(p)) {
        total += rafp->rente;
    }
    for (const PensionNouvelle* nouvelle : {propres.nouvelle(p), propres.nouvelle_agirc_arrco(p)}) {
        total += nouvelle != nullptr ? nouvelle->montant : Cents{0};
    }
    if (const FractionProgressive* fraction = propres.fraction(p)) {
        total += fraction->fin && *fraction->fin < suivant ? Cents{0} : fraction->servie;
    }
    return total;
}

EchecsReversion ouvrir_dossiers(const ContexteRg& ctx, const FaitsReversion& faits, const PensionsPropresRg& propres,
                                Year t, std::span<const unsigned char> retenus,
                                std::vector<DossierReversion>& dossiers) {
    const std::size_t premier = dossiers.size();
    std::vector<PersonId> defunts;
    for (std::size_t i = 0; i < faits.death.size(); ++i) {
        const PersonId q{static_cast<PersonId::rep>(i)};
        if (const std::optional<Date>& deces = faits.death[q];
            deces && year_of(*deces) == t && !faits.unions_de[q].empty()) {
            defunts.push_back(q);
        }
    }
    Assures assures{faits, propres, t, Assures::Question::RegimeGeneral, defunts};
    if (const BatchResult r = assures.executer(ctx); !r) {
        return r.error();
    }
    for (const PersonId q : defunts) {
        const std::optional<Date> deces = faits.death[q];
        const PensionPropreRg* propre = propres.de(q);
        const PensionNouvelle* nouvelle = propres.nouvelle(q);
        const bool assure = propre != nullptr || assures.de(q);
        if (!assure && nouvelle == nullptr) {
            continue;
        }
        const std::size_t debut = dossiers.size();
        for (const UnionId u : faits.unions_de[q]) {
            const PersonId x = faits.unions.a[u] == q ? faits.unions.b[u] : faits.unions.a[u];
            if (!faits.unions.marriage[u] || (!retenus.empty() && retenus[x.value()] == 0) ||
                !vivant_le(faits.death[x], mois_suivant(*deces)) ||
                std::ranges::any_of(std::span{dossiers}.subspan(debut),
                                    [&](const DossierReversion& d) { return d.beneficiaire == x; })) {
                continue;
            }
            if (assure) {
                DossierReversion d{.beneficiaire = x, .defunt = q};
                if (propre != nullptr) {
                    d.base = propre->montants.base;
                    d.surcote = propre->montants.surcote;
                    d.base_taux_plein = propre->montants.base_taux_plein;
                }
                dossiers.push_back(d);
            }
            if (nouvelle != nullptr) {
                // Sans durée d'assurance : elle ne sert qu'au minimum, exclu ici.
                dossiers.push_back({.beneficiaire = x,
                                    .defunt = q,
                                    .nature = PensionKind::ReversionNouvelle,
                                    .base = nouvelle->montant,
                                    .base_taux_plein = nouvelle->montant});
            }
        }
    }

    // Durée d'assurance d'un défunt pensionné : celle de sa liquidation. Pour les autres,
    // elle est calculée à la date d'effet de la réversion.
    LotCarrieresRg carrieres{faits.familles, faits.dr};
    std::vector<std::size_t> rang;
    for (std::size_t k = premier; k < dossiers.size(); ++k) {
        const PersonId q = dossiers[k].defunt;
        if (const PensionPropreRg* propre = propres.de(q);
            propre != nullptr && dossiers[k].nature == PensionKind::Reversion) {
            rang.push_back(k);
            carrieres.ouvrir(q, propre->effet, faits.droits_de[q]);
            faits.publics.verser(q, propre->effet, carrieres);
        }
    }
    if (const BatchResult r = carrieres.executer(ctx); !r) {
        return r.error();
    }
    LotLiquidationRg liq;
    for (std::size_t i = 0; i < rang.size(); ++i) {
        const PersonId q = dossiers[rang[i]].defunt;
        liq.ouvrir(q, faits.birth[q], propres.de(q)->effet, carrieres.enfants(i),
                   {.debut = {}, .annee_2023 = {}, .debut_inaptitude = faits.familles.colonnes().debut_inaptitude[q]});
        carrieres.verser(i, liq);
        liq.fermer();
    }
    if (const BatchResult r = liq.executer(ctx); !r) {
        return r.error();
    }
    for (std::size_t i = 0; i < rang.size(); ++i) {
        dossiers[rang[i]].duree_assurance = liq.duree_assurance(i);
    }
    return {};
}

EchecsReversion avancer_dossiers(const ContexteRg& ctx, const FaitsReversion& faits, const PensionsPropresRg& propres,
                                 const AutresReversions& autres, Year t, std::span<DossierReversion> dossiers) {
    return Annee{ctx, faits, propres, autres, t, dossiers}.run();
}

}  // namespace microsim::legislation
