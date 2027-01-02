// Réversion du régime général via l'adaptateur (J2, tâche 8).
//
// Les cas types sont ceux de legislation/regime_general/tests/test_rg_reversion.catala_fr,
// où les calculs à la main sont détaillés : mêmes valeurs attendues ici, avec les
// barèmes chargés depuis legislation/baremes/ sauf mention contraire. Le backend natif
// a son propre calcul (native_reversion.cpp) ; test différentiel : test_native_reversion.cpp.

#include "microsim/legislation/adaptation_rg.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::months;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        if (!r) {
            FAIL("barèmes : " << r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
        }
        return *std::move(r);
    }();
    return b;
}

/// Barèmes de 2026 appliqués aussi en 2027 et 2028 (cas 3, 12 et 14).
BaremesRg baremes_2026_prolonges() {
    BaremesRg b = baremes();
    for (const int y : {2027, 2028}) {
        ValeursAnnuellesRg v = b.annuel.back();
        v.annee = Year{y};
        b.annuel.push_back(v);
    }
    return b;
}

/// Barèmes d'une seule année, en centimes.
BaremesRg baremes_de(int annee, std::int64_t pass, std::int64_t smic, std::int64_t minimum, std::int64_t plafond) {
    BaremesRg b;
    b.annuel = {ValeursAnnuellesRg{Year{annee}, Cents{pass}, Cents{smic}}};
    b.reversion_minimum = {MontantDateRg{date(annee, 1, 1), Cents{minimum}}};
    b.reversion_plafond_majoration = {MontantDateRg{date(annee, 1, 1), Cents{plafond}}};
    return b;
}

struct Mariage {
    Date debut;
    Date fin;
    AyantDroit de = AyantDroit::Beneficiaire;
};

struct Ressources {
    Cents abattable{0};
    Cents autres{0};
};

/// « Situation de base » du fichier Catala.
struct Situation {
    Date naissance_defunt = date(1955, 3, 10);
    Date deces = date(2026, 5, 20);
    Trimestres duree{160};
    Cents base{100'000};
    Cents base_taux_plein{100'000};
    Cents surcote{0};
    PensionKind nature = PensionKind::Reversion;
    std::vector<Mariage> mariages{{date(1980, 6, 12), date(2026, 5, 20)}};
    Date naissance = date(1960, 8, 5);
    Date effet = date(2026, 6, 1);
    Date calcul = date(2026, 6, 1);
    SituationFamiliale situation = SituationFamiliale::Seul;
    Ressources trimestre{Cents{0}, Cents{270'000}};
    Ressources annee{Cents{0}, Cents{1'080'000}};
    Cents autres_reversions{0};
    DroitsPersonnels droits = DroitsPersonnels::Demandes;
    std::optional<Date> derniere_pension = date(2022, 9, 1);
    NombreEnfants enfants{2};
    EtatReversion etat = EtatReversion::Revisable;
    Cents montant_reduit{0};
    Cents pensions{270'000};
    Cents majorables{0};

    [[nodiscard]] Situation avec(auto&& changer) const {
        Situation s = *this;
        changer(s);
        return s;
    }
};

struct LotReversion {
    std::vector<PersonId> person;
    std::vector<Date> naissance_defunt, deces;
    std::vector<Trimestres> duree;
    std::vector<Cents> base, base_taux_plein, surcote;
    std::vector<PensionKind> nature;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Date> debut, fin;
    std::vector<AyantDroit> ayant_droit;
    std::vector<Date> naissance, effet, calcul;
    std::vector<SituationFamiliale> situation;
    std::vector<Cents> abattable_trimestre, autres_trimestre, abattable_annee, autres_annee, autres_reversions;
    std::vector<DroitsPersonnels> droits;
    std::vector<std::optional<Date>> derniere_pension;
    std::vector<NombreEnfants> enfants;
    std::vector<EtatReversion> etat;
    std::vector<Cents> montant_reduit, pensions, majorables;

    std::vector<StatutReversion> statut;
    std::vector<Date> au_plus_tot;
    std::vector<Cents> plafond, maximum, avant, apres, montant, majoration_enfants, majoration, pension;
    std::vector<std::optional<Date>> definitive;

    explicit LotReversion(const std::vector<Situation>& situations) {
        for (const Situation& s : situations) {
            person.push_back(PersonId{static_cast<std::uint32_t>(person.size() + 100)});
            naissance_defunt.push_back(s.naissance_defunt);
            deces.push_back(s.deces);
            duree.push_back(s.duree);
            base.push_back(s.base);
            base_taux_plein.push_back(s.base_taux_plein);
            surcote.push_back(s.surcote);
            nature.push_back(s.nature);
            for (const Mariage& m : s.mariages) {
                debut.push_back(m.debut);
                fin.push_back(m.fin);
                ayant_droit.push_back(m.de);
            }
            offsets.push_back(static_cast<std::uint32_t>(debut.size()));
            naissance.push_back(s.naissance);
            effet.push_back(s.effet);
            calcul.push_back(s.calcul);
            situation.push_back(s.situation);
            abattable_trimestre.push_back(s.trimestre.abattable);
            autres_trimestre.push_back(s.trimestre.autres);
            abattable_annee.push_back(s.annee.abattable);
            autres_annee.push_back(s.annee.autres);
            autres_reversions.push_back(s.autres_reversions);
            droits.push_back(s.droits);
            derniere_pension.push_back(s.derniere_pension);
            enfants.push_back(s.enfants);
            etat.push_back(s.etat);
            montant_reduit.push_back(s.montant_reduit);
            pensions.push_back(s.pensions);
            majorables.push_back(s.majorables);
        }
        const std::size_t n = situations.size();
        statut.resize(n);
        au_plus_tot.resize(n);
        definitive.resize(n);
        for (auto* c : {&plafond, &maximum, &avant, &apres, &montant, &majoration_enfants, &majoration, &pension}) {
            c->assign(n, Cents{-1});
        }
    }

    [[nodiscard]] ReversionRgIn in() const {
        return ReversionRgIn{person,
                             naissance_defunt,
                             deces,
                             duree,
                             base,
                             base_taux_plein,
                             surcote,
                             nature,
                             MariagesRg{offsets, debut, fin, ayant_droit},
                             naissance,
                             effet,
                             calcul,
                             situation,
                             RessourcesRg{abattable_trimestre, autres_trimestre},
                             RessourcesRg{abattable_annee, autres_annee},
                             autres_reversions,
                             droits,
                             derniere_pension,
                             enfants,
                             etat,
                             montant_reduit,
                             pensions,
                             majorables};
    }
    [[nodiscard]] ReversionRgOut out() {
        return ReversionRgOut{statut, au_plus_tot, plafond,    maximum, avant,     apres,
                              montant, majoration_enfants, majoration, pension, definitive};
    }
};

struct Resultat {
    StatutReversion statut;
    Date au_plus_tot;
    Cents plafond, maximum, avant, apres, montant, majoration_enfants, majoration, pension;
    std::optional<Date> definitive;
};

template <class B>
std::vector<Resultat> calculer(const B& backend, const std::vector<Situation>& situations) {
    LotReversion lot{situations};
    REQUIRE(backend.reversion_rg(lot.in(), lot.out()).has_value());
    std::vector<Resultat> r;
    for (std::size_t i = 0; i < situations.size(); ++i) {
        r.push_back(Resultat{lot.statut[i], lot.au_plus_tot[i], lot.plafond[i], lot.maximum[i], lot.avant[i],
                             lot.apres[i], lot.montant[i], lot.majoration_enfants[i], lot.majoration[i],
                             lot.pension[i], lot.definitive[i]});
    }
    return r;
}

template <class B>
Resultat calculer(const B& backend, const Situation& s) {
    return calculer(backend, std::vector{s}).at(0);
}

}  // namespace

TEMPLATE_TEST_CASE("Réversion : ouverture et ressources, cas 1 à 5", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes_2026_prolonges()};
    const Situation base;

    SECTION("cas 1 : sous le plafond") {
        const Resultat r = calculer(backend, base);
        CHECK(r.statut == StatutReversion::Entiere);
        CHECK(r.au_plus_tot == date(2026, 6, 1));
        CHECK(r.plafond == Cents{2'500'160});
        CHECK(r.maximum == Cents{1'297'620});
        CHECK(r.avant == Cents{54'000});
        CHECK(r.apres == Cents{54'000});
        CHECK(r.montant == Cents{54'000});
        CHECK(r.majoration_enfants == Cents{0});
        CHECK(r.majoration == Cents{0});
        CHECK(r.pension == Cents{54'000});
        CHECK(r.definitive == date(2026, 6, 1));
    }
    SECTION("cas 2 : 54 et 55 ans") {
        const Situation s = base.avec([](Situation& x) {
            x.deces = date(2026, 3, 10);
            x.naissance = date(1971, 6, 15);
            x.droits = DroitsPersonnels::EnAttente;
            x.derniere_pension = std::nullopt;
        });
        const auto effet = [&](Date e, Date naissance) {
            return s.avec([&](Situation& x) {
                x.effet = x.calcul = e;
                x.naissance = naissance;
            });
        };
        const auto r = calculer(backend, {effet(date(2026, 4, 1), s.naissance), effet(date(2026, 6, 1), s.naissance),
                                          effet(date(2026, 7, 1), s.naissance),
                                          effet(date(2026, 7, 1), date(1971, 7, 1)),
                                          effet(date(2026, 7, 1), date(1971, 7, 2))});
        CHECK(r[0].statut == StatutReversion::EffetTropTot);
        CHECK(r[0].au_plus_tot == date(2026, 7, 1));
        CHECK(r[0].avant == Cents{0});
        CHECK(r[0].pension == Cents{0});
        CHECK(r[1].statut == StatutReversion::EffetTropTot);
        CHECK(r[2].statut == StatutReversion::Entiere);
        CHECK(r[2].pension == Cents{54'000});
        CHECK(r[2].definitive == std::nullopt);
        CHECK(r[3].statut == StatutReversion::Entiere);
        CHECK(r[3].au_plus_tot == date(2026, 7, 1));
        CHECK(r[4].statut == StatutReversion::EffetTropTot);
        CHECK(r[4].au_plus_tot == date(2026, 8, 1));
    }
    SECTION("cas 3 : autour du plafond, 3 puis 12 mois") {
        const auto s = [&](std::int64_t trimestre, std::int64_t annee, Date calcul) {
            return base.avec([&](Situation& x) {
                x.trimestre.autres = Cents{trimestre};
                x.annee.autres = Cents{annee};
                x.calcul = calcul;
            });
        };
        const auto r = calculer(backend, {s(625'040, 2'500'160, base.effet), s(625'041, 2'500'161, base.effet),
                                          s(625'041, 2'400'000, base.effet), s(625'041, 2'400'000, date(2027, 1, 1))});
        CHECK(r[0].statut == StatutReversion::Reduite);
        CHECK(r[0].avant == Cents{54'000});
        CHECK(r[0].montant == Cents{0});
        CHECK(r[1].statut == StatutReversion::RessourcesTropElevees);
        CHECK(r[1].avant == Cents{54'000});
        CHECK(r[1].pension == Cents{0});
        CHECK(r[2].statut == StatutReversion::Reduite);
        CHECK(r[2].apres == Cents{8'347});
        CHECK(r[2].pension == Cents{8'347});
        CHECK(r[3].statut == StatutReversion::RessourcesTropElevees);
        CHECK(r[3].pension == Cents{0});
    }
    SECTION("cas 4 : exemples de la circulaire n° 2005-17") {
        const Situation s = base.avec([](Situation& x) {
            x.naissance_defunt = date(1935, 3, 10);
            x.deces = date(2005, 2, 10);
            x.mariages = {{date(1975, 6, 12), date(2005, 2, 10)}};
            x.naissance = date(1950, 1, 15);
            x.effet = x.calcul = date(2005, 3, 1);
            x.droits = DroitsPersonnels::EnAttente;
            x.derniere_pension = std::nullopt;
            x.base = x.base_taux_plein = Cents{98'148};
            x.trimestre.autres = Cents{345'000};
        });
        const TestType en_2005{baremes_de(2005, 3'019'200, 761, 299'431, 240'000)};
        const auto r = calculer(en_2005, {s, s.avec([](Situation& x) {
                                              x.trimestre = {Cents{91'000}, Cents{181'000}};
                                          })});
        CHECK(r[0].plafond == Cents{1'582'880});
        CHECK(r[0].avant == Cents{53'000});
        CHECK(r[0].pension == Cents{16'907});
        CHECK(r[1].pension == Cents{50'340});
        // 55 ans le 15 janvier 2005 : le salaire de février est le premier abattu.
        CHECK(debut_abattement_activite(s.naissance) == date(2005, 2, 1));
        CHECK(debut_abattement_activite(date(1950, 2, 1)) == date(2005, 3, 1));
    }
    SECTION("cas 5 : survivant remis en couple") {
        const Situation s = base.avec([](Situation& x) {
            x.situation = SituationFamiliale::EnMenage;
            x.trimestre.autres = Cents{870'000};
            x.annee.autres = Cents{3'480'000};
        });
        const auto r = calculer(backend, {s, s.avec([](Situation& x) { x.situation = SituationFamiliale::Seul; })});
        CHECK(r[0].plafond == Cents{4'000'256});
        CHECK(r[0].statut == StatutReversion::Reduite);
        CHECK(r[0].pension == Cents{43'355});
        CHECK(r[1].statut == StatutReversion::RessourcesTropElevees);
    }
}

TEMPLATE_TEST_CASE("Réversion : survivant polypensionné, cas 15", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const auto servie = [&](std::int64_t mensuel) {
        return calculer(backend, Situation{}.avec([&](Situation& x) {
            x.naissance = date(1960, 3, 10);
            x.base = x.base_taux_plein = Cents{80'000};
            x.trimestre.autres = Cents{mensuel} * std::int64_t{3};
            x.annee.autres = Cents{mensuel} * std::int64_t{12};
        }));
    };
    const Resultat r = servie(70'000 + 60'000 + 4'000 + 50'000 + 3'000);
    CHECK(r.statut == StatutReversion::Reduite);
    CHECK(r.avant == Cents{43'200});
    CHECK(r.pension == Cents{21'347});
    CHECK(servie(70'000 + 66'000 + 4'000 + 50'000 + 3'000).pension == Cents{15'347});
    CHECK(servie(70'000 + 60'000 + 4'000 + 3'000).pension == Cents{43'200});
}

TEMPLATE_TEST_CASE("Réversion : montant, cas 6 à 9 et 13", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const Situation base;
    using enum AyantDroit;
    const Mariage premier{date(1980, 6, 12), date(2000, 9, 11)};
    const Mariage second{date(2002, 10, 1), date(2026, 5, 20)};
    const auto autre = [](Mariage m) {
        m.de = Autre;
        return m;
    };

    SECTION("cas 6 : deux ex-conjoints") {
        const auto s = [&](std::vector<Mariage> m, std::int64_t pension) {
            return base.avec([&](Situation& x) {
                x.mariages = std::move(m);
                x.base = x.base_taux_plein = Cents{pension};
            });
        };
        const auto r = calculer(
            backend, {s({premier, autre(second)}, 100'000), s({autre(premier), second}, 100'000),
                      s({second}, 100'000), s({premier, autre(second)}, 300'000),
                      s({{date(2000, 3, 5), date(2000, 3, 25)}, {date(2026, 5, 1), date(2026, 5, 20), Autre}}, 100'000)});
        CHECK(r[0].pension == Cents{24'891});
        CHECK(r[1].pension == Cents{29'109});
        CHECK(r[2].pension == Cents{54'000});
        CHECK(r[3].avant == Cents{74'674});
        CHECK(r[3].pension == Cents{49'845});
        CHECK(r[3].maximum == Cents{1'297'620});
        CHECK(r[4].pension == Cents{27'000});
    }
    SECTION("cas 7 : décès avant l'âge du taux plein automatique") {
        const auto s = [&](Date naissance) {
            return base.avec([&](Situation& x) {
                x.naissance_defunt = naissance;
                x.base = Cents{70'000};
                x.base_taux_plein = Cents{75'000};
            });
        };
        const auto r = calculer(backend, {s(date(1959, 5, 21)), s(date(1959, 5, 20))});
        CHECK(r[0].pension == Cents{40'500});
        CHECK(r[1].pension == Cents{37'800});
    }
    SECTION("cas 8 : minimum au prorata") {
        const auto s = [&](std::int32_t duree, std::vector<Mariage> m) {
            return base.avec([&](Situation& x) {
                x.base = x.base_taux_plein = Cents{20'000};
                x.duree = Trimestres{duree};
                x.mariages = std::move(m);
            });
        };
        const auto r = calculer(backend, {s(45, base.mariages), s(60, base.mariages), s(45, {premier, autre(second)})});
        CHECK(r[0].avant == Cents{25'120});
        CHECK(r[0].pension == Cents{25'120});
        CHECK(r[1].pension == Cents{33'493});
        CHECK(r[2].pension == Cents{11'579});
    }
    SECTION("cas 9 : maximum et surcote") {
        const auto s = [&](std::int64_t trimestre) {
            return base.avec([&](Situation& x) {
                x.base = x.base_taux_plein = Cents{250'000};
                x.surcote = Cents{10'000};
                x.trimestre.autres = Cents{trimestre};
            });
        };
        const auto r = calculer(backend, {s(0), s(265'040), s(325'040)});
        CHECK(r[0].statut == StatutReversion::Entiere);
        CHECK(r[0].avant == Cents{140'400});
        CHECK(r[0].pension == Cents{113'535});
        CHECK(r[1].statut == StatutReversion::Reduite);
        CHECK(r[1].apres == Cents{120'000});
        CHECK(r[1].pension == Cents{113'535});
        CHECK(r[2].pension == Cents{100'000});
    }
    SECTION("cas 13 : deux réversions") {
        const auto s = [&](std::int64_t pension, std::int64_t autres) {
            return base.avec([&](Situation& x) {
                x.trimestre.autres = Cents{540'000};
                x.base = x.base_taux_plein = Cents{pension};
                x.autres_reversions = Cents{autres};
            });
        };
        const auto r = calculer(backend, {s(100'000, 36'000), s(66'667, 54'000)});
        CHECK(r[0].pension == Cents{17'008});
        CHECK(r[1].avant == Cents{36'000});
        CHECK(r[1].pension == Cents{11'339});
    }
}

TEMPLATE_TEST_CASE("Réversion : majorations, cas 10 et 11", "[fast][legislation]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    const Situation base;

    SECTION("cas 10 : majoration de 10 % pour enfants") {
        const Situation s = base.avec([](Situation& x) { x.enfants = NombreEnfants{3}; });
        const auto r = calculer(backend, {s,
                                          s.avec([](Situation& x) {
                                              x.trimestre.autres = Cents{625'041};
                                              x.annee.autres = Cents{2'400'000};
                                          }),
                                          s.avec([](Situation& x) { x.trimestre.autres = Cents{625'040}; })});
        CHECK(r[0].majoration_enfants == Cents{5'400});
        CHECK(r[0].pension == Cents{59'400});
        CHECK(r[1].montant == Cents{8'347});
        CHECK(r[1].majoration_enfants == Cents{3'349});  // plancher de R. 353-2
        CHECK(r[1].pension == Cents{11'696});
        CHECK(r[2].montant == Cents{0});
        CHECK(r[2].pension == Cents{0});

        // Circulaire n° 2022-26, § 3.5 : barèmes de 2018, série publiée.
        const Resultat c = calculer(backend, s.avec([](Situation& x) {
            x.deces = date(2017, 12, 20);
            x.mariages = {{date(1980, 6, 12), date(2017, 12, 20)}};
            x.effet = x.calcul = date(2018, 1, 1);
            x.derniere_pension = std::nullopt;
            x.base = x.base_taux_plein = Cents{203'704};
            x.trimestre.autres = Cents{0};
        }));
        CHECK(c.avant == Cents{110'000});
        CHECK(c.montant == Cents{89'397});
        CHECK(c.majoration_enfants == Cents{8'940});
        CHECK(c.pension == Cents{98'337});
    }
    SECTION("cas 11 : majoration de 11,1 %") {
        const Situation s = base.avec([](Situation& x) {
            x.naissance = date(1959, 6, 1);
            x.trimestre.autres = Cents{90'000};
            x.pensions = Cents{90'000};
        });
        const auto r = calculer(
            backend, {s, s.avec([](Situation& x) { x.naissance = date(1959, 6, 2); }),
                      s.avec([](Situation& x) { x.droits = DroitsPersonnels::EnAttente; }),
                      s.avec([](Situation& x) {  // circulaire n° 2022-26, § 3.6
                          x.base = x.base_taux_plein = Cents{55'556};
                          x.duree = Trimestres{30};
                          x.enfants = NombreEnfants{3};
                          x.trimestre.autres = Cents{550'040};
                          x.pensions = Cents{213'507};
                      })});
        CHECK(r[0].majoration == Cents{5'994});
        CHECK(r[0].pension == Cents{59'994});
        CHECK(r[1].majoration == Cents{0});
        CHECK(r[2].majoration == Cents{0});
        CHECK(r[3].avant == Cents{30'000});
        CHECK(r[3].montant == Cents{25'000});
        CHECK(r[3].majoration == Cents{2'000});
        CHECK(r[3].majoration_enfants == Cents{2'500});
        CHECK(r[3].pension == Cents{29'500});

        // Circulaire n° 2010-15, § 3211 : plafond trimestriel de 2 400 €.
        const TestType c2010{baremes_de(2026, 4'806'000, 1'202, 401'913, 240'000)};
        const Resultat c = calculer(c2010, s.avec([](Situation& x) {
            x.base = x.base_taux_plein = Cents{18'519};
            x.duree = Trimestres{10};
            x.trimestre.autres = Cents{192'000};
            x.autres_reversions = Cents{5'000};
            x.pensions = Cents{207'000};
            x.majorables = Cents{15'000};
        }));
        CHECK(c.montant == Cents{10'000});
        CHECK(c.majoration == Cents{667});
    }
}

TEMPLATE_TEST_CASE("Réversion : dernière révision et réformes, cas 12 et 14", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const BaremesRg b = baremes_2026_prolonges();
    const Situation base;

    SECTION("cas 12 : date et montant définitifs") {
        const Situation sans_droit = base.avec([](Situation& x) {
            x.naissance = date(1964, 8, 17);
            x.derniere_pension = std::nullopt;
        });
        const Situation tard = base.avec([](Situation& x) {
            x.calcul = date(2027, 1, 1);
            x.etat = EtatReversion::DefinitiveEntiere;
            x.montant_reduit = Cents{9'000};  // non lu
            x.trimestre.autres = Cents{1'000'000};
            x.annee.autres = Cents{4'000'000};
        });
        const std::vector<Situation> lot{
            base.avec([](Situation& x) { x.derniere_pension = date(2026, 9, 1); }), sans_droit,
            sans_droit.avec([](Situation& x) { x.calcul = date(2027, 1, 1); }), tard,
            tard.avec([](Situation& x) { x.etat = EtatReversion::DefinitiveReduite; })};
        const auto r = calculer(TestType{b}, lot);
        CHECK(r[0].definitive == date(2026, 12, 1));
        CHECK(r[1].definitive == date(2027, 9, 1));
        CHECK(r[2].definitive == date(2027, 6, 1));
        CHECK(r[3].statut == StatutReversion::Entiere);
        CHECK(r[3].pension == Cents{54'000});
        CHECK(r[4].statut == StatutReversion::Reduite);
        CHECK(r[4].apres == Cents{9'000});
        CHECK(r[4].pension == Cents{9'000});

        // L'âge d'ouverture relevé de 12 mois recule d'autant la dernière révision.
        ReformeRg reforme;
        reforme.decalage_age_ouverture_droits = months{12};
        CHECK(calculer(TestType{b, reforme}, sans_droit).definitive == date(2028, 9, 1));
        reforme.decalage_aod_effet_a_partir_du = date(2027, 1, 1);
        CHECK(calculer(TestType{b, reforme}, lot)[1].definitive == date(2027, 9, 1));
        CHECK(calculer(TestType{b, reforme}, lot)[2].definitive == date(2028, 6, 1));
    }
    SECTION("cas 14 : plafond de ressources supprimé à compter de 2028") {
        ReformeRg reforme;
        reforme.plafond_ressources_reversion = PlafondRessources::Supprime;
        reforme.reversion_effet_a_partir_du = date(2028, 1, 1);
        const Situation avant = base.avec([](Situation& x) {
            x.trimestre.autres = Cents{3'000'000};
            x.annee.autres = Cents{12'000'000};
        });
        const Situation apres = avant.avec([](Situation& x) {
            x.deces = date(2027, 12, 20);
            x.effet = x.calcul = date(2028, 1, 1);
        });
        // Réversion de 2026, révisée en 2028 : toujours au droit en vigueur.
        const Situation revisee = avant.avec([](Situation& x) { x.calcul = date(2028, 1, 1); });
        const auto r = calculer(TestType{b, reforme}, {avant, apres, revisee});
        CHECK(r[0].statut == StatutReversion::RessourcesTropElevees);
        CHECK(r[1].statut == StatutReversion::Entiere);
        CHECK(r[1].pension == Cents{54'000});
        CHECK(r[2].statut == StatutReversion::RessourcesTropElevees);
        reforme.plafond_ressources_reversion = PlafondRessources::Applique;
        CHECK(calculer(TestType{b, reforme}, apres).statut == StatutReversion::RessourcesTropElevees);
    }
    SECTION("cas 14 : âge") {
        const auto au_plus_tot = [&](int age, Date a_partir_du, Date naissance) {
            ReformeRg reforme;
            reforme.age_reversion = months{12 * age};
            reforme.reversion_effet_a_partir_du = a_partir_du;
            return calculer(TestType{b, reforme}, base.avec([&](Situation& x) { x.naissance = naissance; }))
                .au_plus_tot;
        };
        CHECK(au_plus_tot(57, date(2026, 1, 1), date(1971, 6, 15)) == date(2028, 7, 1));
        CHECK(au_plus_tot(57, date(2026, 8, 1), date(1971, 6, 15)) == date(2026, 7, 1));
        CHECK(au_plus_tot(50, date(2026, 8, 1), date(1971, 6, 15)) == date(2026, 7, 1));
        CHECK(au_plus_tot(50, date(2026, 8, 1), date(1975, 6, 15)) == date(2026, 8, 1));
    }
    SECTION("cas 14 : taux, puis chacun des autres leviers") {
        ReformeRg taux;
        taux.taux_reversion = Taux{60'000};
        const Resultat r = calculer(TestType{b, taux}, base);
        CHECK(r.pension == Cents{60'000});
        CHECK(r.maximum == Cents{1'441'800});

        // 1 820 heures : 1 820 × 12,02 = 21 876,40 € ; ménage à 150 % : 32 814,60 €.
        ReformeRg plafond;
        plafond.heures_smic_plafond_reversion = std::chrono::hours{1'820};
        plafond.coefficient_menage_reversion = Taux{150'000};
        const Situation menage = base.avec([](Situation& x) { x.situation = SituationFamiliale::EnMenage; });
        const auto p = calculer(TestType{b, plafond}, {base, menage});
        CHECK(p[0].plafond == Cents{2'187'640});
        CHECK(p[1].plafond == Cents{3'281'460});

        // Abattement de 50 % : 6 000 € d'activité comptent 3 000 €, soit 1 000 € par
        // mois ; 540 + 1 000 < 2 083,47. À 30 % : 1 400 €, 1 940 € encore dessous ; à
        // 0 % : 2 000 €, dépassement de 456,5333 €, 83,47 €.
        const Situation actif = base.avec([](Situation& x) { x.trimestre = {Cents{600'000}, Cents{0}}; });
        ReformeRg abattement;
        abattement.abattement_activite_reversion = Taux{0};
        CHECK(calculer(TestType{b}, actif).pension == Cents{54'000});
        CHECK(calculer(TestType{b, abattement}, actif).pension == Cents{8'347});

        // Majoration de 20 % dès 65 ans (âge d'annulation de la décote) : 108 €. Total sur
        // trois mois : 2 700 + 3 × 648 = 4 644 €, dépassement de 1 623,93 € : majoration
        // nulle ; sans autre pension, 1 944 € : entière.
        ReformeRg majoration;
        majoration.taux_majoration_reversion = Taux{20'000};
        majoration.age_annulation_decote = months{65 * 12};
        const auto m = calculer(TestType{b, majoration},
                                {base, base.avec([](Situation& x) { x.pensions = Cents{0}; })});
        CHECK(m[0].majoration == Cents{0});
        CHECK(m[1].majoration == Cents{10'800});

        // Leviers partagés avec la pension de droit propre : maximum de 40 % du plafond,
        // majoration de 15 % dès deux enfants. 54 % × 40 % × 48 060 = 10 380,96 €.
        ReformeRg communs;
        communs.taux_maximum_pension = Taux{40'000};
        communs.nombre_enfants_majoration_pension = NombreEnfants{2};
        communs.taux_majoration_enfants = Taux{15'000};
        const Resultat c = calculer(TestType{b, communs}, base);
        CHECK(c.maximum == Cents{1'038'096});
        CHECK(c.majoration_enfants == Cents{8'100});
    }
}

TEST_CASE("Réversion : plafonds de ressources et maximum publiés par la CNAV", "[fast][legislation]") {
    // Barèmes « Retraite de réversion » de legislation.lassuranceretraite.fr, lus le
    // 23/12/2026 : plafonds annuels (personne seule, couple) et montant maximum annuel.
    struct Publie {
        int annee;
        std::int64_t seul;
        std::int64_t couple;
        std::int64_t maximum;
    };
    const std::vector<Publie> publies{
        {2014, 1'982'240, 3'171'584, 1'013'796}, {2015, 1'998'880, 3'198'208, 1'027'080},
        {2016, 2'011'360, 3'218'176, 1'042'632}, {2017, 2'030'080, 3'248'128, 1'059'156},
        {2018, 2'055'040, 3'288'064, 1'072'764}, {2019, 2'086'240, 3'337'984, 1'094'148},
        {2020, 2'111'200, 3'377'920, 1'110'672}, {2021, 2'132'000, 3'411'200, 1'110'672},
        {2022, 2'198'560, 3'517'696, 1'110'672}, {2023, 2'344'160, 3'750'656, 1'187'784},
        {2024, 2'423'200, 3'877'120, 1'251'936}, {2025, 2'471'040, 3'953'664, 1'271'700},
        {2026, 2'500'160, 4'000'256, 1'297'620}};
    const CatalaBackend backend{baremes()};
    for (const Publie& p : publies) {
        CAPTURE(p.annee);
        const Situation seul = Situation{}.avec([&](Situation& x) {
            x.naissance = date(1940, 8, 5);
            x.deces = date(p.annee - 1, 12, 20);
            x.mariages = {{date(1980, 6, 12), x.deces}};
            x.effet = x.calcul = date(p.annee, 1, 1);
        });
        const auto r = calculer(
            backend, {seul, seul.avec([](Situation& x) { x.situation = SituationFamiliale::EnMenage; })});
        CHECK(r[0].plafond == Cents{p.seul});
        CHECK(r[1].plafond == Cents{p.couple});
        CHECK(r[0].maximum == Cents{p.maximum});
    }
}

TEST_CASE("Réversion : barèmes datés au jour", "[fast][legislation]") {
    // Revalorisation du 1er juillet 2022 : minimum de 3 530,78 € puis 3 672,01 €.
    const BaremesRg& b = baremes();
    CHECK(b.reversion_minimum.size() == 12);
    CHECK(b.reversion_plafond_majoration.size() == 12);
    CHECK(montant_en_vigueur(b.reversion_minimum, date(2022, 6, 30)) == Cents{353'078});
    CHECK(montant_en_vigueur(b.reversion_minimum, date(2022, 7, 1)) == Cents{367'201});
    CHECK(montant_en_vigueur(b.reversion_minimum, date(2030, 1, 1)) == Cents{401'913});
    CHECK(montant_en_vigueur(b.reversion_minimum, date(2013, 4, 1)) == Cents{340'307});
    CHECK(montant_en_vigueur(b.reversion_minimum, date(2013, 3, 31)) == std::nullopt);
    CHECK(montant_en_vigueur(b.reversion_plafond_majoration, date(2026, 6, 1)) == Cents{302'007});
    CHECK(montant_en_vigueur({}, date(2026, 6, 1)) == std::nullopt);

    // Effet au 1er juin puis au 1er juillet 2022, pension du défunt nulle : minimum mensuel.
    // 3 530,78 / 12 = 294,2317 € ; 3 672,01 / 12 = 306,0008 €.
    const auto s = [](Date effet) {
        return Situation{}.avec([&](Situation& x) {
            x.deces = date(2022, 5, 20);
            x.mariages = {{date(1980, 6, 12), x.deces}};
            x.effet = x.calcul = effet;
            x.base = x.base_taux_plein = Cents{0};
        });
    };
    const auto r = calculer(CatalaBackend{b}, {s(date(2022, 6, 1)), s(date(2022, 7, 1))});
    CHECK(r[0].pension == Cents{29'423});
    CHECK(r[1].pension == Cents{30'600});
}

TEMPLATE_TEST_CASE("Réversion : échecs par ligne et lots mal formés", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes()};
    const Situation base;
    const auto echecs = [&](const LotReversion& lot, const ReversionRgOut& out) {
        const BatchResult r = backend.reversion_rg(lot.in(), out);
        REQUIRE_FALSE(r.has_value());
        return r.error();
    };

    SECTION("échecs isolés, autres lignes calculées") {
        LotReversion lot{{base, base.avec([](Situation& x) { x.calcul = date(2027, 1, 1); }),  // pas de barème
                          base.avec([](Situation& x) { x.effet = x.calcul = date(2026, 6, 2); }),
                          base.avec([](Situation& x) { x.effet = date(2026, 7, 1); }),  // calcul avant l'effet
                          base.avec([](Situation& x) { x.mariages[0].de = AyantDroit::Autre; }),
                          base.avec([](Situation& x) { x.mariages.clear(); }), base}};
        CHECK(echecs(lot, lot.out()) ==
              std::vector<LegislationFailure>{{lot.person[1], LegislationError::MissingBareme},
                                              {lot.person[2], LegislationError::AssertionFailed},
                                              {lot.person[3], LegislationError::AssertionFailed},
                                              {lot.person[4], LegislationError::AssertionFailed},
                                              {lot.person[5], LegislationError::InvalidInput}});
        CHECK(lot.pension.front() == Cents{54'000});
        CHECK(lot.pension.back() == Cents{54'000});
    }
    SECTION("SizeMismatch") {
        const std::vector<LegislationFailure> mismatch{{PersonId::invalid(), LegislationError::SizeMismatch}};
        LotReversion entree{{base, base}};
        entree.autres_reversions.pop_back();
        CHECK(echecs(entree, entree.out()) == mismatch);
        LotReversion sortie{{base, base}};
        sortie.definitive.pop_back();
        CHECK(echecs(sortie, sortie.out()) == mismatch);
        LotReversion mariages{{base, base}};
        mariages.offsets.back() += 1;
        CHECK(echecs(mariages, mariages.out()) == mismatch);
    }
    SECTION("lot vide") {
        LotReversion vide{{}};
        CHECK(backend.reversion_rg(vide.in(), vide.out()).has_value());
    }
}

TEMPLATE_TEST_CASE("Réversion : nouvelle pension du défunt, cas 16", "[fast][legislation][seconde_pension]",
                   CatalaBackend, NativeBackend) {
    // S3 (docs/sources-J4bis.md, § 9) : première pension de 1 000 €, nouvelle pension de 101,88 €
    // pour 13 trimestres.
    const TestType backend{baremes()};
    const Situation premiere = Situation{}.avec([](Situation& x) {
        x.naissance_defunt = date(1959, 2, 10);
        x.deces = date(2026, 5, 15);
        x.mariages = {{date(1980, 6, 12), date(2026, 5, 15)}};
        x.naissance = date(1966, 1, 10);
        x.trimestre = x.annee = Ressources{};
        x.derniere_pension = std::nullopt;
        x.pensions = Cents{0};
    });
    const Situation nouvelle = premiere.avec([](Situation& x) {
        x.duree = Trimestres{13};
        x.base = x.base_taux_plein = Cents{10'188};
        x.nature = PensionKind::ReversionNouvelle;
    });
    const auto r = calculer(
        backend, std::vector{premiere, nouvelle,
                             nouvelle.avec([](Situation& x) { x.nature = PensionKind::Reversion; }),
                             nouvelle.avec([](Situation& x) {
                                 x.naissance = date(1958, 5, 1);  // 68 ans : âge de la majoration de 11,1 %
                                 x.enfants = NombreEnfants{3};
                                 x.derniere_pension = date(2020, 6, 1);
                             }),
                             nouvelle.avec([](Situation& x) {
                                 x.autres_reversions = Cents{54'000};
                                 x.trimestre.autres = Cents{480'000};
                                 x.annee.autres = Cents{1'920'000};
                             })});
    CHECK(r[0].pension == Cents{54'000});
    CHECK(r[1].pension == Cents{5'502});
    CHECK(r[2].montant == Cents{7'257});  // le minimum, pour une pension ordinaire
    CHECK(r[3].pension == Cents{5'502});
    CHECK(r[3].majoration_enfants == Cents{0});
    CHECK(r[3].majoration == Cents{0});
    CHECK(r[4].statut == StatutReversion::Reduite);
    CHECK(r[4].pension == Cents{4'470});

    // Une ligne qui n'est pas une réversion est refusée.
    LotReversion lot{{premiere.avec([](Situation& x) { x.nature = PensionKind::NouvellePension; })}};
    const BatchResult refus = backend.reversion_rg(lot.in(), lot.out());
    REQUIRE_FALSE(refus.has_value());
    CHECK(refus.error() == std::vector{LegislationFailure{PersonId{100}, LegislationError::InvalidInput}});
}

TEST_CASE("Réversion : de la liquidation d'un assuré mort sans pension à la réversion", "[fast][legislation]") {
    // Cas 18 de test_rg_liquidation.catala_fr (770,29 € au taux plein d'office, 120 trimestres),
    // puis 54 % : 415,9566 → 415,96 €. Par la référence à un backend quelconque.
    const NativeBackend natif{baremes()};
    const LegislationBackendRef backend{natif};
    const Situation s = Situation{}.avec([](Situation& x) {
        x.naissance_defunt = date(1964, 1, 15);
        x.duree = Trimestres{120};
        x.base = x.base_taux_plein = Cents{77'029};
    });
    CHECK(calculer(backend, s).pension == Cents{41'596});
}
