// Agirc-Arrco : points acquis et pensions prises depuis 2019. La reconstitution des règles de l'Arrco et de
// l'Agirc (J5, tâche 5) ne les change pas, à points égaux. Les empreintes attendues ont été calculées par ce
// même programme sur le code d'avant cette tâche, pour des salaires, des points et des départs tirés au
// sort, et les barèmes publiés, puis projetés.
//
// Tous les points de ces pensions sont acquis depuis 2019 : ceux d'avant suivent d'autres règles, et leur
// majoration pour enfants d'autres taux. Les coefficients de solidarité et majorants, à part, sont dans
// test_coefficient_temporaire.cpp.
//
// Une réforme de ces règles change ces empreintes : les recopier après avoir expliqué l'écart.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/rng/philox.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;

constexpr std::uint32_t kPersonnes = 4'000;

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto publies = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(publies.has_value());
        const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
        REQUIRE(h.has_value());
        const macro::IndicesMacro indices{*h, Year{1949}, Year{2070}};
        auto r = baremes_depuis_hypotheses(*publies, indices, Year{1950}, Year{2070});
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

/// FNV-1a sur des entiers de 64 bits.
class Empreinte {
public:
    void ajouter(std::int64_t v) noexcept {
        for (int octet = 0; octet < 8; ++octet) {
            h_ = (h_ ^ ((static_cast<std::uint64_t>(v) >> (8 * octet)) & 0xFFU)) * 0x100000001B3U;
        }
    }
    [[nodiscard]] std::uint64_t valeur() const noexcept { return h_; }

private:
    std::uint64_t h_ = 0xCBF29CE484222325U;
};

/// Tirages d'une personne, dans l'ordre des appels.
class Tirages {
public:
    explicit Tirages(PersonId p) noexcept : p_{p} {}
    [[nodiscard]] int entre(int min, int max) {
        constexpr rng::StreamKey kCle{rng::Seed{2'019}, rng::StreamId::PopulationSynthetique, Year{2019}};
        const double u = rng::uniform(kCle, p_, rng::EventRank{rang_++});
        return min + std::min(max - min, static_cast<int>(u * (max - min + 1)));
    }

private:
    PersonId p_;
    std::uint32_t rang_ = 0;
};

/// Points d'une année de 2019 à 2070 par personne, sous le plafond comme au-delà, chômage compris.
template <class B>
std::uint64_t acquisitions(const B& backend, int& deux_tranches) {
    Empreinte h;
    for (int annee = 2019; annee <= 2070; ++annee) {
        std::vector<PersonId> person;
        std::vector<Cents> salaire, reference;
        std::vector<Jours> emploi, chomage;
        for (std::uint32_t i = static_cast<std::uint32_t>(annee - 2019); i < kPersonnes; i += 52) {
            Tirages t{PersonId{i}};
            const int jours = t.entre(0, 3) == 0 ? t.entre(0, 365) : 365;
            const int indemnises = t.entre(0, 2) == 0 ? t.entre(0, 365 - jours) : 0;
            person.push_back(PersonId{i});
            salaire.push_back(Cents{jours == 0 ? 0 : t.entre(100'000, 20'000'000)});
            emploi.push_back(Jours{jours});
            reference.push_back(Cents{indemnises == 0 ? 0 : t.entre(100'000, 10'000'000)});
            chomage.push_back(Jours{indemnises});
        }
        std::vector<CentiPoints> t1(person.size()), t2(person.size());
        REQUIRE(backend
                    .acquisition_agirc_arrco(Year{annee},
                                             AcquisitionAgircArrcoIn{person, salaire, emploi, reference, chomage},
                                             AcquisitionAgircArrcoOut{t1, t2})
                    .has_value());
        for (std::size_t i = 0; i < person.size(); ++i) {
            h.ajouter(t1[i].value());
            h.ajouter(t2[i].value());
            deux_tranches += t2[i] > CentiPoints{0} ? 1 : 0;
        }
    }
    return h.valeur();
}

/// Pensions prises de 2019 à 2060, puis servies l'année suivante et dix ans plus tard.
template <class B>
std::uint64_t pensions(const B& backend, int& minorees, int& majorees) {
    Empreinte h;
    std::vector<PersonId> person;
    std::vector<Date> naissance, effet;
    std::vector<PointsAcquis> points;
    std::vector<CentiPoints> acquis;
    std::vector<Trimestres> decote;
    std::vector<NombreEnfants> enfants;
    for (std::uint32_t i = 0; i < kPersonnes; ++i) {
        Tirages t{PersonId{i}};
        const int annee = t.entre(2019, 2060);
        const int mois = t.entre(1, 12);
        const int ne = annee - t.entre(60, 70);
        const int mois_ne = t.entre(1, 12);
        const int total = t.entre(1, 2'500'000);
        const int trimestres = t.entre(0, 1) == 0 ? 0 : t.entre(1, 20);
        const int nombre = t.entre(0, 5);
        person.push_back(PersonId{i});
        naissance.push_back(std::chrono::sys_days{Year{ne} / mois_ne / 15});
        effet.push_back(std::chrono::sys_days{Year{annee} / mois / 1});
        acquis.push_back(CentiPoints{total});
        points.push_back(PointsAcquis{.depuis_2019 = CentiPoints{total}});
        decote.push_back(Trimestres{trimestres});
        enfants.push_back(NombreEnfants{nombre});
    }
    const std::size_t n = person.size();
    std::vector<CentiPoints> totaux(n), majoration(n);
    std::vector<Taux> coefficient(n);
    std::vector<Cents> nuls_1(n), nuls_2(n), nuls_3(n);
    REQUIRE(backend
                .liquidation_agirc_arrco(LiquidationAgircArrcoIn{person, naissance, effet, points, decote, enfants},
                                         LiquidationAgircArrcoOut{totaux, coefficient, majoration, nuls_1, nuls_2, nuls_3})
                .has_value());
    CHECK(totaux == acquis);
    for (std::size_t i = 0; i < n; ++i) {
        h.ajouter(coefficient[i].value());
        h.ajouter(majoration[i].value());
        minorees += coefficient[i] < Taux{100'000} ? 1 : 0;
        majorees += majoration[i] > CentiPoints{0} ? 1 : 0;
    }
    for (int annee = 2019; annee <= 2070; ++annee) {
        std::vector<Cents> total(n), base(n), pleine(n);
        REQUIRE(backend
                    .service_agirc_arrco(Year{annee}, ServiceAgircArrcoIn{person, acquis, coefficient, majoration},
                                         ServiceAgircArrcoOut{total, base, pleine})
                    .has_value());
        for (std::size_t i = static_cast<std::size_t>(annee - 2019); i < n; i += 7) {
            h.ajouter(total[i].value());
            h.ajouter(base[i].value());
            h.ajouter(pleine[i].value());
        }
    }
    return h.valeur();
}

}  // namespace

TEMPLATE_TEST_CASE("Agirc-Arrco : points acquis et pensions prises depuis 2019, comme avant l'historique des règles",
                   "[fast][legislation][historique]", CatalaBackend, NativeBackend) {
    const TestType backend{baremes()};
    int deux_tranches = 0;
    int minorees = 0;
    int majorees = 0;
    CHECK(acquisitions(backend, deux_tranches) == 0x5382D3E52002FA24U);
    CHECK(pensions(backend, minorees, majorees) == 0x85E3367C0AFEBCA3U);
    CHECK(deux_tranches > 1'500);
    CHECK(minorees > 1'500);
    CHECK(majorees > 1'500);
}
