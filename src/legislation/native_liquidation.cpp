// Liquidation native du régime général (décision de la tâche 12, SPEC.md § 7.3).
//
// Réécriture, règle par règle, de legislation/regime_general/rg_liquidation.catala_fr
// (LiquidationRg, DecoteRg, SamRg) et de rg_parametres.catala_fr
// (ParametresGeneration). Les articles cités, les écarts au droit et les cas types
// sont dans ces fichiers : c'est la source du droit. Ce code doit en donner
// exactement les sorties et les échecs (tests/legislation/test_native_backend.cpp).
//
// Arithmétique : Catala calcule en précision arbitraire (entiers et rationnels
// GMP). Ici, tout est entier et exact :
//   - salaire revalorisé = centimes × coefficient en millièmes, en 1e-5 € ;
//   - taux = taux plein × (1e5 − coefficient × décote), en 1e-10 ;
//   - pension = un seul quotient de deux entiers de 128 bits, arrondi au centime.
// Un calcul intermédiaire qui dépasserait 128 bits (leviers hors de toute valeur
// plausible) n'est pas tronqué : la ligne est confiée à Catala.

#include "microsim/legislation/native_backend.hpp"

#include "arithmetique_native.hpp"
#include "batch_checks.hpp"
#include "regles_carriere_longue.hpp"
#include "regles_inaptitude.hpp"
#include "regles_generation.hpp"
#include "regles_retraite_progressive.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

namespace microsim::legislation {
namespace {

using detail::age_annulation_mois;
using detail::age_ouverture_mois;
using detail::ajoute_mois;
using detail::arrondi;
using detail::i128;
using detail::jour;
using detail::tient_dans;
using std::chrono::day;
using std::chrono::year_month_day;

// --- Leviers (variables `contexte` de LiquidationRg) ----------------------------------

struct Leviers {
    std::int64_t decalage_aod_mois;
    Date decalage_aod_nes_a_partir_du;
    Date decalage_aod_effet_a_partir_du;
    std::int64_t decalage_duree_requise;
    Date decalage_duree_effet_a_partir_du;
    std::optional<std::int64_t> age_annulation;  ///< en mois ; absent : barème de la génération
    std::int64_t taux_plein;  ///< en 1e-5
    std::optional<std::int64_t> coefficient_minoration;  ///< absent : barème de la génération
    std::int64_t taux_surcote;
    std::int64_t age_surcote_parentale_mois;
    std::int64_t anticipation_surcote_mois;
    std::int64_t taux_maximum;  ///< en part du plafond annuel, 1e-5
    NombreEnfants enfants_majoration_pension;
    std::int64_t taux_majoration_enfants;
    std::optional<std::int64_t> nombre_annees_sam;  ///< absent : barème de la génération
    std::int64_t reduction_annees_sam_un_enfant;
    std::int64_t reduction_annees_sam_plusieurs_enfants;
    std::int64_t trimestres_max_par_annee;
};

/// Un levier absent prend la définition par défaut du code Catala.
Leviers leviers(const ReformeRg& r) {
    return Leviers{
        r.decalage_age_ouverture_droits.value_or(std::chrono::months{0}).count(),
        r.decalage_aod_nes_a_partir_du.value_or(jour(1800, 1, 1)),
        r.decalage_aod_effet_a_partir_du.value_or(jour(1800, 1, 1)),
        r.decalage_duree_requise.value_or(Trimestres{0}).value(),
        r.decalage_duree_effet_a_partir_du.value_or(jour(1800, 1, 1)),
        r.age_annulation_decote ? std::optional<std::int64_t>{r.age_annulation_decote->count()} : std::nullopt,
        r.taux_plein.value_or(Taux{50'000}).value(),
        r.coefficient_minoration_par_trimestre
            ? std::optional<std::int64_t>{r.coefficient_minoration_par_trimestre->value()}
            : std::nullopt,
        r.taux_surcote_par_trimestre.value_or(Taux{1'250}).value(),
        r.age_ouverture_surcote_parentale.value_or(std::chrono::months{63 * 12}).count(),
        r.anticipation_surcote_parentale.value_or(std::chrono::months{12}).count(),
        r.taux_maximum_pension.value_or(Taux{50'000}).value(),
        r.nombre_enfants_majoration_pension.value_or(NombreEnfants{3}),
        r.taux_majoration_enfants.value_or(Taux{10'000}).value(),
        r.nombre_annees_sam ? std::optional<std::int64_t>{r.nombre_annees_sam->count()} : std::nullopt,
        r.reduction_annees_sam_un_enfant.value_or(std::chrono::years{1}).count(),
        r.reduction_annees_sam_plusieurs_enfants.value_or(std::chrono::years{2}).count(),
        r.trimestres_max_par_annee.value_or(Trimestres{4}).value(),
    };
}

/// Années du salaire annuel moyen (R. 173-3-2 CSS) : réduites, pour un effet à
/// compter du 1er septembre 2026, selon le nombre d'enfants au titre desquels
/// l'assuré a une majoration de durée.
std::int64_t annees_sam(const Leviers& lv, Date naissance, Date effet, NombreEnfants enfants) {
    const std::int64_t annees = lv.nombre_annees_sam.value_or(detail::annees_sam_bareme(naissance, effet));
    if (effet >= jour(2026, 9, 1)) {
        if (enfants >= NombreEnfants{2}) return annees - lv.reduction_annees_sam_plusieurs_enfants;
        if (enfants == NombreEnfants{1}) return annees - lv.reduction_annees_sam_un_enfant;
    }
    return annees;
}

/// Majoration de la pension pour `surcote` trimestres (D. 351-1-4 CSS), en 1e-5. Les derniers
/// trimestres accomplis comptent d'abord : depuis 2009, puis après 65 ans, puis selon leur rang.
i128 taux_surcote(Date effet, std::int64_t surcote, std::int64_t potentielle_depuis_2009,
                  std::int64_t potentielle_apres_65_ans, std::int64_t taux_depuis_2009) {
    if (effet < jour(2007, 1, 1)) {
        return i128{750} * surcote;
    }
    const std::int64_t depuis_2009 = std::min(surcote, potentielle_depuis_2009);
    const std::int64_t apres_65_ans = std::min(surcote - depuis_2009, potentielle_apres_65_ans);
    const std::int64_t autres = surcote - depuis_2009 - apres_65_ans;
    return i128{taux_depuis_2009} * depuis_2009 + i128{1'250} * apres_65_ans +
           i128{750} * std::min<std::int64_t>(autres, 4) + i128{1'000} * std::max<std::int64_t>(0, autres - 4);
}

// --- Arithmétique --------------------------------------------------------------------

/// Produit en place ; vrai en cas de dépassement.
[[nodiscard]] bool multiplie(i128& acc, i128 v) { return __builtin_mul_overflow(acc, v, &acc); }

// --- Une ligne -----------------------------------------------------------------------

enum class Issue : std::uint8_t { Calculee, Echec, ParCatala };

struct Ligne {
    StatutLiquidation statut;
    Date ouverture;
    Trimestres duree_requise;
    Trimestres duree_proratisation;
    Trimestres duree_assurance;
    Trimestres duree_tous_regimes;
    Trimestres cotises_tous_regimes;
    Cents sam;
    Trimestres decote;
    Trimestres surcote;
    Taux taux;
    Cents pension;
    Cents base;
    Cents montant_surcote;
    Cents base_taux_plein;
    Cents sans_majoration;
};

constexpr i128 k1e5 = 100'000;
/// Trimestres de parent au foyer réputés cotisés pour le minimum contributif majoré (D. 351-2-2).
constexpr std::int64_t kAvpfMinimumMaximum = 24;

/// LiquidationRg sur la ligne i. Ordre des échecs, celui du backend Catala :
///   1. barèmes (adaptateur, avant tout calcul) : MissingBareme ;
///   2. durée de proratisation nulle (dénominateur) : DivisionByZero ;
///   3. assertion « date d'effet au 1er du mois » (DecoteRg, évalué après la
///      proratisation) : AssertionFailed ;
///   4. lecture des sorties : Overflow (entiers, centimes), puis NonRepresentable
///      (taux hors de 32 bits).
Issue liquider(const LiquidationRgIn& in, std::size_t i, const BaremesRg& baremes, const Leviers& lv,
               bool avec_sans_majoration, std::vector<std::int64_t>& montants, Ligne& o, LegislationError& erreur) {
    const CarriereRg& c = in.carriere;
    const std::size_t first = c.offsets[i];
    const std::size_t last = c.offsets[i + 1];
    const Date naissance = in.date_naissance[i];
    const Date effet = in.date_effet[i];
    const year_month_day ymd_effet{effet};
    const Year annee_effet = ymd_effet.year();

    // 1. Barèmes : plafond de l'année d'effet, table de la date d'effet,
    //    coefficient de chaque année antérieure.
    const ValeursAnnuellesRg* valeurs = baremes.valeurs(annee_effet);
    const TableCoefficientsRg* table = baremes.table(effet);
    if (valeurs == nullptr || table == nullptr || detail::bareme_carriere_longue_absent(baremes, in.carriere_longue, i)) {
        erreur = LegislationError::MissingBareme;
        return Issue::Echec;
    }
    for (std::size_t k = first; k < last; ++k) {
        if (c.annee[k] < annee_effet && !coefficient(*table, c.annee[k])) {
            erreur = LegislationError::MissingBareme;
            return Issue::Echec;
        }
    }
    // Retraite progressive : liquidation provisoire, ou plancher de la pension complète. Les deux
    // à la fois, ou un assuré mort, est une demande incohérente, dont Catala rend l'échec.
    const std::optional<Quotite> provisoire = detail::valeur_facultative(in.provisoire, i);
    const std::optional<Cents> plancher = detail::valeur_facultative(in.plancher, i);
    if (provisoire && !baremes.progressive) {
        erreur = LegislationError::MissingBareme;
        return Issue::Echec;
    }
    if (provisoire && (plancher || in.date_deces[i])) {
        return Issue::ParCatala;
    }
    // 2. Durée requise (L. 161-17-3), dans sa rédaction de 2014 pour un effet antérieur au
    //    1er septembre 2023, et durée de proratisation (R. 351-6), qui est un dénominateur.
    const std::optional<Trimestres> duree_2014 =
        effet >= jour(2009, 1, 1) ? detail::duree_requise_de_2014(baremes, naissance, effet) : std::nullopt;
    const std::int64_t decalage = effet >= lv.decalage_duree_effet_a_partir_du ? lv.decalage_duree_requise : 0;
    const std::int64_t duree_requise =
        (duree_2014 ? duree_2014->value() : detail::duree_requise_bareme(naissance, effet)) + decalage;
    const std::int64_t duree_prorata = detail::duree_proratisation(naissance, effet, duree_requise, decalage);
    if (duree_prorata == 0) {
        erreur = LegislationError::DivisionByZero;
        return Issue::Echec;
    }
    // 3. R. 351-37 : la pension prend effet le premier jour d'un mois.
    if (ymd_effet.day() != day{1}) {
        erreur = LegislationError::AssertionFailed;
        return Issue::Echec;
    }

    // Âges : ouverture des droits (avec le décalage de la réforme, dans son champ)
    // et annulation de la décote.
    const bool decalage_applique =
        naissance >= lv.decalage_aod_nes_a_partir_du && effet >= lv.decalage_aod_effet_a_partir_du;
    const std::int64_t age_ouverture =
        age_ouverture_mois(naissance, effet) + (decalage_applique ? lv.decalage_aod_mois : 0);
    const Date date_age_legal = ajoute_mois(naissance, age_ouverture);
    // Carrière longue (L. 351-1-1) : âge abaissé, s'il précède l'âge légal.
    const std::optional<Date> anticipee = detail::depart_anticipe<detail::ToutesLesVoies>(
        baremes, in.carriere_longue, c, i, naissance, effet,
        std::int64_t{in.trimestres_enfants[i].value()} + in.majorations_enfants_autres_regimes[i].value(),
        duree_requise, lv.trimestres_max_par_annee);
    const bool carriere_longue = anticipee && effet >= *anticipee;
    // Inaptitude au travail ou invalidité (L. 351-1-5) : l'âge légal, puis 62 ans s'ils viennent avant.
    const bool inapte = detail::valeur_facultative(in.inapte_ou_invalide, i).value_or(false);
    const Date date_inaptitude =
        inapte ? detail::ouverture_inaptitude(naissance, effet, date_age_legal) : date_age_legal;
    Date ouverture = anticipee ? std::min(*anticipee, date_inaptitude) : date_inaptitude;
    // La surcote court de l'âge légal ; surcote parentale (L. 351-1-2-1) : un an plus tôt.
    const bool surcote_parentale =
        age_ouverture >= lv.age_surcote_parentale_mois &&
        (in.nombre_enfants_majoration[i] >= NombreEnfants{1} ||
         in.majorations_enfants_autres_regimes[i] >= Trimestres{1});
    // Aucun trimestre d'avant 2004 ne compte.
    const Date debut_surcote =
        std::max(jour(2003, 12, 31), surcote_parentale
                                         ? ajoute_mois(naissance, age_ouverture - lv.anticipation_surcote_mois)
                                         : date_age_legal);
    const Date debut_apres_65_ans = std::max(debut_surcote, ajoute_mois(naissance, 65 * 12));
    const Date annulation = ajoute_mois(naissance, lv.age_annulation.value_or(age_annulation_mois(naissance, effet)));
    // Taux plein d'office : carrière longue (L. 351-8, 4° ter), inaptitude (2°), ou assuré mort sans pension
    // (R. 353-6), dont le droit est ouvert et la surcote arrêtée au décès.
    const std::optional<Date>& deces = in.date_deces[i];
    const bool taux_plein_d_office =
        deces.has_value() || carriere_longue || (inapte && effet >= date_inaptitude);
    bool droit_ouvert = effet >= ouverture || taux_plein_d_office;
    const Date fin_surcote = deces && *deces < effet ? *deces : effet;

    // Durée au régime général (cotisés + parent au foyer + assimilés + majorations pour enfants), durée
    // tous régimes (R. 351-3, R. 351-5 : les autres régimes complètent l'année jusqu'à
    // quatre trimestres), trimestres de surcote potentiels et trimestres cotisés, tous
    // régimes (D. 351-2-2 : seuil du minimum contributif).
    std::int64_t duree_assurance = in.trimestres_enfants[i].value();
    std::int64_t duree_autres_regimes = in.majorations_enfants_autres_regimes[i].value();
    std::int64_t surcote_potentielle = 0;
    std::int64_t potentielle_depuis_2009 = 0;
    std::int64_t potentielle_apres_65_ans = 0;  // avant 2009
    std::int64_t cotises_tous_regimes = 0;
    std::int64_t avpf_minimum = 0;
    for (std::size_t k = first; k < last; ++k) {
        const std::int64_t cotises = c.trimestres_cotises[k].value();
        const std::int64_t autres = c.trimestres_autres_regimes[k].value();
        const std::int64_t avpf = c.avpf(k).value();
        const std::int64_t rg = cotises + avpf + c.trimestres_assimiles[k].value();
        duree_assurance += rg;
        duree_autres_regimes += std::min(autres, std::max<std::int64_t>(0, lv.trimestres_max_par_annee - rg));
        cotises_tous_regimes +=
            cotises + std::min(autres, std::max<std::int64_t>(0, lv.trimestres_max_par_annee - cotises));
        avpf_minimum += std::min(avpf, std::max<std::int64_t>(0, lv.trimestres_max_par_annee - (cotises + autres)));
        const std::int64_t potentiels =
            std::min(cotises + autres, detail::trimestres_civils_entiers(c.annee[k], debut_surcote, fin_surcote));
        surcote_potentielle += potentiels;
        if (c.annee[k] >= Year{2009}) {
            potentielle_depuis_2009 += potentiels;
        } else {
            potentielle_apres_65_ans += std::min(
                cotises + autres, detail::trimestres_civils_entiers(c.annee[k], debut_apres_65_ans, fin_surcote));
        }
    }

    // Parent au foyer : réputé cotisé pour le minimum contributif, dans une limite (D. 351-2-2).
    if (effet >= detail::kReforme2023) {
        cotises_tous_regimes += std::min<std::int64_t>(kAvpfMinimumMaximum, avpf_minimum);
    }

    const std::int64_t duree_tous_regimes = duree_assurance + duree_autres_regimes;
    if (provisoire) {
        const detail::OuvertureProgressive o_p =
            detail::ouverture_progressive(*baremes.progressive, *provisoire, naissance, effet, duree_tous_regimes);
        ouverture = o_p.date_age;
        droit_ouvert = o_p.droit_ouvert;
    }

    // SamRg (R. 351-29, R. 173-3-2) : années antérieures à celle de l'effet, depuis
    // 1948, avec au moins un trimestre cotisé, à la charge de l'assuré ou de la branche famille ; les n meilleures. Départage
    // inutile : la somme des n plus grandes valeurs n'en dépend pas. Une année sans salaire compte parmi
    // les n, sans rien ajouter à la somme : elle est comptée, pas triée.
    montants.clear();
    std::int64_t disponibles = 0;
    bool negatif = false;  // une entrée hors du modèle, que Catala accepte : alors les zéros comptent
    for (std::size_t k = first; k < last; ++k) {
        if (c.annee[k] >= annee_effet || (c.trimestres_cotises[k] + c.avpf(k)).value() < 1 ||
            c.annee[k] < Year{1948}) {
            continue;
        }
        ++disponibles;
        if (c.salaire_porte_au_compte[k] == Cents{0}) {
            continue;
        }
        negatif = negatif || c.salaire_porte_au_compte[k] < Cents{0};
        std::int64_t m = 0;
        if (__builtin_mul_overflow(c.salaire_porte_au_compte[k].value(),
                                   std::int64_t{coefficient(*table, c.annee[k])->value()}, &m)) {
            return Issue::ParCatala;
        }
        montants.push_back(m);
    }
    if (negatif) [[unlikely]] {
        montants.resize(static_cast<std::size_t>(disponibles), 0);
    }
    const std::int64_t nombre_annees = annees_sam(lv, naissance, effet, in.nombre_enfants_majoration[i]);
    const std::int64_t retenues = std::max<std::int64_t>(0, std::min(nombre_annees, disponibles));
    std::int64_t somme = 0;  // en 1e-5 €
    if (const std::int64_t triees = std::min(retenues, std::ssize(montants)); triees > 0) {
        const auto milieu = montants.begin() + triees;
        std::nth_element(montants.begin(), milieu - 1, montants.end(), std::greater<>{});
        for (auto it = montants.begin(); it != milieu; ++it) {
            if (__builtin_add_overflow(somme, *it, &somme)) {
                return Issue::ParCatala;
            }
        }
    }
    // sam = 1 € × (somme / retenues) en centimes : somme / (retenues × 1 000).
    const i128 sam = retenues > 0 ? arrondi(somme, i128{retenues} * 1000) : 0;

    // DecoteRg (R. 351-27) : mois entamés jusqu'à l'annulation, trimestres
    // arrondis par excès, le plus petit des deux manques.
    std::int64_t decote = 0;
    if (!taux_plein_d_office && duree_tous_regimes < duree_requise && effet < annulation) {
        decote = std::min(duree_requise - duree_tous_regimes, detail::trimestres_jusqu_a(effet, annulation));
    }
    // taux = taux plein × (1 − coefficient × décote), en 1e-10 ; la minoration d'une liquidation
    // provisoire est limitée (R. 161-19-9).
    i128 taux = lv.taux_plein;
    const std::int64_t minoration =
        lv.coefficient_minoration.value_or(detail::coefficient_minoration_bareme(naissance, effet));
    if (multiplie(taux, k1e5 - i128{minoration} * decote)) {
        return Issue::ParCatala;
    }
    if (provisoire && !taux_plein_d_office) {
        taux = std::max(taux, i128{lv.taux_plein} * (k1e5 - baremes.progressive->minoration_maximale.value()));
    }

    // Surcote (L. 351-1-2, EAD-010) : bornée par l'excédent de durée.
    const std::int64_t surcote =
        droit_ouvert ? std::min(surcote_potentielle, std::max<std::int64_t>(0, duree_tous_regimes - duree_requise)) : 0;

    // Montant (L. 351-1, L. 351-12, EAD-013) : min(sam × taux × min(durée, d) / d,
    // maximum), d étant la durée de proratisation, × (1 + taux de surcote × surcote) × (1 + majoration pour
    // enfants) / 12, un seul arrondi au centime. Les montants pour la réversion en
    // sont des parties, arrondies chacune une fois. Montants annuels en centimes,
    // sous forme de fractions.
    i128 pension = 0;
    i128 base = 0;
    i128 montant_surcote = 0;
    i128 base_taux_plein = 0;
    i128 sans_majoration = 0;
    if (droit_ouvert) {
        i128 num = 0;  // pension de base annuelle, avant maximum
        i128 num_plein = 0;  // la même au taux plein, même dénominateur
        i128 den = 1;
        if (retenues > 0) {
            // somme en 1e-5 € = 1e-3 centime ; taux en 1e-10.
            i128 prorata = somme;
            den = i128{retenues} * 1000;
            if (multiplie(prorata, std::min(duree_assurance, duree_prorata)) || multiplie(den, k1e5 * k1e5) ||
                multiplie(den, duree_prorata)) {
                return Issue::ParCatala;
            }
            if (den < 0) {
                prorata = -prorata;
                den = -den;
            }
            num = prorata;
            num_plein = prorata;
            if (multiplie(num, taux) || multiplie(num_plein, i128{lv.taux_plein} * k1e5)) {
                return Issue::ParCatala;
            }
        }
        i128 den_mensuel = den;
        if (multiplie(den_mensuel, 12)) {
            return Issue::ParCatala;
        }
        base = arrondi(num, den_mensuel);
        base_taux_plein = arrondi(num_plein, den_mensuel);

        // Maximum (arrêté du 9 octobre 1986, art. 2) : plafond × taux, en 1e-5 centime.
        i128 maximum = valeurs->plafond_annuel.value();
        i128 avant_maximum = num;
        if (multiplie(maximum, lv.taux_maximum) || multiplie(avant_maximum, k1e5)) {
            return Issue::ParCatala;
        }
        i128 seuil = maximum;
        if (multiplie(seuil, den)) {
            return Issue::ParCatala;
        }
        if (seuil < avant_maximum) {
            num = maximum;
            den = k1e5;
        }
        // Surcote, puis majoration pour enfants (R. 351-30), surcote comprise.
        const i128 part_surcote =
            taux_surcote(effet, surcote, potentielle_depuis_2009, potentielle_apres_65_ans, lv.taux_surcote);
        const bool majoree = in.nombre_enfants_eus[i] >= lv.enfants_majoration_pension;
        i128 num_surcote = num;
        if (multiplie(den, k1e5 * 12) || multiplie(num_surcote, part_surcote) || multiplie(num, k1e5 + part_surcote)) {
            return Issue::ParCatala;
        }
        montant_surcote = arrondi(num_surcote, den);
        sans_majoration = plancher || avec_sans_majoration ? arrondi(num, den) : 0;
        if (majoree && (multiplie(num, k1e5 + i128{lv.taux_majoration_enfants}) || multiplie(den, k1e5))) {
            return Issue::ParCatala;
        }
        pension = arrondi(num, den);
        // Plancher de la pension complète (D. 161-2-24-7), comparé à la pension principale ; la
        // majoration s'y ajoute, et la réversion lit une base portée au plancher.
        if (plancher && plancher->value() > sans_majoration) {
            sans_majoration = plancher->value();
            pension = arrondi(sans_majoration * (k1e5 + (majoree ? i128{lv.taux_majoration_enfants} : 0)), k1e5);
            base = std::max(base, sans_majoration - montant_surcote);
            base_taux_plein = std::max(base_taux_plein, base);
        }
    }

    // 4. Lecture des sorties, comme l'adaptateur Catala.
    if (!tient_dans<std::int32_t>(duree_requise) || !tient_dans<std::int32_t>(duree_prorata) || !tient_dans<std::int32_t>(duree_assurance) ||
        !tient_dans<std::int32_t>(duree_tous_regimes) || !tient_dans<std::int32_t>(cotises_tous_regimes) ||
        !tient_dans<std::int64_t>(sam) ||
        !tient_dans<std::int32_t>(decote) || !tient_dans<std::int32_t>(surcote) ||
        !tient_dans<std::int64_t>(pension) || !tient_dans<std::int64_t>(base) ||
        !tient_dans<std::int64_t>(montant_surcote) || !tient_dans<std::int64_t>(base_taux_plein) ||
        !tient_dans<std::int64_t>(sans_majoration)) {
        erreur = LegislationError::Overflow;
        return Issue::Echec;
    }
    // Le taux rendu est arrondi au cent-millième ; la pension vient du taux exact.
    const i128 taux_rendu = arrondi(taux, k1e5);
    if (!tient_dans<std::int32_t>(taux_rendu)) {
        erreur = LegislationError::NonRepresentable;
        return Issue::Echec;
    }
    o = Ligne{droit_ouvert ? StatutLiquidation::Liquidee : StatutLiquidation::DroitNonOuvert,
              ouverture,
              Trimestres{static_cast<std::int32_t>(duree_requise)},
              Trimestres{static_cast<std::int32_t>(duree_prorata)},
              Trimestres{static_cast<std::int32_t>(duree_assurance)},
              Trimestres{static_cast<std::int32_t>(duree_tous_regimes)},
              Trimestres{static_cast<std::int32_t>(cotises_tous_regimes)},
              Cents{static_cast<std::int64_t>(sam)},
              Trimestres{static_cast<std::int32_t>(decote)},
              Trimestres{static_cast<std::int32_t>(surcote)},
              Taux{static_cast<std::int32_t>(taux_rendu)},
              Cents{static_cast<std::int64_t>(pension)},
              Cents{static_cast<std::int64_t>(base)},
              Cents{static_cast<std::int64_t>(montant_surcote)},
              Cents{static_cast<std::int64_t>(base_taux_plein)},
              Cents{static_cast<std::int64_t>(sans_majoration)}};
    return Issue::Calculee;
}

}  // namespace

BatchResult NativeBackend::liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
    if (!detail::liquidation_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const Leviers lv = leviers(reforme());
    std::vector<std::int64_t> montants;  // une allocation par lot, réutilisée
    montants.reserve(64);
    std::vector<LegislationFailure> failures;
    for (std::size_t i = 0; i < in.person.size(); ++i) {
        Ligne l{};
        LegislationError erreur{};
        switch (liquider(in, i, baremes(), lv, !out.pension_sans_majoration.empty(), montants, l, erreur)) {
            case Issue::Calculee:
                out.statut[i] = l.statut;
                out.date_ouverture_droits[i] = l.ouverture;
                out.duree_requise[i] = l.duree_requise;
                if (!out.duree_proratisation.empty()) {
                    out.duree_proratisation[i] = l.duree_proratisation;
                }
                out.duree_assurance[i] = l.duree_assurance;
                out.duree_tous_regimes[i] = l.duree_tous_regimes;
                out.trimestres_cotises_tous_regimes[i] = l.cotises_tous_regimes;
                out.sam[i] = l.sam;
                out.trimestres_decote[i] = l.decote;
                out.trimestres_surcote[i] = l.surcote;
                out.taux[i] = l.taux;
                out.pension_mensuelle[i] = l.pension;
                out.pension_base[i] = l.base;
                out.montant_surcote[i] = l.montant_surcote;
                out.pension_base_taux_plein[i] = l.base_taux_plein;
                if (!out.pension_sans_majoration.empty()) {
                    out.pension_sans_majoration[i] = l.sans_majoration;
                }
                break;
            case Issue::Echec:
                failures.push_back(LegislationFailure{in.person[i], erreur});
                break;
            case Issue::ParCatala: {
                // Lot d'une ligne, carrière ramenée à ses propres lignes.
                const CarriereRg& c = in.carriere;
                const std::size_t first = c.offsets[i];
                const std::size_t len = c.offsets[i + 1] - first;
                const std::array<std::uint32_t, 2> offsets{0, static_cast<std::uint32_t>(len)};
                const LiquidationRgIn un{in.person.subspan(i, 1), in.date_naissance.subspan(i, 1),
                                         in.date_effet.subspan(i, 1), in.trimestres_enfants.subspan(i, 1),
                                         in.nombre_enfants_majoration.subspan(i, 1),
                                         in.nombre_enfants_eus.subspan(i, 1),
                                         in.majorations_enfants_autres_regimes.subspan(i, 1),
                                         in.date_deces.subspan(i, 1),
                                         CarriereLongueIn{in.carriere_longue.debut_activite.subspan(i, 1),
                                                          in.carriere_longue.annee_2023_avant_reforme.subspan(i, 1)},
                                         c.lignes(offsets, first, len),
                                         detail::lignes_facultatives(in.provisoire, i, 1),
                                         detail::lignes_facultatives(in.plancher, i, 1),
                                         detail::lignes_facultatives(in.inapte_ou_invalide, i, 1)};
                const LiquidationRgOut un_out{
                    out.statut.subspan(i, 1),             out.date_ouverture_droits.subspan(i, 1),
                    out.duree_requise.subspan(i, 1),      out.duree_assurance.subspan(i, 1),
                    out.duree_tous_regimes.subspan(i, 1), out.trimestres_cotises_tous_regimes.subspan(i, 1),
                    out.sam.subspan(i, 1),
                    out.trimestres_decote.subspan(i, 1),  out.trimestres_surcote.subspan(i, 1),
                    out.taux.subspan(i, 1),               out.pension_mensuelle.subspan(i, 1),
                    out.pension_base.subspan(i, 1),
                    out.montant_surcote.subspan(i, 1), out.pension_base_taux_plein.subspan(i, 1),
                    detail::lignes_facultatives(out.pension_sans_majoration, i, 1),
                    detail::lignes_facultatives(out.duree_proratisation, i, 1)};
                if (const BatchResult r = catala_.liquidation_rg(un, un_out); !r) {
                    failures.insert(failures.end(), r.error().begin(), r.error().end());
                }
                break;
            }
        }
    }
    if (!failures.empty()) {
        return std::unexpected(std::move(failures));
    }
    return {};
}

}  // namespace microsim::legislation
