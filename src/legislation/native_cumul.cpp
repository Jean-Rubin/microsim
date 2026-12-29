// Backend natif, cumul d'un emploi et d'une retraite (J4 bis, tâche 6).
//
// Réécriture, règle par règle, de legislation/commun/cumul.catala_fr, qui cite les articles.
// Mêmes sorties et mêmes échecs (tests/legislation/test_cumul.cpp). Montants entiers, en
// centimes ; les seuls quotients sont arrondis au centime comme dans la règle, au plus proche et
// égalité loin de zéro. Une ligne que la règle refuse, ou dont un montant sort de toute valeur
// plausible, est confiée à Catala.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"
#include "batch_checks.hpp"
#include "regles_generation.hpp"
#include "tranche_cumul.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

namespace microsim::legislation {

namespace {

using detail::ajoute_mois;
using detail::arrondi;
using detail::i128;

constexpr std::int64_t kUn = 100'000;
/// Au-delà (dix milliards d'euros), la ligne va à Catala : les produits tiennent en 128 bits.
constexpr std::int64_t kMontantMax = 1'000'000'000'000;
constexpr std::int64_t kHeuresMax = 1'000'000;
constexpr std::size_t kMois = 12;

constexpr std::array kPensions{PensionPropre::Publique, PensionPropre::RegimeGeneral, PensionPropre::AgircArrco,
                               PensionPropre::Rafp};

constexpr bool pension_de_base(PensionPropre p) noexcept {
    return p == PensionPropre::Publique || p == PensionPropre::RegimeGeneral;
}

using Montants = ParPension<std::int64_t>;

/// Valeurs de l'année, et leviers.
struct Annee {
    std::array<Date, kMois> mois{};
    Date nouvelles_regles;
    std::optional<std::int64_t> seuil;  ///< levier compris
    std::int64_t part_avant;
    std::int64_t part_apres;
    std::int64_t part_csg;
    i128 plafond_smic;  ///< mensuel, en centimes / kDenominateur
    std::int64_t abattement_publique;  ///< moitié du minimum garanti
    std::int64_t decalage_mois;
    std::optional<Date> decalage_nes;
    std::optional<Date> decalage_effet;
    std::optional<std::chrono::months> age_taux_plein;  ///< absent : celui de la génération
    bool plausible;
};

/// Dénominateur commun des trois termes du plafond des anciennes règles : 160 % du SMIC
/// (10^5 × 12), dernier salaire (10^3 × 10^5) et salaire de l'emploi (10^5).
constexpr std::int64_t kDenominateur = 300'000'000;

bool petit(std::int64_t v) noexcept { return v <= kMontantMax && v >= -kMontantMax; }

Date mois_suivant(Date d) noexcept {
    const std::chrono::year_month_day x{d};
    return std::chrono::sys_days{(x.year() / x.month() + std::chrono::months{1}) / std::chrono::day{1}};
}

Annee preparer(Year annee, const BaremesRg& b, const ReformeRg& r, const ReformeCumul& c, Cents smic, Cents garanti,
               std::optional<Cents> seuil) {
    const ParametresCumul& p = *b.cumul;
    const std::int64_t coefficient = c.coefficient_seuil.value_or(Taux{kUn}).value();
    Annee a{.mois = {},
            .nouvelles_regles = c.date_application.value_or(p.nouvelles_regles_debut),
            .seuil = std::nullopt,
            .part_avant = c.part_avant_age_legal.value_or(p.part_avant_age_legal).value(),
            .part_apres = c.part_apres_age_legal.value_or(p.part_apres_age_legal).value(),
            .part_csg = p.part_revenu_csg.value(),
            .plafond_smic = i128{p.plafond_smic.value()} * smic.value() * p.plafond_smic_heures.count() * 250,
            .abattement_publique = static_cast<std::int64_t>(arrondi(garanti.value(), 2)),
            .decalage_mois = r.decalage_age_ouverture_droits.value_or(std::chrono::months{0}).count(),
            .decalage_nes = r.decalage_aod_nes_a_partir_du,
            .decalage_effet = r.decalage_aod_effet_a_partir_du,
            .age_taux_plein = r.age_annulation_decote,
            .plausible = petit(smic.value()) && petit(garanti.value()) && (!seuil || petit(seuil->value())) &&
                         std::abs(p.plafond_smic_heures.count()) <= kHeuresMax};
    if (seuil && a.plausible) {
        a.seuil = static_cast<std::int64_t>(arrondi(i128{seuil->value()} * coefficient, kUn));
        a.plausible = petit(*a.seuil);
    }
    for (std::size_t m = 0; m < kMois; ++m) {
        a.mois[m] =
            std::chrono::sys_days{annee / std::chrono::month{static_cast<unsigned>(m) + 1U} / std::chrono::day{1}};
    }
    return a;
}

/// Pensions de base d'abord, la plus forte la première, puis les complémentaires.
Montants imputer(std::int64_t montant, const Montants& limites, const Montants& mensuels) {
    using enum PensionPropre;
    Montants out;
    const auto groupe = [&](std::int64_t reste, PensionPropre a, PensionPropre b) {
        // À montants égaux, `a` d'abord.
        const PensionPropre premiere = mensuels[a] >= mensuels[b] ? a : b;
        const PensionPropre seconde = premiere == a ? b : a;
        out[premiere] = std::min(limites[premiere], reste);
        out[seconde] = std::min(limites[seconde], std::max<std::int64_t>(0, reste - limites[premiere]));
    };
    groupe(montant, Publique, RegimeGeneral);
    groupe(std::max<std::int64_t>(0, montant - (limites[Publique] + limites[RegimeGeneral])), AgircArrco, Rafp);
    return out;
}

/// Calcule la ligne i, ou rend faux si elle est à confier à Catala.
bool calculer(const Annee& a, const CumulIn& in, std::size_t i, const CumulOut& out) {
    using enum PensionPropre;
    const RevenusMensuels& revenus = in.revenus[i];
    if (!a.plausible || in.trimestres_manquants[i] < Trimestres{0} || in.dernier_salaire[i] < Cents{0} ||
        !petit(in.dernier_salaire[i].value()) ||
        !std::ranges::all_of(revenus, [](Cents c) { return petit(c.value()); })) {
        return false;
    }
    Montants mensuels;
    ParPension<std::optional<Date>> effet;
    bool a_demander = false;  // la RAFP n'est jamais attendue
    std::optional<Date> premiere;
    std::optional<Date> derniere;
    for (const PensionPropre p : kPensions) {
        const PensionsCumul& x = in.pensions[p];
        mensuels[p] = x.montant[i].value();
        if (!petit(mensuels[p])) {
            return false;
        }
        if (x.etat[i] == EtatPension::Prise) {
            effet[p] = x.effet[i];
        }
        if (p == Rafp) {
            continue;
        }
        a_demander = a_demander || x.etat[i] == EtatPension::NonDemandee;
        if (effet[p]) {
            derniere = std::max(derniere.value_or(*effet[p]), *effet[p]);
            if (pension_de_base(p)) {
                premiere = std::min(premiere.value_or(*effet[p]), *effet[p]);
            }
        }
    }
    if (!premiere) {
        return false;
    }

    // Âges.
    const Date naissance = in.date_naissance[i];
    const bool decale = (!a.decalage_nes || naissance >= *a.decalage_nes) &&
                        (!a.decalage_effet || *premiere >= *a.decalage_effet);
    const std::int64_t age_taux_plein =
        a.age_taux_plein ? a.age_taux_plein->count() : detail::age_annulation_mois(naissance, a.mois.back());
    const Date debut_taux_plein = mois_suivant(ajoute_mois(naissance, age_taux_plein));
    const Date debut_age_legal =
        std::min(debut_taux_plein,
                 mois_suivant(ajoute_mois(naissance, detail::age_ouverture_mois(naissance, a.mois.back()) +
                                                         (decale ? a.decalage_mois : 0))));

    const std::optional<Date>& deces = in.date_deces[i];
    const auto due = [&](PensionPropre p, Date mois) {
        return effet[p] && *effet[p] <= mois && (!deces || mois <= *deces);
    };
    Montants reductions;
    Montants suspensions;
    MoisCivils suspendus;
    // Une retraite progressive est une entrée en jouissance.
    const Date jouissance = std::min(in.effet_retraite_progressive[i].value_or(*premiere), *premiere);
    const bool nouvelles = jouissance >= a.nouvelles_regles;
    std::optional<Date> integral;

    if (nouvelles) {
        integral = debut_taux_plein;
        const std::size_t debut = in.emplois.offsets[i];
        const std::size_t fin = in.emplois.offsets[i + 1];
        const auto service_suspendu = [&](Date mois) {
            for (std::size_t e = debut; e < fin; ++e) {
                const Date depuis = std::max(mois_suivant(in.emplois.debut[e]), debut_age_legal);
                const std::optional<Date>& terme = in.emplois.fin[e];
                if (depuis <= mois && (!terme || mois < *terme) &&
                    (a_demander || (depuis < *derniere && mois <= *derniere))) {
                    return true;
                }
            }
            return false;
        };
        std::array<Montants, 2> pensions;  // avant, puis après l'âge légal
        std::array<std::int64_t, 2> revenu{};
        for (std::size_t m = 0; m < kMois; ++m) {
            const Date mois = a.mois[m];
            const bool suspendu = service_suspendu(mois);
            ParPension<bool> servie;
            bool une_pension = false;
            for (const PensionPropre p : kPensions) {
                const bool d = due(p, mois);
                const bool s = d && pension_de_base(p) && suspendu && (a_demander || *effet[p] < *derniere);
                if (s) {
                    suspensions[p] += mensuels[p];
                    suspendus.ajouter(std::chrono::month{static_cast<unsigned>(m) + 1U});
                }
                servie[p] = d && !s;
                une_pension = une_pension || servie[p];
            }
            if (revenus[m] <= Cents{0} || !une_pension || mois >= debut_taux_plein) {
                continue;
            }
            const std::size_t tranche = mois < debut_age_legal ? 0 : 1;
            revenu[tranche] += revenus[m].value();
            for (const PensionPropre p : kPensions) {
                pensions[tranche][p] += servie[p] ? mensuels[p] : 0;
            }
        }
        if (!a.seuil) {
            return false;  // aucun seuil avant 2027 : la règle échoue
        }
        const std::array montants{
            static_cast<std::int64_t>(arrondi(i128{revenu[0]} * a.part_avant, kUn)),
            static_cast<std::int64_t>(
                arrondi(i128{std::max<std::int64_t>(0, revenu[1] - *a.seuil)} * a.part_apres, kUn))};
        for (std::size_t t = 0; t < 2; ++t) {
            const Montants r = imputer(montants[t], pensions[t], mensuels);
            for (const PensionPropre p : kPensions) {
                reductions[p] += r[p];
            }
        }
    } else {
        if (!a_demander) {
            integral = std::max(*derniere, in.trimestres_manquants[i] == Trimestres{0} ? debut_age_legal
                                                                                       : debut_taux_plein);
        }
        const i128 plafond =
            std::max(a.plafond_smic, i128{in.dernier_salaire[i].value()} * in.coefficient_dernier_salaire[i].value() *
                                         a.part_csg * 3);
        std::int64_t mois_publique = 0;
        std::int64_t revenu_publique = 0;
        for (std::size_t m = 0; m < kMois; ++m) {
            const Date mois = a.mois[m];
            if (integral && mois >= *integral) {
                break;
            }
            const bool publique = due(Publique, mois);
            if (publique) {
                ++mois_publique;
                revenu_publique += revenus[m].value();
            }
            if (revenus[m] <= Cents{0}) {
                continue;
            }
            const bool rg = due(RegimeGeneral, mois);
            const bool aa = due(AgircArrco, mois);
            const i128 pensions = (publique ? mensuels[Publique] : 0) + (rg ? mensuels[RegimeGeneral] : 0) +
                                  (aa ? mensuels[AgircArrco] : 0);
            const i128 exces = pensions * kDenominateur + i128{revenus[m].value()} * a.part_csg * 3'000 - plafond;
            const auto depassement = static_cast<std::int64_t>(arrondi(std::max<i128>(0, exces), kDenominateur));
            if (rg) {
                reductions[RegimeGeneral] += std::min(mensuels[RegimeGeneral], depassement);
            }
            if (aa && depassement > 0) {
                reductions[AgircArrco] += mensuels[AgircArrco];
            }
        }
        const std::int64_t pension = mensuels[Publique] * mois_publique;
        const i128 exces = 3 * (i128{revenu_publique} - a.abattement_publique) - pension;
        reductions[Publique] =
            std::min(pension, static_cast<std::int64_t>(arrondi(std::max<i128>(0, exces), 3)));
    }

    out.regle[i] = nouvelles ? RegleCumul::Nouvelles : RegleCumul::Anciennes;
    out.date_cumul_integral[i] = integral;
    out.mois_suspendus[i] = suspendus;
    for (const PensionPropre p : kPensions) {
        out.reductions[p][i] = Cents{reductions[p]};
        out.suspensions[p][i] = Cents{suspensions[p]};
    }
    return true;
}

}  // namespace

BatchResult NativeBackend::cumul(Year annee, const CumulIn& in, const CumulOut& out) const {
    const BaremesRg& b = catala_.baremes();
    const Date jan1 = std::chrono::sys_days{annee / std::chrono::January / std::chrono::day{1}};
    const ValeursAnnuellesRg* valeurs = b.valeurs(annee);
    const std::optional<Cents> garanti = montant_en_vigueur(b.minimum_garanti, jan1);
    if (!detail::cumul_valide(in, out) || !b.cumul || valeurs == nullptr || !garanti) {
        return catala_.cumul(annee, in, out);
    }
    const Annee a = preparer(annee, b, catala_.reforme(), catala_.reforme_cumul(), valeurs->smic_horaire_1er_janvier,
                             *garanti, montant_en_vigueur(b.cumul_seuil, jan1));
    std::vector<LegislationFailure> echecs;
    for (std::size_t i = 0; i < in.person.size(); ++i) {
        if (calculer(a, in, i, out)) {
            continue;
        }
        const std::array<std::uint32_t, 2> offsets{0, in.emplois.offsets[i + 1] - in.emplois.offsets[i]};
        if (const BatchResult r = catala_.cumul(annee, detail::tranche(in, i, i + 1, offsets),
                                                detail::tranche(out, i, i + 1));
            !r) {
            echecs.push_back(r.error().front());
        }
    }
    if (echecs.empty()) {
        return {};
    }
    return std::unexpected(std::move(echecs));
}

}  // namespace microsim::legislation
