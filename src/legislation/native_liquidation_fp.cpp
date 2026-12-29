// Liquidation native de la pension publique (J4, tâche 6 ; SPEC.md § 7.3).
//
// Réécriture, règle par règle, de legislation/fonction_publique/fp_liquidation.catala_fr. Les
// articles cités, les écarts au droit et les cas types sont dans ce fichier : c'est la source
// du droit. Ce code doit en donner exactement les sorties et les échecs
// (tests/legislation/test_native_liquidation_fp.cpp).
//
// Arithmétique : Catala calcule en rationnels. Ici, chaque montant mensuel est un seul quotient
// de deux entiers de 128 bits, arrondi une fois au centime. Avec T le traitement de la dernière
// année en centimes, J ses jours, j ceux de services, c le coefficient de revalorisation en
// millièmes, d la durée requise et b le pourcentage de liquidation × 100 × d :
//   traitement annuel         = T × J × c / (1 000 × j)
//   pension sans décote       = traitement annuel × b / (100 × d)
// Réforme du traitement de référence : chaque année de services donne un montant T × J × c /
// (1 000 × j) arrondi au centime ; le traitement annuel est la somme des n plus élevés, sur n.
// Le minimum garanti annuel est M × i / 227 × r : i est l'indice majoré de l'année, et r une fraction de
// dénominateur 4e5, 6e4 ou d.
//
// Une ligne hors du domaine ordinaire (entrées négatives ou démesurées, durée requise nulle,
// effet hors du 1er du mois, barème manquant) est confiée à Catala, qui la calcule en
// précision arbitraire ou en rend l'échec. De même une pension que le minimum garanti et la
// limite au traitement concernent tous deux, quand le minimum est inférieur au traitement.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"
#include "baremes_liquidation_fp.hpp"
#include "batch_checks.hpp"
#include "regles_carriere_longue.hpp"
#include "regles_retraite_progressive.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <vector>

namespace microsim::legislation {
namespace {

using detail::i128;

// Variables `contexte` de LiquidationFp qu'aucun levier ne vise : valeurs par défaut du code
// Catala. Taux en 1e-5.
/// Services actifs exigés, selon la date d'effet et le jour où ils ont atteint quinze ans (décret
/// n° 2011-2103, art. 6).
constexpr Jours jours_actifs_minimum(Date effet, std::optional<Date> quinze_ans) {
    constexpr Date releve = detail::jour(2011, 7, 1);
    if (effet < releve) {
        return Jours{5'478};
    }
    if (!quinze_ans || *quinze_ans >= detail::jour(2015, 1, 1)) {
        return Jours{6'209};
    }
    return *quinze_ans < releve                      ? Jours{5'478}
           : *quinze_ans < detail::jour(2012, 1, 1) ? Jours{5'598}
           : *quinze_ans < detail::jour(2013, 1, 1) ? Jours{5'751}
           : *quinze_ans < detail::jour(2014, 1, 1) ? Jours{5'903}
                                                    : Jours{6'056};
}
constexpr Date kReforme2004 = detail::jour(2004, 1, 1);  // loi n° 2003-775, décret n° 2003-1305
constexpr std::int64_t kPourcentageMaximum = 75;
constexpr std::int64_t kPourcentageMaximumAvecBonifications = 80;
constexpr std::int64_t kDecoteMaximum = 20;
constexpr std::int64_t kMajoration = 1'250;
constexpr std::int64_t kMajorationAvant2009 = 750;
constexpr std::int64_t kSurcoteMaximumAvant2010 = 20;
constexpr Date kSurcoteDe2009 = detail::jour(2009, 4, 1);         // loi n° 2008-1330, art. 89
constexpr Date kSurcoteSansLimite = detail::jour(2010, 11, 11);  // loi n° 2010-1330, art. 50
constexpr std::int64_t kAgeSurcoteParentaleMois = 63 * 12;
constexpr std::int64_t kAnticipationSurcoteParentaleMois = 12;
constexpr std::int64_t kTrimestresParAnnee = 4;
constexpr std::int64_t kEnfantsMajoration = 3;
constexpr std::int64_t kMajorationEnfants = 10'000;
constexpr std::int64_t kMajorationEnfantSuivant = 5'000;
// Minimum garanti : seuils de 15 et 40 ans, en trimestres ; indice majoré du montant du barème.
constexpr std::int64_t kMinimumQuinzeAns = 15 * 4;
constexpr std::int64_t kMinimumEntier = 40 * 4;
constexpr std::int64_t kMinimumIndice = 227;
constexpr Date kMinimumSousCondition = detail::jour(2011, 1, 1);  // loi n° 2010-1330, art. 45, V

/// Tableau de la loi n° 2003-775, art. 66, V, par année de liquidation, de 2003 à 2013. Taux en 1e-5,
/// par année de services ; durées en trimestres.
struct PalierMinimum {
    std::int64_t taux_a_quinze_ans;
    std::int64_t indice;
    std::int64_t points;
    std::int64_t premier;
    std::int64_t points_ensuite;
    std::int64_t bonifications;
};
constexpr std::array<PalierMinimum, 11> kPaliersMinimum{{{60'000, 216, 4'000, 100, 0, 100},
                                                         {59'700, 217, 3'800, 102, 40, 20},
                                                         {59'400, 218, 3'600, 104, 80, 16},
                                                         {59'100, 219, 3'400, 106, 130, 12},
                                                         {58'800, 220, 3'200, 108, 210, 8},
                                                         {58'500, 221, 3'100, 110, 220, 4},
                                                         {58'200, 222, 3'000, 112, 230, 0},
                                                         {57'900, 223, 2'850, 114, 310, 0},
                                                         {57'600, 224, 2'750, 116, 350, 0},
                                                         {57'500, 225, 2'650, 118, 380, 0},
                                                         {57'500, 227, 2'500, 120, 500, 0}}};
constexpr const PalierMinimum& palier_minimum(Date effet) {
    const int annee = static_cast<int>(std::chrono::year_month_day{effet}.year());
    return kPaliersMinimum[static_cast<std::size_t>(std::clamp(annee, 2003, 2013) - 2003)];
}

/// Trimestres dont l'âge d'annulation est minoré pour le minimum garanti, par année d'ouverture.
constexpr std::int64_t minoration_minimum(int annee_ouverture) {
    return annee_ouverture >= 2011 && annee_ouverture <= 2015 ? 9 - 2 * (annee_ouverture - 2011) : 0;
}

constexpr i128 k1e5 = 100'000;

struct Leviers {
    std::int64_t decalage_aod_mois;
    Date decalage_aod_nes_a_partir_du;
    Date decalage_aod_effet_a_partir_du;
    std::int64_t decalage_duree_requise;
    Date decalage_duree_effet_a_partir_du;
};

Leviers leviers(const ReformeRg& r) {
    return {r.decalage_age_ouverture_droits.value_or(std::chrono::months{0}).count(),
            r.decalage_aod_nes_a_partir_du.value_or(detail::jour(1800, 1, 1)),
            r.decalage_aod_effet_a_partir_du.value_or(detail::jour(1800, 1, 1)),
            r.decalage_duree_requise.value_or(Trimestres{0}).value(),
            r.decalage_duree_effet_a_partir_du.value_or(detail::jour(1800, 1, 1))};
}

/// Traitement de référence annuel, en centimes : num / den.
struct Traitement {
    i128 num;
    i128 den;
};

/// Domaine où aucun calcul de cette unité ne dépasse 128 bits. Le plus grand produit est la
/// comparaison au minimum garanti, 1e10 centimes × 366 × 1e5 × 8e4 × 1,4e6 × 1,1e9, soit 4,5e37. Une
/// moyenne d'au plus 200 années de 1e10 × 366 × 100 centimes reste sous le premier facteur.
constexpr std::int64_t kTrimestresMax = 1'000;
constexpr std::int64_t kTraitementMax = 10'000'000'000;
constexpr std::size_t kAnneesMax = 200;
constexpr bool petit(std::int64_t v, std::int64_t max) { return v >= 0 && v <= max; }

/// Minimum garanti mensuel, en centimes : num / den.
struct MinimumMensuel {
    i128 num;
    i128 den;
};

/// L. 17 : `n` trimestres de services effectifs et de bonifications comptées. `ancienne` : règle d'avant
/// 2011 pour moins de quinze ans.
constexpr MinimumMensuel minimum_garanti(const PalierMinimum& p, std::int64_t annuel, std::int64_t n,
                                         std::int64_t requise, bool ancienne) {
    const i128 montant = i128{annuel} * p.indice;
    if (n < kMinimumQuinzeAns) {  // les taux à quinze ans sont des millièmes
        return ancienne ? MinimumMensuel{montant * n * (p.taux_a_quinze_ans / 100),
                                         i128{12} * kMinimumIndice * kMinimumQuinzeAns * 1'000}
                        : MinimumMensuel{montant * n, i128{12} * kMinimumIndice * requise};
    }
    // En quarts de cent-millième : un trimestre vaut le quart des points d'une année.
    const std::int64_t taux =
        n >= kMinimumEntier ? std::int64_t{400'000}
                            : 4 * p.taux_a_quinze_ans + p.points * (std::min(n, p.premier) - kMinimumQuinzeAns) +
                                  p.points_ensuite * std::max<std::int64_t>(0, n - p.premier);
    return {montant * taux, 12 * kMinimumIndice * 4 * k1e5};
}

/// Moyenne des `n` traitements annuels revalorisés les plus élevés, ou de tous s'il y en a
/// moins ; absente si la ligne revient à Catala. `montants` : espace de travail.
std::optional<Traitement> traitement_moyen(const TraitementsFp& t, std::size_t i, const BaremesRg& baremes, Date effet,
                                           std::chrono::years n, std::vector<i128>& montants) {
    const std::size_t first = t.offsets[i];
    const std::size_t len = t.offsets[i + 1] - first;
    if (len == 0 || len > kAnneesMax) {
        return std::nullopt;
    }
    const TableCoefficientsRg* table = baremes.table(effet);
    const Year annee_effet = std::chrono::year_month_day{effet}.year();
    montants.clear();
    for (std::size_t k = first; k < first + len; ++k) {
        const std::int64_t jours_annee = detail::jours_de_l_annee(t.annee[k]);
        const auto c = detail::revalorisation_d_une_annee(table, t.annee[k], annee_effet);
        const std::int64_t jours = t.jours[k].value();
        if (!c || !petit(c->value(), 100'000) || jours < 1 || jours > jours_annee ||
            !petit(t.traitement[k].value(), kTraitementMax)) {
            return std::nullopt;
        }
        montants.push_back(
            detail::arrondi(i128{t.traitement[k].value()} * jours_annee * c->value(), i128{1'000} * jours));
    }
    const std::size_t retenus = std::min(len, static_cast<std::size_t>(n.count()));
    std::ranges::nth_element(montants, montants.begin() + static_cast<std::ptrdiff_t>(retenus - 1), std::greater{});
    i128 somme = 0;
    for (std::size_t k = 0; k < retenus; ++k) {
        somme += montants[k];
    }
    return Traitement{somme, i128{retenus}};
}

/// LiquidationFp sur la ligne i ; faux si la ligne revient à Catala.
bool liquider(const LiquidationFpIn& in, std::size_t i, const BaremesRg& baremes, const Leviers& lv,
              const ReformeFp& reforme_fp, std::vector<i128>& travail, const LiquidationFpOut& out) {
    const Date naissance = in.date_naissance[i];
    const Date effet = in.date_effet[i];
    const auto b = detail::baremes_liquidation_fp(baremes, in, i);
    if (!b || std::chrono::year_month_day{effet}.day() != std::chrono::day{1} ||
        detail::bareme_carriere_longue_absent(baremes, in.carriere_longue, i)) {
        return false;
    }
    // Liquidation provisoire : barème manquant, ou assuré mort, l'échec revient à Catala.
    const std::optional<Quotite> provisoire = detail::valeur_facultative(in.provisoire, i);
    if (provisoire && (!baremes.progressive || in.date_deces[i])) {
        return false;
    }
    const std::int64_t bonification = in.trimestres_bonification[i].value();
    const std::int64_t majoration = in.trimestres_majoration[i].value();
    const std::int64_t enfants_rg = in.trimestres_enfants_rg[i].value();
    const std::int64_t eleves = in.nombre_enfants_eleves[i].value();
    const std::int64_t traitement = in.traitement_derniere_annee[i].value();
    const std::int64_t jours_derniere = in.jours_derniere_annee[i].value();
    const std::int64_t jours = in.jours_services[i].value();
    if (!petit(bonification, kTrimestresMax) || !petit(majoration, kTrimestresMax) ||
        !petit(enfants_rg, kTrimestresMax) || !petit(eleves, 100) || !petit(traitement, kTraitementMax) ||
        jours_derniere < 1 || jours_derniere > b->jours_de_la_derniere_annee || !petit(jours, 80'000) ||
        !petit(b->revalorisation.value(), 100'000) || !petit(b->minimum_garanti.value(), 1'000'000'000)) {
        return false;
    }

    // Catégorie, âge d'ouverture et durée requise.
    const bool actif = in.jours_services_actifs[i] >=
                       jours_actifs_minimum(effet, detail::valeur_facultative(in.quinze_ans_actifs, i));
    const ParametresFp& p = actif ? b->actif : b->sedentaire;
    // Durée de droit commun (L. 161-17-3 CSS), rédaction de 2014 pour un effet antérieur au 1er
    // septembre 2023 ; les actifs gardent celle de leur barème.
    const std::int64_t decalage_duree = effet >= lv.decalage_duree_effet_a_partir_du ? lv.decalage_duree_requise : 0;
    const std::int64_t requise_droit_commun =
        detail::duree_requise_de_2014(baremes, naissance, effet).value_or(b->sedentaire.duree_requise).value() +
        decalage_duree;
    const std::int64_t requise = actif ? p.duree_requise.value() + decalage_duree : requise_droit_commun;
    if (requise < 1 || requise > kTrimestresMax || std::abs(lv.decalage_aod_mois) > 1'200) {
        return false;
    }
    const std::int64_t decalage =
        naissance >= lv.decalage_aod_nes_a_partir_du && effet >= lv.decalage_aod_effet_a_partir_du
            ? lv.decalage_aod_mois
            : 0;
    const Date date_age_de_la_categorie = detail::ajoute_mois(naissance, p.age_ouverture.count() + decalage);
    // Mort sans pension : droit ouvert d'office, sans décote (réversion).
    const bool apres_deces = in.date_deces[i].has_value();
    // Trimestres liquidables : seize pour 1 461 jours, au plus proche (jamais d'égalité) ; avant 2004, par
    // semestres, huit pour 1 461 jours.
    const std::int64_t services = effet < kReforme2004 ? 2 * ((2 * 8 * jours + 1'461) / (2 * 1'461))
                                                       : (2 * 16 * jours + 1'461) / (2 * 1'461);

    // Durée d'assurance, année par année, tous régimes.
    const CarriereRg& c = in.carriere;
    const std::size_t first = c.offsets[i];
    const std::size_t last = c.offsets[i + 1];
    std::int64_t duree = bonification + majoration + enfants_rg;
    for (std::size_t k = first; k < last; ++k) {
        const std::int64_t s = c.trimestres_autres_regimes[k].value();
        const std::int64_t cotises = c.trimestres_cotises[k].value();
        const std::int64_t assimiles = c.trimestres_assimiles[k].value();
        if (!petit(s, kTrimestresMax) || !petit(cotises, kTrimestresMax) || !petit(assimiles, kTrimestresMax)) {
            return false;
        }
        duree += std::min(kTrimestresParAnnee, s + cotises + assimiles);
    }

    // Carrière longue (L. 25 bis) : âge abaissé, s'il précède celui de la catégorie.
    // Jusqu'en 2008, 160 trimestres et ceux de chaque voie, quelle que soit la génération.
    const std::int64_t requise_carriere_longue =
        effet < detail::jour(2009, 1, 1) ? 160 + decalage_duree : requise_droit_commun;
    const std::optional<Date> anticipee = detail::depart_anticipe<detail::VoiesPubliques>(
        baremes, in.carriere_longue, c, i, naissance, effet, bonification + majoration + enfants_rg,
        requise_carriere_longue, kTrimestresParAnnee);
    const bool carriere_longue = anticipee && effet >= *anticipee;
    Date ouverture = anticipee ? std::min(*anticipee, date_age_de_la_categorie) : date_age_de_la_categorie;
    bool ouvert = apres_deces || effet >= ouverture;
    if (provisoire) {  // retraite progressive (L. 89 bis) : ses propres conditions, tout le reste inchangé
        const detail::OuvertureProgressive o =
            detail::ouverture_progressive(*baremes.progressive, *provisoire, naissance, effet, duree);
        ouverture = o.date_age;
        ouvert = o.droit_ouvert;
    }

    // Décote.
    std::int64_t decote = 0;
    const Date annulation = detail::ajoute_mois(naissance, p.age_annulation_decote.count());
    if (!apres_deces && !carriere_longue && duree < requise && effet < annulation) {
        decote = std::min({kDecoteMaximum, requise - duree, detail::trimestres_jusqu_a(effet, annulation)});
    }

    // Surcote, et surcote parentale.
    std::int64_t surcote = 0;
    std::int64_t surcote_depuis_2009 = 0;
    if (ouvert && duree > requise) {
        const std::int64_t age_legal = b->sedentaire.age_ouverture.count() + decalage;
        Date debut = detail::ajoute_mois(naissance, p.age_surcote.count() + decalage);
        if (age_legal >= kAgeSurcoteParentaleMois && bonification + majoration + enfants_rg >= 1) {
            debut = std::min(debut, detail::ajoute_mois(naissance, age_legal - kAnticipationSurcoteParentaleMois));
        }
        debut = std::max(debut, detail::jour(2003, 12, 31));
        const Year premiere = std::chrono::year_month_day{debut}.year();
        for (std::size_t k = first; k < last; ++k) {
            if (c.annee[k] >= premiere) {  // avant, aucun trimestre civil ne suit `debut`
                const bool regle_de_2009 = c.annee[k] >= Year{2009} && effet >= kSurcoteDe2009;
                const std::int64_t accomplis =
                    std::min<std::int64_t>(c.trimestres_autres_regimes[k].value() +
                                               (regle_de_2009 ? c.trimestres_cotises[k].value() : 0),
                                           detail::trimestres_civils_entiers(c.annee[k], debut, effet));
                surcote += accomplis;
                surcote_depuis_2009 += regle_de_2009 ? accomplis : 0;
            }
        }
        surcote = std::min(surcote, duree - requise);
        if (effet < kSurcoteSansLimite) {
            surcote = std::min(surcote, kSurcoteMaximumAvant2010);
        }
        surcote_depuis_2009 = std::min(surcote_depuis_2009, surcote);
    }

    // Montants.
    i128 pension = 0;
    i128 base = 0;
    i128 montant_surcote = 0;
    i128 sans_decote = 0;
    i128 complement = 0;
    // Traitement de référence, puis traitement mensuel, en centimes : t / dt.
    std::optional<Traitement> reference =
        Traitement{i128{traitement} * b->jours_de_la_derniere_annee * b->revalorisation.value(),
                   i128{1'000} * jours_derniere};
    if (reforme_fp.traitement_moyen(effet)) {
        reference = traitement_moyen(in.traitements, i, baremes, effet, *reforme_fp.annees_traitement_reference, travail);
        if (!reference) {
            return false;
        }
    }
    const i128 t = reference->num;
    const i128 dt = 12 * reference->den;
    if (ouvert) {
        const std::int64_t pourcentage =
            std::min(kPourcentageMaximumAvecBonifications * requise,
                     std::min(kPourcentageMaximum * requise, kPourcentageMaximum * services) +
                         kPourcentageMaximum * bonification);
        const i128 num = t * pourcentage;
        const i128 den = dt * 100 * requise;
        sans_decote = detail::arrondi(num, den);
        const i128 minoree = k1e5 - i128{p.minoration.value()} * decote;
        const i128 part_surcote =
            kMajoration * surcote_depuis_2009 + kMajorationAvant2009 * (surcote - surcote_depuis_2009);
        const i128 somme = minoree + part_surcote;
        const i128 majoree =
            k1e5 + (eleves >= kEnfantsMajoration
                        ? kMajorationEnfants + kMajorationEnfantSuivant * (eleves - kEnfantsMajoration)
                        : 0);
        // Minimum garanti : taux plein par la durée, ou âge d'annulation de la décote, sauf avant 2011
        // ou âge d'ouverture atteint avant 2011. Il porte la pension minorée ou majorée, avant la
        // majoration pour enfants.
        const int annee_ouverture = static_cast<int>(
            std::chrono::year_month_day{detail::ajoute_mois(naissance, p.age_ouverture.count())}.year());
        const bool sans_condition = effet < kMinimumSousCondition || annee_ouverture < 2011;
        const bool ouvre_minimum =
            sans_condition || duree >= requise ||
            effet >= detail::ajoute_mois(naissance,
                                         p.age_annulation_decote.count() - 3 * minoration_minimum(annee_ouverture));
        const PalierMinimum& palier = palier_minimum(effet);
        const MinimumMensuel mg =
            minimum_garanti(palier, b->minimum_garanti.value(), services + std::min(bonification, palier.bonifications),
                            requise, sans_condition);
        const bool porte = ouvre_minimum && mg.num * den * k1e5 > num * somme * mg.den;
        const bool au_dessus_du_traitement = ouvre_minimum && mg.num * dt >= t * mg.den;
        const i128 produit = pourcentage * somme * majoree;
        if (porte && majoree > k1e5 && au_dessus_du_traitement) {
            // Le minimum borne la pension majorée : la majoration réduit les trois parties.
            pension = detail::arrondi(mg.num, mg.den);
            base = detail::arrondi(num * minoree, den * majoree);
            montant_surcote = detail::arrondi(num * part_surcote, den * majoree);
            complement = detail::arrondi(mg.num * k1e5, mg.den * majoree) - base - montant_surcote;
        } else if (majoree > k1e5 && ((porte && mg.num * majoree * dt > t * mg.den * k1e5) ||
                                      (!porte && au_dessus_du_traitement))) {
            return false;  // limite et minimum garanti à la fois : fractions hors de 128 bits
        } else if (porte) {
            pension = detail::arrondi(mg.num * majoree, mg.den * k1e5);
            base = detail::arrondi(num * minoree, den * k1e5);
            montant_surcote = detail::arrondi(num * part_surcote, den * k1e5);
            complement = detail::arrondi(mg.num, mg.den) - base - montant_surcote;
        } else if (majoree > k1e5 && produit > 100 * requise * k1e5 * k1e5) {
            // Pension majorée au-dessus du traitement : les trois parties sont réduites d'autant.
            pension = detail::arrondi(t, dt);
            base = detail::arrondi(t * minoree * k1e5, dt * somme * majoree);
            montant_surcote = detail::arrondi(t * part_surcote * k1e5, dt * somme * majoree);
        } else {
            pension = detail::arrondi(num * somme * majoree, den * k1e5 * k1e5);
            base = detail::arrondi(num * minoree, den * k1e5);
            montant_surcote = detail::arrondi(num * part_surcote, den * k1e5);
        }
    }
    out.statut[i] = ouvert ? StatutLiquidation::Liquidee : StatutLiquidation::DroitNonOuvert;
    out.date_ouverture_droits[i] = ouverture;
    out.duree_requise[i] = Trimestres{static_cast<Trimestres::rep>(requise)};
    out.trimestres_liquidables[i] = Trimestres{static_cast<Trimestres::rep>(services + bonification)};
    out.duree_assurance[i] = Trimestres{static_cast<Trimestres::rep>(duree)};
    out.trimestres_decote[i] = Trimestres{static_cast<Trimestres::rep>(decote)};
    out.trimestres_surcote[i] = Trimestres{static_cast<Trimestres::rep>(surcote)};
    out.pension_mensuelle[i] = Cents{static_cast<Cents::rep>(pension)};
    out.pension_base[i] = Cents{static_cast<Cents::rep>(base)};
    out.montant_surcote[i] = Cents{static_cast<Cents::rep>(montant_surcote)};
    out.pension_base_sans_decote[i] = Cents{static_cast<Cents::rep>(sans_decote)};
    out.complement_minimum_garanti[i] = Cents{static_cast<Cents::rep>(std::max<i128>(complement, 0))};
    out.traitement_mensuel[i] = Cents{static_cast<Cents::rep>(detail::arrondi(t, dt))};
    return true;
}

}  // namespace

BatchResult NativeBackend::liquidation_fp(const LiquidationFpIn& in, const LiquidationFpOut& out) const {
    if (!detail::liquidation_fp_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const Leviers lv = leviers(reforme());
    std::vector<LegislationFailure> failures;
    std::vector<i128> travail;
    for (std::size_t i = 0; i < in.person.size(); ++i) {
        if (liquider(in, i, baremes(), lv, reforme_fp(), travail, out)) {
            continue;
        }
        // Lot d'une ligne, carrière et années de services ramenées à leurs propres lignes.
        const CarriereRg& c = in.carriere;
        const std::size_t first = c.offsets[i];
        const std::size_t len = c.offsets[i + 1] - first;
        const std::array<std::uint32_t, 2> offsets{0, static_cast<std::uint32_t>(len)};
        const TraitementsFp& t = in.traitements;
        const std::size_t premier = t.offsets[i];
        const std::size_t annees = t.offsets[i + 1] - premier;
        const std::array<std::uint32_t, 2> offsets_services{0, static_cast<std::uint32_t>(annees)};
        const LiquidationFpIn un{in.person.subspan(i, 1),
                                 in.date_naissance.subspan(i, 1),
                                 in.date_effet.subspan(i, 1),
                                 in.date_deces.subspan(i, 1),
                                 in.date_cessation.subspan(i, 1),
                                 in.jours_services.subspan(i, 1),
                                 in.jours_services_actifs.subspan(i, 1),
                                 in.trimestres_bonification.subspan(i, 1),
                                 in.trimestres_majoration.subspan(i, 1),
                                 in.trimestres_enfants_rg.subspan(i, 1),
                                 in.nombre_enfants_eleves.subspan(i, 1),
                                 in.traitement_derniere_annee.subspan(i, 1),
                                 in.jours_derniere_annee.subspan(i, 1),
                                 CarriereLongueIn{in.carriere_longue.debut_activite.subspan(i, 1),
                                                  in.carriere_longue.annee_2023_avant_reforme.subspan(i, 1)},
                                 CarriereRg{offsets, c.annee.subspan(first, len),
                                            c.salaire_porte_au_compte.subspan(first, len),
                                            c.trimestres_cotises.subspan(first, len),
                                            c.trimestres_assimiles.subspan(first, len),
                                            c.trimestres_autres_regimes.subspan(first, len)},
                                 TraitementsFp{offsets_services, t.annee.subspan(premier, annees),
                                               t.traitement.subspan(premier, annees), t.jours.subspan(premier, annees)},
                                 detail::lignes_facultatives(in.provisoire, i, 1),
                                 detail::lignes_facultatives(in.quinze_ans_actifs, i, 1)};
        const LiquidationFpOut un_out{out.statut.subspan(i, 1),
                                      out.date_ouverture_droits.subspan(i, 1),
                                      out.duree_requise.subspan(i, 1),
                                      out.trimestres_liquidables.subspan(i, 1),
                                      out.duree_assurance.subspan(i, 1),
                                      out.trimestres_decote.subspan(i, 1),
                                      out.trimestres_surcote.subspan(i, 1),
                                      out.pension_mensuelle.subspan(i, 1),
                                      out.pension_base.subspan(i, 1),
                                      out.montant_surcote.subspan(i, 1),
                                      out.pension_base_sans_decote.subspan(i, 1),
                                      out.complement_minimum_garanti.subspan(i, 1),
                                      out.traitement_mensuel.subspan(i, 1)};
        if (const BatchResult r = catala_.liquidation_fp(un, un_out); !r) {
            failures.insert(failures.end(), r.error().begin(), r.error().end());
        }
    }
    if (!failures.empty()) {
        return std::unexpected(std::move(failures));
    }
    return {};
}

}  // namespace microsim::legislation
