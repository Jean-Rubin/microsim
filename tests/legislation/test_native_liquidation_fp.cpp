// Liquidation native de la pension publique (J4, tâche 6, SPEC.md § 7.3) : mêmes sorties et
// mêmes échecs que Catala, au bit près (politique de tolérance Q7 : aucun écart).
//
// Entrées aléatoires, avec les barèmes publiés : naissances et effets quelconques, catégories
// des deux côtés du seuil de 17 ans, carrières de un ou plusieurs régimes, enfants, leviers de
// réforme, traitement de référence compris (ReformeFp). Une ligne sur dix sort du domaine ordinaire (valeurs négatives ou démesurées, effet
// hors du 1er du mois) et passe par le repli. Les cas types passent aussi par les deux backends
// (test_liquidation_fp.cpp), et la simulation complète (test_native_backend.cpp).

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace std::chrono;

Date date(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

/// Barèmes publiés, et des coefficients de revalorisation pour les effets de 1990 à 2089, une
/// année sur sept exceptée (MissingBareme). Minimum garanti : une valeur par année, à partir de
/// 1993 (absent avant), autour de la valeur publiée.
const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        r->coefficients.clear();
        for (int y = 1990; y <= 2089; ++y) {
            if (y % 7 == 0) {
                continue;
            }
            std::vector<Coefficient> coef;
            for (int k = 0; k < y - 1930; ++k) {
                coef.emplace_back(500 + (y * 7919 + k * 104'729) % 20'000);
            }
            r->coefficients.push_back(TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1930}, coef});
        }
        r->minimum_garanti.clear();
        for (int y = 1993; y <= 2089; ++y) {
            r->minimum_garanti.push_back(MontantDateRg{date(y, 1, 1), Cents{1'000'000 + (y * 104'729) % 1'200'000}});
        }
        const auto transitions = charger_baremes_transitions(std::filesystem::path{MICROSIM_PARAMS_DIR});
        REQUIRE(transitions.has_value());
        brancher_carrieres_longues(*r, *transitions);
        return *std::move(r);
    }();
    return b;
}

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, effet, cessation;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<Date>> quinze_ans;
    std::vector<std::optional<DebutAvant>> debut_activite;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<Jours> jours, actifs;
    std::vector<Trimestres> bonification, majoration, enfants_rg;
    std::vector<NombreEnfants> eleves;
    std::vector<Cents> traitement;
    std::vector<Jours> derniere;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises, assimiles, services, avpf;
    std::vector<std::uint32_t> offsets_services{0};
    std::vector<Year> annee_services;
    std::vector<Cents> traitement_services;
    std::vector<Jours> jours_services;

    [[nodiscard]] LiquidationFpIn in() const {
        return {person, naissance, effet, deces, cessation, jours, actifs, bonification, majoration, enfants_rg, eleves,
                traitement, derniere, CarriereLongueIn{debut_activite, annee_2023},
                CarriereRg{offsets, annee, salaire, cotises, assimiles, services, avpf},
                TraitementsFp{offsets_services, annee_services, traitement_services, jours_services}, {}, quinze_ans};
    }
};

struct Sorties {
    explicit Sorties(std::size_t n)
        : statut(n), ouverture(n), requise(n), liquidables(n), duree(n), decote(n), surcote(n), pension(n), base(n),
          montant_surcote(n), sans_decote(n), minimum(n), traitement(n) {}
    std::vector<StatutLiquidation> statut;
    std::vector<Date> ouverture;
    std::vector<Trimestres> requise, liquidables, duree, decote, surcote;
    std::vector<Cents> pension, base, montant_surcote, sans_decote, minimum, traitement;
    std::vector<LegislationFailure> echecs;

    [[nodiscard]] LiquidationFpOut out() {
        return {statut, ouverture, requise, liquidables, duree, decote, surcote, pension, base, montant_surcote,
                sans_decote, minimum, traitement};
    }
    /// Une ligne, telle qu'on l'affiche.
    [[nodiscard]] std::string ligne(std::size_t i) const {
        std::ostringstream os;
        os << static_cast<int>(statut[i]) << ' ' << ouverture[i] << ' ' << requise[i].value() << ' '
           << liquidables[i].value() << ' ' << duree[i].value() << ' ' << decote[i].value() << ' '
           << surcote[i].value() << ' ' << pension[i].value() << ' ' << base[i].value() << ' '
           << montant_surcote[i].value() << ' ' << sans_decote[i].value() << ' '
           << minimum[i].value() << ' ' << traitement[i].value();
        return os.str();
    }
};

template <class B>
Sorties liquide(const B& backend, const Lot& lot) {
    Sorties s{lot.person.size()};
    if (const BatchResult r = backend.liquidation_fp(lot.in(), s.out()); !r) {
        s.echecs = r.error();
    }
    return s;
}

/// Vide si les deux backends donnent les mêmes échecs et les mêmes sorties. Une ligne en échec
/// n'a pas de sortie.
std::string compare(const Lot& lot, const Sorties& c, const Sorties& n) {
    std::ostringstream os;
    if (c.echecs != n.echecs) {
        os << "échecs différents : Catala " << c.echecs.size() << ", natif " << n.echecs.size() << '\n';
        return os.str();
    }
    for (std::size_t i = 0; i < lot.person.size(); ++i) {
        const bool echec = std::ranges::contains(c.echecs, lot.person[i], &LegislationFailure::person);
        if (!echec && c.ligne(i) != n.ligne(i)) {
            os << "ligne " << i << " (né " << lot.naissance[i] << ", effet " << lot.effet[i] << ") : Catala "
               << c.ligne(i) << " ; natif " << n.ligne(i) << '\n';
        }
    }
    return os.str();
}

template <class T, class G>
std::optional<T> parfois(G&& gen) {
    return *rc::gen::inRange(0, 3) == 0 ? std::optional<T>{T{*std::forward<G>(gen)}} : std::nullopt;
}

Date date_quelconque(int y_min, int y_max) {
    const int y = *rc::gen::inRange(y_min, y_max + 1);
    const auto m = static_cast<unsigned>(*rc::gen::inRange(1, 13));
    const auto dernier = static_cast<unsigned>(year_month_day_last{year{y}, month_day_last{month{m}}}.day());
    const unsigned d = *rc::gen::inRange(0, 4) == 0 ? dernier : static_cast<unsigned>(*rc::gen::inRange(1, 29));
    return date(y, m, d);
}

ReformeRg leviers_quelconques() {
    ReformeRg r;
    r.decalage_age_ouverture_droits = parfois<months>(rc::gen::inRange(-36, 37));
    if (*rc::gen::inRange(0, 3) == 0) {
        r.decalage_aod_nes_a_partir_du = date_quelconque(1950, 1980);
        r.decalage_aod_effet_a_partir_du = date_quelconque(2015, 2045);
    }
    // −172 : durée requise nulle ou négative pour presque toutes les générations.
    r.decalage_duree_requise = parfois<Trimestres>(rc::gen::weightedOneOf<std::int32_t>(
        {{9, rc::gen::inRange<std::int32_t>(-10, 11)}, {1, rc::gen::just(std::int32_t{-172})}}));
    if (*rc::gen::inRange(0, 3) == 0) {
        r.decalage_duree_effet_a_partir_du = date_quelconque(2015, 2045);
    }
    // Leviers du régime général seul : sans effet.
    r.taux_surcote_par_trimestre = parfois<Taux>(rc::gen::inRange<std::int32_t>(0, 5'001));
    return r;
}

/// Réforme du traitement de référence, présente trois fois sur quatre.
ReformeFp leviers_fp_quelconques() {
    ReformeFp r;
    if (*rc::gen::inRange(0, 4) != 0) {
        r.annees_traitement_reference = std::chrono::years{*rc::gen::element(0, 1, 3, 10, 25, 25, 25, 60)};
    }
    r.effet_a_partir_du = parfois<Date>(rc::gen::map(rc::gen::inRange(2010, 2050), [](int y) { return date(y, 1, 1); }));
    return r;
}

enum class Tirage : std::uint8_t {
    Quelconque,
    ProcheDuMinimum,  ///< traitement modeste, durée souvent suffisante, services de 0 à 49 ans
    Passe,            ///< effets de 1998 à 2024 ; une personne sur deux avec une carrière courte
};

Lot lot_quelconque(Tirage tirage = Tirage::Quelconque) {
    const bool passe = tirage == Tirage::Passe;
    const bool minimum = tirage == Tirage::ProcheDuMinimum || (passe && *rc::gen::inRange(0, 3) == 0);
    Lot lot;
    const auto n = passe ? *rc::gen::inRange<std::size_t>(16, 41) : *rc::gen::inRange<std::size_t>(1, 9);
    for (std::size_t i = 0; i < n; ++i) {
        const bool actif = *rc::gen::inRange(0, 2) == 0;
        const int age = actif ? *rc::gen::inRange(55, passe ? 60 : 66) : *rc::gen::inRange(60, 72);
        // Un tirage par instruction : gcc et clang n'évaluent pas les arguments dans le même ordre.
        const int tard = passe ? *rc::gen::inRange(2017, 2025) : 0;
        const int effet_tire = passe ? *rc::gen::inRange(1998, 2025) : 0;
        const int effet_passe = passe ? *rc::gen::element(effet_tire, tard, tard, 2008, 2009, 2010, 2012, 2012, 2014) : 0;
        // En 2009 et 2010, la limite de vingt trimestres de surcote suppose 65 ans et une carrière longue.
        const bool limite = !actif && !minimum && (effet_passe == 2009 || effet_passe == 2010) && age > 63;
        const int age_passe = limite ? 67 : age;
        const Date naissance = passe ? date_quelconque(effet_passe - age_passe, effet_passe - age_passe)
                                     : date_quelconque(minimum ? 1955 : 1948, 1985);
        const bool courte = passe && !minimum && !limite && *rc::gen::inRange(0, 2) == 0;
        const int an = static_cast<int>(year_month_day{naissance}.year());
        Date effet = date(an + age_passe, static_cast<unsigned>(*rc::gen::inRange(1, 13)), 1);
        if (!passe && *rc::gen::inRange(0, 8) == 0) {
            effet = date(2026, *rc::gen::element(8U, 9U), 1);
        }
        // Cessation à l'effet, dans le mois qui précède, ou des années avant.
        const int avant = *rc::gen::element(0, 0, 1, 27, 400, 3'000);
        const Date cessation = effet - days{avant == 0 ? 0 : *rc::gen::inRange(1, avant + 1)};
        const year_month_day veille{cessation - days{1}};
        const int fin = static_cast<int>(veille.year());
        const auto jours_annee = static_cast<std::int32_t>((sys_days{veille} - date(fin, 1, 1)).count() + 1);

        lot.person.push_back(PersonId{static_cast<PersonId::rep>(i)});
        lot.naissance.push_back(naissance);
        lot.effet.push_back(effet);
        lot.cessation.push_back(cessation);
        // Un quart de morts sans pension : au plus tôt à la cessation, au plus tard la veille de
        // l'effet, sinon hors du domaine.
        lot.deces.push_back(*rc::gen::inRange(0, 4) == 0
                                ? std::optional{effet - days{*rc::gen::inRange(0, 1 + std::max(1, avant))}}
                                : std::nullopt);
        // Début d'activité et trimestres de 2023, sans lien avec la carrière (test_carriere_longue.cpp
        // vise ces règles).
        lot.debut_activite.push_back(*rc::gen::element<std::optional<DebutAvant>>(
            std::nullopt, std::nullopt, DebutAvant::Ans16, DebutAvant::Ans18, DebutAvant::Ans20, DebutAvant::Ans21));
        lot.annee_2023.push_back(*rc::gen::inRange(0, 2) == 0
                                     ? std::optional{TrimestresAnnee{Trimestres{*rc::gen::inRange<std::int32_t>(0, 9)},
                                                                     Trimestres{*rc::gen::inRange<std::int32_t>(0, 5)}}}
                                     : std::nullopt);
        const int debut = std::min(fin, minimum  ? fin - *rc::gen::element(0, 15, 30, 40) - *rc::gen::inRange(0, 10)
                                        : courte ? fin - *rc::gen::inRange(18, 40)
                                        : limite ? an + *rc::gen::inRange(16, 24)
                                                 : an + *rc::gen::inRange(16, 45));
        const auto jours = static_cast<std::int32_t>((fin - debut) * 365) + jours_annee;
        lot.jours.push_back(Jours{jours});
        lot.actifs.push_back(Jours{actif ? *rc::gen::element(jours, 6'208, 6'209, 6'210) : *rc::gen::element(0, 6'208)});
        // Une durée de la transition, un jour de plus ou de moins, et un jour des quinze ans d'avant ou
        // d'après chacune de ses dates.
        if (passe && *rc::gen::inRange(0, 3) == 0) {
            const int exigee = *rc::gen::element(5'478, 5'598, 5'751, 5'903, 6'056, 6'209);
            lot.actifs.back() = Jours{exigee - *rc::gen::inRange(0, 2)};
        }
        const Date bascule = *rc::gen::element(date(2011, 7, 1), date(2012, 1, 1), date(2013, 1, 1), date(2014, 1, 1),
                                               date(2015, 1, 1));
        const int ecart = *rc::gen::inRange(-1, 1);
        lot.quinze_ans.push_back(*rc::gen::inRange(0, 4) == 0 ? std::nullopt : std::optional{bascule + days{ecart}});
        const bool parent = *rc::gen::inRange(0, 2) == 0;
        lot.bonification.push_back(Trimestres{parent ? *rc::gen::inRange<std::int32_t>(0, 25) : 0});
        lot.majoration.push_back(Trimestres{parent ? *rc::gen::inRange<std::int32_t>(0, 9) : 0});
        lot.enfants_rg.push_back(Trimestres{parent ? *rc::gen::inRange<std::int32_t>(0, 17) : 0});
        lot.eleves.push_back(NombreEnfants{*rc::gen::inRange<std::int32_t>(0, 10)});
        lot.traitement.push_back(Cents{*rc::gen::inRange<std::int64_t>(0, minimum ? 2'000'000 : 12'000'000)});
        // Près du minimum, ce traitement est celui d'une année pleine.
        lot.derniere.push_back(Jours{minimum ? jours_annee : *rc::gen::inRange<std::int32_t>(1, jours_annee + 1)});
        if (minimum) {
            lot.traitement.back() = Cents{lot.traitement.back().value() * jours_annee / 365};
        }

        // Une ligne sur dix hors du domaine ordinaire.
        if (*rc::gen::inRange(0, 10) == 0) {
            switch (*rc::gen::inRange(0, 7)) {
                case 0: lot.effet.back() += days{*rc::gen::inRange(1, 20)}; break;
                case 1: lot.jours.back() = Jours{-*rc::gen::inRange<std::int32_t>(1, 1'000)}; break;
                case 2: lot.derniere.back() = Jours{*rc::gen::element(0, -5, 367)}; break;
                case 3: lot.traitement.back() = Cents{*rc::gen::element<std::int64_t>(-1'000, 90'000'000'000'000)}; break;
                case 4: lot.bonification.back() = Trimestres{*rc::gen::element(-3, 1'500)}; break;
                case 5: lot.eleves.back() = NombreEnfants{*rc::gen::element(-1, 250)}; break;
                default: lot.majoration.back() = Trimestres{-*rc::gen::inRange<std::int32_t>(1, 10)}; break;
            }
        }

        const int entree = courte ? debut : an + (minimum ? *rc::gen::element(18, 20, 40, 40) : *rc::gen::inRange(16, 30));
        const bool complete = minimum || *rc::gen::inRange(0, 3) != 0;  // surcote, sinon rare
        for (int a = std::min(entree, debut); a <= static_cast<int>(year_month_day{effet}.year()); ++a) {
            lot.annee.push_back(Year{a});
            lot.salaire.push_back(Cents{0});
            const bool publique = a >= debut && a <= fin;
            lot.services.push_back(Trimestres{!publique ? 0 : complete ? 4 : *rc::gen::inRange(0, 5)});
            lot.cotises.push_back(Trimestres{publique && complete ? 0 : minimum ? 4 : *rc::gen::inRange(0, 5)});
            lot.assimiles.push_back(Trimestres{*rc::gen::inRange(0, 4) == 0 ? *rc::gen::inRange(0, 5) : 0});
            lot.avpf.push_back(Trimestres{*rc::gen::inRange(0, 6) == 0 ? *rc::gen::inRange(0, 5) : 0});
        }
        lot.offsets.push_back(static_cast<std::uint32_t>(lot.annee.size()));

        // Traitement de chaque année de services : autour du dernier, souvent égal ; année
        // incomplète une fois sur quatre. Une ligne sur vingt a une année hors du domaine.
        const std::int64_t dernier = std::clamp<std::int64_t>(lot.traitement.back().value(), 0, 100'000'000);
        for (int a = debut; a <= fin; ++a) {
            const std::int32_t annee_pleine = a == fin ? jours_annee : Year{a}.is_leap() ? 366 : 365;
            const std::int32_t j = *rc::gen::inRange(0, 4) == 0 ? *rc::gen::inRange(1, annee_pleine + 1) : annee_pleine;
            const std::int64_t taux = *rc::gen::element<std::int64_t>(100, 100, *rc::gen::inRange(20, 200));
            lot.annee_services.push_back(Year{a});
            lot.traitement_services.push_back(Cents{dernier * taux / 100 * j / annee_pleine});
            lot.jours_services.push_back(Jours{j});
        }
        if (*rc::gen::inRange(0, 20) == 0) {
            switch (*rc::gen::inRange(0, 3)) {
                case 0: lot.jours_services.back() = Jours{*rc::gen::element(0, -3, 367)}; break;
                case 1:
                    lot.traitement_services.back() = Cents{*rc::gen::element<std::int64_t>(-1'000, 90'000'000'000'000)};
                    break;
                default: {
                    // Aucune année de services : refusée par la réforme, ignorée sans elle.
                    const std::size_t n_avant = lot.offsets_services.back();
                    lot.annee_services.resize(n_avant, Year{0});
                    lot.traitement_services.resize(n_avant);
                    lot.jours_services.resize(n_avant);
                }
            }
        }
        lot.offsets_services.push_back(static_cast<std::uint32_t>(lot.annee_services.size()));
    }
    return lot;
}

}  // namespace

TEST_CASE("backend natif : pension publique = Catala, entrées et leviers aléatoires",
          "[fast][legislation][fonction_publique]") {
    // Ce que le tirage a couvert : aucune branche de la règle ne reste à l'écart.
    std::size_t ouverts = 0;
    std::size_t fermes = 0;
    std::size_t echecs = 0;
    std::size_t decotes = 0;
    std::size_t surcotes = 0;
    std::size_t reduits = 0;  // pension majorée ramenée au traitement
    std::size_t morts = 0;    // dont l'âge, vivants, n'aurait pas ouvert le droit
    std::size_t moyennes = 0;        // traitement moyen, sur toutes les années de services
    std::size_t moyennes_25 = 0;     // ou sur une partie d'entre elles
    std::size_t moyennes_reduites = 0;  // et pension majorée ramenée à cette moyenne
    const bool ok = rc::check("NativeBackend::liquidation_fp = CatalaBackend::liquidation_fp", [&] {
        const ReformeRg reforme = leviers_quelconques();
        const ReformeFp reforme_fp = leviers_fp_quelconques();
        const Lot lot = lot_quelconque();
        const Sorties c = liquide(CatalaBackend{baremes(), reforme, {}, {}, reforme_fp}, lot);
        const Sorties n = liquide(NativeBackend{baremes(), reforme, {}, {}, reforme_fp}, lot);
        const std::string diff = compare(lot, c, n);
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
        echecs += c.echecs.size();
        for (std::size_t i = 0; i < lot.person.size(); ++i) {
            if (std::ranges::contains(c.echecs, lot.person[i], &LegislationFailure::person)) {
                continue;
            }
            const bool ouvert = c.statut[i] == StatutLiquidation::Liquidee;
            ouverts += ouvert ? 1U : 0U;
            morts += ouvert && lot.deces[i] && c.ouverture[i] > lot.effet[i] ? 1U : 0U;
            fermes += ouvert ? 0U : 1U;
            decotes += ouvert && c.decote[i] > Trimestres{0} ? 1U : 0U;
            surcotes += c.surcote[i] > Trimestres{0} ? 1U : 0U;
            const bool reduit = ouvert && c.decote[i] == Trimestres{0} && c.base[i] < c.sans_decote[i];
            reduits += reduit ? 1U : 0U;
            if (ouvert && reforme_fp.traitement_moyen(lot.effet[i])) {
                const auto annees = static_cast<int>(lot.offsets_services[i + 1] - lot.offsets_services[i]);
                (annees > reforme_fp.annees_traitement_reference->count() ? moyennes_25 : moyennes) += 1U;
                moyennes_reduites += reduit ? 1U : 0U;
            }
        }
    });
    CHECK(ok);
    INFO(ouverts << " ouverts, " << fermes << " fermés, " << echecs << " échecs, " << decotes << " décotes, "
                 << surcotes << " surcotes, " << reduits << " réduites au traitement ; traitement moyen : " << moyennes
                 << " sur toutes les années, " << moyennes_25 << " sur les meilleures, " << moyennes_reduites
                 << " réduites");
    CHECK(ouverts > 0);
    CHECK(fermes > 0);
    CHECK(echecs > 0);
    CHECK(decotes > 0);
    CHECK(surcotes > 0);
    CHECK(reduits > 0);
    CHECK(morts > 0);
    CHECK(moyennes > 0);
    CHECK(moyennes_25 > 0);
    CHECK(moyennes_reduites > 0);
}

TEST_CASE("backend natif : minimum garanti = Catala, pensions proches du minimum",
          "[fast][legislation][fonction_publique]") {
    // Pensions portées au minimum garanti : par durée des services, avec surcote, par l'âge
    // d'annulation seul.
    std::size_t portes_moins_15 = 0;
    std::size_t portes_15_30 = 0;
    std::size_t portes_30_40 = 0;
    std::size_t portes_40 = 0;
    std::size_t portes_surcote = 0;
    std::size_t portes_age = 0;
    std::size_t portes_et_reduits = 0;
    const bool ok = rc::check("NativeBackend::liquidation_fp = CatalaBackend::liquidation_fp, minimum garanti", [&] {
        const ReformeRg reforme = leviers_quelconques();
        const ReformeFp reforme_fp = leviers_fp_quelconques();
        const Lot lot = lot_quelconque(Tirage::ProcheDuMinimum);
        const Sorties c = liquide(CatalaBackend{baremes(), reforme, {}, {}, reforme_fp}, lot);
        const std::string diff = compare(lot, c, liquide(NativeBackend{baremes(), reforme, {}, {}, reforme_fp}, lot));
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
        for (std::size_t i = 0; i < lot.person.size(); ++i) {
            if (std::ranges::contains(c.echecs, lot.person[i], &LegislationFailure::person)) {
                continue;
            }
            if (c.minimum[i] > Cents{0}) {
                const Trimestres s = c.liquidables[i] - lot.bonification[i];
                portes_moins_15 += s < Trimestres{60} ? 1U : 0U;
                portes_15_30 += s >= Trimestres{60} && s < Trimestres{120} ? 1U : 0U;
                portes_30_40 += s >= Trimestres{120} && s < Trimestres{160} ? 1U : 0U;
                portes_40 += s >= Trimestres{160} ? 1U : 0U;
                portes_surcote += c.montant_surcote[i] > Cents{0} ? 1U : 0U;
                portes_age += c.duree[i] < c.requise[i] ? 1U : 0U;
                portes_et_reduits += c.base[i] < c.sans_decote[i] ? 1U : 0U;
                // Un actif né avant 1961 a pu ouvrir son droit avant 2016 : règle d'avant, ou âge minoré.
                if (c.decote[i] > Trimestres{0} && lot.naissance[i] >= date(1961, 1, 1)) {
                    RC_FAIL("minimum garanti avec une décote : " + c.ligne(i));
                }
            }
        }
    });
    CHECK(ok);
    INFO("minimum garanti : " << portes_moins_15 << " sous 15 ans, " << portes_15_30 << ", " << portes_30_40 << ", "
                              << portes_40 << " à 40 ans ; " << portes_surcote << " avec surcote, " << portes_age
                              << " par l'âge, " << portes_et_reduits << " réduites au traitement");
    CHECK(portes_moins_15 > 0);
    CHECK(portes_15_30 > 0);
    CHECK(portes_30_40 > 0);
    CHECK(portes_40 > 0);
    CHECK(portes_surcote > 0);
    CHECK(portes_age > 0);
    CHECK(portes_et_reduits > 0);
}

TEST_CASE("backend natif : pension publique = Catala, règles passées", "[fast][long][legislation][fonction_publique][historique]") {
    // Une règle par compteur.
    std::size_t semestres = 0;                    // avant 2004
    std::array<std::size_t, 4> decotes{};         // droit ouvert en 2006-2010, en 2011-2015, ensuite ; actifs
    std::array<std::size_t, 4> surcotes{};        // avant avril 2009, avant novembre 2010, ensuite, limitées à vingt
    std::array<std::size_t, 5> actifs{};          // admis avec 15 ans, puis chaque durée de la transition
    // Minimum garanti versé : avant 2004, de 2004 à 2008 avec bonification, jusqu'en 2010, ensuite malgré une
    // décote, et pour moins de quinze ans selon la règle d'avant 2011.
    std::array<std::size_t, 5> garantis{};
    const bool ok = rc::check("NativeBackend::liquidation_fp = CatalaBackend::liquidation_fp, règles passées", [&] {
        const Lot lot = lot_quelconque(Tirage::Passe);
        const Sorties c = liquide(CatalaBackend{baremes()}, lot);
        const std::string diff = compare(lot, c, liquide(NativeBackend{baremes()}, lot));
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
        for (std::size_t i = 0; i < lot.person.size(); ++i) {
            if (std::ranges::contains(c.echecs, lot.person[i], &LegislationFailure::person) ||
                c.statut[i] != StatutLiquidation::Liquidee) {
                continue;
            }
            const Date effet = lot.effet[i];
            semestres += effet < date(2004, 1, 1) ? 1U : 0U;
            if (c.minimum[i] > Cents{0}) {
                const bool bonifie = lot.bonification[i] > Trimestres{0};
                garantis[0] += effet < date(2004, 1, 1) ? 1U : 0U;
                garantis[1] += effet >= date(2004, 1, 1) && effet < date(2009, 1, 1) && bonifie ? 1U : 0U;
                garantis[2] += effet >= date(2009, 1, 1) && effet < date(2011, 1, 1) ? 1U : 0U;
                garantis[3] += effet >= date(2011, 1, 1) && c.decote[i] > Trimestres{0} ? 1U : 0U;
                garantis[4] += effet < date(2011, 1, 1) && c.liquidables[i] < Trimestres{60} ? 1U : 0U;
            }
            constexpr std::array<int, 5> kExigees{5'478, 5'598, 5'751, 5'903, 6'056};
            for (std::size_t k = 0; k < kExigees.size(); ++k) {
                actifs[k] += !lot.deces[i] && lot.actifs[i] == Jours{kExigees[k]} &&
                                     effet < lot.naissance[i] + days{60 * 365}
                                 ? 1U
                                 : 0U;
            }
            if (c.decote[i] > Trimestres{0}) {
                const int ouverture = static_cast<int>(year_month_day{c.ouverture[i]}.year());
                decotes[ouverture <= 2010 ? 0 : ouverture <= 2015 ? 1 : 2] += c.base[i] < c.sans_decote[i] ? 1U : 0U;
                decotes[3] += lot.actifs[i] >= Jours{6'209} ? 1U : 0U;
            }
            if (c.montant_surcote[i] > Cents{0}) {
                surcotes[effet < date(2009, 4, 1) ? 0 : effet < date(2010, 12, 1) ? 1 : 2] += 1U;
                surcotes[3] += effet < date(2010, 12, 1) && c.surcote[i] == Trimestres{20} ? 1U : 0U;
            }
        }
    });
    CHECK(ok);
    INFO(semestres << " avant 2004 ; décotes " << decotes[0] << ", " << decotes[1] << ", " << decotes[2] << ", dont "
                   << decotes[3] << " actifs ; surcotes " << surcotes[0] << ", " << surcotes[1] << ", " << surcotes[2]
                   << ", dont " << surcotes[3] << " limitées ; durées des actifs " << actifs[0] << ", " << actifs[1]
                   << ", " << actifs[2] << ", " << actifs[3] << ", " << actifs[4]);
    for (const std::size_t compte : actifs) {
        CHECK(compte > 0);
    }
    INFO("minimum garanti " << garantis[0] << ", " << garantis[1] << ", " << garantis[2] << ", " << garantis[3] << ", "
                            << garantis[4]);
    for (const std::size_t compte : garantis) {
        CHECK(compte > 0);
    }
    CHECK(semestres > 10);
    for (const std::size_t compte : decotes) {
        CHECK(compte > 10);
    }
    for (const std::size_t compte : surcotes) {
        CHECK(compte > 10);
    }
}
