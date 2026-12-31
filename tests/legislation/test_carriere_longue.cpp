// Carrières longues (J4 bis, tâche 2) : cas types C1 à C11 de docs/sources-J4bis.md, § 9, par les
// deux backends et avec les barèmes publiés de params/, puis natif = Catala sur 20 000 tirages qui
// visent ces règles. Le détail des calculs est dans test_rg_carriere_longue.catala_fr et
// test_fp_liquidation.catala_fr (cas 11 à 14).

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/rng/philox.hpp"
#include "support/test_scale.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::days;
using std::chrono::months;

Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

int annee_de(Date d) { return static_cast<int>(std::chrono::year_month_day{d}.year()); }

const BaremesTransitions& transitions() {
    static const BaremesTransitions t = [] {
        auto r = charger_baremes_transitions(std::filesystem::path{MICROSIM_PARAMS_DIR});
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return t;
}

/// Barèmes publiés, sauf : coefficients de revalorisation tous égaux à 1, effets de 2001 à 2045 ;
/// plafond et minimum garanti constants. Sans les carrières longues.
const BaremesRg& baremes_sans_transitions() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        r->annuel.clear();
        r->coefficients.clear();
        for (int y = 2001; y <= 2045; ++y) {
            r->annuel.push_back(ValeursAnnuellesRg{Year{y}, Cents{4'806'000}, Cents{1'202}});
            r->coefficients.push_back(
                TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1940},
                                    std::vector<Coefficient>(static_cast<std::size_t>(y - 1940), Coefficient{1'000})});
        }
        r->minimum_garanti = {MontantDateRg{date(2001, 1, 1), Cents{1'639'619}}};
        return *std::move(r);
    }();
    return b;
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        BaremesRg r = baremes_sans_transitions();
        brancher_carrieres_longues(r, transitions());
        return r;
    }();
    return b;
}

/// Trimestres d'une année, régime par régime.
struct Annee {
    int annee;
    int cotises = 4;
    int assimiles = 0;
    int publics = 0;
    int avpf = 0;  ///< de parent au foyer
};

/// Un assuré à une date d'effet, vu par les deux régimes.
struct Assure {
    Date naissance;
    Date effet;
    std::vector<Annee> carriere;
    int enfants_rg = 0;       ///< trimestres du régime général
    int enfants_publics = 0;  ///< bonification du régime public
    std::optional<DebutAvant> debut = std::nullopt;
    std::optional<TrimestresAnnee> annee_2023 = std::nullopt;
    std::optional<Date> deces = std::nullopt;
    int jours_services = 0;
    int jours_actifs = 0;
};

/// Années de `debut` à `fin` au régime général.
std::vector<Annee> annees(int debut, int fin, int cotises = 4, int assimiles = 0, int publics = 0) {
    std::vector<Annee> out;
    for (int a = debut; a <= fin; ++a) {
        out.push_back(Annee{a, cotises, assimiles, publics});
    }
    return out;
}

std::vector<Annee> operator+(std::vector<Annee> a, const std::vector<Annee>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// Entrées des trois familles, au salaire annuel de 30 000 € et au traitement de 33 600 €.
class Lot {
public:
    explicit Lot(const std::vector<Assure>& assures) : n_{assures.size()} {
        for (const Assure& a : assures) {
            person_.push_back(PersonId{static_cast<std::uint32_t>(person_.size())});
            naissance_.push_back(a.naissance);
            effet_.push_back(a.effet);
            deces_.push_back(a.deces);
            enfants_rg_.push_back(Trimestres{a.enfants_rg});
            enfants_publics_.push_back(Trimestres{a.enfants_publics});
            debut_.push_back(a.debut);
            annee_2023_.push_back(a.annee_2023);
            services_.push_back(Jours{a.jours_services});
            actifs_.push_back(Jours{a.jours_actifs});
            for (const Annee& l : a.carriere) {
                annee_.push_back(Year{l.annee});
                salaire_.push_back(Cents{l.cotises > 0 ? 3'000'000 : l.avpf > 0 ? 1'000'000 : 0});
                cotises_.push_back(Trimestres{l.cotises});
                assimiles_.push_back(Trimestres{l.assimiles});
                publics_.push_back(Trimestres{l.publics});
                avpf_.push_back(Trimestres{l.avpf});
            }
            offsets_.push_back(static_cast<std::uint32_t>(annee_.size()));
            const Year derniere{annee_de(a.effet - days{1})};
            annee_services_.push_back(derniere);
            jours_annee_.push_back(Jours{derniere.is_leap() ? 366 : 365});
            offsets_services_.push_back(static_cast<std::uint32_t>(annee_services_.size()));
        }
        aucun_.assign(n_, Trimestres{0});
        zero_.assign(n_, NombreEnfants{0});
        traitement_.assign(n_, Cents{3'360'000});
    }

    [[nodiscard]] CarriereRg carriere() const {
        return {offsets_, annee_, salaire_, cotises_, assimiles_, publics_, avpf_};
    }
    [[nodiscard]] DebutActiviteIn debut() const { return {person_, naissance_, carriere()}; }
    [[nodiscard]] LiquidationRgIn rg() const {
        return {person_, naissance_, effet_, enfants_rg_, zero_, zero_, enfants_publics_, deces_,
                CarriereLongueIn{debut_, annee_2023_}, carriere()};
    }
    [[nodiscard]] LiquidationFpIn fp() const {
        return {person_,          naissance_, effet_, deces_, effet_, services_, actifs_, enfants_publics_, aucun_,
                enfants_rg_,      zero_,      traitement_, jours_annee_, CarriereLongueIn{debut_, annee_2023_},
                carriere(),       TraitementsFp{offsets_services_, annee_services_, traitement_, jours_annee_}};
    }

private:
    std::size_t n_;
    std::vector<PersonId> person_;
    std::vector<Date> naissance_, effet_;
    std::vector<std::optional<Date>> deces_;
    std::vector<Trimestres> enfants_rg_, enfants_publics_, aucun_;
    std::vector<NombreEnfants> zero_;
    std::vector<std::optional<DebutAvant>> debut_;
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    std::vector<Jours> services_, actifs_, jours_annee_;
    std::vector<Cents> traitement_;
    std::vector<std::uint32_t> offsets_{0}, offsets_services_{0};
    std::vector<Year> annee_, annee_services_;
    std::vector<Cents> salaire_;
    std::vector<Trimestres> cotises_, assimiles_, publics_, avpf_;
};

/// Sorties communes aux deux liquidations.
struct Pension {
    StatutLiquidation statut{};
    Date ouverture;
    Trimestres requise, duree, decote, surcote;
    Cents montant, base;

    friend bool operator==(const Pension&, const Pension&) = default;
    [[nodiscard]] bool ouvert() const { return statut == StatutLiquidation::Liquidee; }
};

struct Resultat {
    std::vector<Pension> pension;
    std::vector<LegislationFailure> echecs;
};

template <class B>
std::vector<std::optional<DebutAvant>> debuts(const B& backend, const std::vector<Assure>& assures) {
    std::vector<std::optional<DebutAvant>> out(assures.size());
    const Lot lot{assures};
    REQUIRE(backend.debut_activite(lot.debut(), DebutActiviteOut{out}).has_value());
    return out;
}

template <class Colonnes>
Resultat resultat(const Colonnes& c, const BatchResult& r) {
    Resultat out;
    out.echecs = r ? std::vector<LegislationFailure>{} : r.error();
    for (std::size_t i = 0; i < c.statut.size(); ++i) {
        out.pension.push_back(Pension{c.statut[i], c.ouverture[i], c.requise[i], c.duree[i], c.decote[i], c.surcote[i],
                                      c.montant[i], c.base[i]});
    }
    return out;
}

struct Colonnes {
    explicit Colonnes(std::size_t n)
        : statut(n), ouverture(n), requise(n), liquidables(n), duree(n), cotises(n), decote(n), surcote(n), taux(n),
          montant(n), base(n), autre_1(n), autre_2(n), autre_3(n), autre_4(n) {}
    std::vector<StatutLiquidation> statut;
    std::vector<Date> ouverture;
    std::vector<Trimestres> requise, liquidables, duree, cotises, decote, surcote;
    std::vector<Taux> taux;
    std::vector<Cents> montant, base, autre_1, autre_2, autre_3, autre_4;
};

template <class B>
Resultat rg(const B& backend, const std::vector<Assure>& assures) {
    const Lot lot{assures};
    Colonnes c{assures.size()};
    return resultat(c, backend.liquidation_rg(
                           lot.rg(), LiquidationRgOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.cotises,
                                                      c.autre_1, c.decote, c.surcote, c.taux, c.montant, c.base,
                                                      c.autre_2, c.autre_3}));
}

template <class B>
Resultat fp(const B& backend, const std::vector<Assure>& assures) {
    const Lot lot{assures};
    Colonnes c{assures.size()};
    return resultat(c, backend.liquidation_fp(
                           lot.fp(), LiquidationFpOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.decote,
                                                      c.surcote, c.montant, c.base, c.autre_1, c.autre_2, c.autre_3,
                                                      c.autre_4}));
}

/// Début d'activité lu dans la carrière, puis pension du régime général, comme le modèle.
template <class B>
Pension rg_un(const B& backend, Assure a) {
    a.debut = debuts(backend, {a}).front();
    const Resultat r = rg(backend, {a});
    REQUIRE(r.echecs.empty());
    return r.pension.front();
}

template <class B>
Pension fp_un(const B& backend, Assure a) {
    a.debut = debuts(backend, {a}).front();
    const Resultat r = fp(backend, {a});
    REQUIRE(r.echecs.empty());
    return r.pension.front();
}

constexpr std::optional<TrimestresAnnee> kDeuxEn2023{TrimestresAnnee{Trimestres{2}, Trimestres{0}}};

}  // namespace

TEMPLATE_TEST_CASE("Carrière longue : début d'activité", "[fast][legislation][carriere_longue]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};
    const Date mars = date(1966, 3, 15);
    const auto debut = [&](Date naissance, std::vector<Annee> carriere) {
        return debuts(backend, {Assure{.naissance = naissance, .effet = date(2030, 1, 1), .carriere = std::move(carriere)}})
            .front();
    };
    // C1 : 7 trimestres à la fin de l'année des 18 ans. C10 : 8 à la fin de celle des 16 ans.
    CHECK(debut(mars, annees(1983, 1983, 3) + annees(1984, 2025)) == DebutAvant::Ans18);
    CHECK(debut(date(1961, 2, 5), annees(1976, 2019)) == DebutAvant::Ans16);
    // Cinq trimestres, pas quatre, sauf pour une naissance d'octobre à décembre (C4, C6).
    CHECK(debut(date(1964, 12, 10), annees(1982, 2024)) == DebutAvant::Ans18);
    CHECK(debut(date(1964, 10, 1), annees(1982, 2024)) == DebutAvant::Ans18);
    CHECK(debut(date(1964, 9, 30), annees(1982, 2024)) == DebutAvant::Ans20);
    CHECK(debut(date(1964, 12, 10), annees(1982, 1982, 3) + annees(1983, 2024)) == DebutAvant::Ans20);
    CHECK(debut(date(1970, 5, 10), annees(1990, 2032)) == DebutAvant::Ans21);
    CHECK(debut(date(1970, 11, 10), annees(1990, 2032)) == DebutAvant::Ans20);
    // Périodes assimilées et autre régime comptés, quatre trimestres par an au plus.
    CHECK(debut(mars, {Annee{1983, 2}, Annee{1984, 1, 2}}) == DebutAvant::Ans18);
    CHECK(debut(mars, {Annee{1983, 2}, Annee{1984, 0, 0, 3}}) == DebutAvant::Ans18);
    CHECK(debut(mars, {Annee{1984, 4, 0, 4}, Annee{1986, 1}}) == DebutAvant::Ans20);
    CHECK(debut(mars, {Annee{1984, 2, 3, 2}, Annee{1987, 1}}) == DebutAvant::Ans21);
    CHECK(debut(mars, {Annee{1983, 2}, Annee{1984, 0, 0, 0, 3}}) == DebutAvant::Ans18);
    // Trop tard, ou aucune carrière.
    CHECK(debut(mars, annees(1988, 2025)) == std::nullopt);
    CHECK(debut(mars, annees(1987, 1987)) == std::nullopt);
    CHECK(debut(mars, {}) == std::nullopt);
}

TEMPLATE_TEST_CASE("Carrière longue : cas types du régime général", "[fast][legislation][carriere_longue]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const auto pension = [&](const Assure& a) { return rg_un(backend, a); };

    SECTION("C1 et C2 : début avant 18 ans, un trimestre manquant") {
        const Date ne = date(1966, 3, 15);
        const Pension c1 = pension({ne, date(2026, 4, 1), annees(1983, 1983, 3) + annees(1984, 2025) + annees(2026, 2026, 1)});
        CHECK(c1 == Pension{StatutLiquidation::Liquidee, date(2026, 3, 15), Trimestres{172}, Trimestres{172},
                            Trimestres{0}, Trimestres{0}, Cents{125'000}, Cents{125'000}});
        const auto c2 = [&](Date effet, int t2026) {
            return pension({ne, effet, annees(1983, 1983, 2) + annees(1984, 2025) + annees(2026, 2026, t2026)});
        };
        CHECK_FALSE(c2(date(2026, 4, 1), 1).ouvert());
        CHECK(c2(date(2026, 4, 1), 1).ouverture == date(2029, 9, 15));  // âge légal, rédaction de 2023
        CHECK(c2(date(2026, 7, 1), 2).ouvert());
        // Âge non atteint, avec la durée.
        CHECK_FALSE(pension({ne, date(2026, 3, 1), annees(1983, 2025)}).ouvert());
        // Sans début d'activité, l'assuré C1 attend l'âge légal, 172 trimestres ou non.
        const Resultat sans = rg(backend, {{ne, date(2026, 4, 1), annees(1983, 2025) + annees(2026, 2026, 1)}});
        CHECK_FALSE(sans.pension[0].ouvert());
    }
    SECTION("C3 : trimestres réputés cotisés, majorations pour enfants") {
        const auto c3 = [&](Date effet, int t2026, int enfants_rg = 0, int t1985 = 4, int enfants_publics = 0) {
            return pension({date(1966, 3, 15), effet,
                            annees(1983, 1983, 3) + annees(1984, 1984) + annees(1985, 1985, t1985) + annees(1986, 2008) +
                                annees(2009, 2009, 2, 2) + annees(2010, 2010, 0, 4) + annees(2011, 2025) +
                                annees(2026, 2026, t2026),
                            enfants_rg, enfants_publics});
        };
        const Pension avril = c3(date(2026, 4, 1), 1);
        CHECK(avril.duree == Trimestres{172});  // 166 cotisés + 4 réputés : 170
        CHECK_FALSE(avril.ouvert());
        CHECK_FALSE(c3(date(2026, 7, 1), 2).ouvert());
        CHECK(c3(date(2026, 10, 1), 3).ouvert());
        // Mère de deux enfants : deux trimestres, pour un effet dès le 1er septembre 2026.
        CHECK_FALSE(c3(date(2026, 8, 1), 2, 16).ouvert());
        CHECK(c3(date(2026, 9, 1), 2, 16).ouvert());
        CHECK_FALSE(c3(date(2026, 9, 1), 2, 16, 1).ouvert());
        // Un trimestre dans chaque régime, puis deux en tout même si chacun en accorde deux.
        CHECK(c3(date(2026, 9, 1), 2, 1, 4, 0).ouvert());
        CHECK(c3(date(2026, 9, 1), 2, 1, 3, 1).ouvert());
        CHECK_FALSE(c3(date(2026, 9, 1), 2, 2, 2, 2).ouvert());
    }
    SECTION("C4 et C5 : né en décembre, génération 1965") {
        CHECK(pension({date(1964, 12, 10), date(2025, 1, 1), annees(1982, 2024)}).ouverture == date(2024, 12, 10));
        const Pension septembre = pension({date(1964, 9, 30), date(2025, 4, 1), annees(1982, 2024) + annees(2025, 2025, 1)});
        CHECK(septembre.ouverture == date(2025, 3, 30));
        CHECK(septembre.ouvert());
        const auto c5 = [&](Date effet, int t2026) {
            return pension({date(1965, 5, 10), effet, annees(1984, 2025) + annees(2026, 2026, t2026)});
        };
        CHECK_FALSE(c5(date(2026, 3, 1), 0).ouvert());
        CHECK(c5(date(2026, 3, 1), 0).requise == Trimestres{172});
        CHECK_FALSE(c5(date(2026, 9, 1), 2).ouvert());
        CHECK(c5(date(2026, 10, 1), 3).ouvert());
        CHECK(c5(date(2026, 10, 1), 3).requise == Trimestres{171});
        CHECK(c5(date(2026, 10, 1), 3).ouverture == date(2026, 2, 10));
        // Né le 10 décembre 1965 : 60 ans et 8 mois dès le 1er septembre 2026, 9 mois avant.
        const auto decembre = [&](Date effet) {
            return pension({date(1965, 12, 10), effet, annees(1983, 1983, 3) + annees(1984, 2025) + annees(2026, 2026, 2)});
        };
        CHECK_FALSE(decembre(date(2026, 8, 1)).ouvert());
        CHECK(decembre(date(2026, 8, 1)).ouverture == date(2026, 9, 10));
        CHECK(decembre(date(2026, 9, 1)).ouvert());
        CHECK(decembre(date(2026, 9, 1)).ouverture == date(2026, 8, 10));
    }
    SECTION("C6 : début avant 21 ans, borné par l'âge légal") {
        const Pension mai = pension({date(1970, 5, 10), date(2033, 6, 1), annees(1990, 2032) + annees(2033, 2033, 1)});
        CHECK(mai.ouvert());
        CHECK(mai.ouverture == date(2033, 5, 10));
        CHECK_FALSE(pension({date(1970, 11, 10), date(2032, 9, 1), annees(1990, 2031) + annees(2032, 2032, 2)}).ouvert());
        const Pension novembre = pension({date(1970, 11, 10), date(2033, 1, 1), annees(1990, 2032)});
        CHECK(novembre.ouvert());
        CHECK(novembre.ouverture == date(2032, 8, 10));
        const Pension borne = pension({date(1963, 5, 10), date(2026, 3, 1), annees(1983, 2025)});
        CHECK(borne.ouverture == date(2026, 2, 10));  // 62 ans et 9 mois, et non 63 ans
        CHECK(borne.ouvert());
    }
    SECTION("C9 et C10 : effets d'avant septembre 2023") {
        const std::vector<Annee> c9 = annees(1980, 1980, 2) + annees(1981, 2021);
        CHECK_FALSE(pension({date(1962, 3, 10), date(2022, 4, 1), c9 + annees(2022, 2022, 1)}).ouvert());
        CHECK(pension({date(1962, 3, 10), date(2022, 7, 1), c9 + annees(2022, 2022, 2)}) ==
              Pension{StatutLiquidation::Liquidee, date(2022, 3, 10), Trimestres{168}, Trimestres{168}, Trimestres{0},
                      Trimestres{0}, Cents{125'000}, Cents{125'000}});
        const Date ne = date(1961, 2, 5);
        CHECK(pension({ne, date(2020, 1, 1), annees(1976, 2019)}).ouvert());
        CHECK(pension({ne, date(2020, 1, 1), annees(1976, 2019)}).ouverture == date(2019, 2, 5));
        CHECK_FALSE(pension({ne, date(2019, 10, 1), annees(1976, 2018) + annees(2019, 2019, 3)}).ouvert());
        CHECK_FALSE(pension({ne, date(2020, 1, 1), annees(1976, 1979) + annees(1981, 2019)}).ouvert());
        // 172 trimestres : la voie des 16 ans est fermée, celle des 20 ans est ouverte.
        const Pension voie_20 = pension({ne, date(2021, 3, 1), annees(1976, 1978) + annees(1981, 2020)});
        CHECK(voie_20.ouvert());
        CHECK(voie_20.ouverture == date(2021, 2, 5));
    }
    SECTION("C11 : clause de sauvegarde") {
        const Date ne = date(1963, 10, 20);
        const auto c11 = [&](int t1981, Date effet, const std::vector<Annee>& fin,
                             std::optional<TrimestresAnnee> compte = kDeuxEn2023) {
            return pension({.naissance = ne, .effet = effet, .carriere = annees(1981, 1981, t1981) + annees(1982, 2022) + fin,
                            .annee_2023 = compte});
        };
        const Date novembre = date(2023, 11, 1);
        CHECK(c11(2, novembre, annees(2023, 2023, 3)) ==
              Pension{StatutLiquidation::Liquidee, date(2023, 10, 20), Trimestres{170}, Trimestres{169}, Trimestres{0},
                      Trimestres{0}, Cents{124'265}, Cents{124'265}});
        // Sans les trimestres de 2023, ou avec un de moins en 1981 : pas de sauvegarde.
        CHECK_FALSE(c11(2, novembre, annees(2023, 2023, 3), std::nullopt).ouvert());
        CHECK_FALSE(c11(1, novembre, annees(2023, 2023, 3)).ouvert());
        CHECK(c11(2, date(2024, 2, 1), annees(2023, 2023)).ouvert());
        CHECK_FALSE(c11(1, date(2024, 2, 1), annees(2023, 2023)).ouvert());
        CHECK(c11(1, date(2024, 4, 1), annees(2023, 2023) + annees(2024, 2024, 1)).ouvert());
        CHECK(c11(1, date(2024, 4, 1), annees(2023, 2023) + annees(2024, 2024, 1)).ouverture == date(2024, 1, 20));
    }
    SECTION("bornes de la clause de sauvegarde") {
        // 168 trimestres au 30 juin 2023 ; un de moins que la durée requise à l'effet.
        const auto ne_en_1961 = [&](Date ne) {
            return pension({.naissance = ne,
                            .effet = date(2023, 9, 1),
                            .carriere = annees(1980, 2000) + annees(2001, 2001, 2) + annees(2003, 2022) +
                                        annees(2023, 2023, 2),
                            .annee_2023 = kDeuxEn2023});
        };
        CHECK(ne_en_1961(date(1961, 9, 1)).ouvert());
        CHECK(ne_en_1961(date(1961, 9, 1)).requise == Trimestres{169});
        CHECK(ne_en_1961(date(1961, 9, 1)).duree == Trimestres{168});
        const auto fin_1963 = [&](Date ne) {
            return pension({.naissance = ne, .effet = date(2024, 2, 1),
                            .carriere = annees(1981, 1981, 2) + annees(1982, 2023), .annee_2023 = kDeuxEn2023});
        };
        CHECK(fin_1963(date(1963, 12, 31)).ouvert());
        CHECK(fin_1963(date(1963, 12, 31)).ouverture == date(2023, 12, 31));
        CHECK_FALSE(fin_1963(date(1964, 1, 1)).ouvert());
    }
    SECTION("surcote : à partir de l'âge légal") {
        const Pension p = pension({date(1966, 3, 15), date(2030, 1, 1), annees(1983, 1983, 3) + annees(1984, 2029)});
        CHECK(p.ouverture == date(2026, 3, 15));
        CHECK(p.surcote == Trimestres{2});
        CHECK(p.montant == Cents{128'125});
    }
}

TEMPLATE_TEST_CASE("Carrière longue : cas types de la fonction publique", "[fast][legislation][carriere_longue]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    SECTION("C7 : fonctionnaire") {
        const Date ne = date(1966, 3, 20);
        const Pension p = fp_un(backend, {.naissance = ne, .effet = date(2027, 1, 1), .carriere = annees(1984, 2026, 0, 0, 4),
                                          .jours_services = 15'706});
        CHECK(p == Pension{StatutLiquidation::Liquidee, date(2026, 12, 20), Trimestres{172}, Trimestres{172},
                           Trimestres{0}, Trimestres{0}, Cents{210'000}, Cents{210'000}});
        const Pension decembre =
            fp_un(backend, {.naissance = ne, .effet = date(2026, 12, 1),
                            .carriere = annees(1984, 2025, 0, 0, 4) + annees(2026, 2026, 0, 0, 3), .jours_services = 15'675});
        CHECK_FALSE(decembre.ouvert());
        CHECK(decembre.ouverture == date(2029, 6, 20));
        // Actif : l'âge anticipé, 57 ans, précède l'âge abaissé.
        const Pension actif =
            fp_un(backend, {.naissance = ne, .effet = date(2027, 1, 1), .carriere = annees(1984, 2026, 0, 0, 4),
                            .jours_services = 15'706, .jours_actifs = 6'209});
        CHECK(actif.ouverture == date(2023, 3, 20));
        CHECK(actif.requise == Trimestres{168});
    }
    SECTION("C8 : polypensionné, mêmes conditions dans les deux régimes") {
        // Construit deux fois plutôt que copié : la copie de ses std::optional vides déclenche à tort
        // -Wmaybe-uninitialized avec GCC 14.
        const auto assure = [](std::vector<Annee> carriere) {
            return Assure{.naissance = date(1966, 3, 20),
                          .effet = date(2026, 4, 1),
                          .carriere = std::move(carriere),
                          .jours_services = 11'778};
        };
        const Assure c8 = assure(annees(1983, 1993) + annees(1994, 2025, 0, 0, 4) + annees(2026, 2026, 0, 0, 1));
        const Pension publique = fp_un(backend, c8);
        CHECK(publique == Pension{StatutLiquidation::Liquidee, date(2026, 3, 20), Trimestres{172}, Trimestres{173},
                                  Trimestres{0}, Trimestres{0}, Cents{157'500}, Cents{157'500}});
        const Pension privee = rg_un(backend, c8);
        CHECK(privee == Pension{StatutLiquidation::Liquidee, date(2026, 3, 20), Trimestres{172}, Trimestres{173},
                                Trimestres{0}, Trimestres{0}, Cents{31'977}, Cents{31'977}});
        // Un seul régime : la durée manque.
        Assure public_seul = assure(annees(1994, 2025, 0, 0, 4) + annees(2026, 2026, 0, 0, 1));
        CHECK_FALSE(fp_un(backend, public_seul).ouvert());
        public_seul.debut = DebutAvant::Ans18;
        CHECK_FALSE(fp(backend, {public_seul}).pension[0].ouvert());
    }
    SECTION("C9 et C11 transposés : durée de 2014, clause de sauvegarde") {
        CHECK(fp_un(backend, {.naissance = date(1962, 3, 10), .effet = date(2022, 7, 1),
                              .carriere = annees(1980, 1980, 0, 0, 2) + annees(1981, 2021, 0, 0, 4) + annees(2022, 2022, 0, 0, 2),
                              .jours_services = 15'248}) ==
              Pension{StatutLiquidation::Liquidee, date(2022, 3, 10), Trimestres{168}, Trimestres{168}, Trimestres{0},
                      Trimestres{0}, Cents{208'750}, Cents{208'750}});
        CHECK(fp_un(backend, {.naissance = date(1963, 10, 20), .effet = date(2023, 11, 1),
                              .carriere = annees(1981, 1981, 0, 0, 2) + annees(1982, 2022, 0, 0, 4) + annees(2023, 2023, 0, 0, 3),
                              .annee_2023 = kDeuxEn2023, .jours_services = 15'371}) ==
              Pension{StatutLiquidation::Liquidee, date(2023, 10, 20), Trimestres{170}, Trimestres{169}, Trimestres{0},
                      Trimestres{0}, Cents{207'529}, Cents{207'529}});
    }
}

TEMPLATE_TEST_CASE("Durée requise de 2014 : effets d'avant septembre 2023", "[fast][legislation][carriere_longue]",
                   CatalaBackend, NativeBackend) {
    // Assuré mort jeune : le droit est ouvert d'office, à tout âge.
    const auto requise = [](const BaremesRg& b, Date naissance, Date effet, int actifs = 0) {
        const Assure a{.naissance = naissance, .effet = effet, .carriere = annees(2000, 2010), .deces = effet - days{5},
                       .jours_services = 7'000, .jours_actifs = actifs};
        const TestType backend{b};
        return std::pair{rg(backend, {a}).pension.at(0).requise.value(), fp(backend, {a}).pension.at(0).requise.value()};
    };
    using R = std::pair<int, int>;
    const Date aout = date(2023, 8, 1);
    const Date septembre = date(2023, 9, 1);
    // Rédaction de 2014, puis celle de 2023, pour la même génération.
    CHECK(requise(baremes(), date(1966, 5, 1), aout) == R{169, 169});
    CHECK(requise(baremes(), date(1966, 5, 1), septembre) == R{172, 172});
    CHECK(requise(baremes(), date(1961, 9, 1), aout) == R{168, 168});
    CHECK(requise(baremes(), date(1961, 9, 1), septembre) == R{169, 169});
    CHECK(requise(baremes(), date(1973, 1, 1), aout) == R{172, 172});
    // Un actif garde la durée de son barème ; avant 1958, chaque régime a la sienne.
    CHECK(requise(baremes(), date(1966, 5, 1), aout, 6'209) == R{169, 168});
    CHECK(requise(baremes(), date(1957, 12, 31), aout) == requise(baremes_sans_transitions(), date(1957, 12, 31), aout));
    // Barème non attaché : la rédaction de 2023 vaut pour toutes les dates d'effet au régime général ; le
    // barème public porte la même durée que lui.
    CHECK(requise(baremes_sans_transitions(), date(1966, 5, 1), aout) == R{172, 169});
}

TEMPLATE_TEST_CASE("Carrière longue : erreurs et leviers", "[fast][legislation][carriere_longue]", CatalaBackend,
                   NativeBackend) {
    const Assure c1{.naissance = date(1966, 3, 15), .effet = date(2026, 4, 1),
                    .carriere = annees(1983, 1983, 3) + annees(1984, 2025) + annees(2026, 2026, 1),
                    .debut = DebutAvant::Ans18, .jours_services = 6'000};
    Assure sans_debut = c1;
    sans_debut.debut = std::nullopt;
    SECTION("un début d'activité sans barème est une erreur, pas un refus") {
        const TestType backend{baremes_sans_transitions()};
        const std::vector<LegislationFailure> attendu{{PersonId{1}, LegislationError::MissingBareme}};
        CHECK(rg(backend, {sans_debut, c1}).echecs == attendu);
        CHECK(fp(backend, {sans_debut, c1}).echecs == attendu);
    }
    SECTION("colonnes trop courtes") {
        const TestType backend{baremes()};
        const std::vector<LegislationFailure> attendu{{PersonId::invalid(), LegislationError::SizeMismatch}};
        const std::vector<Assure> deux{c1, c1};
        const Lot lot{deux};
        Colonnes c{2};
        const LiquidationRgOut out{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.cotises, c.autre_1, c.decote,
                                   c.surcote, c.taux, c.montant, c.base, c.autre_2, c.autre_3};
        LiquidationRgIn in = lot.rg();
        in.carriere_longue.debut_activite = in.carriere_longue.debut_activite.first(1);
        CHECK(backend.liquidation_rg(in, out).error() == attendu);
        in = lot.rg();
        in.carriere_longue.annee_2023_avant_reforme = {};
        CHECK(backend.liquidation_rg(in, out).error() == attendu);
        LiquidationFpIn in_fp = lot.fp();
        in_fp.carriere_longue.debut_activite = {};
        CHECK(backend
                  .liquidation_fp(in_fp, LiquidationFpOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree,
                                                          c.decote, c.surcote, c.montant, c.base, c.autre_1, c.autre_2,
                                                          c.autre_3, c.autre_4})
                  .error() == attendu);
        std::vector<std::optional<DebutAvant>> un(1);
        CHECK(backend.debut_activite(lot.debut(), DebutActiviteOut{un}).error() == attendu);
    }
    SECTION("une réforme de la durée requise déplace le seuil, pas celle de l'âge légal") {
        ReformeRg duree;
        duree.decalage_duree_requise = Trimestres{1};
        CHECK_FALSE(rg(TestType{baremes(), duree}, {c1}).pension[0].ouvert());
        ReformeRg age;
        age.decalage_age_ouverture_droits = months{12};
        const Pension p = rg(TestType{baremes(), age}, {c1}).pension[0];
        CHECK(p.ouvert());
        CHECK(p.ouverture == date(2026, 3, 15));
    }
}

TEMPLATE_TEST_CASE("Carrière longue : cas types d'avant novembre 2012", "[fast][legislation][carriere_longue][historique]",
                   CatalaBackend, NativeBackend) {
    // C12 de test_rg_carriere_longue.catala_fr, avec les barèmes publiés.
    const TestType backend{baremes()};
    const Date ne = date(1948, 3, 15);
    const Pension a_56_ans = rg_un(backend, {ne, date(2004, 4, 1), annees(1962, 2003) + annees(2004, 2004, 1)});
    CHECK(a_56_ans.ouvert());
    CHECK(a_56_ans.ouverture == date(2004, 3, 15));
    CHECK(a_56_ans.montant == Cents{125'000});
    CHECK_FALSE(rg_un(backend, {ne, date(2004, 4, 1), annees(1963, 2003) + annees(2004, 2004, 1)}).ouvert());
    const Pension a_58_ans =
        rg_un(backend, {ne, date(2006, 4, 1), annees(1963, 2003) + annees(2004, 2005, 0, 4) + annees(2006, 2006, 1)});
    CHECK(a_58_ans.ouvert());
    CHECK(a_58_ans.ouverture == date(2006, 3, 15));

    const auto ne_en_1949 = [&](int chomage, int vides) {
        return rg_un(backend, {date(1949, 6, 10), date(2008, 7, 1),
                               annees(1965, 1965, 1) + annees(1966, 2007 - chomage - vides) +
                                   annees(2008 - chomage - vides, 2007 - vides, 0, 4) + annees(2008, 2008, 2)});
    };
    CHECK(ne_en_1949(2, 0).ouvert());
    CHECK(ne_en_1949(2, 0).ouverture == date(2008, 6, 10));
    CHECK(ne_en_1949(2, 0).montant == Cents{125'000});
    CHECK_FALSE(ne_en_1949(3, 0).ouvert());  // 159 cotisés : le chômage ne compte pas
    CHECK_FALSE(ne_en_1949(0, 1).ouvert());  // 167 validés
}

TEMPLATE_TEST_CASE("Carrière longue publique : cas types d'avant juillet 2011",
                   "[fast][legislation][carriere_longue][historique]", CatalaBackend, NativeBackend) {
    // Cas 6 de test_fp_historique.catala_fr, avec les barèmes publiés. Traitement de 33 600 €.
    const TestType backend{baremes()};
    const auto publics = [](int debut, int fin) { return annees(debut, fin, 0, 0, 4); };
    const auto agent = [&](Date ne, Date effet, std::vector<Annee> carriere, int jours) {
        return fp_un(backend, {.naissance = ne, .effet = effet, .carriere = std::move(carriere), .jours_services = jours});
    };
    // 59 ans depuis 2005 : 168 trimestres validés, 160 cotisés.
    const Date ne_1946 = date(1946, 3, 15);
    const Pension a_59_ans = agent(ne_1946, date(2005, 4, 1), annees(1962, 1963, 0, 4) + publics(1964, 2004), 14'976);
    CHECK(a_59_ans.ouvert());
    CHECK(a_59_ans.ouverture == date(2005, 3, 15));
    CHECK_FALSE(agent(ne_1946, date(2005, 4, 1), annees(1962, 1964, 0, 4) + publics(1966, 2004), 14'245).ouvert());
    const Date ne_1945 = date(1945, 10, 15);
    CHECK_FALSE(agent(ne_1945, date(2004, 12, 1), publics(1961, 2003), 15'705).ouvert());
    CHECK(agent(ne_1945, date(2005, 1, 1), publics(1962, 2004), 15'706).ouvert());
    // 58 ans depuis juillet 2006, 56 ans depuis 2008 ; le régime général les ouvrait dès 2004.
    const Date ne_1948 = date(1948, 3, 15);
    CHECK_FALSE(agent(ne_1948, date(2006, 6, 1), publics(1963, 2005), 15'706).ouvert());
    const Pension a_58_ans = agent(ne_1948, date(2006, 7, 1), publics(1963, 2005), 15'706);
    CHECK(a_58_ans.ouvert());
    CHECK(a_58_ans.requise == Trimestres{160});
    CHECK(a_58_ans.montant == Cents{210'000});
    const Date ne_1951 = date(1951, 9, 15);
    CHECK_FALSE(agent(ne_1951, date(2007, 12, 1), publics(1965, 2006), 15'340).ouvert());
    CHECK(agent(ne_1951, date(2008, 1, 1), publics(1966, 2007), 15'340).ouvert());
    // Depuis 2009, la durée de la génération : 164 pour 1952, donc 172 cotisés à 56 ans.
    const Date ne_1952 = date(1952, 12, 10);
    CHECK_FALSE(agent(ne_1952, date(2009, 1, 1), publics(1967, 2008), 15'341).ouvert());
    CHECK(agent(ne_1952, date(2009, 1, 1), publics(1966, 2008), 15'706).ouvert());
}

TEST_CASE("Barèmes projetés : les carrières longues gardent le droit en vigueur",
          "[fast][legislation][carriere_longue]") {
    const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    auto publies = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    REQUIRE(publies.has_value());
    const macro::IndicesMacro indices{*h, Year{1949}, Year{2070}};
    CHECK(baremes_depuis_hypotheses(*publies, indices, Year{1950}, Year{2070})->carriere_longue.empty());
    brancher_carrieres_longues(*publies, transitions());
    const auto projetes = baremes_depuis_hypotheses(*publies, indices, Year{1950}, Year{2070});
    REQUIRE(projetes.has_value());
    std::vector<RegleCarriereLongue> avant_20_ans;
    pour_chaque_voie(projetes->carriere_longue, date(1966, 1, 1), date(2060, 1, 1),
                     [&](DebutAvant d, const RegleCarriereLongue& r) {
                         if (d == DebutAvant::Ans20) {
                             avant_20_ans.push_back(r);
                         }
                     });
    CHECK(avant_20_ans == std::vector{RegleCarriereLongue{months{729}, Trimestres{0}}});
    CHECK(duree_requise_avant_2023(projetes->duree_avant_2023, date(1962, 1, 1)) == Trimestres{168});
}

namespace {

/// Tirages d'une personne : flux Philox des tests, un rang par tirage.
class Des {
public:
    explicit Des(std::uint32_t personne) : id_{personne} {}
    /// Entier uniforme de [min, max].
    int entre(int min, int max) {
        const double u = rng::uniform(kCle, id_, rng::EventRank{rang_++});
        return min + std::min(max - min, static_cast<int>(u * (max - min + 1)));
    }
    bool une_fois_sur(int n) { return entre(1, n) == 1; }

private:
    static constexpr rng::StreamKey kCle{rng::Seed{40'402}, rng::StreamId::PopulationSynthetique, Year{2026}};
    PersonId id_;
    std::uint32_t rang_ = 0;
};

/// Assuré au début d'activité précoce et à la carrière presque complète, liquidé autour des âges
/// abaissés. Un tiers est privé, un tiers public, un tiers change de régime une fois.
Assure assure_aleatoire(std::uint32_t i) {
    Des d{i};
    Assure a;
    // Un quart est né du 1er septembre 1961 au 31 décembre 1963 (sauvegarde).
    const bool sauvegarde = d.une_fois_sur(4);
    a.naissance = sauvegarde ? date(1961, 9, 1) + days{d.entre(0, 851)} : date(1958, 1, 1) + days{d.entre(0, 15 * 365)};
    // Un tirage par instruction : l'ordre d'évaluation des arguments n'est pas fixé par la norme,
    // et gcc et clang tireraient des carrières différentes.
    const int mois_effet = d.entre(1, 12);
    const int age_effet = d.entre(57, 64);
    a.effet = date(annee_de(a.naissance) + age_effet, static_cast<unsigned>(mois_effet), 1);
    if (sauvegarde && !d.une_fois_sur(3)) {
        const int mois = d.entre(0, d.une_fois_sur(2) ? 5 : 16);  // d'août 2023 à janvier ou décembre 2024
        a.effet = date(2023 + (7 + mois) / 12, static_cast<unsigned>((7 + mois) % 12 + 1), 1);
    }
    if (d.une_fois_sur(500)) {
        a.effet += days{d.entre(1, 27)};  // pas un premier du mois : échec
    }
    // La moitié des carrières compte 41 à 44 années : la durée est proche du seuil, et chaque
    // trimestre réputé cotisé, pour enfant ou de la clause de sauvegarde peut décider.
    const bool au_seuil = d.une_fois_sur(2);
    // Clause de sauvegarde : 168 ou 169 trimestres au 30 juin 2023, soit une carrière sans trou
    // commencée au milieu de 1981, et un effet dans les cinq mois qui suivent la réforme.
    const bool juste_avant_2023 = sauvegarde && au_seuil;
    if (juste_avant_2023) {
        a.naissance = date(1962, 1, 1) + days{d.entre(0, 729)};
        const int mois = 8 + d.entre(0, 4);
        a.effet = date(2023 + mois / 12, static_cast<unsigned>(mois % 12 + 1), 1);
    }
    const int ne = annee_de(a.naissance);
    const std::chrono::year_month_day effet{a.effet};
    const int fin = static_cast<int>(effet.year());
    const int trimestres_fin = (static_cast<int>(static_cast<unsigned>(effet.month())) - 1) / 3;
    const int debut = juste_avant_2023 ? 1981
                      : au_seuil       ? std::clamp(fin - d.entre(41, 44), ne + 14, ne + 21)
                                       : ne + d.entre(14, 21);
    const int regime = d.entre(0, 2);
    const int bascule = regime == 0 ? 9'999 : regime == 1 ? 0 : d.entre(debut, fin);
    const int chomage = !juste_avant_2023 && d.une_fois_sur(au_seuil ? 4 : 2) ? d.entre(debut, fin) : 9'999;
    const int duree_chomage = d.entre(1, 4);
    const int trou = !juste_avant_2023 && d.une_fois_sur(au_seuil ? 8 : 4) ? d.entre(debut, fin) : 9'999;
    const int foyer = !juste_avant_2023 && d.une_fois_sur(3) ? d.entre(debut, fin) : 9'999;
    const int duree_foyer = d.entre(1, 3);
    for (int y = debut; y <= fin; ++y) {
        int t = y != debut ? 4 : juste_avant_2023 ? d.entre(2, 3) : d.entre(1, 4);
        if (y == trou) {
            t = d.entre(0, 3);
        }
        int assimiles = 0;
        if (y >= chomage && y < chomage + duree_chomage) {
            assimiles = d.entre(1, 4);
            t = std::min(t, d.entre(0, 5 - assimiles));  // parfois cinq trimestres dans l'année
        }
        int avpf = 0;
        if (y >= foyer && y < foyer + duree_foyer) {
            avpf = d.entre(1, 4);
            t = std::min(t, d.entre(0, 5 - avpf));  // même remarque
        }
        if (y == fin) {
            t = std::min(t, trimestres_fin);
            assimiles = std::min(assimiles, trimestres_fin);
            avpf = std::min(avpf, trimestres_fin);
        }
        const bool publique = y >= bascule;
        a.carriere.push_back(Annee{y, publique ? 0 : t, assimiles, publique ? t : 0, avpf});
        if (y == bascule && d.une_fois_sur(2)) {
            a.carriere.back().cotises = d.entre(0, 4);  // deux régimes la même année
        }
        if (y == 2023 && !d.une_fois_sur(8)) {
            const int cotises = a.carriere.back().cotises + a.carriere.back().publics;
            a.annee_2023 = TrimestresAnnee{Trimestres{std::min(cotises, 2)}, Trimestres{std::min(assimiles, 2)}};
        }
    }
    if (d.une_fois_sur(2)) {
        const int au_rg = d.entre(0, 1);
        a.enfants_rg = au_rg * d.entre(1, 16);
        const int au_public = d.entre(0, 1);
        a.enfants_publics = au_public * d.entre(1, 8);
    }
    if (d.une_fois_sur(20)) {
        a.deces = a.effet - days{d.entre(1, 400)};
    }
    a.jours_services = bascule > fin ? 1 : (fin - std::max(debut, bascule) + 1) * 365;
    a.jours_actifs = d.une_fois_sur(5) ? std::min(a.jours_services, 9'000) : 0;
    return a;
}

ReformeRg reforme_aleatoire(std::uint32_t lot) {
    Des d{1'000'000 + lot};
    ReformeRg r;
    if (d.une_fois_sur(2)) {
        return r;  // droit en vigueur
    }
    if (d.une_fois_sur(2)) {
        r.decalage_duree_requise = Trimestres{d.entre(-6, 4)};
    }
    if (d.une_fois_sur(2)) {
        r.decalage_age_ouverture_droits = months{d.entre(-24, 24)};
    }
    if (d.une_fois_sur(4)) {
        r.trimestres_max_par_annee = Trimestres{d.entre(3, 5)};
    }
    // En dernier : les autres tirages restent ceux dont la couverture est mesurée.
    if (r.decalage_duree_requise && d.une_fois_sur(2)) {
        r.decalage_duree_effet_a_partir_du = date(d.entre(2018, 2030), 1, 1);
    }
    return r;
}

std::string ligne(const Pension& p) {
    std::ostringstream os;
    os << static_cast<int>(p.statut) << ' ' << p.ouverture << ' ' << p.requise.value() << ' ' << p.duree.value() << ' '
       << p.decote.value() << ' ' << p.surcote.value() << ' ' << p.montant.value() << ' ' << p.base.value();
    return os.str();
}

/// Branches atteintes par les tirages, dans un régime.
struct Couverture {
    std::size_t calcules = 0;
    std::size_t avancees = 0;      ///< ouverture avancée par une voie de carrière longue
    std::size_t departs = 0;       ///< dont droit ouvert à la date d'effet, avant l'âge légal
    std::size_t avant_59_ans = 0;  ///< par l'ancienne voie des 16 ans, avec huit trimestres de plus
    std::size_t voie_21 = 0;       ///< par la voie des 63 ans
    std::size_t sauvegarde = 0;    ///< taux plein sans la durée requise
    std::size_t avant_2023 = 0;
    std::size_t reputes = 0;       ///< sans les trimestres réputés cotisés, le droit serait fermé
    std::size_t enfants = 0;       ///< sans les trimestres pour enfants, le droit serait fermé
};

}  // namespace

TEST_CASE("Carrière longue : natif = Catala sur 20 000 tirages", "[slow][legislation][carriere_longue]") {
    const auto tirages = static_cast<std::uint32_t>(testing::slow_test_size(20'000));
    constexpr std::uint32_t kLot = 50;
    Couverture au_rg;
    Couverture au_fp;
    std::array<std::size_t, 5> par_debut{};
    std::string diff;
    for (std::uint32_t l = 0; l < tirages / kLot && diff.empty(); ++l) {
        const ReformeRg reforme = reforme_aleatoire(l);
        const CatalaBackend catala{baremes(), reforme};
        const NativeBackend natif{baremes(), reforme};
        std::vector<Assure> assures;
        for (std::uint32_t i = 0; i < kLot; ++i) {
            assures.push_back(assure_aleatoire(l * kLot + i));
        }
        const auto debut = debuts(catala, assures);
        if (debut != debuts(natif, assures)) {
            diff = "débuts d'activité différents, lot " + std::to_string(l);
        }
        for (std::size_t i = 0; i < assures.size(); ++i) {
            assures[i].debut = debut[i];
            const auto rang = debut[i] ? static_cast<std::size_t>(*debut[i] == DebutAvant::Ans16   ? 0
                                                                  : *debut[i] <= DebutAvant::Ans18 ? 1
                                                                  : *debut[i] == DebutAvant::Ans20 ? 2
                                                                                                   : 3)
                                       : 4U;
            ++par_debut[rang];
        }
        // Mêmes assurés, moins une condition : la différence dit laquelle a ouvert le droit.
        std::vector<Assure> sans_debut = assures;
        std::vector<Assure> sans_chomage = assures;
        std::vector<Assure> sans_enfants = assures;
        for (std::size_t i = 0; i < assures.size(); ++i) {
            sans_debut[i].debut = std::nullopt;
            sans_enfants[i].enfants_rg = 0;
            sans_enfants[i].enfants_publics = 0;
            for (Annee& a : sans_chomage[i].carriere) {
                a.assimiles = 0;
            }
        }
        const auto verifie = [&](const auto& liquide, Couverture& couverture, const char* regime) {
            const Resultat c = liquide(catala, assures);
            const Resultat n = liquide(natif, assures);
            if (c.echecs != n.echecs) {
                diff += std::string{regime} + " : échecs différents, lot " + std::to_string(l) + '\n';
                return;
            }
            const Resultat legal = liquide(natif, sans_debut);
            const Resultat chomage = liquide(natif, sans_chomage);
            const Resultat enfants = liquide(natif, sans_enfants);
            for (std::size_t i = 0; i < assures.size(); ++i) {
                if (std::ranges::contains(c.echecs, PersonId{static_cast<std::uint32_t>(i)}, &LegislationFailure::person)) {
                    continue;
                }
                const Pension& p = c.pension[i];
                if (p != n.pension[i]) {
                    std::ostringstream os;
                    os << regime << ", né " << assures[i].naissance << ", effet " << assures[i].effet << " : Catala "
                       << ligne(p) << " ; natif " << ligne(n.pension[i]) << '\n';
                    diff += os.str();
                }
                ++couverture.calcules;
                if (p.ouverture == legal.pension[i].ouverture) {
                    continue;
                }
                ++couverture.avancees;
                const Date effet = assures[i].effet;
                if (assures[i].deces || !p.ouvert() || legal.pension[i].ouvert()) {
                    continue;
                }
                ++couverture.departs;
                const auto age = [&](int ans) {
                    const std::chrono::year_month_day ymd{assures[i].naissance};
                    return Date{std::chrono::sys_days{(ymd.year() + std::chrono::years{ans}) / ymd.month() /
                                                      std::min(ymd.day(), std::chrono::day{28})}};
                };
                couverture.avant_2023 += effet < date(2023, 9, 1) ? 1U : 0U;
                couverture.avant_59_ans += effet < date(2023, 9, 1) && p.ouverture < age(59) ? 1U : 0U;
                couverture.voie_21 += p.ouverture >= age(63) ? 1U : 0U;
                couverture.sauvegarde += p.duree < p.requise ? 1U : 0U;
                couverture.reputes += chomage.pension[i].ouvert() ? 0U : 1U;
                couverture.enfants += enfants.pension[i].ouvert() ? 0U : 1U;
            }
        };
        verifie([](const auto& b, const auto& a) { return rg(b, a); }, au_rg, "régime général");
        verifie([](const auto& b, const auto& a) { return fp(b, a); }, au_fp, "fonction publique");
    }
    CHECK(diff == "");
    const auto resume = [](const char* regime, const Couverture& c) {
        std::ostringstream os;
        os << regime << " : " << c.calcules << " calculés, " << c.avancees << " ouvertures avancées, " << c.departs
           << " départs avant l'âge légal (dont " << c.avant_2023 << " avant septembre 2023, " << c.avant_59_ans
           << " avant 59 ans avec 8 trimestres de plus, " << c.voie_21 << " à 63 ans, " << c.sauvegarde
           << " sans la durée requise, " << c.reputes << " grâce au chômage réputé cotisé, " << c.enfants
           << " grâce aux enfants)\n";
        return os.str();
    };
    std::ostringstream debuts_tires;
    for (const std::size_t n : par_debut) {
        debuts_tires << ' ' << n;
    }
    INFO(resume("régime général", au_rg) << resume("fonction publique", au_fp)
                                         << "débuts (16, 17 ou 18, 20, 21, aucun) :" << debuts_tires.str());
    // Planchers : chaque branche est atteinte. Les effectifs obtenus sont dans docs/plan-J4-bis.md.
    CHECK(std::ranges::all_of(par_debut, [&](std::size_t n) { return n > tirages / 20; }));
    for (const Couverture& c : {au_rg, au_fp}) {
        CHECK(c.calcules > tirages * 9 / 10);
        CHECK(c.departs > tirages / 5);
        CHECK(c.avant_2023 > tirages / 40);
        CHECK(c.avant_59_ans > tirages / 100);
        CHECK(c.voie_21 > tirages / 400);
        CHECK(c.sauvegarde > tirages / 400);
        CHECK(c.reputes > tirages / 100);
        CHECK(c.enfants > tirages / 1'000);
    }
}

namespace {

/// Même carrière, quatorze ans plus tôt : générations 1944 à 1959, effets de 2001 à 2023.
Assure quatorze_ans_plus_tot(Assure a) {
    const auto decale = [](Date d) {
        const std::chrono::year_month_day ymd{d};
        return Date{std::chrono::sys_days{(ymd.year() - std::chrono::years{14}) / ymd.month() /
                                          std::min(ymd.day(), std::chrono::day{28})}};
    };
    a.naissance = decale(a.naissance);
    a.effet = decale(a.effet);
    a.annee_2023 = std::nullopt;
    if (a.deces) {
        a.deces = decale(*a.deces);
    }
    for (Annee& l : a.carriere) {
        l.annee -= 14;
    }
    return a;
}

}  // namespace

TEST_CASE("Carrière longue avant 2013 : natif = Catala sur 20 000 tirages",
          "[slow][legislation][carriere_longue][historique]") {
    const auto tirages = static_cast<std::uint32_t>(testing::slow_test_size(20'000));
    constexpr std::uint32_t kLot = 50;
    std::size_t avant_2011 = 0;    // droits ouverts avant l'âge légal, par rédaction
    std::size_t avant_2012 = 0;
    std::size_t depuis_2012 = 0;
    std::size_t avant_58_ans = 0;
    std::array<std::size_t, 3> publics{};  // de même dans la fonction publique : durée de 160, puis de la génération
    std::size_t publics_avant_1958 = 0;
    std::size_t publics_plus_tard = 0;
    std::string diff;
    for (std::uint32_t l = 0; l < tirages / kLot && diff.empty(); ++l) {
        const ReformeRg reforme = reforme_aleatoire(l);
        const CatalaBackend catala{baremes(), reforme};
        const NativeBackend natif{baremes(), reforme};
        std::vector<Assure> assures;
        for (std::uint32_t i = 0; i < kLot; ++i) {
            assures.push_back(quatorze_ans_plus_tot(assure_aleatoire(5'000'000 + l * kLot + i)));
        }
        const auto debut = debuts(catala, assures);
        if (debut != debuts(natif, assures)) {
            diff = "débuts d'activité différents, lot " + std::to_string(l);
        }
        std::vector<Assure> sans_debut = assures;
        for (std::size_t i = 0; i < assures.size(); ++i) {
            assures[i].debut = debut[i];
        }
        const auto verifie = [&](const auto& liquide, const char* regime) {
            const Resultat c = liquide(catala, assures);
            const Resultat n = liquide(natif, assures);
            if (c.echecs != n.echecs) {
                diff += std::string{regime} + " : échecs différents, lot " + std::to_string(l) + '\n';
            }
            for (std::size_t i = 0; i < assures.size() && diff.empty(); ++i) {
                const bool echec = std::ranges::contains(c.echecs, PersonId{static_cast<std::uint32_t>(i)},
                                                         &LegislationFailure::person);
                if (!echec && c.pension[i] != n.pension[i]) {
                    std::ostringstream os;
                    os << regime << ", né " << assures[i].naissance << ", effet " << assures[i].effet << " : Catala "
                       << ligne(c.pension[i]) << " ; natif " << ligne(n.pension[i]) << '\n';
                    diff += os.str();
                }
            }
            return n;
        };
        const Resultat r = verifie([](const auto& b, const auto& a) { return rg(b, a); }, "régime général");
        const Resultat publique = verifie([](const auto& b, const auto& a) { return fp(b, a); }, "fonction publique");
        const Resultat legal = rg(natif, sans_debut);
        const Resultat legal_public = fp(natif, sans_debut);
        for (std::size_t i = 0; i < assures.size(); ++i) {
            if (!assures[i].deces && publique.pension[i].ouvert() && !legal_public.pension[i].ouvert()) {
                const Date effet = assures[i].effet;
                ++publics[effet < date(2009, 1, 1) ? 0 : effet < date(2011, 7, 1) ? 1 : 2];
                publics_avant_1958 += assures[i].naissance < date(1958, 1, 1) ? 1U : 0U;
            }
            // Avant les dates de L. 25 bis, le régime général ouvre et la fonction publique non.
            publics_plus_tard += !assures[i].deces && !publique.pension[i].ouvert() && r.pension[i].ouvert() &&
                                         assures[i].effet < date(2008, 1, 1)
                                     ? 1U
                                     : 0U;
        }
        for (std::size_t i = 0; i < assures.size(); ++i) {
            if (assures[i].deces || !r.pension[i].ouvert() || legal.pension[i].ouvert()) {
                continue;
            }
            const Date effet = assures[i].effet;
            ++(effet < date(2011, 7, 1) ? avant_2011 : effet < date(2012, 11, 1) ? avant_2012 : depuis_2012);
            avant_58_ans += r.pension[i].ouverture < assures[i].naissance + days{58 * 365} ? 1U : 0U;
        }
    }
    CHECK(diff == "");
    INFO("droits ouverts avant l'âge légal : " << avant_2011 << " avant juillet 2011, " << avant_2012
                                              << " avant novembre 2012, " << depuis_2012 << " ensuite ; "
                                              << avant_58_ans << " avant 58 ans ; publics " << publics[0]
                                              << " avant 2009, " << publics[1] << " avant juillet 2011, "
                                              << publics[2] << " ensuite, " << publics_avant_1958 << " nés avant 1958, "
                                              << publics_plus_tard << " ouverts au seul régime général");
    CHECK(publics[0] > tirages / 400);
    CHECK(publics[1] > tirages / 400);
    CHECK(publics[2] > tirages / 20);
    CHECK(publics_avant_1958 > tirages / 100);
    CHECK(publics_plus_tard > tirages / 1'000);
    CHECK(avant_2011 > tirages / 100);
    CHECK(avant_2012 > tirages / 1'000);
    CHECK(depuis_2012 > tirages / 20);
    CHECK(avant_58_ans > tirages / 1'000);
}
