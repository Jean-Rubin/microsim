// Backend natif, ASPA : écarte les foyers sans aucun droit, et confie les autres à Catala
// (legislation/commun/aspa.catala_fr, « Allocation »).
//
// Chaque année, tous les foyers âgés sont examinés, et la plupart n'ont droit à rien. Deux
// constats suffisent à le savoir, sans calculer l'allocation :
//   - aucun membre ne demande l'allocation en ayant l'âge requis (R. 815-1 CSS : 65 ans, 62 pour une carrière longue, ou le
//     levier de la réforme) ;
//   - les pensions atteignent déjà le plafond du foyer (L. 815-9 CSS). Les autres ressources
//     ne peuvent que s'y ajouter, et l'allocation est la différence au plafond.
// Une ligne dont une entrée sort du domaine de la règle n'est jamais écartée : Catala la
// refuse, avec la même erreur que dans le backend de référence.

#include "microsim/calendar.hpp"
#include "batch_checks.hpp"

#include "microsim/legislation/native_backend.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim::legislation {

namespace {

constexpr std::chrono::months kAgeEnVigueur{65 * 12};  // R. 815-1 CSS
constexpr std::chrono::months kAgeCarriereLongue{62 * 12};
constexpr Date kCarriereLongueDepuis =
    std::chrono::sys_days{std::chrono::year{2023} / std::chrono::September / std::chrono::day{1}};
constexpr std::int64_t kUn = 100'000;                  // coefficient 1, en cent-millièmes
/// Au-delà (dix milliards d'euros), la ligne va à Catala : les produits tiennent en 64 bits.
constexpr std::int64_t kMontantMax = 1'000'000'000'000;
constexpr std::int64_t kCoefficientMax = 1'000'000;

/// Valeurs applicables à une date de calcul ; `connues` : la règle les accepte.
struct Applicables {
    Date calcul;
    bool connues = false;
    std::int64_t plafond_seul = 0;  ///< annuel, centimes × 10^5
    std::int64_t plafond_couple = 0;
    std::chrono::months age{};
    std::chrono::months age_carriere_longue{};
};

Applicables applicables(const BaremesRg& baremes, const ReformeAspa& reforme, Date calcul) {
    Applicables a{.calcul = calcul};
    const std::optional<AspaDatee> m = aspa_en_vigueur(baremes.aspa, calcul);
    const ValeursAnnuellesRg* v = baremes.valeurs(year_of(calcul));
    const bool reformee = !reforme.effet_a_partir_du || calcul >= *reforme.effet_a_partir_du;
    const std::int64_t seul = reformee ? reforme.coefficient_montant_seul.value_or(Taux{kUn}).value() : kUn;
    const std::int64_t couple = reformee ? reforme.coefficient_montant_couple.value_or(Taux{kUn}).value() : kUn;
    a.connues = std::chrono::year_month_day{calcul}.day() == std::chrono::day{1} && m && v != nullptr &&
                v->smic_horaire_1er_janvier > Cents{0} && m->seul > Cents{0} && m->couple >= m->seul &&
                m->couple.value() <= kMontantMax && seul >= 0 && seul <= kCoefficientMax && couple >= 0 &&
                couple <= kCoefficientMax;
    if (a.connues) {
        a.plafond_seul = m->seul.value() * seul;
        a.plafond_couple = m->couple.value() * couple;
        a.age = reformee ? reforme.age.value_or(kAgeEnVigueur) : kAgeEnVigueur;
        a.age_carriere_longue =
            reformee ? reforme.age_carriere_longue.value_or(kAgeCarriereLongue) : kAgeCarriereLongue;
    }
    return a;
}

/// Âge atteint à la date de calcul, un 1er du mois : seul le mois de l'anniversaire compte,
/// sauf pour une naissance un 1er.
bool a_l_age(Date naissance, std::chrono::months age, Date calcul) noexcept {
    const std::chrono::year_month_day n{naissance};
    const auto anniversaire = std::chrono::year_month{n.year(), n.month()} + age;
    const std::chrono::year_month_day c{calcul};
    const std::chrono::year_month mois{c.year(), c.month()};
    return anniversaire < mois || (anniversaire == mois && n.day() == std::chrono::day{1});
}

bool a_l_age_requis(Date naissance, const std::optional<Date>& carriere_longue, const std::optional<Date>& inaptitude,
                    const Applicables& a) noexcept {
    return a_l_age(naissance, a.age, a.calcul) || (inaptitude && *inaptitude <= a.calcul) ||
           (carriere_longue && *carriere_longue >= kCarriereLongueDepuis && *carriere_longue <= a.calcul &&
            a_l_age(naissance, a.age_carriere_longue, a.calcul));
}

}  // namespace

BatchResult NativeBackend::aspa(const AspaIn& in, const AspaOut& out) const {
    const std::size_t n = in.person.size();
    if (in.date_calcul.size() != n || in.date_naissance.size() != n || in.date_naissance_partenaire.size() != n ||
        in.effet_carriere_longue.size() != n || in.effet_carriere_longue_partenaire.size() != n ||
        in.pensions.size() != n || in.revenus_activite.size() != n || in.autres_ressources.size() != n ||
        in.demande.size() != n || in.demande_partenaire.size() != n ||
        !detail::facultative(in.effet_inaptitude, n) || !detail::facultative(in.effet_inaptitude_partenaire, n) ||
        out.allocation.size() != n || out.allocation_partenaire.size() != n) {
        return catala_.aspa(in, out);
    }
    Applicables a{};
    const auto sans_droit = [&](std::size_t i) {
        if (i == 0 || in.date_calcul[i] != a.calcul) {
            a = applicables(catala_.baremes(), catala_.reforme_aspa(), in.date_calcul[i]);
        }
        const std::int64_t pensions = in.pensions[i].value();
        if (!a.connues || pensions < 0 || pensions > kMontantMax || in.revenus_activite[i] < Cents{0} ||
            in.autres_ressources[i] < Cents{0}) {
            return false;
        }
        const std::optional<Date> partenaire = in.date_naissance_partenaire[i];
        return pensions * 12 * kUn >= (partenaire ? a.plafond_couple : a.plafond_seul) ||
               !((in.demande[i] != 0 && a_l_age_requis(in.date_naissance[i], in.effet_carriere_longue[i],
                                                       detail::valeur_facultative(in.effet_inaptitude, i), a)) ||
                 (partenaire && in.demande_partenaire[i] != 0 &&
                  a_l_age_requis(*partenaire, in.effet_carriere_longue_partenaire[i],
                                 detail::valeur_facultative(in.effet_inaptitude_partenaire, i), a)));
    };
    // Lignes confiées à Catala, dans l'ordre du lot.
    std::vector<std::size_t> rang;
    std::vector<PersonId> person;
    std::vector<Date> calcul;
    std::vector<Date> naissance;
    std::vector<std::optional<Date>> partenaire;
    std::vector<std::optional<Date>> carriere_longue;
    std::vector<std::optional<Date>> carriere_longue_partenaire;
    std::vector<Cents> pensions;
    std::vector<Cents> revenus;
    std::vector<Cents> autres;
    std::vector<std::uint8_t> demande;
    std::vector<std::uint8_t> demande_partenaire;
    std::vector<std::optional<Date>> inaptitude;
    std::vector<std::optional<Date>> inaptitude_partenaire;
    for (std::size_t i = 0; i < n; ++i) {
        out.allocation[i] = Cents{0};
        out.allocation_partenaire[i] = Cents{0};
        if (!sans_droit(i)) {
            rang.push_back(i);
            person.push_back(in.person[i]);
            calcul.push_back(in.date_calcul[i]);
            naissance.push_back(in.date_naissance[i]);
            partenaire.push_back(in.date_naissance_partenaire[i]);
            carriere_longue.push_back(in.effet_carriere_longue[i]);
            carriere_longue_partenaire.push_back(in.effet_carriere_longue_partenaire[i]);
            pensions.push_back(in.pensions[i]);
            revenus.push_back(in.revenus_activite[i]);
            autres.push_back(in.autres_ressources[i]);
            demande.push_back(in.demande[i]);
            demande_partenaire.push_back(in.demande_partenaire[i]);
            inaptitude.push_back(detail::valeur_facultative(in.effet_inaptitude, i));
            inaptitude_partenaire.push_back(detail::valeur_facultative(in.effet_inaptitude_partenaire, i));
        }
    }
    if (rang.empty()) {
        return {};
    }
    std::vector<Cents> allocation(rang.size());
    std::vector<Cents> allocation_partenaire(rang.size());
    BatchResult r = catala_.aspa(AspaIn{person, calcul, naissance, partenaire, carriere_longue,
                                        carriere_longue_partenaire, pensions, revenus, autres, demande, demande_partenaire,
                                        inaptitude, inaptitude_partenaire},
                                 AspaOut{allocation, allocation_partenaire});
    for (std::size_t k = 0; k < rang.size(); ++k) {
        out.allocation[rang[k]] = allocation[k];
        out.allocation_partenaire[rang[k]] = allocation_partenaire[k];
    }
    return r;
}

}  // namespace microsim::legislation
