// Retraite progressive (J4 bis, tâche 8) : cas types R1 à R4 de docs/sources-J4bis.md, § 9, par les
// deux backends, puis jusqu'à toutes les pensions d'une personne (liquider_droits_propres), et natif =
// Catala sur 20 000 tirages qui visent ces règles. Le détail des calculs est dans
// legislation/commun/tests/test_retraite_progressive.catala_fr.

#include "support/engine_support.hpp"
#include "support/faits_population.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/rng/philox.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::days;
using std::chrono::months;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}
constexpr Cents euros(std::int64_t e, std::int64_t centimes = 0) { return Cents{e * 100 + centimes}; }
int annee_de(Date d) { return static_cast<int>(std::chrono::year_month_day{d}.year()); }

/// Barèmes publiés, sauf : coefficients de revalorisation tous égaux à 1 et plafond constant, effets
/// de 2020 à 2045 ; minimum garanti constant. Sans la retraite progressive.
const BaremesRg& baremes_sans_progressive() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        r->annuel.clear();
        r->coefficients.clear();
        for (int y = 2020; y <= 2045; ++y) {
            r->annuel.push_back(ValeursAnnuellesRg{Year{y}, Cents{4'806'000}, Cents{1'202}});
            r->coefficients.push_back(
                TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1940},
                                    std::vector<Coefficient>(static_cast<std::size_t>(y - 1940), Coefficient{1'000})});
        }
        r->minimum_garanti = {MontantDateRg{date(2010, 1, 1), Cents{1'639'619}}};
        const auto t = charger_baremes_transitions(std::filesystem::path{MICROSIM_PARAMS_DIR});
        REQUIRE(t.has_value());
        brancher_carrieres_longues(*r, *t);
        return *std::move(r);
    }();
    return b;
}

const ParametresRetraiteProgressive& parametres() {
    static const ParametresRetraiteProgressive p = [] {
        const auto r = charger_progressive(std::filesystem::path{MICROSIM_PARAMS_DIR} / "retraite_progressive.csv");
        REQUIRE(r.has_value());
        return *r;
    }();
    return p;
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        BaremesRg r = baremes_sans_progressive();
        r.progressive = parametres();
        return r;
    }();
    return b;
}

/// Une année de carrière, régime par régime.
struct Annee {
    int annee;
    Cents salaire;
    int cotises = 4;
    int assimiles = 0;
    int publics = 0;
};

std::vector<Annee> annees(int debut, int fin, Cents salaire, int cotises = 4, int assimiles = 0, int publics = 0) {
    std::vector<Annee> out;
    for (int a = debut; a <= fin; ++a) {
        out.push_back(Annee{a, salaire, cotises, assimiles, publics});
    }
    return out;
}

std::vector<Annee> operator+(std::vector<Annee> a, const std::vector<Annee>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// Un assuré à une date d'effet, vu par les deux régimes ; par défaut celui de R1.
struct Assure {
    Date naissance = date(1966, 5, 10);
    Date effet = date(2026, 6, 1);
    std::optional<Quotite> quotite = Quotite{60};
    std::optional<Cents> plancher = std::nullopt;
    std::vector<Annee> carriere{};
    int trimestres_enfants = 0;
    int enfants = 0;
    std::optional<DebutAvant> debut = std::nullopt;
    std::optional<Date> deces = std::nullopt;
    Jours services{0};
    Jours actifs{0};
    Cents traitement = euros(33'600);
};

/// Entrées des deux liquidations. Les colonnes facultatives restent vides si rien ne les remplit.
class Lot {
public:
    explicit Lot(const std::vector<Assure>& assures) : n_{assures.size()} {
        for (const Assure& a : assures) {
            person_.push_back(PersonId{static_cast<std::uint32_t>(person_.size())});
            naissance_.push_back(a.naissance);
            effet_.push_back(a.effet);
            deces_.push_back(a.deces);
            trimestres_.push_back(Trimestres{a.trimestres_enfants});
            enfants_.push_back(NombreEnfants{a.enfants});
            debut_.push_back(a.debut);
            quotite_.push_back(a.quotite);
            plancher_.push_back(a.plancher);
            services_.push_back(a.services);
            actifs_.push_back(a.actifs);
            traitement_.push_back(a.traitement);
            for (const Annee& l : a.carriere) {
                annee_.push_back(Year{l.annee});
                salaire_.push_back(l.salaire);
                cotises_.push_back(Trimestres{l.cotises});
                assimiles_.push_back(Trimestres{l.assimiles});
                publics_.push_back(Trimestres{l.publics});
            }
            offsets_.push_back(static_cast<std::uint32_t>(annee_.size()));
            const Year derniere{annee_de(a.effet - days{1})};
            annee_services_.push_back(derniere);
            jours_annee_.push_back(Jours{derniere.is_leap() ? 366 : 365});
            offsets_services_.push_back(static_cast<std::uint32_t>(annee_services_.size()));
        }
        aucun_.assign(n_, Trimestres{0});
        annee_2023_.assign(n_, std::nullopt);
        if (std::ranges::none_of(quotite_, [](const auto& q) { return q.has_value(); })) {
            quotite_.clear();
        }
        if (std::ranges::none_of(plancher_, [](const auto& q) { return q.has_value(); })) {
            plancher_.clear();
        }
    }

    [[nodiscard]] LiquidationRgIn rg() const {
        return {person_, naissance_, effet_, trimestres_, enfants_, enfants_, aucun_, deces_,
                CarriereLongueIn{debut_, annee_2023_}, carriere(), quotite_, plancher_};
    }
    [[nodiscard]] LiquidationFpIn fp() const {
        return {person_,    naissance_, effet_,     deces_,       effet_,
                services_,  actifs_,    aucun_,     aucun_,       trimestres_,
                enfants_,   traitement_, jours_annee_, CarriereLongueIn{debut_, annee_2023_},
                carriere(), TraitementsFp{offsets_services_, annee_services_, traitement_, jours_annee_}, quotite_};
    }

private:
    [[nodiscard]] CarriereRg carriere() const { return {offsets_, annee_, salaire_, cotises_, assimiles_, publics_}; }

    std::size_t n_;
    std::vector<PersonId> person_;
    std::vector<Date> naissance_, effet_;
    std::vector<std::optional<Date>> deces_;
    std::vector<Trimestres> trimestres_, aucun_;
    std::vector<NombreEnfants> enfants_;
    std::vector<std::optional<DebutAvant>> debut_;
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    std::vector<std::optional<Quotite>> quotite_;
    std::vector<std::optional<Cents>> plancher_;
    std::vector<Jours> services_, actifs_, jours_annee_;
    std::vector<Cents> traitement_;
    std::vector<std::uint32_t> offsets_{0}, offsets_services_{0};
    std::vector<Year> annee_, annee_services_;
    std::vector<Cents> salaire_;
    std::vector<Trimestres> cotises_, assimiles_, publics_;
};

/// Sorties d'une liquidation. Au régime général, `autre` est la pension sans majoration, et `taux`
/// est calculé ; dans la fonction publique, `autre` est le complément du minimum garanti.
struct Pension {
    StatutLiquidation statut{};
    Date ouverture;
    Trimestres requise, duree, decote, surcote;
    Taux taux;
    Cents montant, base, montant_surcote, sans_decote, autre;

    friend bool operator==(const Pension&, const Pension&) = default;
    [[nodiscard]] bool ouvert() const { return statut == StatutLiquidation::Liquidee; }
};

struct Resultat {
    std::vector<Pension> pension;
    std::vector<LegislationFailure> echecs;
};

struct Colonnes {
    explicit Colonnes(std::size_t n)
        : statut(n), ouverture(n), requise(n), liquidables(n), duree(n), cotises(n), decote(n), surcote(n), taux(n),
          montant(n), base(n), montant_surcote(n), sans_decote(n), sam(n), autre(n) {}
    std::vector<StatutLiquidation> statut;
    std::vector<Date> ouverture;
    std::vector<Trimestres> requise, liquidables, duree, cotises, decote, surcote;
    std::vector<Taux> taux;
    std::vector<Cents> montant, base, montant_surcote, sans_decote, sam, autre;

    [[nodiscard]] Resultat resultat(const BatchResult& r) const {
        Resultat out;
        out.echecs = r ? std::vector<LegislationFailure>{} : r.error();
        for (std::size_t i = 0; i < statut.size(); ++i) {
            out.pension.push_back(Pension{statut[i], ouverture[i], requise[i], duree[i], decote[i], surcote[i], taux[i],
                                          montant[i], base[i], montant_surcote[i], sans_decote[i], autre[i]});
        }
        return out;
    }
};

template <class B>
Resultat rg(const B& backend, const std::vector<Assure>& assures) {
    const Lot lot{assures};
    Colonnes c{assures.size()};
    return c.resultat(backend.liquidation_rg(
        lot.rg(), LiquidationRgOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.cotises, c.sam, c.decote,
                                   c.surcote, c.taux, c.montant, c.base, c.montant_surcote, c.sans_decote, c.autre}));
}

template <class B>
Resultat fp(const B& backend, const std::vector<Assure>& assures) {
    const Lot lot{assures};
    Colonnes c{assures.size()};
    return c.resultat(backend.liquidation_fp(
        lot.fp(), LiquidationFpOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.decote, c.surcote,
                                   c.montant, c.base, c.montant_surcote, c.sans_decote, c.autre, c.sam}));
}

template <class B>
Pension rg_un(const B& backend, const Assure& a) {
    const Resultat r = rg(backend, {a});
    REQUIRE(r.echecs.empty());
    return r.pension.front();
}

template <class B>
Pension fp_un(const B& backend, const Assure& a) {
    const Resultat r = fp(backend, {a});
    REQUIRE(r.echecs.empty());
    return r.pension.front();
}

/// Part versée d'un montant entier.
template <class B>
Cents servi(const B& backend, Cents entier, Quotite quotite = Quotite{60}) {
    const std::array person{PersonId{0}};
    const std::array montant{entier};
    const std::array quotites{quotite};
    std::array out{Cents{-1}};
    REQUIRE(backend.fraction_progressive({person, montant, quotites}, {out}).has_value());
    return out[0];
}

/// Coefficient d'anticipation.
template <class B>
Taux coefficient(const B& backend, int decote, std::optional<NatureLiquidation> nature) {
    const std::array person{PersonId{0}};
    const std::array naissance{date(1966, 5, 10)};
    const std::array effet{date(2026, 6, 1)};
    const std::array points{PointsAcquis{.depuis_2019 = CentiPoints{500'000}}};
    const std::array manquants{Trimestres{decote}};
    const std::array enfants{NombreEnfants{0}};
    const std::array natures{nature.value_or(NatureLiquidation::Definitive)};
    std::array out{Taux{-1}};
    std::array total{CentiPoints{-1}};
    std::array majoration{CentiPoints{-1}};
    std::array montant{Cents{-1}};
    std::array base{Cents{-1}};
    std::array pleine{Cents{-1}};
    const std::span<const NatureLiquidation> colonne{natures};
    REQUIRE(backend
                .liquidation_agirc_arrco({person, naissance, effet, points, manquants, enfants,
                                          nature ? colonne : std::span<const NatureLiquidation>{}},
                                         {total, out, majoration, montant, base, pleine})
                .has_value());
    return out[0];
}

const Cents kSalaire = euros(30'000);

/// 160 trimestres (R1).
std::vector<Annee> carriere_r1() {
    return annees(1986, 1986, kSalaire, 3) + annees(1987, 2025, kSalaire) + annees(2026, 2026, euros(12'500), 1);
}
std::vector<Annee> carriere_149() {
    return annees(1989, 2025, kSalaire) + annees(2026, 2026, euros(12'500), 1);
}
std::vector<Annee> carriere_150() { return annees(1988, 1988, kSalaire, 1) + carriere_149(); }
/// Privé puis public (R4), jusqu'au 1er juin 2026.
std::vector<Annee> carriere_r4() {
    return annees(1986, 2000, euros(24'000)) + annees(2001, 2001, Cents{0}, 0, 0, 2) +
           annees(2002, 2025, Cents{0}, 0, 0, 4) + annees(2026, 2026, Cents{0}, 0, 0, 2);
}

}  // namespace

TEMPLATE_TEST_CASE("Retraite progressive : cas types du régime général", "[fast][legislation][progressive]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const Assure r1{.carriere = carriere_r1()};

    SECTION("R1 : fraction d'une pension avec décote") {
        const Pension p = rg_un(backend, r1);
        CHECK(p.ouvert());
        CHECK(p.ouverture == date(2026, 5, 10));
        CHECK(p.decote == Trimestres{12});
        CHECK(p.taux == Taux{42'500});
        CHECK(p.montant == euros(988, 37));
        CHECK(p.autre == euros(988, 37));
        CHECK(servi(backend, p.montant) == euros(395, 35));
        CHECK(coefficient(backend, 12, NatureLiquidation::Provisoire) == Taux{88'000});
        // Hors retraite progressive, rien avant l'âge légal.
        Assure ordinaire = r1;
        ordinaire.quotite = std::nullopt;
        CHECK_FALSE(rg_un(backend, ordinaire).ouvert());
    }
    SECTION("R1 : refus") {
        const auto ouvert = [&](Assure a) {
            const Pension p = rg_un(backend, a);
            CHECK((p.montant > Cents{0}) == p.ouvert());
            return p.ouvert();
        };
        for (const auto& [quotite, attendu] :
             {std::pair{39, false}, {40, true}, {60, true}, {80, true}, {81, false}, {100, false}}) {
            Assure a = r1;
            a.quotite = Quotite{quotite};
            INFO(quotite);
            CHECK(ouvert(a) == attendu);
        }
        CHECK_FALSE(ouvert({.carriere = carriere_149()}));
        CHECK(ouvert({.carriere = carriere_150()}));
        CHECK_FALSE(ouvert({.effet = date(2026, 5, 1), .carriere = carriere_r1()}));
        // Âge de 60 ans, pour les effets à compter du 1er septembre 2025.
        const auto ne_en_1965 = [](Date effet) {
            return Assure{.naissance = date(1965, 5, 10), .effet = effet, .carriere = annees(1985, 2024, kSalaire)};
        };
        CHECK_FALSE(ouvert(ne_en_1965(date(2025, 8, 1))));
        CHECK(ouvert(ne_en_1965(date(2025, 9, 1))));
    }
    SECTION("R2 : décote limitée à 25 %") {
        const Pension p = rg_un(backend, {.carriere = carriere_150()});
        CHECK(p.decote == Trimestres{22});
        CHECK(p.taux == Taux{37'500});
        CHECK(p.montant == euros(817, 59));
        CHECK(servi(backend, p.montant) == euros(327, 4));
        CHECK(coefficient(backend, 22, NatureLiquidation::Provisoire) == Taux{78'000});
        CHECK(coefficient(backend, 22, NatureLiquidation::Definitive) == Taux{74'500});
        CHECK(coefficient(backend, 22, std::nullopt) == Taux{74'500});
        BaremesRg sans_limite = baremes();
        sans_limite.progressive->minoration_maximale = Taux{100'000};
        const Pension q = rg_un(TestType{sans_limite}, {.carriere = carriere_150()});
        CHECK(q.taux == Taux{36'250});
        CHECK(q.montant == euros(790, 33));
    }
    SECTION("R3 : trois enfants, puis plancher de la pension complète") {
        const Pension p =
            rg_un(backend, {.carriere = annees(1989, 2010, kSalaire) + annees(2011, 2025, Cents{0}, 0, 4),
                            .trimestres_enfants = 24, .enfants = 3});
        CHECK(p.taux == Taux{50'000});
        CHECK(p.montant == euros(1'375));
        CHECK(p.autre == euros(1'250));
        CHECK(servi(backend, p.montant) == euros(550));

        // Salaires déjà revalorisés ; 25 années au plus.
        ReformeRg reforme;
        reforme.reduction_annees_sam_plusieurs_enfants = std::chrono::years{0};
        const TestType sur_25_ans{baremes(), reforme};
        Assure complete{.effet = date(2029, 9, 1), .quotite = std::nullopt, .plancher = euros(1'317, 42),
                        .carriere = annees(1989, 2010, euros(31'500)) + annees(2011, 2025, Cents{0}, 0, 4) +
                                    annees(2026, 2028, euros(13'500)) + annees(2029, 2029, euros(8'000), 2),
                        .trimestres_enfants = 24, .enfants = 3};
        const Pension c = rg_un(sur_25_ans, complete);
        CHECK(c.surcote == Trimestres{3});
        CHECK(c.montant_surcote == euros(45, 84));
        CHECK(c.autre == euros(1'317, 42));
        CHECK(c.montant == euros(1'449, 16));
        CHECK(c.base == euros(1'271, 58));
        CHECK(c.sans_decote == euros(1'271, 58));
        const Pension sur_23_ans = rg_un(backend, complete);  // au-dessus du plancher
        CHECK(sur_23_ans.autre == euros(1'327, 89));
        for (const auto& [plancher, attendu] : {std::pair{std::optional<Cents>{}, euros(1'268, 34)},
                                                {std::optional{euros(1'268, 33)}, euros(1'268, 34)},
                                                {std::optional{euros(1'268, 34)}, euros(1'268, 34)},
                                                {std::optional{euros(1'268, 35)}, euros(1'268, 35)}}) {
            complete.plancher = plancher;
            CHECK(rg_un(sur_25_ans, complete).autre == attendu);
        }
        // Un plancher n'ouvre aucun droit.
        complete.effet = date(2029, 8, 1);
        complete.plancher = euros(5'000);
        const Pension trop_tot = rg_un(sur_25_ans, complete);
        CHECK_FALSE(trop_tot.ouvert());
        CHECK(trop_tot.montant == Cents{0});
        CHECK(trop_tot.autre == Cents{0});
    }
    SECTION("Surcote d'une liquidation demandée après l'âge légal") {
        const Pension p = rg_un(backend, {.naissance = date(1963, 5, 10), .effet = date(2027, 6, 1),
                                          .carriere = annees(1983, 2026, kSalaire) + annees(2027, 2027, euros(12'500), 1)});
        CHECK(p.surcote == Trimestres{4});
        CHECK(p.montant_surcote == euros(62, 50));
        CHECK(p.autre == euros(1'312, 50));
        CHECK(servi(backend, p.montant) == euros(525));
    }
    SECTION("Carrière longue : l'assuré choisit") {
        Assure a{.carriere = annees(1983, 2025, kSalaire), .debut = DebutAvant::Ans18};
        CHECK(rg_un(backend, a).ouvert());
        CHECK(rg_un(backend, a).montant == euros(1'250));
        a.quotite = Quotite{90};
        CHECK_FALSE(rg_un(backend, a).ouvert());
        a.quotite = std::nullopt;
        CHECK(rg_un(backend, a).ouvert());
    }
    SECTION("Demandes incohérentes, barème absent") {
        const auto echec = [](const auto& b, const Assure& a) {
            const Resultat r = rg(b, {Assure{.carriere = carriere_r1()}, a});
            REQUIRE(r.echecs.size() == 1);
            CHECK(r.echecs[0].person == PersonId{1});
            return r.echecs[0].error;
        };
        Assure mort = r1;
        mort.deces = date(2026, 5, 20);
        CHECK(echec(backend, mort) == LegislationError::AssertionFailed);
        Assure deux = r1;
        deux.plancher = euros(100);
        CHECK(echec(backend, deux) == LegislationError::AssertionFailed);

        const TestType sans{baremes_sans_progressive()};
        const Resultat r = rg(sans, {r1, Assure{.quotite = std::nullopt, .carriere = carriere_r1()}});
        CHECK(r.echecs == std::vector{LegislationFailure{PersonId{0}, LegislationError::MissingBareme}});
        CHECK_FALSE(r.pension[1].ouvert());
    }
    SECTION("Colonnes facultatives : vides, ou une valeur par ligne") {
        const Lot lot{{r1, r1}};
        Colonnes c{2};
        const LiquidationRgOut out{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.cotises, c.sam, c.decote,
                                   c.surcote, c.taux, c.montant, c.base, c.montant_surcote, c.sans_decote, c.autre};
        const auto refuse = [&](const LiquidationRgIn& in, const LiquidationRgOut& o) {
            const BatchResult r = backend.liquidation_rg(in, o);
            return !r && r.error().front().error == LegislationError::SizeMismatch;
        };
        const std::vector<std::optional<Cents>> planchers(1);
        LiquidationRgIn in = lot.rg();
        CHECK_FALSE(refuse(in, out));
        in.provisoire = in.provisoire.first(1);
        CHECK(refuse(in, out));
        in = lot.rg();
        in.plancher = planchers;
        CHECK(refuse(in, out));
        LiquidationRgOut court = out;
        court.pension_sans_majoration = court.pension_sans_majoration.first(1);
        CHECK(refuse(lot.rg(), court));
    }
}

TEMPLATE_TEST_CASE("Retraite progressive : cas types de la fonction publique",
                   "[fast][legislation][fonction_publique][progressive]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};

    SECTION("R4 : polypensionné") {
        Assure a{.carriere = carriere_r4(), .services = Jours{9'131}};
        const Pension p = fp_un(backend, a);
        CHECK(p.ouvert());
        CHECK(p.ouverture == date(2026, 5, 10));
        CHECK(p.duree == Trimestres{160});
        CHECK(p.decote == Trimestres{12});
        CHECK(p.montant == euros(1'037, 79));
        CHECK(p.autre == Cents{0});
        CHECK(servi(backend, p.montant) == euros(415, 12));
        const Pension privee = rg_un(backend, a);
        CHECK(privee.decote == Trimestres{12});
        CHECK(privee.montant == euros(296, 51));
        CHECK(servi(backend, privee.montant) == euros(118, 60));

        a.enfants = 3;  // L. 18
        CHECK(fp_un(backend, a).montant == euros(1'141, 57));
        CHECK(servi(backend, euros(1'141, 57)) == euros(456, 63));
        a.enfants = 0;
        a.quotite = Quotite{81};
        CHECK_FALSE(fp_un(backend, a).ouvert());
        a.quotite = std::nullopt;
        CHECK_FALSE(fp_un(backend, a).ouvert());

        const Assure complete{.effet = date(2029, 9, 1), .quotite = std::nullopt,
                              .carriere = annees(1986, 2000, euros(24'000)) + annees(2001, 2001, Cents{0}, 0, 0, 2) +
                                          annees(2002, 2028, Cents{0}, 0, 0, 4) + annees(2029, 2029, Cents{0}, 0, 0, 3),
                              .services = Jours{9'844}};
        CHECK(fp_un(backend, complete).montant == euros(1'318, 60));
        CHECK(rg_un(backend, complete).montant == euros(348, 84));
    }
    SECTION("Minimum garanti : aux conditions ordinaires") {
        const Pension p = fp_un(backend, {.carriere = annees(1983, 1983, Cents{0}, 0, 0, 2) +
                                                      annees(1984, 2025, Cents{0}, 0, 0, 4) +
                                                      annees(2026, 2026, Cents{0}, 0, 0, 2),
                                          .services = Jours{15'706}, .traitement = euros(20'000)});
        CHECK(p.base == euros(1'250));
        CHECK(p.autre == euros(116, 35));
        CHECK(p.montant == euros(1'366, 35));
        CHECK(servi(backend, p.montant) == euros(546, 54));
        CHECK(fp_un(backend, {.carriere = carriere_r4(), .services = Jours{9'131}, .traitement = euros(20'000)}).autre ==
              Cents{0});
    }
    SECTION("Surcote") {
        const Pension p = fp_un(backend, {.naissance = date(1963, 5, 10), .effet = date(2027, 6, 1),
                                          .carriere = annees(1984, 1984, Cents{0}, 0, 0, 2) +
                                                      annees(1985, 2026, Cents{0}, 0, 0, 4) +
                                                      annees(2027, 2027, Cents{0}, 0, 0, 2),
                                          .services = Jours{15'705}});
        CHECK(p.surcote == Trimestres{2});
        CHECK(p.montant == euros(2'152, 50));
        CHECK(servi(backend, p.montant) == euros(861));
    }
    SECTION("Catégorie active : 60 ans aussi") {
        Assure a{.naissance = date(1968, 5, 10), .effet = date(2026, 10, 1), .quotite = std::nullopt,
                 .carriere = annees(1988, 2025, Cents{0}, 0, 0, 4), .services = Jours{14'000}, .actifs = Jours{14'000}};
        CHECK(fp_un(backend, a).ouvert());
        a.quotite = Quotite{60};
        CHECK_FALSE(fp_un(backend, a).ouvert());
        a.effet = date(2028, 6, 1);
        CHECK(fp_un(backend, a).ouvert());
    }
    SECTION("Demande incohérente, barème absent, taille") {
        Assure mort{.carriere = carriere_r4(), .services = Jours{9'131}};
        mort.deces = date(2026, 5, 20);
        CHECK(fp(backend, {mort}).echecs == std::vector{LegislationFailure{PersonId{0}, LegislationError::AssertionFailed}});
        mort.deces = std::nullopt;
        CHECK(fp(TestType{baremes_sans_progressive()}, {mort}).echecs ==
              std::vector{LegislationFailure{PersonId{0}, LegislationError::MissingBareme}});
        const Lot lot{{mort, mort}};
        LiquidationFpIn in = lot.fp();
        in.provisoire = in.provisoire.first(1);
        Colonnes c{2};
        const BatchResult r = backend.liquidation_fp(
            in, LiquidationFpOut{c.statut, c.ouverture, c.requise, c.liquidables, c.duree, c.decote, c.surcote, c.montant,
                                 c.base, c.montant_surcote, c.sans_decote, c.autre, c.sam});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().front().error == LegislationError::SizeMismatch);
    }
}

TEMPLATE_TEST_CASE("Retraite progressive : fraction servie", "[fast][legislation][progressive]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes_sans_progressive()};  // aucun barème n'y est lu
    CHECK(servi(backend, euros(988, 37), Quotite{80}) == euros(197, 67));
    CHECK(servi(backend, euros(988, 37), Quotite{40}) == euros(593, 2));
    CHECK(servi(backend, euros(988, 37), Quotite{100}) == Cents{0});
    CHECK(servi(backend, euros(988, 37), Quotite{0}) == euros(988, 37));
    CHECK(servi(backend, Cents{5}, Quotite{70}) == Cents{2});  // 1,5 centime
    CHECK(servi(backend, Cents{0}) == Cents{0});

    const std::vector<PersonId> person{PersonId{0}, PersonId{1}, PersonId{2}, PersonId{3}};
    const std::vector<Cents> entier{Cents{100}, Cents{-1}, Cents{100}, Cents{100}};
    const std::vector<Quotite> quotite{Quotite{60}, Quotite{60}, Quotite{101}, Quotite{-1}};
    std::vector<Cents> out(4);
    const BatchResult r = backend.fraction_progressive({person, entier, quotite}, {out});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector{LegislationFailure{PersonId{1}, LegislationError::AssertionFailed},
                                   LegislationFailure{PersonId{2}, LegislationError::AssertionFailed},
                                   LegislationFailure{PersonId{3}, LegislationError::AssertionFailed}});
    CHECK(out[0] == Cents{40});
    CHECK_FALSE(backend.fraction_progressive({person, entier, quotite}, {std::span{out}.first(3)}).has_value());
}

namespace {

using namespace microsim::testing;

/// Carrières privée et publique inscrites telles quelles, sans rejeu : les droits sont ceux des cas
/// types, à la date d'effet.
class Dossiers {
public:
    Population pop{Year{2026}};

    PersonId personne(Date naissance, EpisodeState emploi = EpisodeState::EmploymentPrivate,
                      Date debut = date(1986, 1, 1)) {
        const PersonId p = add_person(pop, add_household(pop), naissance);
        add_episode(pop, p, debut, std::nullopt, emploi, euros(33'600));
        return p;
    }
    void compte(PersonId p, const std::vector<Annee>& carriere) {
        for (const Annee& a : carriere) {
            if (a.cotises + a.assimiles > 0) {
                add_droits_rg(pop, p, Year{a.annee}, a.salaire, Trimestres{a.cotises}, Trimestres{a.assimiles});
            }
        }
    }
    void points(PersonId p, std::int64_t points) { add_droits_agirc_arrco(pop, p, Year{2025}, CentiPoints{points * 100}); }
    void enfants(PersonId p, int n) {
        for (int i = 0; i < n; ++i) {
            add_filiation(pop, p, add_person(pop, add_household(pop), date(1990 + 2 * i, 3, 1)));
        }
    }
    /// 1er juin 2001 - 31 mai 2026, 33 600 € par an.
    PersonId polypensionne() {
        const PersonId p = personne(date(1966, 5, 10), EpisodeState::EmploymentFpSedentaire, date(2001, 6, 1));
        compte(p, annees(1986, 2000, euros(24'000)));
        for (int y = 2001; y <= 2026; ++y) {
            const int annee = Year{y}.is_leap() ? 366 : 365;
            const int jours = y == 2001 ? 214 : y == 2026 ? 151 : annee;
            add_droits_fp(pop, p, Year{y}, Cents{(3'360'000LL * jours + annee / 2) / annee}, Jours{jours}, Jours{0},
                          Trimestres{jours < 365 ? 2 : 4});
        }
        return p;
    }
};

template <class Backend>
class Droit {
public:
    explicit Droit(const BaremesRg& b)
        : backend_{b}, indices_{test_hypotheses(), Year{1900}, Year{2100}},
          ctx_{LegislationBackendRef{backend_}, &indices_, test_parts_fp()} {}
    Droit(const Droit&) = delete;
    Droit& operator=(const Droit&) = delete;
    [[nodiscard]] const ContexteRg& ctx() const { return ctx_; }

private:
    Backend backend_;
    macro::IndicesMacro indices_;
    ContexteRg ctx_;
};

/// Demande de retraite progressive à 60 %, au 1er juin 2026.
DepartEnRetraite demande(PersonId p, bool publique = false) {
    const Date effet = date(2026, 6, 1);
    return {.person = p, .effet_public = publique ? std::optional{effet} : std::nullopt, .effet_rg = effet,
            .progressive = Quotite{60}};
}

}  // namespace

TEMPLATE_TEST_CASE("Retraite progressive : toutes les pensions d'une personne", "[fast][legislation][progressive]",
                   CatalaBackend, NativeBackend) {
    const Droit<TestType> droit{baremes()};
    Dossiers d;
    const PersonId r1 = d.personne(date(1966, 5, 10));
    d.compte(r1, carriere_r1());
    d.points(r1, 6'000);
    const PersonId r2 = d.personne(date(1966, 5, 10));
    d.compte(r2, carriere_150());
    d.points(r2, 5'000);
    const PersonId r3 = d.personne(date(1966, 5, 10));
    d.compte(r3, annees(1989, 2010, kSalaire) + annees(2011, 2025, Cents{0}, 0, 4));
    d.enfants(r3, 3);
    const PersonId r4 = d.polypensionne();
    const PersonId modeste = d.personne(date(1966, 5, 10));
    d.compte(modeste, annees(1983, 1983, euros(12'000), 3) + annees(1984, 2025, euros(12'000)) +
                          annees(2026, 2026, euros(5'000), 1));
    const PersonId ecretee = d.personne(date(1966, 5, 10));  // 600 € de complémentaire
    d.compte(ecretee, annees(1983, 1983, euros(12'000), 3) + annees(1984, 2025, euros(12'000)) +
                          annees(2026, 2026, euros(5'000), 1));
    add_droits_agirc_arrco(d.pop, ecretee, Year{2025}, CentiPoints{500'487});
    const FaitsPopulation f{d.pop};

    SECTION("Cas types : montants entiers, et fractions servies") {
        const std::vector demandes{demande(r1), demande(r2),      demande(r3),
                                   demande(r4, true), demande(modeste), demande(ecretee)};
        const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, demandes);
        REQUIRE(r.echecs.empty());
        REQUIRE(r.pensions.size() == demandes.size());
        const auto servies = [&](std::size_t i) {
            const FractionsServies& s = r.pensions[i].servies.value();
            return std::array{s.publique, s.rg, s.agirc_arrco};
        };
        CHECK(r.pensions[0].rg.total == euros(988, 37));
        CHECK(r.pensions[0].rg_sans_majoration == euros(988, 37));
        CHECK(r.pensions[0].rg_manquants == Trimestres{12});
        CHECK(r.pensions[0].agirc_arrco.value().montants.total == euros(632, 98));
        CHECK(servies(0) == std::array{Cents{0}, euros(395, 35), euros(253, 19)});

        CHECK(r.pensions[1].rg.total == euros(817, 59));
        CHECK(r.pensions[1].agirc_arrco.value().montants.total == euros(467, 55));
        CHECK(servies(1) == std::array{Cents{0}, euros(327, 4), euros(187, 2)});

        CHECK(r.pensions[2].rg.total == euros(1'375));
        CHECK(r.pensions[2].rg_sans_majoration == euros(1'250));
        CHECK(servies(2) == std::array{Cents{0}, euros(550), Cents{0}});

        CHECK(r.pensions[3].publique.value().montants.total == euros(1'037, 79));
        CHECK(r.pensions[3].rg.total == euros(296, 51));
        CHECK(servies(3) == std::array{euros(415, 12), euros(118, 60), Cents{0}});

        // Minimum contributif, comparé à son plafond sur les montants entiers.
        CHECK(r.pensions[4].rg.minimum == euros(403, 94));
        CHECK(r.pensions[4].rg.total == euros(903, 94));
        CHECK(r.pensions[4].rg_sans_majoration == euros(500));
        CHECK(servies(4) == std::array{Cents{0}, euros(361, 58), Cents{0}});
        CHECK(r.pensions[5].agirc_arrco.value().montants.total == euros(600));
        CHECK(r.pensions[5].rg.minimum == euros(344, 89));
    }
    SECTION("Une liquidation définitive n'a pas de fraction, et un plancher sans provisoire s'applique") {
        const PersonId p = PersonId{r1};
        Population& pop = d.pop;
        pop.get_mut<persons::BirthDate>()[p] = date(1963, 5, 10);  // âge légal atteint en février 2026
        DepartEnRetraite x{.person = p, .effet_public = std::nullopt, .effet_rg = date(2026, 6, 1)};
        const auto liquide = [&] {
            const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, std::span{&x, 1});
            REQUIRE(r.echecs.empty());
            return r.pensions.front();
        };
        const PensionsLiquidees sans = liquide();
        CHECK_FALSE(sans.servies.has_value());
        CHECK(sans.rg.total < euros(1'200));
        x.plancher_rg = euros(1'200);
        const PensionsLiquidees avec = liquide();
        CHECK_FALSE(avec.servies.has_value());
        CHECK(avec.rg.total == euros(1'200));
        CHECK(avec.rg.base + avec.rg.surcote == euros(1'200));
        CHECK(avec.agirc_arrco.value().montants == sans.agirc_arrco.value().montants);
    }
    SECTION("Refus et demandes incohérentes, sans effet sur les autres") {
        const Date effet = date(2026, 6, 1);
        const auto echecs = [&](DepartEnRetraite x) {
            const std::vector demandes{x, demande(r2)};
            const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, demandes);
            REQUIRE(r.echecs.size() == 1);
            CHECK(r.echecs[0].echec.person == x.person);
            CHECK_FALSE(r.pensions[0].valide);
            CHECK_FALSE(r.pensions[0].servies.has_value());
            CHECK(r.pensions[1].valide);
            CHECK(r.pensions[1].servies.value().rg == euros(327, 4));
            return std::pair{r.echecs[0].appel, r.echecs[0].echec.error};
        };
        constexpr auto kIncoherente = std::pair{LegislationCall::Progressive, LegislationError::InvalidInput};
        const auto avec = [&](PersonId p, auto&& change) {
            DepartEnRetraite x = demande(p);
            change(x);
            return x;
        };
        CHECK(echecs(avec(r1, [](auto& x) { x.progressive = Quotite{81}; })) ==
              std::pair{LegislationCall::Liquidation, LegislationError::DroitNonOuvert});
        CHECK(echecs(avec(r1, [](auto& x) { x.effet_rg = date(2026, 5, 1); })) ==
              std::pair{LegislationCall::Liquidation, LegislationError::DroitNonOuvert});
        CHECK(echecs(avec(r4, [&](auto& x) { x.effet_public = effet; x.progressive = Quotite{39}; })) ==
              std::pair{LegislationCall::LiquidationFp, LegislationError::DroitNonOuvert});
        // Une même fraction dans tous les régimes de base, à la même date.
        CHECK(echecs(demande(r4)) == kIncoherente);
        CHECK(echecs(avec(r4, [&](auto& x) { x.effet_public = effet; x.effet_rg = std::nullopt; })) == kIncoherente);
        CHECK(echecs(avec(r4, [&](auto& x) { x.effet_public = date(2026, 7, 1); })) == kIncoherente);
        CHECK(echecs(avec(r1, [](auto& x) { x.effet_rg = std::nullopt; })) == kIncoherente);
        // Un seul échec : une demande incohérente n'est pas liquidée, même là où elle serait refusée.
        CHECK(echecs(avec(r4, [&](auto& x) {
                  x.effet_public = date(2026, 7, 1);
                  x.progressive = Quotite{39};
              })) == kIncoherente);
        // Aucune pension personnelle déjà servie, aucune retraite progressive antérieure.
        CHECK(echecs(avec(r1, [](auto& x) { x.publique_servie = MontantsPensionRg{}; })) == kIncoherente);
        CHECK(echecs(avec(r1, [](auto& x) { x.rente_rafp = Cents{1}; })) == kIncoherente);
        CHECK(echecs(avec(r1, [](auto& x) { x.plancher_rg = Cents{1}; })) == kIncoherente);
    }
    SECTION("Paramètres absents") {
        const Droit<TestType> sans{baremes_sans_progressive()};
        const std::vector demandes{demande(r1), demande(r4, true)};
        const ResultatLiquidations r = liquider_droits_propres(sans.ctx(), f.faits, demandes);
        REQUIRE(r.echecs.size() == 2);
        CHECK(r.echecs[0].echec == LegislationFailure{r4, LegislationError::MissingBareme});
        CHECK(r.echecs[1].echec == LegislationFailure{r1, LegislationError::MissingBareme});
    }
}

TEST_CASE("Retraite progressive : lots de plusieurs tranches", "[slow][legislation][progressive][omp]") {
    // La colonne facultative d'une tranche est la sienne, pas celle de la première : la dernière
    // ligne, seule dans sa tranche, diffère de toutes les autres.
    constexpr std::size_t kTranche = 16'384;  // tranches.hpp ; 64 pour le régime général
    BaremesRg b = baremes();
    b.progressive->duree_minimale = Trimestres{0};
    const Droit<NativeBackend> droit{b};

    SECTION("Régime général : quotité") {
        Dossiers d;
        std::vector<DepartEnRetraite> demandes;
        for (int i = 0; i <= 64; ++i) {
            const PersonId p = d.personne(date(1966, 5, 10));
            d.compte(p, annees(2020, 2025, kSalaire));
            demandes.push_back(demande(p));
        }
        demandes.back().progressive = Quotite{90};
        const FaitsPopulation f{d.pop};
        const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, demandes);
        REQUIRE(r.echecs.size() == 1);
        CHECK(r.echecs[0].appel == LegislationCall::Liquidation);
        CHECK(r.echecs[0].echec == LegislationFailure{demandes.back().person, LegislationError::DroitNonOuvert});
    }
    SECTION("Régime général : plancher") {
        Dossiers d;
        std::vector<DepartEnRetraite> demandes;
        for (int i = 0; i <= 64; ++i) {
            const PersonId p = d.personne(date(1963, 5, 10));  // âge légal atteint
            d.compte(p, annees(2020, 2025, kSalaire));
            demandes.push_back({.person = p, .effet_public = std::nullopt, .effet_rg = date(2026, 6, 1)});
        }
        demandes.back().plancher_rg = euros(1'000);
        const FaitsPopulation f{d.pop};
        const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, demandes);
        REQUIRE(r.echecs.empty());
        CHECK(r.pensions.front().rg.total < euros(1'000));
        CHECK(r.pensions.back().rg.total == euros(1'000));
    }
    SECTION("Fonction publique : quotité") {
        Dossiers d;
        std::vector<DepartEnRetraite> demandes;
        for (std::size_t i = 0; i <= kTranche; ++i) {
            const PersonId p = d.personne(date(1966, 5, 10), EpisodeState::EmploymentFpSedentaire, date(2023, 1, 1));
            for (int y = 2023; y <= 2025; ++y) {
                add_droits_fp(d.pop, p, Year{y}, euros(33'600), Jours{Year{y}.is_leap() ? 366 : 365}, Jours{0},
                              Trimestres{4});
            }
            demandes.push_back(demande(p, true));
        }
        demandes.back().progressive = Quotite{90};
        const FaitsPopulation f{d.pop};
        const ResultatLiquidations r = liquider_droits_propres(droit.ctx(), f.faits, demandes);
        REQUIRE(r.echecs.size() == 1);
        CHECK(r.echecs[0].appel == LegislationCall::LiquidationFp);
        CHECK(r.echecs[0].echec == LegislationFailure{demandes.back().person, LegislationError::DroitNonOuvert});
    }
    SECTION("Agirc-Arrco : nature de la liquidation") {
        LotLiquidationAgircArrco lot;
        for (std::size_t i = 0; i <= kTranche; ++i) {
            lot.ajouter(PersonId{static_cast<std::uint32_t>(i)}, date(1966, 5, 10), date(2026, 6, 1),
                        PointsAcquis{.depuis_2019 = CentiPoints{500'000}}, Trimestres{28}, NombreEnfants{0},
                        i < kTranche ? NatureLiquidation::Definitive : NatureLiquidation::Provisoire);
        }
        REQUIRE(lot.executer(droit.ctx()).has_value());
        CHECK(lot.pension(0).coefficient == Taux{64'000});
        CHECK(lot.pension(kTranche - 1).coefficient == Taux{64'000});
        CHECK(lot.pension(kTranche).coefficient == Taux{78'000});
    }
}

// --- Natif = Catala ---------------------------------------------------------------------------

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
    static constexpr rng::StreamKey kCle{rng::Seed{40'408}, rng::StreamId::PopulationSynthetique, Year{2026}};
    PersonId id_;
    std::uint32_t rang_ = 0;
};

/// Deux tiers de liquidations provisoires, autour de 60 ans, de 150 et 172 trimestres, de 40 et 80 % ;
/// le reste, des pensions complètes, avec un plancher deux fois sur trois.
Assure assure_aleatoire(std::uint32_t i) {
    Des d{i};
    Assure a;
    const bool provisoire = !d.une_fois_sur(3);
    a.naissance = date(1962, 1, 1) + days{d.entre(0, 12 * 365)};
    const int age = provisoire ? (d.une_fois_sur(4) ? d.entre(61, 67) : 60) : d.entre(62, 67);
    a.effet = date(annee_de(a.naissance) + age, static_cast<unsigned>(d.entre(1, 12)), 1);
    if (d.une_fois_sur(8)) {
        a.effet = date(2025, static_cast<unsigned>(d.entre(6, 12)), 1);
        a.naissance = date(1965, 1, 1) + days{d.entre(0, 300)};
    }
    a.quotite = std::nullopt;
    if (provisoire) {
        a.quotite = Quotite{d.entre(35, 85)};
        if (d.une_fois_sur(4)) {
            a.quotite = Quotite{std::array{39, 40, 80, 81}[static_cast<std::size_t>(d.entre(0, 3))]};
        }
    } else if (!d.une_fois_sur(3)) {
        a.plancher = Cents{d.entre(0, 250'000)};
    }
    if (d.une_fois_sur(300)) {
        a.effet += days{d.entre(1, 27)};
    }
    if (d.une_fois_sur(100)) {
        a.deces = a.effet - days{d.entre(1, 300)};
    }
    if (provisoire && d.une_fois_sur(100)) {
        a.plancher = Cents{100};
    }
    const std::chrono::year_month_day effet{a.effet};
    const int fin = static_cast<int>(effet.year());
    const int trimestres_fin = (static_cast<int>(static_cast<unsigned>(effet.month())) - 1) / 3;
    const int debut = fin - (d.une_fois_sur(3) ? d.entre(41, 44) : d.entre(36, 39));
    const int regime = d.entre(0, 2);  // privé, public, puis l'un après l'autre
    const int bascule = regime == 0 ? 9'999 : regime == 1 ? 0 : d.entre(debut, fin);
    const int chomage = d.une_fois_sur(3) ? d.entre(debut, fin) : 9'999;
    const Cents salaire{d.entre(800'000, d.une_fois_sur(4) ? 9'000'000 : 3'500'000)};
    for (int y = debut; y <= fin; ++y) {
        int t = y == debut ? d.entre(1, 4) : 4;
        int assimiles = 0;
        if (y >= chomage && y < chomage + 3) {
            assimiles = d.entre(1, 4);
            t = 4 - assimiles;
        }
        if (y == fin) {
            t = std::min(t, trimestres_fin);
            assimiles = 0;
        }
        const bool publique = y >= bascule;
        a.carriere.push_back(Annee{y, publique || t == 0 ? Cents{0} : salaire, publique ? 0 : t, assimiles,
                                   publique ? t : 0});
    }
    if (d.une_fois_sur(3)) {
        a.enfants = d.entre(1, 5);
        a.trimestres_enfants = d.entre(0, 1) * 8 * a.enfants;
    }
    if (d.une_fois_sur(3)) {
        a.debut = d.une_fois_sur(2) ? DebutAvant::Ans18 : DebutAvant::Ans20;
    }
    a.services = Jours{bascule > fin ? 1 : (fin - std::max(debut, bascule) + 1) * 365};
    a.actifs = Jours{d.une_fois_sur(6) ? std::min(a.services.value(), 9'000) : 0};
    a.traitement = salaire;
    return a;
}

/// Taux ronds : un taux de liquidation qui n'est pas un nombre entier de cent-millièmes échoue.
ReformeRg reforme_aleatoire(Des& d) {
    ReformeRg r;
    if (d.une_fois_sur(2)) {
        return r;  // droit en vigueur
    }
    const auto parfois = [&](auto& levier, auto valeur) {
        if (d.une_fois_sur(3)) {
            levier = valeur;
        }
    };
    parfois(r.decalage_duree_requise, Trimestres{d.entre(-6, 4)});
    parfois(r.decalage_duree_effet_a_partir_du, date(d.entre(2024, 2032), 1, 1));
    parfois(r.decalage_age_ouverture_droits, months{d.entre(-24, 24)});
    parfois(r.taux_plein, Taux{2'000 * d.entre(15, 35)});
    parfois(r.coefficient_minoration_par_trimestre, Taux{100 * d.entre(0, 50)});
    parfois(r.taux_surcote_par_trimestre, Taux{d.entre(0, 5'000)});
    parfois(r.taux_majoration_enfants, Taux{d.entre(0, 30'000)});
    parfois(r.taux_maximum_pension, Taux{d.entre(20'000, 60'000)});
    return r;
}

/// Paramètres en vigueur deux fois sur trois.
BaremesRg baremes_aleatoires(Des& d) {
    BaremesRg b = baremes();
    if (d.une_fois_sur(3)) {
        ParametresRetraiteProgressive& p = *b.progressive;
        p.age_minimum = months{d.entre(700, 760)};
        p.duree_minimale = Trimestres{d.entre(140, 160)};
        p.quotite_minimale = Taux{d.entre(30, 50) * 1'000};
        p.quotite_maximale = Taux{d.entre(70, 90) * 1'000};
        p.minoration_maximale = Taux{100 * d.entre(0, 1'000)};
    }
    return b;
}

std::string ligne(const Pension& p) {
    std::ostringstream os;
    os << static_cast<int>(p.statut) << ' ' << p.ouverture << ' ' << p.requise.value() << ' ' << p.duree.value() << ' '
       << p.decote.value() << ' ' << p.surcote.value() << ' ' << p.taux.value() << ' ' << p.montant.value() << ' '
       << p.base.value() << ' ' << p.montant_surcote.value() << ' ' << p.sans_decote.value() << ' ' << p.autre.value();
    return os.str();
}

/// Branches atteintes, dans un régime. Un refus « seul » n'a qu'une condition en défaut.
struct Couverture {
    std::size_t calculees = 0;
    std::size_t echecs = 0;
    std::size_t provisoires = 0;  ///< ouvertes
    std::size_t refus_age = 0, refus_duree = 0, refus_quotite = 0, refus_date = 0;  ///< seuls
    std::size_t avant_l_age_complet = 0;  ///< ouvertes, quand la pension complète ne l'est pas
    std::size_t complete_ouverte = 0;     ///< refusées, quand la pension complète est ouverte
    std::size_t limitees = 0;             ///< minoration au-delà de la limite
    std::size_t surcotes = 0, majorees = 0, minimum = 0;
    std::size_t planchers = 0, planchers_majores = 0, planchers_surcotes = 0, planchers_sans_effet = 0;
};

}  // namespace

TEST_CASE("Retraite progressive : natif = Catala sur 20 000 tirages", "[slow][legislation][progressive]") {
    const auto tirages = static_cast<std::uint32_t>(testing::slow_test_size(20'000));
    constexpr std::uint32_t kLot = 50;
    Couverture au_rg;
    Couverture au_fp;
    std::string diff;
    for (std::uint32_t l = 0; l < tirages / kLot && diff.empty(); ++l) {
        Des d{1'000'000 + l};
        const ReformeRg reforme = reforme_aleatoire(d);
        const BaremesRg b = baremes_aleatoires(d);
        const ParametresRetraiteProgressive& p = *b.progressive;
        const CatalaBackend catala{b, reforme};
        const NativeBackend natif{b, reforme};
        std::vector<Assure> assures;
        for (std::uint32_t i = 0; i < kLot; ++i) {
            assures.push_back(assure_aleatoire(l * kLot + i));
        }
        std::vector<Assure> ordinaires = assures;  // ni retraite progressive, ni plancher
        for (Assure& a : ordinaires) {
            a.quotite = std::nullopt;
            a.plancher = std::nullopt;
        }
        const auto verifie = [&](const auto& liquide, Couverture& couverture, const char* regime) {
            const bool general = &couverture == &au_rg;
            const Resultat c = liquide(catala, assures);
            const Resultat n = liquide(natif, assures);
            if (c.echecs != n.echecs) {
                diff += std::string{regime} + " : échecs différents, lot " + std::to_string(l) + '\n';
                return;
            }
            couverture.echecs += c.echecs.size();
            const Resultat ordinaire = liquide(natif, ordinaires);
            for (std::size_t i = 0; i < assures.size(); ++i) {
                if (std::ranges::contains(c.echecs, PersonId{static_cast<std::uint32_t>(i)}, &LegislationFailure::person)) {
                    continue;
                }
                const Assure& a = assures[i];
                const Pension& x = c.pension[i];
                const Pension& sans = ordinaire.pension[i];
                if (x != n.pension[i]) {
                    std::ostringstream os;
                    os << regime << ", né " << a.naissance << ", effet " << a.effet << ", quotité "
                       << (a.quotite ? a.quotite->value() : -1) << ", plancher " << (a.plancher ? a.plancher->value() : -1)
                       << " : Catala " << ligne(x) << " ; natif " << ligne(n.pension[i]) << '\n';
                    diff += os.str();
                }
                ++couverture.calculees;
                if (!a.quotite) {
                    const bool applique = general && a.plancher && x.ouvert() && x.autre > sans.autre;
                    couverture.planchers += applique ? 1U : 0U;
                    couverture.planchers_majores += applique && x.montant > x.autre ? 1U : 0U;
                    couverture.planchers_surcotes += applique && x.montant_surcote > Cents{0} ? 1U : 0U;
                    couverture.planchers_sans_effet += general && a.plancher && x.ouvert() && !applique ? 1U : 0U;
                    continue;
                }
                const Taux part{a.quotite->value() * 1'000};
                const std::array conditions{a.effet >= x.ouverture, x.duree >= p.duree_minimale,
                                            part >= p.quotite_minimale && part <= p.quotite_maximale,
                                            a.effet >= p.age_minimum_debut};
                const std::array compteurs{&couverture.refus_age, &couverture.refus_duree, &couverture.refus_quotite,
                                           &couverture.refus_date};
                if (x.ouvert() != std::ranges::all_of(conditions, [](bool ok) { return ok; })) {
                    diff += std::string{regime} + " : ouverture contraire aux conditions, né " +
                            std::to_string(annee_de(a.naissance)) + '\n';
                }
                if (std::ranges::count(conditions, false) == 1) {
                    ++*compteurs[static_cast<std::size_t>(std::ranges::find(conditions, false) - conditions.begin())];
                }
                couverture.complete_ouverte += !x.ouvert() && sans.ouvert() ? 1U : 0U;
                if (!x.ouvert()) {
                    continue;
                }
                ++couverture.provisoires;
                couverture.avant_l_age_complet += sans.ouvert() ? 0U : 1U;
                const Taux par_trimestre = reforme.coefficient_minoration_par_trimestre.value_or(Taux{1'250});
                couverture.limitees +=
                    x.decote.value() * par_trimestre.value() > p.minoration_maximale.value() ? 1U : 0U;
                couverture.surcotes += x.surcote > Trimestres{0} ? 1U : 0U;
                couverture.majorees += a.enfants >= 3 && x.montant > x.base ? 1U : 0U;
                couverture.minimum += !general && x.autre > Cents{0} ? 1U : 0U;
            }
        };
        verifie([](const auto& backend, const auto& a) { return rg(backend, a); }, au_rg, "régime général");
        verifie([](const auto& backend, const auto& a) { return fp(backend, a); }, au_fp, "fonction publique");
    }
    CHECK(diff == "");
    const auto resume = [](const char* regime, const Couverture& c) {
        std::ostringstream os;
        os << regime << " : " << c.calculees << " calculées, " << c.echecs << " échecs, " << c.provisoires
           << " provisoires ouvertes (dont " << c.avant_l_age_complet << " avant l'âge de la pension complète, "
           << c.limitees << " à la minoration limitée, " << c.surcotes << " avec surcote, " << c.majorees
           << " majorées, " << c.minimum << " au minimum garanti), refus par l'âge " << c.refus_age << ", la durée "
           << c.refus_duree << ", la quotité " << c.refus_quotite << ", la date " << c.refus_date
           << ", malgré une pension complète ouverte " << c.complete_ouverte << " ; planchers " << c.planchers << " (majorés " << c.planchers_majores
           << ", avec surcote " << c.planchers_surcotes << "), sans effet " << c.planchers_sans_effet << '\n';
        return os.str();
    };
    INFO(resume("régime général", au_rg) << resume("fonction publique", au_fp));
    // Planchers : chaque branche est atteinte. Les effectifs obtenus sont dans docs/plan-J4-bis.md.
    for (const Couverture& c : {au_rg, au_fp}) {
        CHECK(c.calculees > tirages * 9 / 10);
        CHECK(c.echecs > tirages / 400);
        CHECK(c.provisoires > tirages / 10);
        CHECK(c.avant_l_age_complet > tirages / 20);
        CHECK(c.refus_age > tirages / 200);
        CHECK(c.refus_duree > tirages / 200);
        CHECK(c.refus_quotite > tirages / 200);
        CHECK(c.refus_date > tirages / 1'000);
        CHECK(c.complete_ouverte > tirages / 1'000);
        CHECK(c.surcotes > tirages / 1'000);
        CHECK(c.majorees > tirages / 200);
    }
    CHECK(au_rg.limitees > tirages / 100);
    CHECK(au_fp.minimum > tirages / 1'000);
    CHECK(au_rg.planchers > tirages / 50);
    CHECK(au_rg.planchers_majores > tirages / 400);
    CHECK(au_rg.planchers_surcotes > tirages / 1'000);
    CHECK(au_rg.planchers_sans_effet > tirages / 50);
}
