// Borne du gain natif (tâche 12) : les réécritures en int64 de la décote et du
// SAM (bench/native_rules.cpp) doivent donner exactement les mêmes résultats que
// les champs d'application Catala DecoteRg et SamRg. Sinon, la mesure qui les
// compare ne borne rien. Test différentiel sur des entrées aléatoires, plus les
// cas types de legislation/regime_general/tests/test_rg_liquidation.catala_fr
// (cas 10 et 11).

#include "native_rules.hpp"

#include "microsim/legislation/decote_rg.hpp"
#include "microsim/legislation/sam_rg.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

struct Lignes {
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<Date> annulation;
    std::vector<Trimestres> duree;
    std::vector<Trimestres> requise;

    void add(Date e, Date a, std::int32_t d, std::int32_t r) {
        person.push_back(PersonId{static_cast<PersonId::rep>(person.size())});
        effet.push_back(e);
        annulation.push_back(a);
        duree.emplace_back(d);
        requise.emplace_back(r);
    }
};

struct Resultat {
    BatchResult status;
    std::vector<Trimestres> decote;
    std::vector<Taux> taux;
};

template <class F>
Resultat calcule(F&& f, const Lignes& l, Taux taux_plein, Taux coefficient) {
    Resultat r{{}, std::vector<Trimestres>(l.person.size()), std::vector<Taux>(l.person.size())};
    const DecoteRgIn in{l.person, l.effet, l.annulation, l.duree, l.requise, taux_plein, coefficient};
    r.status = f(in, DecoteRgOut{r.decote, r.taux});
    return r;
}

/// Mêmes échecs (personne et cause) et mêmes sorties sur les lignes calculées.
std::string compare(const Lignes& l, const Resultat& c, const Resultat& n) {
    std::ostringstream os;
    const std::vector<LegislationFailure> none;
    const auto& fc = c.status ? none : c.status.error();
    const auto& fn = n.status ? none : n.status.error();
    if (fc != fn) {
        os << "échecs différents : Catala " << fc.size() << ", natif " << fn.size() << '\n';
        return os.str();
    }
    std::vector<bool> failed(l.person.size(), false);
    for (const auto& f : fc) {
        failed[f.person.value()] = true;
    }
    for (std::size_t i = 0; i < l.person.size(); ++i) {
        if (!failed[i] && (c.decote[i] != n.decote[i] || c.taux[i] != n.taux[i])) {
            os << "ligne " << i << " : effet " << l.effet[i] << ", annulation " << l.annulation[i] << ", durée "
               << l.duree[i].value() << "/" << l.requise[i].value() << " : Catala " << c.decote[i].value() << " / "
               << c.taux[i].value() << ", natif " << n.decote[i].value() << " / " << n.taux[i].value() << '\n';
        }
    }
    return os.str();
}

TEST_CASE("borne native : décote natif = DecoteRg, cas types", "[fast][legislation]") {
    // Cas 10 de test_rg_liquidation.catala_fr, valeurs attendues calculées à la main.
    Lignes l;
    l.add(date(2024, 4, 1), date(2028, 11, 8), 150, 172);   // 19 trimestres, 38,125 %
    l.add(date(2024, 4, 1), date(2028, 11, 8), 170, 172);   // 2, 48,75 %
    l.add(date(2024, 4, 1), date(2028, 11, 8), 172, 172);   // 0, 50 %
    l.add(date(2026, 10, 1), date(2031, 1, 1), 100, 172);   // 17, 39,375 %
    l.add(date(2031, 2, 1), date(2031, 1, 15), 100, 172);   // 0, 50 %
    l.add(date(2031, 1, 1), date(2031, 1, 1), 100, 172);    // annulation le jour même : 0
    l.add(date(2030, 12, 1), date(2031, 1, 1), 100, 172);   // 1 mois : 1 trimestre
    l.add(date(2030, 12, 1), date(2030, 12, 2), 100, 172);  // même mois, entamé : 1
    l.add(date(2026, 10, 2), date(2031, 1, 1), 100, 172);   // pas un 1er du mois : assertion
    const Resultat c = calcule(decote_rg_catala, l, Taux{50'000}, Taux{1'250});
    const Resultat n = calcule(microsim::bench::decote_rg_natif, l, Taux{50'000}, Taux{1'250});

    const std::vector<std::int32_t> decote{19, 2, 0, 17, 0, 0, 1, 1};
    const std::vector<std::int32_t> taux{38'125, 48'750, 50'000, 39'375, 50'000, 50'000, 49'375, 49'375};
    for (std::size_t i = 0; i < decote.size(); ++i) {
        CHECK(c.decote[i] == Trimestres{decote[i]});
        CHECK(c.taux[i] == Taux{taux[i]});
    }
    REQUIRE_FALSE(c.status.has_value());
    CHECK(c.status.error() == std::vector{LegislationFailure{PersonId{8}, LegislationError::AssertionFailed}});
    CHECK(compare(l, c, n).empty());
}

TEST_CASE("borne native : décote natif = DecoteRg, entrées aléatoires", "[fast][legislation]") {
    const bool ok = rc::check("decote_rg_natif = decote_rg_catala", [] {
        // Domaine légal élargi : dates d'effet de 1950 à 2120 (1er du mois, plus
        // quelques jours quelconques), annulation à ±25 ans, durées 0-300,
        // leviers au droit en vigueur ou quelconques (taux non représentables
        // compris).
        const auto n = *rc::gen::inRange<std::size_t>(1, 40);
        Lignes l;
        for (std::size_t i = 0; i < n; ++i) {
            const int ye = *rc::gen::inRange(1950, 2121);
            const auto me = static_cast<unsigned>(*rc::gen::inRange(1, 13));
            const auto de = static_cast<unsigned>(*rc::gen::weightedOneOf<int>(
                {{9, rc::gen::just(1)}, {1, rc::gen::inRange(2, 29)}}));
            const Date effet = date(ye, me, de);
            const Date annulation = effet + std::chrono::days{*rc::gen::inRange(-25 * 366, 25 * 366)};
            l.add(effet, annulation, *rc::gen::inRange(0, 301), *rc::gen::inRange(140, 181));
        }
        const Taux tp{*rc::gen::weightedOneOf<std::int32_t>(
            {{3, rc::gen::just(std::int32_t{50'000})}, {1, rc::gen::inRange<std::int32_t>(0, 100'001)}})};
        const Taux coef{*rc::gen::weightedOneOf<std::int32_t>(
            {{3, rc::gen::just(std::int32_t{1'250})}, {1, rc::gen::inRange<std::int32_t>(0, 5'001)}})};
        const Resultat c = calcule(decote_rg_catala, l, tp, coef);
        const Resultat nat = calcule(microsim::bench::decote_rg_natif, l, tp, coef);
        const std::string diff = compare(l, c, nat);
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
    });
    CHECK(ok);
}

// --- SAM ------------------------------------------------------------------------

struct Carrieres {
    std::vector<PersonId> person;
    std::vector<Date> effet;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises;
    std::vector<Trimestres> assimiles;
    std::vector<Trimestres> autres;
    std::vector<Trimestres> avpf;

    void personne(Date e) {
        person.push_back(PersonId{static_cast<PersonId::rep>(person.size())});
        effet.push_back(e);
        offsets.push_back(offsets.back());
    }
    void ligne(int a, std::int64_t cents, std::int32_t cot, std::int32_t assim = 0, std::int32_t parent = 0) {
        annee.emplace_back(a);
        salaire.emplace_back(cents);
        cotises.emplace_back(cot);
        assimiles.emplace_back(assim);
        autres.emplace_back(0);
        avpf.emplace_back(parent);
        ++offsets.back();
    }
    [[nodiscard]] CarriereRg view() const {
        return CarriereRg{offsets, annee, salaire, cotises, assimiles, autres, avpf};
    }
};

struct ResultatSam {
    BatchResult status;
    std::vector<Cents> sam;
};

template <class F>
ResultatSam calcule_sam(F&& f, const Carrieres& c, const BaremesRg& b, int nombre) {
    ResultatSam r{{}, std::vector<Cents>(c.person.size(), Cents{-1})};
    const SamRgIn in{c.person, c.effet, c.view(), &b, std::chrono::years{nombre}};
    r.status = f(in, SamRgOut{r.sam});
    return r;
}

std::string compare_sam(const Carrieres& l, const ResultatSam& c, const ResultatSam& n) {
    std::ostringstream os;
    const std::vector<LegislationFailure> none;
    const auto& fc = c.status ? none : c.status.error();
    const auto& fn = n.status ? none : n.status.error();
    if (fc != fn) {
        os << "échecs différents : Catala " << fc.size() << ", natif " << fn.size() << '\n';
        return os.str();
    }
    std::vector<bool> failed(l.person.size(), false);
    for (const auto& f : fc) {
        failed[f.person.value()] = true;
    }
    for (std::size_t i = 0; i < l.person.size(); ++i) {
        if (!failed[i] && c.sam[i] != n.sam[i]) {
            os << "ligne " << i << " : effet " << l.effet[i] << " : Catala " << c.sam[i].value() << ", natif "
               << n.sam[i].value() << '\n';
        }
    }
    return os.str();
}

TEST_CASE("borne native : SAM natif = SamRg, cas types", "[fast][legislation]") {
    // Cas 11 de test_rg_liquidation.catala_fr : coefficients fictifs, effet au
    // 1er janvier 2026. Table : années 1940 à 2025 (1,000 sauf les années du cas).
    BaremesRg b;
    TableCoefficientsRg t{date(2026, 1, 1), date(2026, 12, 31), Year{1940},
                          std::vector<Coefficient>(2025 - 1940 + 1, Coefficient{1000})};
    t.coefficients[1947 - 1940] = Coefficient{2000};
    t.coefficients[2020 - 1940] = Coefficient{1100};
    t.coefficients[2022 - 1940] = Coefficient{1050};
    t.coefficients[2023 - 1940] = Coefficient{1001};
    b.coefficients.push_back(t);

    Carrieres c;
    c.personne(date(2026, 1, 1));
    c.ligne(1947, 1'000'000, 4);     // avant 1948 : exclue
    c.ligne(2020, 2'000'000, 4);     // 22 000
    c.ligne(2021, 3'000'000, 0, 4);  // aucun trimestre cotisé : exclue
    c.ligne(2022, 1'500'001, 4);     // 15 750,010 5
    c.ligne(2023, 2'100'000, 4);     // 21 021
    c.ligne(2026, 5'000'000, 4);     // année d'effet : exclue (R. 351-29)
    c.personne(date(2026, 1, 1));    // carrière vide : 0
    c.personne(date(2040, 1, 1));    // aucune table : MissingBareme
    c.ligne(2030, 1'000'000, 4);
    c.personne(date(2026, 6, 1));    // année hors de la table : MissingBareme
    c.ligne(1930, 1'000'000, 0);

    const std::vector<std::pair<int, std::int64_t>> attendu{{1, 2'200'000}, {2, 2'151'050}, {25, 1'959'034}};
    for (const auto& [nombre, cents] : attendu) {
        const ResultatSam cat = calcule_sam(sam_rg_catala, c, b, nombre);
        const ResultatSam nat = calcule_sam(microsim::bench::sam_rg_natif, c, b, nombre);
        CHECK(cat.sam[0] == Cents{cents});
        CHECK(cat.sam[1] == Cents{0});
        REQUIRE_FALSE(cat.status.has_value());
        CHECK(cat.status.error() == std::vector{LegislationFailure{PersonId{2}, LegislationError::MissingBareme},
                                                LegislationFailure{PersonId{3}, LegislationError::MissingBareme}});
        CHECK(compare_sam(c, cat, nat).empty());
    }
}

TEST_CASE("borne native : SAM natif = SamRg, entrées aléatoires", "[fast][legislation]") {
    const bool ok = rc::check("sam_rg_natif = sam_rg_catala", [] {
        // Une table de coefficients par année d'effet de 2000 à 2060, couvrant les
        // années 1930 à (effet − 1), tronquée une fois sur dix (MissingBareme) ; dates
        // d'effet de 2000 à 2065 (sans table au-delà de 2060), jour quelconque ;
        // carrières de 0 à 50 lignes, années 1930-2065 dans le désordre et avec
        // doublons, salaires de 0 à 200 000 € ; 0 à 40 années retenues.
        BaremesRg b;
        for (int y = 2000; y <= 2060; ++y) {
            const int couvertes = y - 1930 - (*rc::gen::inRange(0, 10) == 0 ? *rc::gen::inRange(1, 30) : 0);
            std::vector<Coefficient> coef;
            for (int k = 0; k < couvertes; ++k) {
                // Valeurs déterministes de 0,500 à 20,499 (tirer 6 000 coefficients
                // par essai ralentirait le test sous sanitizers sans rien couvrir de plus).
                coef.emplace_back(500 + (y * 7919 + k * 104'729) % 20'000);
            }
            b.coefficients.push_back(TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1930}, coef});
        }
        Carrieres c;
        const auto n = *rc::gen::inRange<std::size_t>(1, 20);
        for (std::size_t i = 0; i < n; ++i) {
            const int ye = *rc::gen::inRange(2000, 2066);
            c.personne(date(ye, static_cast<unsigned>(*rc::gen::inRange(1, 13)),
                            static_cast<unsigned>(*rc::gen::inRange(1, 29))));
            const int lignes = *rc::gen::inRange(0, 51);
            for (int k = 0; k < lignes; ++k) {
                c.ligne(*rc::gen::inRange(1930, 2066), *rc::gen::inRange<std::int64_t>(0, 20'000'001),
                        *rc::gen::inRange(0, 5), *rc::gen::inRange(0, 5),
                        *rc::gen::inRange(0, 3) == 0 ? *rc::gen::inRange(1, 5) : 0);
            }
        }
        const int nombre = *rc::gen::inRange(0, 41);
        const ResultatSam cat = calcule_sam(sam_rg_catala, c, b, nombre);
        const ResultatSam nat = calcule_sam(microsim::bench::sam_rg_natif, c, b, nombre);
        const std::string diff = compare_sam(c, cat, nat);
        if (!diff.empty()) {
            RC_FAIL(diff);
        }
    });
    CHECK(ok);
}

}  // namespace
