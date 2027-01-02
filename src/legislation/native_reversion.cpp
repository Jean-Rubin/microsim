// Réversion native du régime général (J5, tâche 8 bis ; SPEC.md § 7.3).
//
// Réécriture, règle par règle, de legislation/regime_general/rg_reversion.catala_fr. Les articles
// cités, les écarts au droit et les cas types sont dans ce fichier : c'est la source du droit. Ce
// code doit en donner exactement les sorties et les échecs
// (tests/legislation/test_native_reversion.cpp).
//
// Arithmétique : Catala calcule en rationnels, et arrondit au centime chaque montant rendu, plus
// quelques produits « argent × décimal ». Ici, chaque montant est un quotient de deux entiers de
// 128 bits, arrondi aux mêmes endroits. Montants en centimes, taux en cent-millièmes :
//   part                 = p / q, mois du bénéficiaire sur mois de tous les mariages
//   montant calculé      m = X / e × p / q, le plus grand de deux termes :
//     pension du défunt    X = (base + surcote) × taux,              e = 100 000
//     minimum              X = minimum annuel × min(trimestres, 60), e = 720
//   Un montant réduit définitif M le remplace : X = M, e = 1, sans partage.
//   plafond annuel       P = arrondi(SMIC × heures × coefficient / 100 000)
//   marge mensuelle      g = P / 12 − ressources mensuelles = G / 1 200 000, G entier
// Avec a les autres réversions, le dépassement est d = m + a − g. S'il est positif :
//   montant réduit       m − d × m / (m + a) = m × g / (m + a) = N × G / (1 200 000 × (N + a × D))
// où N = X × p et D = e × q : le dénominateur de m s'est simplifié, ce qui garde les produits sous
// 128 bits. Le montant réduit n'est jamais négatif : g ≥ 0 quand les ressources sont admises.
//
// L'arrondi est croissant : arrondi(min(x, y)) = min(arrondi(x), arrondi(y)). Le maximum mensuel se
// compare donc au montant après arrondi, sans produit croisé ; de même pour les deux termes de la
// majoration pour enfants.
//
// Domaine traité : montants, taux et durées positifs ou nuls et sous les bornes ci-dessous, dates
// de 1800 à 2399. Une ligne qui en sort, ou que Catala refuse (nature, barème manquant, date hors
// du 1er du mois, calcul avant l'effet, aucun mariage du bénéficiaire), lui est confiée : il la
// calcule en précision arbitraire ou en rend l'échec. Des leviers hors de ces bornes lui confient
// tout le lot.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"
#include "batch_checks.hpp"
#include "regles_generation.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim::legislation {
namespace {

using detail::ajoute_mois;
using detail::arrondi;
using detail::i128;
using detail::jour;

constexpr std::int64_t k1e5 = 100'000;

// Bornes du domaine. Les plus grands produits :
//   N = X × p             ≤ 2e9 × 1e6 × 1e4 = 2e19
//   N × G                 ≤ 2e19 × 1e15 = 2e34
//   maximum mensuel       ≤ (1e10 × 1e6 + 1,2e6 × 1e9) × 1e6 × 1e4 = 1,1e26
// loin de 1,7e38, même doublés par l'arrondi.
constexpr std::int64_t kMontantMensuelMax = 1'000'000'000;  // 10 millions d'euros
constexpr std::int64_t kMontantMax = 10'000'000'000;        // annuel ou trimestriel : 100 millions
constexpr std::int64_t kTauxMax = 1'000'000;                // 1 000 %
constexpr std::int64_t kHeuresMax = 1'000'000;
constexpr std::int64_t kAgeMoisMax = 2'400;
constexpr std::int64_t kMoisDeMariageMax = 10'000;

constexpr bool dans(std::int64_t v, std::int64_t max) { return v >= 0 && v <= max; }
constexpr bool age_dans(std::int64_t mois) { return mois >= -kAgeMoisMax && mois <= kAgeMoisMax; }
constexpr bool date_dans(Date d) { return d >= jour(1800, 1, 1) && d < jour(2400, 1, 1); }

/// Leviers propres à la réversion. Par défaut, le droit en vigueur.
struct Regles {
    std::int64_t taux = 54'000;
    std::int64_t age_mois = 55 * 12;
    std::int64_t heures_smic = 2'080;
    std::int64_t coefficient_menage = 160'000;
    std::int64_t abattement = 30'000;
    std::int64_t taux_majoration = 11'100;
    bool plafond_oppose = true;
};
constexpr Regles kEnVigueur{};

struct Leviers {
    Regles reforme;  ///< pour un effet à compter de `reforme_des`
    Date reforme_des;
    // Partagés avec la liquidation.
    std::optional<std::int64_t> age_annulation_mois;
    std::int64_t decalage_aod_mois;
    Date decalage_aod_nes_a_partir_du;
    Date decalage_aod_effet_a_partir_du;
    std::int64_t taux_maximum;
    std::int64_t enfants_majoration;
    std::int64_t taux_enfants;
};

/// Absents si un levier sort du domaine.
std::optional<Leviers> leviers(const ReformeRg& r) {
    Leviers l{};
    const auto taux = [](const std::optional<Taux>& t, std::int64_t defaut) { return t ? t->value() : defaut; };
    l.reforme.taux = taux(r.taux_reversion, kEnVigueur.taux);
    l.reforme.age_mois = r.age_reversion ? r.age_reversion->count() : kEnVigueur.age_mois;
    l.reforme.heures_smic =
        r.heures_smic_plafond_reversion ? r.heures_smic_plafond_reversion->count() : kEnVigueur.heures_smic;
    l.reforme.coefficient_menage = taux(r.coefficient_menage_reversion, kEnVigueur.coefficient_menage);
    l.reforme.abattement = taux(r.abattement_activite_reversion, kEnVigueur.abattement);
    l.reforme.taux_majoration = taux(r.taux_majoration_reversion, kEnVigueur.taux_majoration);
    l.reforme.plafond_oppose = r.plafond_ressources_reversion != PlafondRessources::Supprime;
    l.reforme_des = r.reversion_effet_a_partir_du.value_or(jour(1800, 1, 1));
    if (r.age_annulation_decote) {
        l.age_annulation_mois = r.age_annulation_decote->count();
    }
    l.decalage_aod_mois = r.decalage_age_ouverture_droits.value_or(std::chrono::months{0}).count();
    l.decalage_aod_nes_a_partir_du = r.decalage_aod_nes_a_partir_du.value_or(jour(1800, 1, 1));
    l.decalage_aod_effet_a_partir_du = r.decalage_aod_effet_a_partir_du.value_or(jour(1800, 1, 1));
    l.taux_maximum = taux(r.taux_maximum_pension, 50'000);
    l.enfants_majoration = r.nombre_enfants_majoration_pension.value_or(NombreEnfants{3}).value();
    l.taux_enfants = taux(r.taux_majoration_enfants, 10'000);

    const Regles& x = l.reforme;
    if (!dans(x.taux, kTauxMax) || !age_dans(x.age_mois) || !dans(x.heures_smic, kHeuresMax) ||
        !dans(x.coefficient_menage, kTauxMax) || !dans(x.abattement, k1e5) || !dans(x.taux_majoration, kTauxMax) ||
        !date_dans(l.reforme_des) || !age_dans(l.age_annulation_mois.value_or(0)) || !age_dans(l.decalage_aod_mois) ||
        !date_dans(l.decalage_aod_nes_a_partir_du) || !date_dans(l.decalage_aod_effet_a_partir_du) ||
        !dans(l.taux_maximum, kTauxMax) || !dans(l.taux_enfants, kTauxMax)) {
        return std::nullopt;
    }
    return l;
}

/// premier_du_mois_suivant : premier jour du mois qui suit celui de d.
Date premier_du_mois_suivant(Date d) {
    const std::chrono::year_month_day ymd{d};
    return std::chrono::sys_days{(ymd.year() / ymd.month() + std::chrono::months{1}) / std::chrono::day{1}};
}

bool premier_du_mois(Date d) { return std::chrono::year_month_day{d}.day() == std::chrono::day{1}; }

/// premier_du_mois_a_partir_de : premier jour d'un mois postérieur ou égal à d.
Date premier_du_mois_a_partir_de(Date d) { return premier_du_mois(d) ? d : premier_du_mois_suivant(d); }

/// mois_entiers : durée d'un mariage de date à date, arrondie au nombre inférieur de mois.
std::int64_t mois_entiers(Date debut, Date fin) {
    const std::chrono::year_month_day d{debut};
    const std::chrono::year_month_day f{fin};
    return (std::int64_t{static_cast<int>(f.year())} - static_cast<int>(d.year())) * 12 +
           std::int64_t{static_cast<unsigned>(f.month())} - static_cast<unsigned>(d.month()) -
           (f.day() < d.day() ? 1 : 0);
}

/// Part du bénéficiaire : p / q, q > 0.
struct Part {
    std::int64_t p;
    std::int64_t q;
};

/// Absente si la ligne revient à Catala : aucun mariage du bénéficiaire, ou durées hors du domaine.
std::optional<Part> partage(const MariagesRg& m, std::size_t i) {
    Part mois{0, 0};
    Part nombre{0, 0};
    for (std::size_t k = m.offsets[i]; k < m.offsets[i + 1]; ++k) {
        const std::int64_t n = mois_entiers(m.debut[k], m.fin[k]);
        if (!dans(n, kMoisDeMariageMax)) {
            return std::nullopt;
        }
        const std::int64_t du_beneficiaire = m.ayant_droit[k] == AyantDroit::Beneficiaire ? 1 : 0;
        mois.p += du_beneficiaire * n;
        mois.q += n;
        nombre.p += du_beneficiaire;
        ++nombre.q;
    }
    if (nombre.p == 0 || nombre.q > kMoisDeMariageMax || mois.q > kMoisDeMariageMax) {
        return std::nullopt;
    }
    return mois.q == 0 ? nombre : mois;
}

/// ressources_retenues, en 1e-5 centime ; absentes hors du domaine.
std::optional<std::int64_t> ressources_retenues(const RessourcesRg& r, std::size_t i, std::int64_t abattement) {
    const std::int64_t activite = r.activite_abattable[i].value();
    const std::int64_t autres = r.autres[i].value();
    if (!dans(activite, kMontantMax) || !dans(autres, kMontantMax)) {
        return std::nullopt;
    }
    return activite * (k1e5 - abattement) + autres * k1e5;
}

/// Produit « argent × taux », arrondi comme dans Catala.
std::int64_t au_taux(std::int64_t montant, std::int64_t taux) {
    return static_cast<std::int64_t>(arrondi(i128{montant} * taux, k1e5));
}

/// ReversionRg sur la ligne i ; faux, sans rien écrire, si la ligne revient à Catala.
bool reverser(const ReversionRgIn& in, std::size_t i, const BaremesRg& baremes, const Leviers& lv,
              const ReversionRgOut& out) {
    const bool nouvelle = in.nature[i] == PensionKind::ReversionNouvelle;
    const Date naissance_defunt = in.naissance_defunt[i];
    const Date deces = in.deces[i];
    const Date naissance = in.naissance[i];
    const Date effet = in.date_effet[i];
    const Date calcul = in.date_calcul[i];
    const std::optional<Date> derniere = in.derniere_pension_personnelle[i];
    if ((!nouvelle && in.nature[i] != PensionKind::Reversion) || !date_dans(naissance_defunt) || !date_dans(deces) ||
        !date_dans(naissance) || !date_dans(effet) || !date_dans(calcul) || !date_dans(derniere.value_or(effet)) ||
        !premier_du_mois(effet) || !premier_du_mois(calcul) || calcul < effet) {
        return false;
    }
    const ValeursAnnuellesRg* valeurs = baremes.valeurs(std::chrono::year_month_day{calcul}.year());
    const std::optional<Cents> bareme_minimum = montant_en_vigueur(baremes.reversion_minimum, calcul);
    const std::optional<Cents> bareme_plafond = montant_en_vigueur(baremes.reversion_plafond_majoration, calcul);
    if (valeurs == nullptr || !bareme_minimum || !bareme_plafond) {
        return false;
    }
    const std::int64_t pass = valeurs->plafond_annuel.value();
    const std::int64_t smic = valeurs->smic_horaire_1er_janvier.value();
    const std::int64_t minimum_annuel = bareme_minimum->value();
    const std::int64_t plafond_majoration = bareme_plafond->value();

    const Regles& regles = effet >= lv.reforme_des ? lv.reforme : kEnVigueur;
    const std::optional<Part> part = partage(in.mariages, i);
    const std::optional<std::int64_t> trimestre =
        ressources_retenues(in.ressources_trimestre, i, regles.abattement);
    const std::optional<std::int64_t> annee = ressources_retenues(in.ressources_annee, i, regles.abattement);

    // Étape 1. Pension du défunt : à 50 % s'il est mort avant l'âge du taux plein automatique.
    const std::int64_t annulation_defunt =
        lv.age_annulation_mois.value_or(detail::age_annulation_mois(naissance_defunt, effet));
    const std::int64_t pension = (deces < ajoute_mois(naissance_defunt, annulation_defunt)
                                      ? in.pension_base_taux_plein[i]
                                      : in.pension_base[i])
                                     .value();
    const std::int64_t surcote = in.montant_surcote[i].value();
    const std::int64_t duree = in.duree_assurance_defunt[i].value();
    const std::int64_t autres = in.autres_reversions[i].value();
    const std::int64_t pensions_trimestre = in.pensions_trimestre[i].value();
    const std::int64_t majorables = in.reversions_majorables_trimestre[i].value();
    const bool definitive = in.etat[i] != EtatReversion::Revisable;
    const bool deja_reduite = in.etat[i] == EtatReversion::DefinitiveReduite;
    const std::int64_t reduit = deja_reduite ? in.montant_reduit[i].value() : 0;
    if (!part || !trimestre || !annee || !dans(pass, kMontantMax) || !dans(smic, kMontantMax) ||
        !dans(minimum_annuel, kMontantMax) || !dans(plafond_majoration, kMontantMax) ||
        !dans(pension, kMontantMensuelMax) || !dans(surcote, kMontantMensuelMax) || duree < 0 ||
        !dans(autres, kMontantMensuelMax) || !dans(pensions_trimestre, kMontantMax) ||
        !dans(majorables, kMontantMax) || !dans(reduit, kMontantMensuelMax)) {
        return false;
    }
    const auto [p, q] = *part;

    // Plafond de ressources, puis étape 2 : ouverture du droit.
    const std::int64_t coefficient = in.situation[i] == SituationFamiliale::EnMenage ? regles.coefficient_menage : k1e5;
    const i128 plafond = arrondi(i128{smic} * regles.heures_smic * coefficient, k1e5);
    if (plafond > kMontantMax) {
        return false;
    }
    const Date suivant_le_deces = premier_du_mois_suivant(deces);
    const bool recevable = effet >= suivant_le_deces && effet >= ajoute_mois(naissance, regles.age_mois);
    // Marge G = 1 200 000 × (P / 12 − ressources mensuelles), nulle ou positive quand elles sont admises :
    // celles du trimestre, ou de l'année si elle seule, à l'effet, respecte le plafond.
    const std::int64_t plafond_1e5 = static_cast<std::int64_t>(plafond) * k1e5;
    const bool sur_l_annee = calcul == effet && 4 * *trimestre > plafond_1e5 && *annee <= plafond_1e5;
    const std::int64_t marge = plafond_1e5 - (sur_l_annee ? *annee : 4 * *trimestre);
    const bool sans_plafond = !regles.plafond_oppose || definitive;
    const bool admises = sans_plafond || marge >= 0;

    // Étapes 3 et 4. Montant calculé, X / e × p / q = n / d : part de la pension, ou minimum.
    const i128 minimum_x = nouvelle ? i128{0} : i128{minimum_annuel} * std::min<std::int64_t>(duree, 60);
    const i128 pension_x = i128{pension + surcote} * regles.taux;
    i128 n = reduit;
    i128 d = 1;
    if (!deja_reduite) {
        const bool au_minimum = minimum_x * k1e5 > pension_x * 720;
        n = (au_minimum ? minimum_x : pension_x) * p;
        d = i128{au_minimum ? 720 : k1e5} * q;
    }

    // Étape 5. Réduction du dépassement ; étape 6 : maximum mensuel.
    i128 avant = 0;
    i128 apres = 0;
    i128 montant = 0;
    bool reduite = false;
    if (recevable) {
        avant = arrondi(n, d);
    }
    if (recevable && admises) {
        const i128 total = n + autres * d;  // (m + a) × d
        const bool depasse = !sans_plafond && 12 * k1e5 * total > marge * d;
        reduite = depasse || deja_reduite;
        apres = depasse ? arrondi(n * marge, 12 * k1e5 * total) : avant;
        const i128 maximum = arrondi((i128{pass} * lv.taux_maximum + 12 * k1e5 * i128{surcote}) * regles.taux * p,
                                     12 * k1e5 * i128{k1e5} * q);
        montant = std::min(apres, maximum);
    }

    // Étape 7. Majoration pour enfants, au moins un dixième du minimum.
    i128 enfants = 0;
    if (montant > 0 && !nouvelle && in.nombre_enfants_eus[i].value() >= lv.enfants_majoration) {
        enfants = std::max(arrondi(montant * lv.taux_enfants, k1e5), arrondi(minimum_x * p, i128{7'200} * q));
    }

    // Étape 8. Majoration de 11,1 %, réduite du dépassement du plafond trimestriel.
    const std::int64_t annulation = lv.age_annulation_mois.value_or(detail::age_annulation_mois(naissance, calcul));
    const bool en_attente = in.droits_personnels[i] == DroitsPersonnels::EnAttente;
    i128 majoration = 0;
    if (montant > 0 && !en_attente && !nouvelle && calcul >= ajoute_mois(naissance, annulation)) {
        const i128 theorique = arrondi(montant * regles.taux_majoration, k1e5);
        const i128 total = pensions_trimestre + au_taux(majorables, regles.taux_majoration) +
                           3 * (montant + enfants + theorique);
        const i128 depassement = std::max<i128>(0, total - plafond_majoration);
        const i128 base = 3 * montant + majorables;
        majoration = arrondi(std::max<i128>(0, theorique * base - depassement * montant), base);
    }

    // Première date d'effet possible : droit en vigueur, tant que l'effet précède la réforme.
    const auto au_plus_tot = [&](std::int64_t age_mois) {
        return std::max(premier_du_mois_a_partir_de(ajoute_mois(naissance, age_mois)), suivant_le_deces);
    };
    Date premiere = au_plus_tot(kEnVigueur.age_mois);
    if (premiere >= lv.reforme_des) {
        premiere = std::max(au_plus_tot(lv.reforme.age_mois), premier_du_mois_a_partir_de(lv.reforme_des));
    }

    // Dernière révision.
    std::optional<Date> definitive_des;
    if (!en_attente) {
        const bool decale =
            naissance >= lv.decalage_aod_nes_a_partir_du && calcul >= lv.decalage_aod_effet_a_partir_du;
        const Date revision =
            derniere ? ajoute_mois(*derniere, 3)
                     : premier_du_mois_a_partir_de(ajoute_mois(
                           naissance, detail::age_ouverture_mois(naissance, calcul) + (decale ? lv.decalage_aod_mois : 0)));
        definitive_des = std::max(revision, effet);
    }

    const auto cents = [](i128 v) { return Cents{static_cast<Cents::rep>(v)}; };
    out.statut[i] = !recevable ? StatutReversion::EffetTropTot
                    : !admises ? StatutReversion::RessourcesTropElevees
                    : reduite  ? StatutReversion::Reduite
                               : StatutReversion::Entiere;
    out.date_effet_au_plus_tot[i] = premiere;
    out.plafond_ressources[i] = cents(plafond);
    out.maximum_annuel[i] = cents(arrondi(i128{pass} * lv.taux_maximum * regles.taux, i128{k1e5} * k1e5));
    out.montant_avant_ressources[i] = cents(avant);
    out.montant_apres_ressources[i] = cents(apres);
    out.montant[i] = cents(montant);
    out.majoration_enfants[i] = cents(enfants);
    out.majoration_reversion[i] = cents(majoration);
    out.pension_mensuelle[i] = cents(montant + enfants + majoration);
    out.date_definitive[i] = definitive_des;
    return true;
}

/// Lot de la seule ligne i ; `offsets`, ceux de ses mariages, ramenés à 0.
ReversionRgIn ligne(const ReversionRgIn& in, std::size_t i, const std::array<std::uint32_t, 2>& offsets) {
    const auto une = [i](const auto& colonne) { return colonne.subspan(i, 1); };
    const MariagesRg& m = in.mariages;
    const std::size_t premier = m.offsets[i];
    const std::size_t nombre = offsets[1];
    return {une(in.person),
            une(in.naissance_defunt),
            une(in.deces),
            une(in.duree_assurance_defunt),
            une(in.pension_base),
            une(in.pension_base_taux_plein),
            une(in.montant_surcote),
            une(in.nature),
            MariagesRg{offsets, m.debut.subspan(premier, nombre), m.fin.subspan(premier, nombre),
                       m.ayant_droit.subspan(premier, nombre)},
            une(in.naissance),
            une(in.date_effet),
            une(in.date_calcul),
            une(in.situation),
            RessourcesRg{une(in.ressources_trimestre.activite_abattable), une(in.ressources_trimestre.autres)},
            RessourcesRg{une(in.ressources_annee.activite_abattable), une(in.ressources_annee.autres)},
            une(in.autres_reversions),
            une(in.droits_personnels),
            une(in.derniere_pension_personnelle),
            une(in.nombre_enfants_eus),
            une(in.etat),
            une(in.montant_reduit),
            une(in.pensions_trimestre),
            une(in.reversions_majorables_trimestre)};
}

ReversionRgOut ligne(const ReversionRgOut& out, std::size_t i) {
    const auto une = [i](const auto& colonne) { return colonne.subspan(i, 1); };
    return {une(out.statut),
            une(out.date_effet_au_plus_tot),
            une(out.plafond_ressources),
            une(out.maximum_annuel),
            une(out.montant_avant_ressources),
            une(out.montant_apres_ressources),
            une(out.montant),
            une(out.majoration_enfants),
            une(out.majoration_reversion),
            une(out.pension_mensuelle),
            une(out.date_definitive)};
}

}  // namespace

BatchResult NativeBackend::reversion_rg(const ReversionRgIn& in, const ReversionRgOut& out) const {
    if (!detail::reversion_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const std::optional<Leviers> lv = leviers(reforme());
    if (!lv) {
        return catala_.reversion_rg(in, out);
    }
    std::vector<LegislationFailure> failures;
    for (std::size_t i = 0; i < in.person.size(); ++i) {
        if (reverser(in, i, baremes(), *lv, out)) {
            continue;
        }
        const std::array<std::uint32_t, 2> offsets{0, in.mariages.offsets[i + 1] - in.mariages.offsets[i]};
        if (const BatchResult r = catala_.reversion_rg(ligne(in, i, offsets), ligne(out, i)); !r) {
            failures.insert(failures.end(), r.error().begin(), r.error().end());
        }
    }
    if (!failures.empty()) {
        return std::unexpected(std::move(failures));
    }
    return {};
}

}  // namespace microsim::legislation
