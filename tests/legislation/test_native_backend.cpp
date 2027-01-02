// Backend natif (décision de la tâche 12, SPEC.md § 7.3) : la liquidation native
// doit donner EXACTEMENT les sorties et les échecs du backend Catala, qui reste la
// source du droit (politique de tolérance Q7 : aucun écart).
//
//   - entrées aléatoires (RapidCheck) : dates de naissance et d'effet
//     quelconques (jours en fin de mois, 29 février, effet hors du 1er du mois),
//     carrières désordonnées avec années manquantes à la table, leviers de
//     réforme absents ou quelconques ;
//   - repli sur Catala quand un calcul dépasse 128 bits ;
//   - simulation complète 2020-2070 avec chacun des deux backends : populations
//     identiques au bit près (droit en vigueur, réforme de la tâche 11, réforme de
//     l'acquisition Agirc-Arrco).
//
// Les cas types du régime général passent aussi par les deux backends
// (test_regime_general.cpp).

#include "support/engine_support.hpp"
#include "support/population_equal.hpp"
#include "support/test_scale.hpp"

#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <chrono>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;
using namespace std::chrono;

Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<Date> effet;
    std::vector<Trimestres> trimestres_enfants;
    std::vector<NombreEnfants> nombre_enfants;
    std::vector<NombreEnfants> enfants_eus;
    std::vector<Trimestres> enfants_autres_regimes;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut_activite;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<std::optional<bool>> inapte;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> autres;
    std::vector<Trimestres> avpf;

    void personne(Date n, Date e, Trimestres enfants = Trimestres{0}, NombreEnfants nombre = NombreEnfants{0},
                  NombreEnfants eus = NombreEnfants{0}, std::optional<Date> mort = std::nullopt,
                  Trimestres publics = Trimestres{0}) {
        person.push_back(PersonId{static_cast<PersonId::rep>(person.size())});
        naissance.push_back(n);
        effet.push_back(e);
        trimestres_enfants.push_back(enfants);
        nombre_enfants.push_back(nombre);
        enfants_eus.push_back(eus);
        enfants_autres_regimes.push_back(publics);
        deces.push_back(mort);
        debut_activite.push_back(std::nullopt);
        annee_2023.push_back(std::nullopt);
        inapte.push_back(std::nullopt);
        offsets.push_back(offsets.back());
    }
    void ligne(int a, std::int64_t cents, std::int32_t cot, std::int32_t assim, std::int32_t autre = 0,
               std::int32_t parent = 0) {
        annee.emplace_back(a);
        salaire.emplace_back(cents);
        cotises.emplace_back(cot);
        assimiles.emplace_back(assim);
        autres.emplace_back(autre);
        avpf.emplace_back(parent);
        ++offsets.back();
    }
    [[nodiscard]] LiquidationRgIn in() const {
        return LiquidationRgIn{person, naissance, effet, trimestres_enfants, nombre_enfants, enfants_eus,
                               enfants_autres_regimes, deces, CarriereLongueIn{debut_activite, annee_2023},
                               CarriereRg{offsets, annee, salaire, cotises, assimiles, autres, avpf}, {}, {}, inapte};
    }
};

struct Sorties {
    explicit Sorties(std::size_t n)
        : statut(n), ouverture(n), requise(n, Trimestres{-1}), duree(n, Trimestres{-1}),
          tous_regimes(n, Trimestres{-1}), cotises_tous_regimes(n, Trimestres{-1}), sam(n, Cents{-1}),
          decote(n, Trimestres{-1}), surcote(n, Trimestres{-1}), taux(n, Taux{-1}), pension(n, Cents{-1}),
          base(n, Cents{-1}), montant_surcote(n, Cents{-1}), base_taux_plein(n, Cents{-1}),
          proratisation(n, Trimestres{-1}) {}
    std::vector<StatutLiquidation> statut;
    std::vector<Date> ouverture;
    std::vector<Trimestres> requise;
    std::vector<Trimestres> duree;
    std::vector<Trimestres> tous_regimes;
    std::vector<Trimestres> cotises_tous_regimes;
    std::vector<Cents> sam;
    std::vector<Trimestres> decote;
    std::vector<Trimestres> surcote;
    std::vector<Taux> taux;
    std::vector<Cents> pension;
    std::vector<Cents> base;
    std::vector<Cents> montant_surcote;
    std::vector<Cents> base_taux_plein;
    std::vector<Trimestres> proratisation;
    BatchResult status;

    [[nodiscard]] LiquidationRgOut out() {
        LiquidationRgOut o{statut, ouverture, requise, duree, tous_regimes, cotises_tous_regimes, sam,
                           decote, surcote, taux, pension, base, montant_surcote, base_taux_plein};
        o.duree_proratisation = proratisation;
        return o;
    }
};

template <class B>
Sorties liquide(const B& backend, const Lot& lot) {
    Sorties s{lot.person.size()};
    s.status = backend.liquidation_rg(lot.in(), s.out());
    return s;
}

/// Vide si les deux backends donnent les mêmes échecs et les mêmes sorties.
std::string compare(const Lot& lot, const Sorties& c, const Sorties& n) {
    std::ostringstream os;
    const std::vector<LegislationFailure> none;
    const auto& fc = c.status ? none : c.status.error();
    const auto& fn = n.status ? none : n.status.error();
    if (fc != fn) {
        os << "échecs différents : Catala " << fc.size() << ", natif " << fn.size() << " ;";
        for (const auto& f : fc) {
            os << " C" << f.person.value() << ":" << static_cast<int>(f.error);
        }
        for (const auto& f : fn) {
            os << " N" << f.person.value() << ":" << static_cast<int>(f.error);
        }
        os << '\n';
        return os.str();
    }
    std::vector<bool> failed(lot.person.size(), false);
    for (const auto& f : fc) {
        failed[f.person.value()] = true;
    }
    for (std::size_t i = 0; i < lot.person.size(); ++i) {
        if (failed[i]) {
            continue;
        }
        if (c.statut[i] != n.statut[i] || c.ouverture[i] != n.ouverture[i] || c.requise[i] != n.requise[i] ||
            c.duree[i] != n.duree[i] || c.tous_regimes[i] != n.tous_regimes[i] ||
            c.cotises_tous_regimes[i] != n.cotises_tous_regimes[i] || c.sam[i] != n.sam[i] || c.decote[i] != n.decote[i] ||
            c.surcote[i] != n.surcote[i] || c.taux[i] != n.taux[i] || c.pension[i] != n.pension[i] ||
            c.base[i] != n.base[i] || c.montant_surcote[i] != n.montant_surcote[i] ||
            c.base_taux_plein[i] != n.base_taux_plein[i] || c.proratisation[i] != n.proratisation[i]) {
            os << "ligne " << i << " (né " << lot.naissance[i] << ", effet " << lot.effet[i] << ", enfants " << lot.nombre_enfants[i].value() << " / "
               << lot.trimestres_enfants[i].value() << " / " << lot.enfants_eus[i].value()
               << " / " << lot.enfants_autres_regimes[i].value()
               << (lot.deces[i] ? ", mort sans pension" : "") << ") : Catala "
               << static_cast<int>(c.statut[i]) << " " << c.ouverture[i] << " " << c.requise[i].value() << " "
               << c.duree[i].value() << " " << c.tous_regimes[i].value() << " " << c.cotises_tous_regimes[i].value() << " " << c.sam[i].value() << " " << c.decote[i].value() << " "
               << c.surcote[i].value() << " " << c.taux[i].value() << " " << c.pension[i].value() << " "
               << c.base[i].value() << " " << c.montant_surcote[i].value() << " " << c.base_taux_plein[i].value()
               << " " << c.proratisation[i].value()
               << " ; natif "
               << static_cast<int>(n.statut[i]) << " " << n.ouverture[i] << " " << n.requise[i].value() << " "
               << n.duree[i].value() << " " << n.tous_regimes[i].value() << " " << n.cotises_tous_regimes[i].value() << " " << n.sam[i].value() << " " << n.decote[i].value() << " "
               << n.surcote[i].value() << " " << n.taux[i].value() << " " << n.pension[i].value() << " "
               << n.base[i].value() << " " << n.montant_surcote[i].value() << " " << n.base_taux_plein[i].value()
               << " " << n.proratisation[i].value()
               << "\n  carrière :";
            for (std::uint32_t k = lot.offsets[i]; k < lot.offsets[i + 1]; ++k) {
                os << " (" << static_cast<int>(lot.annee[k]) << ", " << lot.salaire[k].value() << ", "
                   << lot.cotises[k].value() << ", " << lot.assimiles[k].value() << ", "
                   << lot.autres[k].value() << ", " << lot.avpf[k].value() << ")";
            }
            os << '\n';
        }
    }
    return os.str();
}

/// Tables de coefficients pour les dates d'effet de 1983 à 2099, années 1930 à
/// (effet − 1) ; une table sur sept tronquée de 20 ans (MissingBareme).
/// Coefficients déterministes de 0,500 à 20,499. Plafonds annuels de 5 000 € à
/// 995 000 €, sauf pour 1991 (MissingBareme) : le maximum de la pension joue
/// souvent, mais pas toujours.
const BaremesRg& baremes_varies() {
    static const BaremesRg b = [] {
        BaremesRg r;
        for (int y = 1983; y <= 2099; ++y) {
            const int couvertes = y - 1930 - (y % 7 == 0 ? 20 : 0);
            std::vector<Coefficient> coef;
            for (int k = 0; k < couvertes; ++k) {
                coef.emplace_back(500 + (y * 7919 + k * 104'729) % 20'000);
            }
            r.coefficients.push_back(TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1930}, coef});
            if (y != 1991) {
                r.annuel.push_back(ValeursAnnuellesRg{Year{y}, Cents{500'000 + (y * 7919 % 100) * 1'000'000}, Cents{1'000}});
            }
        }
        const auto transitions = charger_baremes_transitions(std::filesystem::path{MICROSIM_PARAMS_DIR});
        REQUIRE(transitions.has_value());
        brancher_carrieres_longues(r, *transitions);
        return r;
    }();
    return b;
}

Date date_quelconque(int y_min, int y_max) {
    const int y = *rc::gen::inRange(y_min, y_max + 1);
    const auto m = static_cast<unsigned>(*rc::gen::inRange(1, 13));
    const unsigned dernier = static_cast<unsigned>(year_month_day_last{year{y}, month_day_last{month{m}}}.day());
    // Fins de mois (31, 30, 29 février) une fois sur quatre : arrondi des âges.
    const unsigned d = *rc::gen::inRange(0, 4) == 0 ? dernier : static_cast<unsigned>(*rc::gen::inRange(1, 29));
    return date(y, m, d);
}

template <class T, class G>
std::optional<T> parfois(G&& gen) {
    if (*rc::gen::inRange(0, 3) == 0) {
        return T{*std::forward<G>(gen)};
    }
    return std::nullopt;
}

ReformeRg leviers_quelconques() {
    ReformeRg r;
    r.decalage_age_ouverture_droits = parfois<months>(rc::gen::inRange(-36, 37));
    if (*rc::gen::inRange(0, 3) == 0) {
        r.decalage_aod_nes_a_partir_du = date_quelconque(1950, 2000);
        r.decalage_aod_effet_a_partir_du = date_quelconque(2000, 2060);
    }
    // Durée requise : décalages modérés, et parfois −172 (durée nulle pour les
    // générations à 172 trimestres) ou −150 (proratisation d'avant 2004) : DivisionByZero.
    r.decalage_duree_requise = parfois<Trimestres>(rc::gen::weightedOneOf<std::int32_t>(
        {{9, rc::gen::inRange<std::int32_t>(-10, 11)}, {1, rc::gen::element(std::int32_t{-172}, std::int32_t{-150})}}));
    if (*rc::gen::inRange(0, 3) == 0) {
        r.decalage_duree_effet_a_partir_du = date_quelconque(2015, 2045);
    }
    r.age_annulation_decote = parfois<months>(rc::gen::inRange(60 * 12, 72 * 12 + 1));
    r.taux_plein = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 100'001));
    r.coefficient_minoration_par_trimestre = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 5'001));
    r.taux_surcote_par_trimestre = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 5'001));
    r.taux_maximum_pension = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 200'001));
    r.age_ouverture_surcote_parentale = parfois<months>(rc::gen::inRange(60 * 12, 68 * 12));
    r.anticipation_surcote_parentale = parfois<months>(rc::gen::inRange(-6, 37));
    r.nombre_enfants_majoration_pension = parfois<NombreEnfants>(rc::gen::inRange<std::int32_t>(0, 6));
    r.taux_majoration_enfants = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 50'001));
    r.trimestres_max_par_annee = parfois<Trimestres>(rc::gen::inRange<std::int32_t>(0, 7));
    r.nombre_annees_sam = parfois<years>(rc::gen::inRange(-2, 41));
    r.reduction_annees_sam_un_enfant = parfois<years>(rc::gen::inRange(-3, 30));
    r.reduction_annees_sam_plusieurs_enfants = parfois<years>(rc::gen::inRange(-3, 30));
    return r;
}

/// Bonifications et majorations publiques : aucune une fois sur deux.
Trimestres enfants_publics() {
    return Trimestres{*rc::gen::inRange(0, 2) == 0 ? 0 : *rc::gen::inRange<std::int32_t>(1, 25)};
}

/// Début d'activité et trimestres de 2023, sans lien avec la carrière : la liquidation n'en suppose
/// aucun. Les tirages qui atteignent souvent ces règles sont dans test_carriere_longue.cpp.
void carriere_longue_quelconque(Lot& lot) {
    lot.debut_activite.back() = *rc::gen::element<std::optional<DebutAvant>>(
        std::nullopt, std::nullopt, DebutAvant::Ans16, DebutAvant::Ans18, DebutAvant::Ans20, DebutAvant::Ans21);
    if (*rc::gen::inRange(0, 2) == 0) {
        lot.annee_2023.back() = TrimestresAnnee{Trimestres{*rc::gen::inRange<std::int32_t>(0, 9)},
                                                Trimestres{*rc::gen::inRange<std::int32_t>(0, 5)}};
    }
    // Inapte ou invalide : une personne sur quatre ; absent, puis faux, valent « non ».
    lot.inapte.back() = *rc::gen::element<std::optional<bool>>(std::nullopt, std::nullopt, false, true);
}

/// Trimestres d'autres régimes : la moitié des personnes n'en a aucun. Le compte d'une année
/// peut alors dépasser quatre trimestres, tous régimes.
Lot lot_quelconque() {
    Lot lot;
    const auto n = *rc::gen::inRange<std::size_t>(1, 9);
    for (std::size_t i = 0; i < n; ++i) {
        const bool polypensionnee = *rc::gen::inRange(0, 2) == 0;
        const auto autres = [&] { return polypensionnee ? *rc::gen::inRange<std::int32_t>(0, 5) : 0; };
        // Une personne sur deux a des trimestres de parent au foyer, une année sur trois.
        const bool au_foyer = *rc::gen::inRange(0, 2) == 0;
        const auto parent = [&] {
            return au_foyer && *rc::gen::inRange(0, 3) == 0 ? *rc::gen::inRange<std::int32_t>(1, 5) : 0;
        };
        // Une personne sur quatre dans la zone de la surcote parentale : née de 1964 à
        // 1966 (âge d'ouverture de 62 ans et 9 mois à 63 ans et 6 mois, dont 63 ans
        // juste), carrière complète, effet de 62 à 66 ans. Rare dans le tirage général.
        if (*rc::gen::inRange(0, 4) == 0) {
            const Date ne = date_quelconque(1964, 1966);
            const int an = static_cast<int>(year_month_day{ne}.year());
            const Date e = date(an + *rc::gen::inRange(62, 67), static_cast<unsigned>(*rc::gen::inRange(1, 13)), 1);
            // Une fois sur quatre, mort dans les cinq ans qui précèdent l'effet : surcote
            // arrêtée en cours de compte.
            const std::optional<Date> mort =
                *rc::gen::inRange(0, 4) == 0 ? std::optional<Date>{e - days{*rc::gen::inRange(1, 5 * 365)}}
                                             : std::nullopt;
            lot.personne(ne, e, Trimestres{*rc::gen::inRange<std::int32_t>(0, 25)},
                         NombreEnfants{*rc::gen::inRange<std::int32_t>(0, 3)},
                         NombreEnfants{*rc::gen::inRange<std::int32_t>(0, 6)}, mort, enfants_publics());
            carriere_longue_quelconque(lot);
            const int fin = static_cast<int>(year_month_day{e}.year());
            for (int a = an + *rc::gen::inRange(18, 24); a <= fin; ++a) {
                // Une année sur deux d'une polypensionnée est entièrement publique.
                if (polypensionnee && *rc::gen::inRange(0, 2) == 0) {
                    lot.ligne(a, 0, 0, 0, *rc::gen::inRange<std::int32_t>(1, 5));
                    continue;
                }
                lot.ligne(a, *rc::gen::inRange<std::int64_t>(1'000'000, 5'000'000), *rc::gen::inRange(3, 5), 0,
                          autres(), parent());
            }
            continue;
        }
        // Une fois sur trois, une génération d'avant 1958 et un effet de 1983 à 2024 : règles de
        // chaque période. Une fois sur quatre alors, l'effet est à l'un des changements de règle.
        const bool historique = *rc::gen::inRange(0, 3) == 0;
        const Date naissance = historique ? date_quelconque(1915, 1958) : date_quelconque(1925, 2035);
        const year_month_day yn{naissance};
        // Effet de 55 à 75 ans, au 1er du mois neuf fois sur dix.
        Date e0 = sys_days{yn} + days{*rc::gen::inRange(55 * 365, 75 * 365)};
        if (historique && *rc::gen::inRange(0, 4) == 0) {
            e0 = *rc::gen::element(date(1993, 12, 1), date(1994, 1, 1), date(2002, 12, 1), date(2003, 1, 1),
                                   date(2003, 12, 1), date(2004, 1, 1), date(2006, 12, 1), date(2007, 1, 1),
                                   date(2008, 12, 1), date(2009, 1, 1), date(2009, 4, 1), date(2011, 7, 1));
        }
        const year_month_day ye{e0};
        const Date effet =
            *rc::gen::inRange(0, 10) == 0 ? e0 : sys_days{ye.year() / ye.month() / day{1}};
        // Enfants : 0, 1, 2, 3 ou plus, un nombre d'enfants eus et un total de
        // trimestres indépendants (la liquidation ne suppose aucun lien entre eux). Une fois sur six,
        // l'effet est ramené au mois d'août ou de septembre 2026 (24 ou 23 ans).
        const NombreEnfants nombre{*rc::gen::inRange<std::int32_t>(0, 5)};
        const NombreEnfants eus{*rc::gen::inRange<std::int32_t>(0, 6)};
        const Trimestres enfants{*rc::gen::inRange<std::int32_t>(0, 41)};
        const Date effet_retenu =
            *rc::gen::inRange(0, 6) == 0 ? date(2026, *rc::gen::element(8U, 9U), 1) : effet;
        // Une personne sur quatre est morte sans pension : le décès, de 30 ans à un an après
        // l'effet, ne suit aucun ordre (la liquidation n'en suppose pas).
        const std::optional<Date> mort =
            *rc::gen::inRange(0, 4) == 0
                ? std::optional<Date>{effet_retenu - days{*rc::gen::inRange(-365, 30 * 365)}}
                : std::nullopt;
        lot.personne(naissance, effet_retenu, enfants, nombre, eus, mort, enfants_publics());
        carriere_longue_quelconque(lot);
        // Carrière de 0 à 50 lignes, de 16 ans à l'année suivant l'effet ; quelques
        // années très anciennes (avant 1948, ou absentes de la table).
        const int debut = static_cast<int>(yn.year()) + *rc::gen::inRange(16, 31);
        const int fin = static_cast<int>(year_month_day{effet}.year()) + 1;
        const int lignes = *rc::gen::inRange(0, 51);
        for (int k = 0; k < lignes; ++k) {
            const int a = *rc::gen::inRange(0, 40) == 0 ? *rc::gen::inRange(1925, 1950)
                                                         : *rc::gen::inRange(std::min(debut, fin), fin + 1);
            const std::int64_t cents =
                *rc::gen::inRange(0, 4) == 0 ? 0 : *rc::gen::inRange<std::int64_t>(0, 10'000'001);
            lot.ligne(a, cents, *rc::gen::inRange(0, 5), *rc::gen::inRange(0, 5), autres(), parent());
        }
    }
    return lot;
}

}  // namespace

TEST_CASE("backend natif : liquidation = Catala, entrées et leviers aléatoires", "[fast][legislation]") {
    const bool ok = rc::check("NativeBackend::liquidation_rg = CatalaBackend::liquidation_rg", [] {
        const ReformeRg reforme = leviers_quelconques();
        const Lot lot = lot_quelconque();
        const CatalaBackend catala{baremes_varies(), reforme};
        const NativeBackend natif{baremes_varies(), reforme};
        const std::string diff = compare(lot, liquide(catala, lot), liquide(natif, lot));
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
    });
    CHECK(ok);
}

TEST_CASE("backend natif : liquidation = Catala sur 20 000 tirages, règles de chaque période",
          "[slow][legislation][historique]") {
    // Mêmes tirages que ci-dessus, 1 à 8 personnes par lot. `periodes` : pensions liquidées par date d'effet.
    const std::size_t tirages = testing::slow_test_size(20'000);
    std::size_t personnes = 0;
    std::array<std::size_t, 6> periodes{};
    rc::detail::TestParams parametres;
    parametres.seed = 1'983;
    parametres.maxSuccess = static_cast<int>(tirages / 2);  // 2,7 personnes par lot
    parametres.disableShrinking = true;
    const auto resultat = rc::detail::checkTestable(
        [&] {
            const ReformeRg reforme = leviers_quelconques();
            const Lot lot = lot_quelconque();
            const Sorties natif = liquide(NativeBackend{baremes_varies(), reforme}, lot);
            const std::string diff = compare(lot, liquide(CatalaBackend{baremes_varies(), reforme}, lot), natif);
            if (!diff.empty()) {
                RC_FAIL(diff);
            }
            personnes += lot.person.size();
            for (std::size_t i = 0; i < lot.person.size(); ++i) {
                if (natif.sam[i] >= Cents{0} && natif.statut[i] == StatutLiquidation::Liquidee) {
                    const std::array bornes{date(1994, 1, 1), date(2004, 1, 1), date(2009, 1, 1), date(2012, 1, 1),
                                            date(2023, 9, 1)};
                    ++periodes[static_cast<std::size_t>(std::ranges::upper_bound(bornes, lot.effet[i]) - bornes.begin())];
                }
            }
        },
        rc::detail::TestMetadata{"liquidation_rg, 20 000 tirages", "liquidation_rg, 20 000 tirages"}, parametres);
    rc::detail::printResultMessage(resultat, std::cerr);
    CHECK(resultat.is<rc::detail::SuccessResult>());
    CHECK(personnes >= tirages);
    INFO("pensions liquidées avant 1994, 2004, 2009, 2012, septembre 2023, puis ensuite : "
         << periodes[0] << ", " << periodes[1] << ", " << periodes[2] << ", " << periodes[3] << ", " << periodes[4] << ", "
         << periodes[5]);
    CHECK(std::ranges::min(periodes) > tirages / 200);
}

TEST_CASE("backend natif : départ d'un inapte ou d'un ex-invalide = Catala", "[fast][legislation][inaptitude]") {
    // Grille serrée : nés de 1950 à 1974, chaque effet de 59 ans et 10 mois à 65 ans et 2 mois, de part et
    // d'autre du 1er septembre 2023. Un âge légal relevé ou abaissé ne change rien après cette date, sauf en
    // dessous de 62 ans.
    ReformeRg releve;
    releve.decalage_age_ouverture_droits = months{12};
    ReformeRg abaisse;
    abaisse.decalage_age_ouverture_droits = months{-36};
    std::size_t avant_l_age_legal = 0;
    for (const ReformeRg& reforme : {ReformeRg{}, releve, abaisse}) {
        Lot lot;
        for (int an = 1950; an < 1975; ++an) {
            for (const Date ne : {date(an, 1, 1), sys_days{year{an} / February / last}, date(an, 10, 20)}) {
                const year_month_day n{ne};
                for (int m = 59 * 12 + 10; m <= 65 * 12 + 2; ++m) {
                    const year_month_day e = n.year() / n.month() / day{1} + months{m};
                    for (const std::optional<bool>& inapte : {std::optional<bool>{true}, std::optional<bool>{}}) {
                        lot.personne(ne, sys_days{e});
                        lot.inapte.back() = inapte;
                        for (int a = an + 30; a < static_cast<int>(e.year()); a += 3) {
                            lot.ligne(a, 2'000'000, 4, 0);
                        }
                    }
                }
            }
        }
        const Sorties c = liquide(CatalaBackend{baremes_varies(), reforme}, lot);
        const Sorties n = liquide(NativeBackend{baremes_varies(), reforme}, lot);
        CHECK(compare(lot, c, n).empty());
        std::vector<unsigned char> echec(lot.person.size(), 0);  // barèmes troués, exprès (baremes_varies)
        if (!n.status) {
            for (const LegislationFailure& f : n.status.error()) {
                echec[f.person.value()] = 1;
            }
        }
        for (std::size_t i = 0; i + 1 < lot.person.size(); i += 2) {
            if (echec[i] != 0 || echec[i + 1] != 0) {
                continue;
            }
            // L'inapte a toujours le droit au moins aussi tôt que l'autre, et jamais de décote.
            if (n.ouverture[i] > n.ouverture[i + 1]) {
                FAIL_CHECK("né le " << lot.naissance[i] << ", effet " << lot.effet[i]);
            }
            if (n.statut[i] == StatutLiquidation::Liquidee) {
                CHECK(n.decote[i] == Trimestres{0});
                avant_l_age_legal += n.statut[i + 1] == StatutLiquidation::DroitNonOuvert ? 1U : 0U;
            }
        }
    }
    CHECK(avant_l_age_legal > 200);
}

TEST_CASE("backend natif : échecs dans l'ordre de Catala", "[fast][legislation]") {
    // Une ligne par cause, et une ligne saine entre chacune.
    ReformeRg r;
    r.decalage_duree_requise = Trimestres{-172};  // nés à partir de 1966 : durée requise nulle
    Lot lot;
    lot.personne(date(1960, 3, 10), date(2024, 5, 1));  // saine (durée 168)
    lot.ligne(2000, 3'000'000, 4, 0);
    lot.personne(date(1960, 3, 10), date(2120, 5, 1));  // aucune table : MissingBareme
    lot.personne(date(1960, 3, 10), date(2024, 5, 2));  // pas un 1er du mois : AssertionFailed
    lot.personne(date(1960, 3, 10), date(2024, 5, 2));  // barème manquant ET jour : MissingBareme d'abord
    lot.ligne(1925, 100, 4, 0);
    lot.personne(date(1970, 3, 10), date(2034, 5, 1));  // durée requise nulle : DivisionByZero
    lot.personne(date(1970, 3, 10), date(2034, 5, 2));  // durée nulle ET jour : DivisionByZero d'abord
    const CatalaBackend catala{baremes_varies(), r};
    const NativeBackend natif{baremes_varies(), r};
    const Sorties c = liquide(catala, lot);
    const Sorties n = liquide(natif, lot);
    REQUIRE_FALSE(c.status.has_value());
    CHECK(c.status.error() == std::vector<LegislationFailure>{{PersonId{1}, LegislationError::MissingBareme},
                                                              {PersonId{2}, LegislationError::AssertionFailed},
                                                              {PersonId{3}, LegislationError::MissingBareme},
                                                              {PersonId{4}, LegislationError::DivisionByZero},
                                                              {PersonId{5}, LegislationError::DivisionByZero}});
    CHECK(compare(lot, c, n).empty());

    SECTION("lot mal formé : SizeMismatch une seule fois") {
        Lot faux = lot;
        faux.offsets.back() += 1;
        const Sorties fc = liquide(catala, faux);
        const Sorties fn = liquide(natif, faux);
        REQUIRE_FALSE(fn.status.has_value());
        CHECK(fn.status.error() ==
              std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
        CHECK(fc.status.error() == fn.status.error());
    }
}

TEMPLATE_TEST_CASE("âge d'ouverture abaissé : multiple négatif de 12 mois (dates_calc.c corrigé)",
                   "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Né le 30 juin 1950, âge de 60 ans, décalage de −29 mois : le runtime C de
    // Catala calcule 2010-06-30 puis 5 − 29 = −24 mois et, sans le correctif de
    // cmake/catala_dates_patch.cmake, obtient la date « 2007-13-30 », affichée
    // 2008-01-30 mais comparée comme antérieure à 2008-01-01 : droit ouvert dès
    // janvier 2008 et un trimestre de surcote de trop pour 2004. L'interpréteur
    // Catala et le backend natif donnent l'ouverture au 30 janvier 2008.
    ReformeRg r;
    r.decalage_age_ouverture_droits = months{-29};
    Lot lot;
    lot.personne(date(1950, 6, 30), date(2008, 1, 1));  // la veille de l'âge : droit non ouvert
    lot.ligne(2007, 3'000'000, 4, 0);
    lot.personne(date(1950, 6, 30), date(2008, 2, 1));  // âge atteint
    lot.ligne(2007, 3'000'000, 4, 0);
    // Surcote : ouverture le 12 janvier 2004 (né le 12 juin 1946), effet en 2010.
    // Le premier trimestre de 2004 commence avant l'ouverture : 3 trimestres en
    // 2004, pas 4.
    lot.personne(date(1946, 6, 12), date(2010, 1, 1));
    lot.ligne(2004, 3'000'000, 4, 0);
    for (int a = 1968; a < 2004; ++a) {
        lot.ligne(a, 3'000'000, 4, 0);
    }
    const Sorties s = liquide(TestType{baremes_varies(), r}, lot);
    REQUIRE(s.status.has_value());
    CHECK(s.ouverture[0] == date(2008, 1, 30));
    CHECK(s.statut[0] == StatutLiquidation::DroitNonOuvert);
    CHECK(s.statut[1] == StatutLiquidation::Liquidee);
    CHECK(s.ouverture[2] == date(2004, 1, 12));
    CHECK(s.statut[2] == StatutLiquidation::Liquidee);
    // Surcote visible si la durée excède largement la durée requise : 37 lignes
    // × 4 = 148 trimestres, requis 160 − 30 = 130,
    // excédent 18. Surcote potentielle : avril, juillet et octobre 2004 = 3 (les
    // années antérieures précèdent l'ouverture). Sans le correctif : 4.
    ReformeRg r2 = r;
    r2.decalage_duree_requise = Trimestres{-30};
    const Sorties s2 = liquide(TestType{baremes_varies(), r2}, lot);
    REQUIRE(s2.status.has_value());
    CHECK(s2.duree[2] == Trimestres{148});
    CHECK(s2.requise[2] == Trimestres{130});
    CHECK(s2.surcote[2] == Trimestres{3});
}

TEST_CASE("backend natif : revalorisation des pensions = Catala", "[fast][legislation]") {
    // Coefficients de 0,85 à 1,15 et sous-indexation quelconque, coefficient appliqué négatif
    // compris ; montants choisis pour tomber une fois sur trois sur une égalité d'arrondi.
    const bool ok = rc::check("NativeBackend::service_rg = CatalaBackend::service_rg", [] {
        BaremesRg b;
        const Coefficient coefficient{*rc::gen::weightedOneOf<std::int32_t>(
            {{6, rc::gen::inRange<std::int32_t>(850, 1'151)}, {1, rc::gen::inRange<std::int32_t>(-1, 2)}})};
        // Une fois sur deux, des revalorisations en cours d'année, au millième ou plus fines ; celle
        // d'avril 2028 est hors de la période.
        if (*rc::gen::inRange(0, 2) == 0) {
            b.revalorisation_pensions = {{date(2028, 4, 1), Taux{150'000}}, {date(2029, 1, 1), Taux{120'000}}};
            for (const unsigned mois : {4U, 7U, 10U}) {
                if (*rc::gen::inRange(0, 2) == 0) {
                    b.revalorisation_pensions.push_back(
                        {date(2029, mois, 1), Taux{*rc::gen::inRange<std::int32_t>(98'000, 107'000)}});
                }
            }
        }
        b.revalorisation_pensions.push_back({date(2030, 1, 1), Taux{100 * coefficient.value()}});
        // Série des pensions publiques, absente une fois sur huit.
        if (*rc::gen::inRange(0, 8) != 0) {
            b.revalorisation_pensions_publiques = {
                {date(2029, 7, 1), Taux{*rc::gen::inRange<std::int32_t>(98'000, 107'000)}}, {date(2030, 1, 1), Taux{101'500}}};
        }
        ReformeRg r;
        r.sous_indexation = parfois<Taux>(rc::gen::inRange<std::int32_t>(-5'000, 150'001));
        std::vector<PersonId> person;
        std::vector<Cents> avant;
        std::vector<Date> effet;
        std::vector<SerieRevalorisation> serie;
        const auto n = *rc::gen::inRange<std::size_t>(0, 20);
        for (std::size_t i = 0; i < n; ++i) {
            person.emplace_back(static_cast<std::uint32_t>(i));
            const std::int64_t m = *rc::gen::inRange<std::int64_t>(0, 1'000'000);
            avant.emplace_back(*rc::gen::inRange(0, 3) == 0 ? m / 500 * 500 : m);
            effet.push_back(date_quelconque(2028, 2031));
            serie.push_back(*rc::gen::element(SerieRevalorisation::RegimeGeneral, SerieRevalorisation::FonctionPublique));
        }
        if (n > 0 && *rc::gen::inRange(0, 8) == 0) {
            avant.back() = *rc::gen::element(Cents{-1}, Cents{4'000'000'000'000'000'000}, Cents{20'000'000'000'000});
        }
        if (n > 1) {  // la veille, et le jour de la revalorisation
            effet[0] = date(2029, 12, 31);
            effet[1] = date(2030, 1, 1);
        }
        const auto service = [&](const auto& backend, Year annee) {
            std::vector<Cents> apres(n, Cents{-7});
            const BatchResult res = backend.service_rg(annee, ServiceRgIn{person, avant, effet, {}, serie}, ServiceRgOut{apres});
            for (const LegislationFailure& f : res ? std::vector<LegislationFailure>{} : res.error()) {
                if (f.person.is_valid()) {
                    apres[f.person.value()] = Cents{-9};  // sortie indéterminée
                }
            }
            return std::pair{res, apres};
        };
        const CatalaBackend catala{b, r};
        const NativeBackend natif{b, r};
        RC_ASSERT(service(catala, 2030y) == service(natif, 2030y));
        RC_ASSERT(service(catala, 2031y) == service(natif, 2031y));  // barème absent
    });
    CHECK(ok);
}

TEST_CASE("backend natif : acquisition annuelle = Catala", "[fast][legislation]") {
    // Barème et leviers quelconques, avec ou sans seuil publié (avant 2014) ; salaires tirés une fois sur
    // deux à un centime près d'un multiple du seuil, avec ou sans l'assiette de l'AVPF, ou du plafond. Un
    // lot sur huit contient une ligne ou un barème hors du domaine de la règle : les deux backends
    // échouent alors pour les mêmes personnes, et rendent les mêmes lignes ailleurs.
    std::array<std::size_t, 8> vus{};  // branches atteintes, sur l'ensemble des lots
    const bool ok = rc::check("NativeBackend::acquisition_rg = CatalaBackend::acquisition_rg", [&] {
        const bool anormal = *rc::gen::inRange(0, 8) == 0;
        const auto parfois_anormal = [&](auto normal, auto... autres) {
            return anormal && *rc::gen::inRange(0, 3) == 0 ? *rc::gen::element(autres...) : normal;
        };
        ValeursAnnuellesRg v{};
        v.annee = 2030y;
        v.smic_horaire_1er_janvier =
            parfois_anormal(Cents{*rc::gen::inRange<std::int64_t>(1, 2'000)}, Cents{0}, Cents{-3});
        v.plafond_annuel = parfois_anormal(Cents{*rc::gen::inRange<std::int64_t>(1, 6'000'000)}, Cents{0}, Cents{-1});
        if (*rc::gen::inRange(0, 2) == 0) {
            v.salaire_validant_un_trimestre =
                parfois_anormal(Cents{*rc::gen::inRange<std::int64_t>(1, 300'000)}, Cents{0}, Cents{-1});
        }
        v.assiette_avpf_mensuelle = parfois_anormal(
            Cents{*rc::gen::inRange(0, 4) == 0 ? 0 : *rc::gen::inRange<std::int64_t>(1, 250'000)}, Cents{-1});
        ReformeRg r;
        if (*rc::gen::inRange(0, 3) == 0) {
            r.heures_smic_par_trimestre = parfois_anormal(hours{*rc::gen::inRange(1, 400)}, hours{0}, hours{-1});
            r.jours_chomage_par_trimestre = parfois_anormal(Jours{*rc::gen::inRange(1, 120)}, Jours{0}, Jours{-5});
            r.trimestres_max_par_annee = parfois_anormal(Trimestres{*rc::gen::inRange(0, 7)}, Trimestres{-1});
        }
        const std::int64_t seuil =
            v.salaire_validant_un_trimestre
                ? v.salaire_validant_un_trimestre->value()
                : v.smic_horaire_1er_janvier.value() * r.heures_smic_par_trimestre.value_or(hours{150}).count();
        BaremesRg b;
        b.annuel.push_back(v);

        const auto n = *rc::gen::inRange<std::size_t>(0, 60);
        const bool avec_avpf = *rc::gen::inRange(0, 4) != 0;
        std::vector<PersonId> person;
        std::vector<Cents> salaire;
        std::vector<Jours> chomage;
        std::vector<Trimestres> arret;
        std::vector<months> avpf;
        const bool avec_invalidite = *rc::gen::inRange(0, 3) != 0;
        std::vector<Trimestres> invalidite;
        for (std::size_t i = 0; i < n; ++i) {
            person.emplace_back(static_cast<PersonId::rep>(i));
            invalidite.emplace_back(parfois_anormal(*rc::gen::inRange(0, 5), -1, 5));
            // Un lot sans assiette n'a pas de mois d'AVPF : une assertion de la règle, vérifiée plus bas.
            const int m = v.assiette_avpf_mensuelle > Cents{0} && *rc::gen::inRange(0, 2) == 0 ? *rc::gen::inRange(0, 13) : 0;
            avpf.emplace_back(parfois_anormal(m, -1, 13));
            const std::int64_t assiette = avec_avpf ? v.assiette_avpf_mensuelle.value() * m : 0;
            const std::int64_t pres = *rc::gen::inRange<std::int64_t>(-1, 2);
            const std::int64_t k = *rc::gen::inRange<std::int64_t>(0, 6);
            const std::int64_t w = *rc::gen::weightedOneOf<std::int64_t>(
                {{3, rc::gen::inRange<std::int64_t>(0, 8'000'000)}, {1, rc::gen::just(std::int64_t{0})},
                 {2, rc::gen::just(k * seuil + pres)}, {1, rc::gen::just(k * seuil - assiette + pres)},
                 {1, rc::gen::just(v.plafond_annuel.value() - assiette + pres)}});
            salaire.emplace_back(parfois_anormal(std::max<std::int64_t>(0, w), std::int64_t{-1},
                                                 std::int64_t{4'000'000'000'000'000'000}));
            chomage.emplace_back(parfois_anormal(*rc::gen::inRange(0, 367), -1));
            arret.emplace_back(parfois_anormal(*rc::gen::inRange(0, 5), -1, 5));
        }
        struct Resultat {
            BatchResult statut;
            std::vector<Cents> porte;
            std::vector<Trimestres> cotises, assimiles, parents;
            bool operator==(const Resultat&) const = default;
        };
        const auto acquerir = [&](const auto& backend, Year annee) {
            Resultat x{{}, std::vector<Cents>(n, Cents{-7}), std::vector<Trimestres>(n, Trimestres{-7}),
                       std::vector<Trimestres>(n, Trimestres{-7}),
                       std::vector<Trimestres>(avec_avpf ? n : 0, Trimestres{-7})};
            AcquisitionRgIn in{person, salaire, chomage, arret, {}};
            if (avec_avpf) {
                in.mois_avpf = avpf;
            }
            if (avec_invalidite) {
                in.trimestres_invalidite = invalidite;
            }
            x.statut = backend.acquisition_rg(annee, in, AcquisitionRgOut{x.porte, x.cotises, x.assimiles, x.parents});
            for (const LegislationFailure& f : x.statut ? std::vector<LegislationFailure>{} : x.statut.error()) {
                if (f.person.is_valid()) {  // sorties indéterminées
                    const std::size_t i = f.person.value();
                    x.porte[i] = Cents{-9};
                    x.cotises[i] = x.assimiles[i] = Trimestres{-9};
                    if (avec_avpf) {
                        x.parents[i] = Trimestres{-9};
                    }
                }
            }
            return x;
        };
        const CatalaBackend catala{b, r};
        const NativeBackend natif{b, r};
        const Resultat attendu = acquerir(catala, 2030y);
        RC_ASSERT(acquerir(natif, 2030y) == attendu);
        RC_ASSERT(acquerir(natif, 2031y) == acquerir(catala, 2031y));  // barème absent
        vus[0] += attendu.statut ? 0U : 1U;
        for (std::size_t i = 0; attendu.statut && i < n; ++i) {
            vus[1] += attendu.porte[i] == v.plafond_annuel ? 1U : 0U;
            vus[2] += attendu.porte[i] < v.plafond_annuel ? 1U : 0U;
            vus[3] += avec_avpf && attendu.parents[i] > Trimestres{0} ? 1U : 0U;
            vus[4] += attendu.assimiles[i] > Trimestres{0} ? 1U : 0U;
            vus[5] += attendu.cotises[i] > Trimestres{0} && attendu.assimiles[i] > Trimestres{0} ? 1U : 0U;
            vus[6] += arret[i] < Trimestres{4} && attendu.cotises[i] == arret[i] ? 1U : 0U;
            vus[7] += avec_avpf && attendu.parents[i] > Trimestres{0} && attendu.cotises[i] > Trimestres{0} ? 1U : 0U;
        }
    });
    CHECK(ok);
    for (const std::size_t k : vus) {
        CHECK(k > 0);
    }

    // Des mois d'AVPF, et aucune assiette au barème : la règle refuse, même pour une ligne par ailleurs
    // ordinaire.
    ValeursAnnuellesRg v{};
    v.annee = 2030y;
    v.smic_horaire_1er_janvier = Cents{1'200};
    v.plafond_annuel = Cents{4'000'000};
    BaremesRg b;
    b.annuel.push_back(v);
    const std::vector<PersonId> person{PersonId{0}};
    const std::vector<Cents> salaire{Cents{2'000'000}};
    const std::vector<Jours> chomage{Jours{0}};
    const std::vector<Trimestres> arret{Trimestres{4}};
    const std::vector<months> avpf{months{3}};
    const auto echec = [&](const auto& backend) {
        std::vector<Cents> porte(1);
        std::vector<Trimestres> cotises(1), assimiles(1), parents(1);
        const BatchResult r = backend.acquisition_rg(2030y, {person, salaire, chomage, arret, avpf},
                                                     AcquisitionRgOut{porte, cotises, assimiles, parents});
        REQUIRE(!r.has_value());
        return r.error();
    };
    CHECK(echec(NativeBackend{b}) == echec(CatalaBackend{b}));
}

TEST_CASE("backend natif : tri avant le minimum contributif = Catala", "[fast][legislation]") {
    // Pensions au centime près du montant majoré mensuel, avec ou sans décote, effets de part et d'autre de 2009,
    // 2012 et du début des barèmes, leviers sur les montants, lignes hors du domaine : mêmes compléments, et mêmes
    // échecs pour les mêmes personnes.
    std::array<std::size_t, 5> vus{};  // triées pour leur décote, pour leur montant, calculées, échecs, leviers
    const bool ok = rc::check("NativeBackend::minimum_rg = CatalaBackend::minimum_rg", [&] {
        BaremesRg b;
        const std::int64_t simple = *rc::gen::inRange<std::int64_t>(1, 900'000);
        const std::int64_t majore = simple + *rc::gen::inRange<std::int64_t>(0, 200'000);
        b.minimum_contributif.push_back({.effet = Date{sys_days{2005y / 1 / 1}}, .simple = Cents{simple}, .majore = Cents{majore}});
        // Un plafond publié trop tôt ne compte pas avant 2012.
        b.minimum_contributif_plafond.push_back({Date{sys_days{year{*rc::gen::element(2005, 2012)} / 1 / 1}}, Cents{*rc::gen::inRange<std::int64_t>(50'000, 250'000)}});
        ReformeRg r;
        const bool levier = *rc::gen::inRange(0, 2) == 0;
        if (levier) {
            (*rc::gen::inRange(0, 4) == 0 ? r.coefficient_minimum_simple : r.coefficient_minimum_majore) =
                Taux{*rc::gen::inRange(100'000, 250'000)};
        }
        const auto n = *rc::gen::element<std::size_t>(0, 1, 60, 120, 120);
        const bool anormal = *rc::gen::inRange(0, 4) == 0;
        std::vector<PersonId> person;
        std::vector<Date> effet;
        std::array<std::vector<Cents>, 8> euros;  // base, surcote, complémentaire, publique ×4, rente
        std::array<std::vector<Trimestres>, 6> durees;  // décote, assurance, tous, proratisation, cotisés ×2
        std::vector<NombreEnfants> enfants;
        for (std::size_t i = 0; i < n; ++i) {
            person.emplace_back(static_cast<PersonId::rep>(i));
            effet.emplace_back(sys_days{year{*rc::gen::inRange(2004, 2016)} / month{*rc::gen::element(1U, 4U, 12U)} / 1});
            for (std::size_t c = 0; c < euros.size(); ++c) {
                if (c == 0) {  // une fois sur quatre quelconque ; sinon autour du seuil, ou au-dessus sous un levier
                    const std::int64_t ecart = *rc::gen::oneOf(
                        rc::gen::inRange<std::int64_t>((simple - majore) / 12 - 2, 3), rc::gen::inRange<std::int64_t>(-2, 3),
                        rc::gen::inRange<std::int64_t>(0, levier ? 3 + majore / 60 : 3));
                    euros[c].emplace_back(*rc::gen::inRange(0, 4) == 0 ? *rc::gen::inRange<std::int64_t>(0, 150'000)
                                                                       : std::max<std::int64_t>(0, majore / 12 + ecart));
                } else {
                    euros[c].emplace_back(
                        *rc::gen::weightedElement<std::int64_t>({{12, 0}, {2, 12'345}, {1, 90'000}}));
                }
            }
            const int cotises = *rc::gen::weightedOneOf<int>({{1, rc::gen::inRange(0, 120)}, {2, rc::gen::inRange(120, 180)}});
            const int assurance = cotises + *rc::gen::inRange(0, 60);
            durees[0].emplace_back(*rc::gen::element(0, 0, 0, 1, 12));
            durees[1].emplace_back(assurance);
            durees[2].emplace_back(assurance + *rc::gen::element(0, 0, 30));
            durees[3].emplace_back(*rc::gen::inRange(150, 173));
            durees[4].emplace_back(cotises);
            durees[5].emplace_back(cotises + *rc::gen::element(0, 0, 30));
            enfants.emplace_back(*rc::gen::inRange(0, 5));
            if (anormal && *rc::gen::inRange(0, 4) == 0) {
                switch (*rc::gen::inRange(0, 4)) {
                    case 0: euros[*rc::gen::inRange<std::size_t>(0, 8)].back() = Cents{-1}; break;
                    case 1: durees[3].back() = Trimestres{0}; break;
                    case 2: durees[*rc::gen::element<std::size_t>(0, 4)].back() = Trimestres{-1}; break;
                    default: durees[2].back() = durees[1].back() - Trimestres{1}; break;
                }
            }
        }
        const MinimumRgIn in{.person = person,
                             .date_effet = effet,
                             .pension_base = euros[0],
                             .pension_complementaire = euros[2],
                             .pension_publique = euros[3],
                             .pension_publique_base = euros[4],
                             .surcote_publique = euros[5],
                             .complement_minimum_garanti = euros[6],
                             .rente_additionnelle = euros[7],
                             .trimestres_decote = durees[0],
                             .duree_assurance = durees[1],
                             .duree_tous_regimes = durees[2],
                             .duree_proratisation = durees[3],
                             .trimestres_cotises = durees[4],
                             .trimestres_cotises_tous_regimes = durees[5],
                             .nombre_enfants_eus = enfants,
                             .surcote = *rc::gen::inRange(0, 2) == 0 ? std::span<const Cents>{euros[1]} : std::span<const Cents>{}};
        const auto calculer = [&](const auto& backend) {
            std::vector<Cents> complement(n, Cents{-7});
            std::vector<Cents> servi(n, Cents{-7});
            const BatchResult statut = backend.minimum_rg(in, MinimumRgOut{complement, servi});
            for (const LegislationFailure& f : statut ? std::vector<LegislationFailure>{} : statut.error()) {
                complement[f.person.value()] = servi[f.person.value()] = Cents{-9};  // sorties indéterminées
            }
            return std::tuple{statut, complement, servi};
        };
        const auto attendu = calculer(CatalaBackend{b, r});
        RC_ASSERT(calculer(NativeBackend{b, r}) == attendu);
        for (std::size_t i = 0; i < n; ++i) {
            const Cents c = std::get<1>(attendu)[i];
            const bool recent = effet[i] >= Date{sys_days{2012y / 1 / 1}};
            vus[0] += recent && c == Cents{0} && durees[0][i] > Trimestres{0} ? 1U : 0U;
            vus[1] += recent && c == Cents{0} && durees[0][i] == Trimestres{0} && euros[0][i].value() * 12 >= majore ? 1U : 0U;
            vus[2] += c > Cents{0} ? 1U : 0U;
            vus[3] += c == Cents{-9} ? 1U : 0U;
            vus[4] += levier && c > Cents{0} && euros[0][i].value() * 12 >= majore ? 1U : 0U;
        }
    });
    CHECK(ok);
    for (std::size_t k = 0; k < vus.size(); ++k) {
        INFO("branche " << k);
        CHECK(vus[k] > 20);
    }
}

TEST_CASE("backend natif : années sans salaire dans le salaire moyen", "[fast][legislation]") {
    // Une année cotisée sans salaire compte parmi les meilleures années, pour zéro. Le natif ne la trie
    // pas : le résultat doit rester celui de Catala, même avec un salaire négatif, qui passe après elle.
    for (const std::int64_t dernier : {std::int64_t{3'000'000}, std::int64_t{0}, std::int64_t{-500'000}}) {
        for (const int zeros : {0, 1, 24, 25, 30, 45}) {
            CAPTURE(dernier, zeros);
            Lot lot;
            lot.personne(date(1955, 3, 10), date(2022, 5, 1));
            int a = 1975;
            for (int k = 0; k < zeros; ++k) {
                lot.ligne(a++, 0, 4, 0);
            }
            lot.ligne(a++, 2'000'000, 4, 0);
            lot.ligne(a, dernier, 4, 0);
            const Sorties c = liquide(CatalaBackend{baremes_varies()}, lot);
            const Sorties n = liquide(NativeBackend{baremes_varies()}, lot);
            CHECK(compare(lot, c, n).empty());
            CHECK(c.status.has_value() == n.status.has_value());
        }
    }
}

TEST_CASE("backend natif : repli sur Catala au-delà de 128 bits", "[fast][legislation]") {
    // Salaire porté au compte proche de la limite d'int64 : le salaire revalorisé
    // (centimes × coefficient) ne tient plus dans 64 bits ; Catala, en précision
    // arbitraire, calcule la ligne. Le résultat est le sien.
    Lot lot;
    lot.personne(date(1960, 3, 10), date(2024, 5, 1));
    lot.ligne(2000, 4'000'000'000'000'000'000, 4, 0);
    lot.ligne(2001, 3'000'000, 4, 0);
    lot.personne(date(1960, 3, 10), date(2024, 5, 1));  // ligne ordinaire, calculée en natif
    lot.ligne(2000, 3'000'000, 4, 0);
    const CatalaBackend catala{baremes_varies()};
    const NativeBackend natif{baremes_varies()};
    const Sorties c = liquide(catala, lot);
    const Sorties n = liquide(natif, lot);
    INFO(compare(lot, c, n));
    CHECK(compare(lot, c, n).empty());
    CHECK(c.status.has_value() == n.status.has_value());
}

namespace {

constexpr rng::Seed kSeed{20201};

template <class Legislation>
Population simule(const Population& initial, const Legislation& l) {
    Population pop = initial;
    const EngineParams params;  // l'ordonnanceur en garde une référence
    const AnnualScheduler scheduler = make_annual_scheduler(params, l.context());
    REQUIRE(simulate(pop, scheduler,
                     SimulationOptions{.seed = kSeed, .last_year = 2070y, .validate = ValidateEachYear::No})
                .has_value());
    return pop;
}

ReformeRg aod_plus_1an() {
    ReformeRg r;
    r.decalage_age_ouverture_droits = months{12};
    r.decalage_aod_nes_a_partir_du = date(1965, 1, 1);
    r.decalage_aod_effet_a_partir_du = date(2028, 1, 1);
    return r;
}

}  // namespace

TEST_CASE("backend natif : simulation complète identique au bit près", "[slow][legislation][omp]") {
    // 4 300 foyers (430 sous sanitizers), 2020-2070, rejeu par le backend Catala
    // de référence puis simulation par chacun des deux backends.
    const Population initial = replayed_population(kSeed, slow_test_size(4'300));
    SECTION("droit en vigueur") {
        const TestLegislation catala;
        const NativeTestLegislation natif;
        const Population c = simule(initial, catala);
        const Population n = simule(initial, natif);
        REQUIRE(c.size<Pensions>() > initial.size<Pensions>());
        INFO(first_difference(c, n));
        CHECK(first_difference(c, n).empty());
    }
    SECTION("réforme « âge d'ouverture + 1 an » (tâche 11)") {
        const TestLegislation catala{aod_plus_1an()};
        const NativeTestLegislation natif{aod_plus_1an()};
        const Population c = simule(initial, catala);
        const Population n = simule(initial, natif);
        INFO(first_difference(c, n));
        CHECK(first_difference(c, n).empty());
    }
    SECTION("réforme du traitement de référence : moyenne des 25 meilleures années (J4, tâche 11)") {
        const ReformeFp r{.effet_a_partir_du = date(2028, 1, 1), .annees_traitement_reference = years{25}};
        const TestLegislation catala{{}, test_hypotheses(), {}, {}, r};
        const NativeTestLegislation natif{{}, test_hypotheses(), {}, {}, r};
        const Population c = simule(initial, catala);
        const Population n = simule(initial, natif);
        INFO(first_difference(c, n));
        CHECK(first_difference(c, n).empty());
    }
    SECTION("réforme de l'acquisition Agirc-Arrco : taux et valeur d'achat") {
        ReformeAgircArrco r;
        r.effet_a_partir_du = date(2028, 1, 1);
        r.taux_tranche_1 = Taux{7'000};
        r.taux_tranche_2 = Taux{18'000};
        r.coefficient_valeur_achat = Taux{110'000};
        const TestLegislation catala{{}, test_hypotheses(), r};
        const NativeTestLegislation natif{{}, test_hypotheses(), r};
        const Population c = simule(initial, catala);
        const Population n = simule(initial, natif);
        INFO(first_difference(c, n));
        CHECK(first_difference(c, n).empty());
    }
}
