// Cumul d'un emploi et d'une retraite (J4 bis, tâche 6).
//
// Les cas types N1 à N7 et A1 à A5 sont ceux de legislation/commun/tests/test_cumul.catala_fr
// (calculs détaillés à la main dans ce fichier et dans docs/sources-J4bis.md, § 9). Ils passent ici
// par les deux backends, avec les barèmes chargés depuis legislation/baremes/ et params/. Puis le
// différentiel : le natif rend ce que rend Catala, au centime et au refus près, sur des lignes
// tirées au hasard.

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
#include <span>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::months;
using enum PensionPropre;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

constexpr Cents euros(std::int64_t e, std::int64_t centimes = 0) { return Cents{e * 100 + centimes}; }

/// Barèmes publiés. Faute de valeurs publiées après 2026, le SMIC, le minimum garanti et le seuil
/// de 2027 valent aussi ensuite, comme dans les cas types.
const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(r.has_value());
        const ValeursAnnuellesRg* de_2026 = r->valeurs(Year{2026});
        REQUIRE(de_2026 != nullptr);
        ValeursAnnuellesRg v = *de_2026;
        CHECK(v.smic_horaire_1er_janvier == euros(12, 2));
        for (int y = 2027; y <= 2036; ++y) {
            v.annee = Year{y};
            r->annuel.push_back(v);
        }
        const auto cumul = charger_cumul(std::filesystem::path{MICROSIM_PARAMS_DIR} / "cumul_emploi_retraite.csv");
        REQUIRE(cumul.has_value());
        r->cumul = *cumul;
        r->cumul_seuil = {MontantDateRg{date(2027, 1, 1), cumul->seuil_annuel}};
        return *std::move(r);
    }();
    return b;
}

struct Pension {
    EtatPension etat = EtatPension::SansDroit;
    Date effet{};
    Cents montant{0};
};
constexpr Pension kADemander{EtatPension::NonDemandee, Date{}, Cents{0}};
constexpr Pension prise(Date effet, Cents montant) { return {EtatPension::Prise, effet, montant}; }

struct Emploi {
    Date debut;
    std::optional<Date> fin;
};

/// Une ligne. Le salaire est versé chaque mois, du premier au dernier compris.
struct Cas {
    int annee = 2027;
    Date naissance = date(1964, 5, 10);
    std::optional<Date> deces{};
    Cents salaire{0};
    unsigned premier_mois = 1;
    unsigned dernier_mois = 12;
    std::vector<Emploi> emplois{{date(2027, 1, 1), date(2028, 1, 1)}};
    Pension publique{};
    Pension rg{};
    Pension complementaire{};
    Pension rente{};
    Trimestres manquants{0};
    Cents dernier_salaire{0};
    Coefficient coefficient{1000};
    std::optional<RevenusMensuels> revenus{};  ///< à la place du salaire
    std::optional<Date> progressive{};         ///< effet d'une retraite progressive

    [[nodiscard]] RevenusMensuels par_mois() const {
        if (revenus) {
            return *revenus;
        }
        RevenusMensuels r{};
        for (unsigned m = premier_mois; m <= dernier_mois; ++m) {
            r[m - 1] = salaire;
        }
        return r;
    }
};

struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance;
    std::vector<std::optional<Date>> deces;
    ParPension<std::vector<EtatPension>> etat;
    ParPension<std::vector<Date>> effet;
    ParPension<std::vector<Cents>> montant;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Date> debut;
    std::vector<std::optional<Date>> fin;
    std::vector<RevenusMensuels> revenus;
    std::vector<Trimestres> manquants;
    std::vector<Cents> dernier_salaire;
    std::vector<Coefficient> coefficient;
    std::vector<std::optional<Date>> progressive;

    std::vector<RegleCumul> regle;
    std::vector<std::optional<Date>> integral;
    ParPension<std::vector<Cents>> reductions, suspensions;
    std::vector<MoisCivils> suspendus;

    void add(const Cas& c) {
        person.emplace_back(static_cast<PersonId::rep>(person.size()));
        naissance.push_back(c.naissance);
        deces.push_back(c.deces);
        for (const auto& [p, x] : {std::pair{Publique, c.publique}, std::pair{RegimeGeneral, c.rg},
                                   std::pair{AgircArrco, c.complementaire}, std::pair{Rafp, c.rente}}) {
            etat[p].push_back(x.etat);
            effet[p].push_back(x.effet);
            montant[p].push_back(x.montant);
        }
        for (const Emploi& e : c.emplois) {
            debut.push_back(e.debut);
            fin.push_back(e.fin);
        }
        offsets.push_back(static_cast<std::uint32_t>(debut.size()));
        revenus.push_back(c.par_mois());
        manquants.push_back(c.manquants);
        dernier_salaire.push_back(c.dernier_salaire);
        coefficient.push_back(c.coefficient);
        progressive.push_back(c.progressive);
    }

    template <class Backend>
    BatchResult run(const Backend& backend, int annee) {
        const std::size_t n = person.size();
        // Valeurs fausses : une sortie oubliée se voit.
        regle.assign(n, RegleCumul{});
        integral.assign(n, date(1800, 1, 1));
        suspendus.assign(n, MoisCivils{});
        CumulIn in{person, naissance, deces, {}, {offsets, debut, fin}, revenus, manquants, dernier_salaire, coefficient,
                   progressive};
        CumulOut out{regle, integral, {}, {}, suspendus};
        for (std::size_t p = 0; p < kPensionsPropres; ++p) {
            in.pensions.valeurs[p] = {etat.valeurs[p], effet.valeurs[p], montant.valeurs[p]};
            reductions.valeurs[p].assign(n, Cents{-1});
            suspensions.valeurs[p].assign(n, Cents{-1});
            out.reductions.valeurs[p] = reductions.valeurs[p];
            out.suspensions.valeurs[p] = suspensions.valeurs[p];
        }
        return backend.cumul(Year{annee}, in, out);
    }
};

struct Resultat {
    std::array<Cents, 4> reductions{};  ///< publique, régime général, Agirc-Arrco, RAFP
    std::array<Cents, 4> suspensions{};
    RegleCumul regle{};
    std::optional<Date> integral;
    MoisCivils suspendus;

    friend bool operator==(const Resultat&, const Resultat&) = default;
};

Resultat resultat(const Lot& lot, std::size_t i) {
    Resultat r{{}, {}, lot.regle[i], lot.integral[i], lot.suspendus[i]};
    for (std::size_t p = 0; p < kPensionsPropres; ++p) {
        r.reductions[p] = lot.reductions.valeurs[p][i];
        r.suspensions[p] = lot.suspensions.valeurs[p][i];
    }
    return r;
}

template <class Backend>
Resultat calculer(const Cas& c, const ReformeRg& reforme = {}, const ReformeCumul& cumul = {}) {
    const Backend backend{baremes(), reforme, {}, {}, {}, cumul};
    Lot lot;
    lot.add(c);
    REQUIRE(lot.run(backend, c.annee).has_value());
    return resultat(lot, 0);
}

using Montants = std::array<Cents, 4>;
Montants montants(Cents publique, Cents rg, Cents complementaire = Cents{0}, Cents rente = Cents{0}) {
    return {publique, rg, complementaire, rente};
}

MoisCivils de(unsigned premier, unsigned dernier) {
    MoisCivils m;
    for (unsigned k = premier; k <= dernier; ++k) {
        m.ajouter(std::chrono::month{k});
    }
    return m;
}

const std::vector<Emploi> kSecondSemestre{{date(2027, 7, 1), date(2028, 1, 1)}};


/// Un droit dont seuls quelques leviers changent.
template <class Reforme, class F>
Reforme avec(F&& regler) {
    Reforme r;
    regler(r);
    return r;
}

/// N1 : parti pour carrière longue, avant l'âge légal.
Cas n1() {
    return {.naissance = date(1967, 3, 15),
            .salaire = euros(1'000),
            .premier_mois = 7,
            .emplois = kSecondSemestre,
            .rg = prise(date(2027, 4, 1), euros(1'300)),
            .complementaire = prise(date(2027, 4, 1), euros(500))};
}
/// N3 : après l'âge légal, au-dessus du seuil.
Cas n3() {
    return {.salaire = euros(2'000),
            .premier_mois = 7,
            .emplois = kSecondSemestre,
            .rg = prise(date(2027, 3, 1), euros(1'200)),
            .complementaire = prise(date(2027, 3, 1), euros(400))};
}

}  // namespace

TEMPLATE_TEST_CASE("cumul : cas types des nouvelles règles", "[fast][legislation][cumul]", CatalaBackend,
                   NativeBackend) {
    const auto reductions = [](const Cas& c) { return calculer<TestType>(c).reductions; };

    // N1, avant l'âge légal : 100 % du revenu.
    CHECK(reductions(n1()) == montants({}, euros(6'000)));
    CHECK(calculer<TestType>(n1()).regle == RegleCumul::Nouvelles);
    CHECK(calculer<TestType>(n1()).integral == date(2034, 4, 1));

    // N2, seuil : dessous, à l'égalité, un centime au-delà.
    Cas n2 = n3();
    n2.premier_mois = 9;
    n2.emplois = {{date(2027, 9, 1), std::nullopt}};
    n2.salaire = euros(1'500);
    CHECK(reductions(n2) == montants({}, {}));
    n2.salaire = euros(1'750);
    CHECK(reductions(n2) == montants({}, {}));
    n2.salaire = euros(1'750, 2);
    CHECK(reductions(n2) == montants({}, Cents{4}));

    // N3, et l'exemple publié : 10 000 € de revenus, 1 500 € de réduction.
    CHECK(reductions(n3()) == montants({}, euros(2'500)));
    n2.salaire = euros(2'500);
    CHECK(reductions(n2) == montants({}, euros(1'500)));

    // N4, âge légal atteint dans l'année : deux périodes, chacune limitée à ses pensions.
    const Cas n4{.naissance = date(1965, 1, 15),
                 .salaire = euros(4'500),
                 .rg = prise(date(2027, 1, 1), euros(1'100)),
                 .complementaire = prise(date(2027, 1, 1), euros(400))};
    CHECK(reductions(n4) == montants({}, euros(12'000), euros(4'000)));

    // N5, 67 ans dans l'année.
    Cas n5{.naissance = date(1960, 8, 12),
           .salaire = euros(3'000),
           .rg = prise(date(2027, 1, 1), euros(1'500)),
           .complementaire = prise(date(2027, 1, 1), euros(600))};
    CHECK(reductions(n5) == montants({}, euros(8'500)));
    CHECK(calculer<TestType>(n5).integral == date(2027, 9, 1));
    n5.premier_mois = 9;
    CHECK(reductions(n5) == montants({}, {}));

    // N6, ordre d'imputation.
    Cas n6 = n1();
    n6.salaire = euros(1'500);
    n6.rg.montant = euros(900);
    n6.complementaire.montant = euros(700);
    CHECK(reductions(n6) == montants({}, euros(5'400), euros(3'600)));
    n6.salaire = euros(2'000);
    CHECK(reductions(n6) == montants({}, euros(5'400), euros(4'200)));
    n6.salaire = euros(1'200);
    n6.publique = prise(date(2027, 4, 1), euros(1'000));
    n6.rg.montant = euros(600);
    n6.complementaire.montant = euros(300);
    CHECK(reductions(n6) == montants(euros(6'000), euros(1'200)));
    std::swap(n6.publique.montant, n6.rg.montant);
    CHECK(reductions(n6) == montants(euros(1'200), euros(6'000)));

    // Rente de la RAFP.
    Cas rafp{.naissance = date(1964, 1, 10),
             .salaire = euros(3'000),
             .rg = prise(date(2027, 1, 1), euros(800)),
             .complementaire = prise(date(2027, 1, 1), euros(200)),
             .rente = prise(date(2027, 1, 1), euros(300))};
    CHECK(reductions(rafp) == montants({}, euros(9'600), euros(1'300), euros(3'600)));
    rafp.rente.montant = euros(100);
    CHECK(reductions(rafp) == montants({}, euros(9'600), euros(2'400), euros(1'200)));

    // Décès : la pension est due pour le mois du décès, pas au-delà.
    Cas deces = n1();
    deces.salaire = euros(2'000);
    deces.dernier_mois = 9;
    deces.deces = date(2027, 9, 20);
    CHECK(reductions(deces) == montants({}, euros(3'900), euros(1'500)));
}

TEMPLATE_TEST_CASE("cumul : suspension faute d'avoir toutes ses pensions", "[fast][legislation][cumul]",
                   CatalaBackend, NativeBackend) {
    // N7 : pension publique servie, régime général encore à demander.
    Cas n7{.salaire = euros(1'500),
           .premier_mois = 7,
           .emplois = {{date(2027, 7, 1), date(2028, 7, 1)}},
           .publique = prise(date(2027, 3, 1), euros(1'000)),
           .rg = kADemander};
    const auto lit = [](const Cas& c) { return calculer<TestType>(c); };
    CHECK(lit(n7).suspensions == montants(euros(5'000), {}));
    CHECK(lit(n7).reductions == montants({}, {}));
    CHECK(lit(n7).suspendus == de(8, 12));
    // La date de la dernière pension, déjà connue, ne change rien à l'année qui la précède.
    n7.rg = prise(date(2028, 3, 1), euros(400));
    CHECK(lit(n7).suspensions == montants(euros(5'000), {}));
    // Année suivante : rétablie le mois qui suit la dernière entrée en jouissance.
    n7.annee = 2028;
    n7.premier_mois = 1;
    n7.dernier_mois = 6;
    CHECK(lit(n7).suspensions == montants(euros(3'000), {}));
    CHECK(lit(n7).suspendus == de(1, 3));
    CHECK(lit(n7).reductions == montants({}, {}));
    // Sans droit au régime général : une réduction, pas de suspension.
    n7.annee = 2027;
    n7.premier_mois = 7;
    n7.dernier_mois = 12;
    n7.rg = {};
    CHECK(lit(n7).suspensions == montants({}, {}));
    CHECK(lit(n7).reductions == montants(euros(1'000), {}));
    CHECK(lit(n7).suspendus.vide());

    // Poursuite d'activité, fin de l'emploi, après 67 ans, complémentaire attendue.
    Cas poursuite{.naissance = date(1965, 1, 15),
                  .salaire = euros(500),
                  .publique = prise(date(2027, 1, 1), euros(1'000)),
                  .rg = kADemander};
    CHECK(lit(poursuite).reductions == montants(euros(5'000), {}));
    CHECK(lit(poursuite).suspensions == montants(euros(2'000), {}));
    Cas fini = poursuite;
    fini.dernier_mois = 11;
    fini.emplois = {{date(2027, 1, 1), date(2027, 11, 16)}};
    CHECK(lit(fini).suspensions == montants(euros(1'000), {}));
    Cas apres_67_ans = poursuite;
    apres_67_ans.naissance = date(1960, 1, 10);
    CHECK(lit(apres_67_ans).reductions == montants({}, {}));
    CHECK(lit(apres_67_ans).suspensions == montants(euros(11'000), {}));
    Cas complementaire = poursuite;
    complementaire.rg = {};
    complementaire.complementaire = kADemander;
    CHECK(lit(complementaire).suspensions == montants(euros(2'000), {}));
    // La rente de la RAFP n'est pas attendue : elle ne suspend rien.
    complementaire.complementaire = {};
    complementaire.rente = kADemander;
    CHECK(lit(complementaire).suspensions == montants({}, {}));
}

TEMPLATE_TEST_CASE("cumul : cas types des anciennes règles", "[fast][legislation][cumul]", CatalaBackend,
                   NativeBackend) {
    const std::vector<Emploi> en_2026{{date(2026, 1, 1), date(2027, 1, 1)}};
    const std::vector<Emploi> en_decembre{{date(2026, 12, 1), date(2027, 1, 1)}};
    const auto lit = [](const Cas& c) { return calculer<TestType>(c); };

    // A1 : cumul intégral ; un trimestre manque ; une pension reste à demander.
    Cas a1{.annee = 2026,
           .naissance = date(1961, 4, 10),
           .salaire = euros(3'000),
           .emplois = en_2026,
           .rg = prise(date(2023, 5, 1), euros(1'200)),
           .complementaire = prise(date(2023, 5, 1), euros(400))};
    CHECK(lit(a1).reductions == montants({}, {}));
    CHECK(lit(a1).regle == RegleCumul::Anciennes);
    CHECK(lit(a1).integral == date(2023, 5, 1));
    Cas manque = a1;
    manque.manquants = Trimestres{1};
    CHECK(lit(manque).reductions == montants({}, euros(14'400), euros(4'800)));
    CHECK(lit(manque).integral == date(2028, 5, 1));
    Cas attend = a1;
    attend.publique = attend.rg;
    attend.rg = kADemander;
    CHECK_FALSE(lit(attend).integral.has_value());
    CHECK(lit(attend).suspensions == montants({}, {}));

    // A1 bis : carrière longue, plafond jusqu'à l'âge légal.
    Cas a1_bis{.annee = 2026,
               .naissance = date(1966, 3, 15),
               .salaire = euros(3'000),
               .emplois = en_2026,
               .rg = prise(date(2026, 4, 1), euros(1'250)),
               .complementaire = prise(date(2026, 4, 1), euros(400))};
    CHECK(lit(a1_bis).reductions == montants({}, euros(11'250), euros(3'600)));
    CHECK(lit(a1_bis).integral == date(2029, 7, 1));

    // A1 ter : pension complète en 2028. Une retraite progressive commencée en 2026 garde les
    // anciennes règles ; en 2027, ou sans elle, les nouvelles.
    Cas a1_ter{.annee = 2028,
               .naissance = date(1965, 2, 10),
               .salaire = euros(3'000),
               .premier_mois = 2,
               .emplois = {{date(2028, 2, 1), date(2029, 1, 1)}},
               .rg = prise(date(2028, 2, 1), euros(1'200)),
               .complementaire = prise(date(2028, 2, 1), euros(400)),
               .progressive = date(2026, 10, 1)};
    CHECK(lit(a1_ter).regle == RegleCumul::Anciennes);
    CHECK(lit(a1_ter).reductions == montants({}, {}));
    CHECK(lit(a1_ter).integral == date(2028, 2, 1));
    for (const std::optional<Date> d : {std::optional{date(2027, 1, 1)}, std::optional<Date>{}}) {
        a1_ter.progressive = d;
        CHECK(lit(a1_ter).regle == RegleCumul::Nouvelles);
        CHECK(lit(a1_ter).reductions == montants({}, euros(13'000)));
    }

    // A2 : 160 % du SMIC ; A3 : dernier salaire, revalorisé.
    Cas a2 = a1_bis;
    a2.salaire = euros(2'000);
    a2.premier_mois = 12;
    a2.emplois = en_decembre;
    a2.dernier_salaire = euros(2'400);
    a2.rg.montant = euros(900);
    a2.complementaire.montant = euros(300);
    CHECK(lit(a2).reductions == montants({}, euros(248, 15), euros(300)));
    a2.salaire = euros(1'747);
    CHECK(lit(a2).reductions == montants({}, {}));
    Cas a3 = a2;
    a3.salaire = euros(2'000);
    a3.dernier_salaire = euros(4'000);
    a3.rg.montant = euros(1'400);
    a3.complementaire.montant = euros(900);
    CHECK(lit(a3).reductions == montants({}, euros(335), euros(900)));
    a3.dernier_salaire = euros(3'200);
    a3.coefficient = Coefficient{1'250};
    CHECK(lit(a3).reductions == montants({}, euros(335), euros(900)));
    a3.salaire = euros(1'600);
    CHECK(lit(a3).reductions == montants({}, {}));

    // A4 : pension publique ; A5 : polypensionné.
    Cas a4{.annee = 2026,
           .naissance = date(1966, 3, 20),
           .salaire = euros(1'500),
           .emplois = en_2026,
           .publique = prise(date(2025, 12, 1), euros(1'575))};
    CHECK(lit(a4).reductions == montants(euros(3'501, 90), {}));
    a4.salaire = euros(1'000);
    CHECK(lit(a4).reductions == montants({}, {}));
    a4.salaire = euros(1'500);
    a4.publique.effet = date(2026, 7, 1);
    CHECK(lit(a4).reductions == montants({}, {}));
    Cas a5 = a4;
    a5.salaire = euros(2'000);
    a5.publique = prise(date(2025, 12, 1), euros(1'000));
    a5.rg = prise(date(2025, 12, 1), euros(400));
    CHECK(lit(a5).reductions == montants(euros(11'801, 90), euros(4'800)));
    a5.salaire = euros(3'000);
    CHECK(lit(a5).reductions == montants(euros(12'000), euros(4'800)));
}

TEMPLATE_TEST_CASE("cumul : leviers de réforme", "[fast][legislation][cumul]", CatalaBackend, NativeBackend) {
    const auto lit = [](const Cas& c, const ReformeRg& rg, const ReformeCumul& cumul) {
        return calculer<TestType>(c, rg, cumul).reductions;
    };
    const auto cumul = [](auto&& regler) { return avec<ReformeCumul>(regler); };
    const auto ages = [](auto&& regler) { return avec<ReformeRg>(regler); };
    Cas anciennes = n3();
    anciennes.manquants = Trimestres{4};
    CHECK(lit(anciennes, {}, cumul([](auto& r) { r.date_application = date(2100, 1, 1); })) ==
          montants({}, euros(3'888, 90), euros(2'400)));
    CHECK(lit(n3(), {}, cumul([](auto& r) { r.coefficient_seuil = Taux{50'000}; })) == montants({}, euros(4'250)));
    CHECK(lit(n3(), {}, cumul([](auto& r) { r.part_apres_age_legal = Taux{100'000}; })) == montants({}, euros(5'000)));
    CHECK(lit(n1(), {}, cumul([](auto& r) { r.part_avant_age_legal = Taux{50'000}; })) == montants({}, euros(3'000)));
    CHECK(lit(n3(), ages([](auto& r) { r.decalage_age_ouverture_droits = months{24}; }), {}) ==
          montants({}, euros(7'200), euros(2'400)));
    CHECK(lit(n3(), ages([](auto& r) {
                  r.decalage_age_ouverture_droits = months{24};
                  r.decalage_aod_effet_a_partir_du = date(2028, 1, 1);
              }),
              {}) == montants({}, euros(2'500)));
    CHECK(lit(n3(), ages([](auto& r) {
                  r.decalage_age_ouverture_droits = months{24};
                  r.decalage_aod_nes_a_partir_du = date(1965, 1, 1);
              }),
              {}) == montants({}, euros(2'500)));
    CHECK(lit(n3(), ages([](auto& r) { r.age_annulation_decote = months{62 * 12}; }), {}) == montants({}, {}));
}

TEMPLATE_TEST_CASE("cumul : lignes refusées et barèmes absents", "[fast][legislation][cumul]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};
    Lot lot;
    lot.add(n3());
    Cas sans_pension = n3();
    sans_pension.rg = {};
    lot.add(sans_pension);
    Cas negatif = n3();
    negatif.manquants = Trimestres{-1};
    lot.add(negatif);
    negatif = n3();
    negatif.dernier_salaire = Cents{-1};
    lot.add(negatif);
    lot.add(n1());
    const BatchResult r = lot.run(backend, 2027);
    REQUIRE_FALSE(r.has_value());
    REQUIRE(r.error().size() == 3);
    for (std::size_t k = 0; k < 3; ++k) {
        CHECK(r.error()[k].person == lot.person[k + 1]);
    }
    // Les autres lignes sont calculées.
    CHECK(resultat(lot, 0).reductions == montants({}, euros(2'500)));
    CHECK(resultat(lot, 4).reductions == montants({}, euros(6'000)));

    const auto echec = [&](const BaremesRg& b, int annee) {
        Lot l;
        l.add(n3());
        l.add(n1());
        const BatchResult x = l.run(TestType{b}, annee);
        REQUIRE_FALSE(x.has_value());
        REQUIRE(x.error().size() == 2);
        return x.error().front().error;
    };
    BaremesRg b = baremes();
    b.cumul.reset();
    CHECK(echec(b, 2027) == LegislationError::MissingBareme);
    CHECK(echec(baremes(), 2060) == LegislationError::MissingBareme);  // SMIC absent
    b = baremes();
    b.minimum_garanti.clear();
    CHECK(echec(b, 2027) == LegislationError::MissingBareme);
    // Sans seuil, les nouvelles règles échouent ; les anciennes n'en ont pas besoin.
    b = baremes();
    b.cumul_seuil.clear();
    CHECK(echec(b, 2027) != LegislationError::MissingBareme);
    Cas ancienne = n3();
    ancienne.rg.effet = date(2026, 12, 1);
    Lot l;
    l.add(ancienne);
    CHECK(l.run(TestType{b}, 2027).has_value());

    // Lot mal formé : un seul échec, sans personne.
    Lot court;
    court.add(n3());
    court.offsets.back() = 7;
    const BatchResult mal = court.run(backend, 2027);
    REQUIRE_FALSE(mal.has_value());
    CHECK(mal.error() == std::vector{LegislationFailure{PersonId::invalid(), LegislationError::SizeMismatch}});
}

namespace {

/// Tirages d'une ligne : une suite d'uniformes propre à chaque personne.
class Tirages {
public:
    Tirages(std::uint32_t graine, std::uint32_t ligne)
        : key_{rng::Seed{graine}, rng::StreamId::CumulEmploi, Year{2027}}, ligne_{ligne} {}
    double u() { return rng::uniform(key_, PersonId{ligne_}, rng::EventRank{0}, rng::DrawIndex{n_++}); }
    std::int64_t entier(std::int64_t min, std::int64_t max) {
        return min + static_cast<std::int64_t>(u() * static_cast<double>(max - min + 1));
    }
    bool avec(double p) { return u() < p; }
    Date jour(int premiere, int derniere) {
        const Date a = date(premiere, 1, 1);
        return a + std::chrono::days{entier(0, (date(derniere, 12, 31) - a).count())};
    }
    Date premier_du_mois(int premiere, int derniere) {
        return date(static_cast<int>(entier(premiere, derniere)), static_cast<unsigned>(entier(1, 12)), 1);
    }

private:
    rng::StreamKey key_;
    std::uint32_t ligne_;
    std::uint32_t n_ = 0;
};

/// Une personne quelconque l'année `annee`. Montants ronds une fois sur trois : égalités entre
/// pensions, seuils exacts, moitiés de centime.
Cas ligne_quelconque(Tirages& t, int annee) {
    const auto argent = [&](std::int64_t max) {
        return t.avec(0.33) ? euros(100 * t.entier(0, max / 100)) : Cents{t.entier(0, 100 * max)};
    };
    Cas c{.annee = annee};
    c.naissance = t.jour(annee - 72, annee - 56);
    if (t.avec(0.2)) {  // âge atteint au premier ou au dernier jour d'un mois
        c.naissance = t.premier_du_mois(annee - 70, annee - 60) - std::chrono::days{t.entier(0, 1)};
    }
    if (t.avec(0.1)) {
        c.deces = t.jour(annee, annee + 1);
    }
    // Pension : souvent antérieure à l'année, parfois en cours d'année, ou l'année suivante.
    const auto pension = [&](double sans_droit, double a_demander) {
        const double u = t.u();
        if (u < sans_droit) {
            return Pension{};
        }
        if (u < sans_droit + a_demander) {
            return kADemander;
        }
        const Date effet = t.avec(0.4) ? t.premier_du_mois(annee, annee) : t.premier_du_mois(annee - 6, annee + 1);
        return prise(t.avec(0.02) ? effet + std::chrono::days{14} : effet, argent(2'500));
    };
    c.publique = pension(0.5, 0.02);
    c.rg = c.publique.etat == EtatPension::Prise ? pension(0.2, 0.2) : pension(0.02, 0.02);
    c.complementaire = pension(0.3, 0.2);
    c.rente = pension(0.6, 0.02);
    if (t.avec(0.5)) {  // toutes le même jour
        for (Pension* p : {&c.publique, &c.complementaire, &c.rente}) {
            p->effet = c.rg.effet;
        }
    }
    c.emplois.clear();
    RevenusMensuels revenus{};
    const auto n = t.entier(0, 3);
    for (std::int64_t k = 0; k < n; ++k) {
        const Date debut = t.avec(0.5) ? t.jour(annee - 2, annee) : t.premier_du_mois(annee - 1, annee);
        const std::optional<Date> fin =
            t.avec(0.4) ? std::nullopt : std::optional{debut + std::chrono::days{t.entier(1, 500)}};
        c.emplois.push_back({debut, fin});
        const Cents salaire = argent(t.avec(0.5) ? 1'500 : 6'000);
        for (unsigned m = 0; m < 12; ++m) {
            const Date mois = date(annee, m + 1, 1);
            if (debut < mois + std::chrono::days{28} && (!fin || *fin > mois)) {
                revenus[m] += salaire;
            }
        }
    }
    if (t.avec(0.03)) {
        revenus[static_cast<std::size_t>(t.entier(0, 11))] = Cents{-t.entier(1, 100'000)};
    }
    c.revenus = revenus;
    c.manquants = Trimestres{static_cast<Trimestres::rep>(t.avec(0.5) ? 0 : t.entier(-1, 12))};
    c.dernier_salaire = t.avec(0.02) ? Cents{-1} : argent(6'000);
    c.coefficient = Coefficient{static_cast<Coefficient::rep>(t.avec(0.3) ? 1'000 : t.entier(900, 2'500))};
    if (t.avec(0.3)) {  // de part et d'autre de 2027, et parfois après la pension
        c.progressive = t.premier_du_mois(2026, 2028);
    }
    if (t.avec(0.01)) {  // au-delà des valeurs plausibles : confiée à Catala
        c.rg.montant = Cents{2'000'000'000'000};
    }
    return c;
}

struct Droit {
    ReformeRg rg;
    ReformeCumul cumul;
};

/// Droit en vigueur, puis chaque levier.
std::vector<Droit> droits() {
    std::vector<Droit> d(8);
    d[1].cumul.date_application = date(2024, 1, 1);
    d[2].cumul.date_application = date(2100, 1, 1);
    d[3].cumul.coefficient_seuil = Taux{33'333};
    d[3].cumul.part_avant_age_legal = Taux{71'234};
    d[4].cumul.part_apres_age_legal = Taux{37'501};
    d[5].rg.decalage_age_ouverture_droits = months{17};
    d[5].rg.decalage_aod_nes_a_partir_du = date(1963, 7, 14);
    d[6].rg.decalage_age_ouverture_droits = months{-9};
    d[6].rg.decalage_aod_effet_a_partir_du = date(2026, 6, 1);
    d[7].rg.decalage_age_ouverture_droits = months{60};
    d[7].rg.age_annulation_decote = months{66 * 12 + 5};
    return d;
}

}  // namespace

TEST_CASE("cumul : natif = Catala, à l'unité et au refus près", "[slow][legislation][cumul]") {
    // Années des deux régimes, avec et sans seuil ; barèmes de 2027 pour les suivantes.
    const std::vector<int> annees{2024, 2025, 2026, 2027, 2028, 2030, 2034};
    const std::vector<Droit> tous = droits();
    const std::uint32_t lignes = testing::slow_test_size(20'000);
    const auto lots = static_cast<std::uint32_t>(annees.size() * tous.size());
    const std::uint32_t par_lot = (lignes + lots - 1) / lots;

    // Branches atteintes.
    std::size_t anciennes = 0, nouvelles = 0, refus = 0;
    std::size_t suspendues = 0, partie_d_annee = 0, deux_bases_suspendues = 0;
    std::size_t sur_publique = 0, sur_rg = 0, sur_complementaire = 0, sur_rente = 0, epuisees = 0;
    std::size_t plafond_partiel = 0, plafond_total = 0, publique_ancienne = 0, integral_dans_l_annee = 0,
                sans_integral = 0;
    std::uint32_t graine = 1;
    std::size_t total = 0;
    for (const int annee : annees) {
        for (const Droit& d : tous) {
            Lot catala;
            for (std::uint32_t i = 0; i < par_lot; ++i) {
                Tirages t{graine, i};
                catala.add(ligne_quelconque(t, annee));
            }
            ++graine;
            total += par_lot;
            Lot natif = catala;
            const BatchResult attendu = catala.run(CatalaBackend{baremes(), d.rg, {}, {}, {}, d.cumul}, annee);
            const BatchResult obtenu = natif.run(NativeBackend{baremes(), d.rg, {}, {}, {}, d.cumul}, annee);
            CAPTURE(annee, graine);
            REQUIRE(attendu.has_value() == obtenu.has_value());
            std::vector<unsigned char> refusee(par_lot, 0);
            if (!attendu) {
                CHECK(obtenu.error() == attendu.error());
                refus += attendu.error().size();
                for (const LegislationFailure& f : attendu.error()) {
                    refusee[f.person.value()] = 1;
                }
            }
            for (std::uint32_t i = 0; i < par_lot; ++i) {
                if (refusee[i] != 0) {
                    continue;
                }
                const Resultat r = resultat(catala, i);
                if (r != resultat(natif, i)) {
                    CAPTURE(i);
                    CHECK(resultat(natif, i).reductions == r.reductions);
                    CHECK(resultat(natif, i).suspensions == r.suspensions);
                    CHECK(resultat(natif, i) == r);
                }
                const Cents zero{0};
                const auto epuisee = [&](std::size_t p) {
                    return r.reductions[p] > zero && r.reductions[p].value() % catala.montant.valeurs[p][i].value() == 0;
                };
                if (r.regle == RegleCumul::Nouvelles) {
                    ++nouvelles;
                    suspendues += r.suspendus.vide() ? 0U : 1U;
                    partie_d_annee += !r.suspendus.vide() && r.suspendus != de(1, 12) ? 1U : 0U;
                    deux_bases_suspendues += r.suspensions[0] > zero && r.suspensions[1] > zero ? 1U : 0U;
                    sur_publique += r.reductions[0] > zero ? 1U : 0U;
                    sur_rg += r.reductions[1] > zero ? 1U : 0U;
                    sur_complementaire += r.reductions[2] > zero ? 1U : 0U;
                    sur_rente += r.reductions[3] > zero ? 1U : 0U;
                    epuisees += epuisee(0) || epuisee(1) ? 1U : 0U;
                } else {
                    ++anciennes;
                    CHECK(r.reductions[3] == zero);
                    CHECK(r.suspendus.vide());
                    const bool rg = r.reductions[1] > zero;
                    plafond_total += rg && epuisee(1) ? 1U : 0U;
                    plafond_partiel += rg && !epuisee(1) ? 1U : 0U;
                    publique_ancienne += r.reductions[0] > zero ? 1U : 0U;
                    sans_integral += r.integral ? 0U : 1U;
                    integral_dans_l_annee +=
                        r.integral && *r.integral > date(annee, 1, 1) && *r.integral <= date(annee, 12, 1) ? 1U : 0U;
                }
            }
        }
    }
    CHECK(total >= lignes);
    // Planchers, pour 20 000 lignes : assez de cas dans chaque branche.
    const std::size_t cent = lignes / 200;
    CAPTURE(anciennes, nouvelles, refus, suspendues, partie_d_annee, deux_bases_suspendues, sur_publique, sur_rg,
            sur_complementaire, sur_rente, epuisees, plafond_partiel, plafond_total, publique_ancienne,
            integral_dans_l_annee, sans_integral);
    for (const std::size_t atteint :
         {anciennes, nouvelles, refus, suspendues, partie_d_annee, deux_bases_suspendues, sur_publique, sur_rg,
          sur_complementaire, sur_rente, epuisees, plafond_partiel, plafond_total, publique_ancienne,
          integral_dans_l_annee, sans_integral}) {
        CHECK(atteint >= cent);
    }
}
