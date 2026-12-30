#include "microsim/legislation/reversion_agirc_arrco.hpp"

#include "microsim/calendar.hpp"
#include "microsim/legislation/carriere_effective.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace microsim::legislation {

namespace {

/// Âge d'ouverture, pour dater l'appel : la règle elle-même est vérifiée par le backend,
/// qui refuse une date d'effet trop précoce (DroitNonOuvert).
constexpr std::chrono::years kAgeReversion{55};

class Histoires {
public:
    Histoires(const FaitsMariages& f, Date fin) : f_{f}, fin_{fin} {}

    [[nodiscard]] PersonId autre(UnionId u, PersonId p) const noexcept {
        return f_.unions.a[u] == p ? f_.unions.b[u] : f_.unions.a[u];
    }

    /// Première date d'effet possible, remariage mis à part.
    [[nodiscard]] Date effet(PersonId x, PersonId defunt) const noexcept {
        return std::max(first_of_month_plus(*f_.death[defunt], std::chrono::months{1}),
                        first_of_month_on_or_after(add_years(f_.birth[x], kAgeReversion)));
    }

    /// Premier mariage de x avec une autre personne que `defunt`, après la date `depuis`.
    [[nodiscard]] std::optional<Date> remariage(PersonId x, PersonId defunt, Date depuis) const noexcept {
        std::optional<Date> premier;
        for (const UnionId u : f_.unions_de[x]) {
            const std::optional<Date> m = f_.unions.marriage[u];
            if (m && *m > depuis && *m < fin_ && autre(u, x) != defunt && (!premier || *m < *premier)) {
                premier = m;
            }
        }
        return premier;
    }

    /// Dernier mariage de x avec `defunt`. Un remariage s'apprécie après lui : épouser de
    /// nouveau le défunt, après un autre mariage, rouvre le droit pour ce seul mariage.
    [[nodiscard]] Date dernier_mariage(PersonId x, PersonId defunt) const noexcept {
        Date dernier = Date::min();
        for (const UnionId u : f_.unions_de[x]) {
            if (f_.unions.marriage[u] && autre(u, x) == defunt) {
                dernier = std::max(dernier, *f_.unions.marriage[u]);
            }
        }
        return dernier;
    }

    /// x reçoit-il une réversion à sa première date possible, `effet` ?
    [[nodiscard]] bool ouvre(PersonId x, Date effet, std::optional<Date> remariage) const noexcept {
        return vivant_le(f_.death[x], effet) && (!remariage || *remariage >= effet);
    }

    /// Date d'effet de la première réversion liquidée au titre de `defunt`.
    [[nodiscard]] Date premiere(PersonId defunt) const noexcept {
        Date date = Date::max();
        for (const UnionId u : f_.unions_de[defunt]) {
            const PersonId y = autre(u, defunt);
            if (!f_.unions.marriage[u]) {
                continue;
            }
            const Date e = effet(y, defunt);
            if (e < date && ouvre(y, e, remariage(y, defunt, dernier_mariage(y, defunt)))) {
                date = e;
            }
        }
        return date;
    }

private:
    const FaitsMariages& f_;
    Date fin_;
};

/// Colonnes d'un lot de reversion_agirc_arrco.
struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, deces, effet;
    std::vector<CentiPoints> points;
    std::vector<Taux> coefficient;
    std::vector<CentiPoints> majoration;
    std::vector<Trimestres> duree;
    std::vector<std::optional<Date>> remariage;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Date> debut, fin;
    std::vector<AyantDroit> ayant_droit;
};

/// Droits d'un défunt, à répartir.
struct DroitsDefunt {
    PensionAgircArrco pension;
    PensionAgircArrco nouvelle;  ///< sur les points acquis en cumul intégral
    Trimestres duree;
};

}  // namespace

std::vector<DatesReversionAgircArrco> dater_reversions_agirc_arrco(const FaitsMariages& faits, Date debut, Date fin) {
    const Histoires h{faits, fin};
    std::vector<DatesReversionAgircArrco> dates;
    const auto examiner = [&](UnionId u, PersonId x, PersonId defunt) {
        const std::optional<Date> deces = faits.death[defunt];
        if (!deces || *deces >= fin || !vivant_le(faits.death[x], debut)) {
            return;
        }
        // Plusieurs mariages avec le même défunt : une seule réversion, au titre du premier.
        for (const UnionId v : faits.unions_de[x]) {
            if (v < u && faits.unions.marriage[v] && h.autre(v, x) == defunt) {
                return;
            }
        }
        const Date effet = h.effet(x, defunt);
        if (effet >= fin) {
            return;
        }
        const std::optional<Date> remariage = h.remariage(x, defunt, h.dernier_mariage(x, defunt));
        if (h.ouvre(x, effet, remariage) && (effet >= debut || (remariage && *remariage >= debut))) {
            dates.push_back({x, defunt, effet, h.premiere(defunt), remariage});
        }
    };
    for (std::size_t i = 0; i < faits.unions.marriage.size(); ++i) {
        const UnionId u{static_cast<UnionId::rep>(i)};
        if (faits.unions.marriage[u]) {
            examiner(u, faits.unions.a[u], faits.unions.b[u]);
            examiner(u, faits.unions.b[u], faits.unions.a[u]);
        }
    }
    std::ranges::sort(dates, {}, [](const DatesReversionAgircArrco& d) { return std::pair{d.defunt, d.beneficiaire}; });
    return dates;
}

ResultatReversionsAgircArrco liquider_reversions_agirc_arrco(const ContexteRg& ctx, const FaitsMariages& faits,
                                                             const FaitsDroitsPropres& droits,
                                                             const PensionsPropresAgircArrco& propres,
                                                             const PointsDeCumul& nouveaux,
                                                             std::span<const DatesReversionAgircArrco> dates) {
    ResultatReversionsAgircArrco r;
    const auto noter = [&](const BatchResult& b) {
        if (!b) {
            r.echecs.insert(r.echecs.end(), b.error().begin(), b.error().end());
        }
        return b.has_value();
    };

    // 1. Droits des défunts, un par groupe de dates : leur pension, ou les points acquis au
    // décès, sans minoration. Enfants et plafond : à la date d'effet de la pension, sinon à
    // celle de la première réversion.
    std::vector<DroitsDefunt> defunts;
    std::vector<std::size_t> rang(dates.size());  // de chaque date dans `defunts`
    LotCarrieresRg carrieres{droits.familles, droits.dr};
    for (std::size_t i = 0; i < dates.size(); ++i) {
        const PersonId q = dates[i].defunt;
        if (i == 0 || dates[i - 1].defunt != q) {
            const auto* propre = propres.de(q);
            defunts.push_back(
                {propre != nullptr ? propre->pension
                                   : PensionAgircArrco{points_acquis(droits.aa, droits.points_de[q]).total(),
                                                       Taux{100'000}, CentiPoints{0}},
                 nouvelle_pension_agirc_arrco(effet_apres_deces(*faits.death[q], kPremiereNouvellePensionAgircArrco)
                                                  ? points_de_cumul(nouveaux.cumul, nouveaux.cumul_de[q])
                                                  : CentiPoints{0}),
                 Trimestres{0}});
            const Date effet = propre != nullptr ? propre->effet : dates[i].premiere;
            carrieres.ouvrir(q, effet, droits.droits_de[q]);
            droits.publics.verser(q, effet, carrieres);
        }
        rang[i] = defunts.size() - 1;
    }
    if (!noter(carrieres.executer(ctx))) {
        return r;
    }
    LotLiquidationAgircArrco sans_pension;
    std::vector<std::size_t> rang_sans_pension;
    for (std::size_t i = 0; i < dates.size(); ++i) {
        const std::size_t k = rang[i];
        if (i > 0 && rang[i - 1] == k) {
            continue;
        }
        const PersonId q = dates[i].defunt;
        defunts[k].duree = carrieres.duree_rg(k);
        if (propres.de(q) == nullptr && defunts[k].pension.points > CentiPoints{0}) {
            sans_pension.ajouter(q, faits.birth[q], dates[i].premiere,
                                 points_acquis(droits.aa, droits.points_de[q]), Trimestres{0}, carrieres.enfants(k).eus);
            rang_sans_pension.push_back(k);
        }
    }
    if (!noter(sans_pension.executer(ctx))) {
        return r;
    }
    for (std::size_t k = 0; k < rang_sans_pension.size(); ++k) {
        defunts[rang_sans_pension[k]].pension = sans_pension.pension(k);
    }

    // 2. Part de chaque bénéficiaire.
    const Histoires h{faits, Date::max()};
    Lot lot;
    std::vector<std::size_t> retenues;
    std::vector<PensionKind> natures;
    const auto repartir = [&](std::size_t i, PensionKind nature) {
        const DatesReversionAgircArrco& d = dates[i];
        const DroitsDefunt& q = defunts[rang[i]];
        const PensionAgircArrco& pension = is_nouvelle(nature) ? q.nouvelle : q.pension;
        if (pension.points <= CentiPoints{0}) {
            return;
        }
        const Date deces = *faits.death[d.defunt];
        for (const UnionId u : faits.unions_de[d.defunt]) {
            const std::optional<Date> mariage = faits.unions.marriage[u];
            const PersonId x = h.autre(u, d.defunt);
            if (!mariage || !vivant_le(faits.death[x], d.premiere)) {
                continue;
            }
            const std::optional<Date> remariage = h.remariage(x, d.defunt, *mariage);
            if (remariage && *remariage < d.premiere) {
                continue;
            }
            lot.debut.push_back(*mariage);
            lot.fin.push_back(std::min(faits.unions.end[u].value_or(deces), deces));
            lot.ayant_droit.push_back(x == d.beneficiaire ? AyantDroit::Beneficiaire : AyantDroit::Autre);
        }
        lot.offsets.push_back(static_cast<std::uint32_t>(lot.debut.size()));
        lot.person.push_back(d.beneficiaire);
        lot.naissance.push_back(faits.birth[d.beneficiaire]);
        lot.deces.push_back(deces);
        lot.effet.push_back(d.effet);
        lot.points.push_back(pension.points);
        lot.coefficient.push_back(pension.coefficient);
        lot.majoration.push_back(pension.majoration);
        lot.duree.push_back(q.duree);
        lot.remariage.push_back(d.remariage);
        retenues.push_back(i);
        natures.push_back(nature);
    };
    for (const PensionKind nature : {PensionKind::Reversion, PensionKind::ReversionNouvelle}) {
        for (std::size_t i = 0; i < dates.size(); ++i) {
            repartir(i, nature);
        }
    }
    const std::size_t n = retenues.size();
    if (n == 0) {
        return r;
    }
    std::vector<CentiPoints> points(n);
    std::vector<CentiPoints> majoration(n);
    std::vector<std::optional<Date>> extinction(n);
    if (!noter(ctx.backend.reversion_agirc_arrco(
            ReversionAgircArrcoIn{lot.person, lot.naissance, lot.deces, lot.effet, lot.points, lot.coefficient,
                                  lot.majoration, lot.duree,
                                  MariagesRg{lot.offsets, lot.debut, lot.fin, lot.ayant_droit}, lot.remariage},
            ReversionAgircArrcoOut{points, majoration, extinction}))) {
        return r;
    }

    // 3. Montants à la date d'effet.
    std::vector<ReversionAgircArrco> reversions;
    std::vector<PensionDatee> datees;
    for (std::size_t k = 0; k < n; ++k) {
        if (points[k] <= CentiPoints{0}) {
            continue;  // moins d'un demi-centième de point
        }
        const DatesReversionAgircArrco& d = dates[retenues[k]];
        ReversionAgircArrco x{.dates = d,
                              .nature = natures[k],
                              .pension = {points[k], Taux{100'000}, majoration[k]},
                              .a_l_effet = {},
                              .extinction = extinction[k]};
        if (x.extinction && !vivant_le(faits.death[d.beneficiaire], *x.extinction)) {
            x.extinction.reset();
        }
        datees.push_back({d.beneficiaire, year_of(d.effet), x.pension});
        reversions.push_back(x);
    }
    std::vector<MontantsAgircArrco> montants;
    if (!noter(montants_agirc_arrco(ctx, datees, montants))) {
        return r;
    }
    for (std::size_t k = 0; k < reversions.size(); ++k) {
        reversions[k].a_l_effet = montants[k];
    }
    r.reversions = std::move(reversions);
    return r;
}

}  // namespace microsim::legislation
