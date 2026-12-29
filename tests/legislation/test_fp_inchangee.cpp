// Pensions publiques prenant effet à compter de 2020 : la reconstitution des règles passées (J5, tâche 4)
// ne les change pas pour les générations déjà bien traitées, à carrière égale. Les empreintes attendues
// ont été calculées par ce même programme sur le code d'avant cette tâche (commit 231bf1f), pour des
// carrières tirées au sort et les barèmes publiés, puis projetés.
//
// Générations : sédentaires nés à compter de 1958, actifs nés à compter de 1961 dont les quinze ans de
// services actifs datent de 2015 ou d'après. Les autres ont désormais leur propre barème (tâche 4 de J5) : c'est
// le droit, et la seule différence attendue. La date d'ouverture d'un agent mort en service, que rien ne
// lit, n'est pas dans l'empreinte : avant septembre 2023, c'est désormais celle de 2010 (62 ans). N'y sont pas
// non plus les agents qui ont quitté leurs fonctions avant 2019 et partent plus tard : leur traitement suit les
// pensions publiques, et non les salaires portés au compte, qui ont eu 1,015 et non 1,003 en 2019 (L. 25).
//
// Une réforme de ces règles change ces empreintes : les recopier après avoir expliqué l'écart.

#include "microsim/legislation/backend.hpp"
#include "microsim/legislation/baremes_rg.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/macro/hypotheses.hpp"
#include "microsim/rng/philox.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;

constexpr std::size_t kPersonnes = 4'000;

Date date(int y, int m, int d) { return std::chrono::sys_days{std::chrono::year{y} / m / d}; }

const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto publies = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
        REQUIRE(publies.has_value());
        const auto transitions = charger_baremes_transitions(std::filesystem::path{MICROSIM_PARAMS_DIR});
        REQUIRE(transitions.has_value());
        brancher_carrieres_longues(*publies, *transitions);
        const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
        REQUIRE(h.has_value());
        const macro::IndicesMacro indices{*h, Year{1949}, Year{2070}};
        auto r = baremes_depuis_hypotheses(*publies, indices, Year{1950}, Year{2070});
        REQUIRE(r.has_value());
        return *std::move(r);
    }();
    return b;
}

/// Effets de 2020 à 2055, entre 56 et 70 ans, sédentaires et actifs, carrières publiques entières ou non,
/// avec ou sans autre régime, enfants, début précoce et cessation antérieure à l'effet.
struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, effet, cessation;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<Jours> jours, actifs, derniere;
    std::vector<Trimestres> bonification, majoration, enfants_rg;
    std::vector<NombreEnfants> eleves;
    std::vector<Cents> traitement;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire;
    std::vector<Trimestres> cotises, assimiles, services;
    std::vector<std::uint32_t> sans_annees;

    Lot() {
        constexpr rng::StreamKey kCle{rng::Seed{2'020}, rng::StreamId::PopulationSynthetique, Year{2020}};
        for (std::uint32_t i = 0; i < kPersonnes; ++i) {
            std::uint32_t rang = 0;
            const auto entre = [&](int min, int max) {
                const double u = rng::uniform(kCle, PersonId{i}, rng::EventRank{rang++});
                return min + std::min(max - min, static_cast<int>(u * (max - min + 1)));
            };
            const bool actif = entre(0, 2) == 0;
            const int ne = entre(actif ? 1961 : 1958, 1985);
            const int mois_ne = entre(1, 12);
            const int jour_ne = entre(1, 28);
            const int age = entre(actif ? 57 : 60, 69);
            const int decalage = entre(0, 11);
            const int mois = std::max(12 * 2020, 12 * (ne + age) + decalage);
            const int fin = mois / 12;
            const int debut_carriere = ne + entre(15, 26);
            const int entree = std::min(fin - 3, debut_carriere + entre(0, 4) * entre(0, 8));
            const int sortie = entre(0, 3) == 0 ? std::max(entree + 2, fin - entre(0, 15)) : fin;
            int annees_services = 0;
            for (int y = debut_carriere; y <= fin; ++y) {
                const int maximum = y == fin ? (mois % 12) / 3 : 4;
                const bool public_y = y >= entree && y < sortie;
                const int chomage = !public_y && maximum == 4 && entre(0, 9) == 0 ? 3 : 0;
                annee.push_back(Year{y});
                salaire.push_back(Cents{0});
                services.push_back(Trimestres{public_y ? maximum : 0});
                cotises.push_back(Trimestres{public_y ? 0 : maximum - chomage});
                assimiles.push_back(Trimestres{chomage});
                annees_services += public_y ? 1 : 0;
            }
            offsets.push_back(static_cast<std::uint32_t>(annee.size()));
            const int jours_i = annees_services * 365 + entre(0, 300);
            person.push_back(PersonId{i});
            naissance.push_back(date(ne, mois_ne, jour_ne));
            effet.push_back(date(fin, mois % 12 + 1, 1));
            cessation.push_back(sortie == fin ? effet.back() : date(sortie, 1, 1));
            deces.push_back(entre(0, 14) == 0 ? std::optional{effet.back() - std::chrono::days{12}} : std::nullopt);
            jours.push_back(Jours{jours_i});
            actifs.push_back(Jours{actif ? jours_i : 0});
            derniere.push_back(Jours{entre(30, 365)});
            const int enfants = std::max(0, entre(-2, 4));
            const int avant_2004 = std::min(enfants, entre(0, 3));
            bonification.push_back(Trimestres{4 * avant_2004});
            majoration.push_back(Trimestres{2 * (enfants - avant_2004)});
            enfants_rg.push_back(Trimestres{entre(0, 5) == 0 ? 8 : 0});
            eleves.push_back(NombreEnfants{enfants});
            traitement.push_back(Cents{entre(200'000, 5'000'000)});
            const int age_debut = debut_carriere - ne;
            debut.push_back(age_debut < 16   ? std::optional{DebutAvant::Ans16}
                            : age_debut < 18 ? std::optional{DebutAvant::Ans18}
                            : age_debut < 20 ? std::optional{DebutAvant::Ans20}
                                             : std::nullopt);
            annee_2023.push_back(TrimestresAnnee{Trimestres{2}, Trimestres{0}});
        }
        sans_annees.assign(kPersonnes + 1, 0);
    }
};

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

struct Resultat {
    std::array<std::uint64_t, 4> empreintes{};  ///< par période d'effet
    int ouvertes = 0, actives = 0, decotes = 0, surcotes = 0, minimums = 0, anticipees = 0, sans_pension = 0;
};

template <class B>
Resultat liquider(const B& backend) {
    static const Lot lot;
    constexpr std::size_t n = kPersonnes;
    std::vector<StatutLiquidation> statut(n);
    std::vector<Date> ouverture(n);
    std::vector<Trimestres> requise(n), liquidables(n), duree(n), decote(n), surcote(n);
    std::vector<Cents> pension(n), base(n), montant_surcote(n), sans_decote(n), minimum(n), traitement(n);
    REQUIRE(backend
                .liquidation_fp(
                    LiquidationFpIn{lot.person, lot.naissance, lot.effet, lot.deces, lot.cessation, lot.jours, lot.actifs,
                                    lot.bonification, lot.majoration, lot.enfants_rg, lot.eleves, lot.traitement,
                                    lot.derniere, CarriereLongueIn{lot.debut, lot.annee_2023},
                                    CarriereRg{lot.offsets, lot.annee, lot.salaire, lot.cotises, lot.assimiles, lot.services},
                                    TraitementsFp{lot.sans_annees, {}, {}, {}}},
                    LiquidationFpOut{statut, ouverture, requise, liquidables, duree, decote, surcote, pension, base,
                                     montant_surcote, sans_decote, minimum, traitement})
                .has_value());
    Resultat r;
    std::array<Empreinte, 4> e;
    for (std::size_t i = 0; i < n; ++i) {
        const Date effet = lot.effet[i];
        if (lot.cessation[i] < effet && lot.cessation[i] <= date(2019, 1, 1)) {
            continue;  // traitement revalorisé autrement : voir l'en-tête
        }
        const bool ouverte = statut[i] == StatutLiquidation::Liquidee;
        Empreinte& h = e[effet < date(2023, 9, 1) ? 0 : effet < date(2026, 9, 1) ? 1 : effet < date(2035, 1, 1) ? 2 : 3];
        for (const std::int64_t v :
             {static_cast<std::int64_t>(statut[i]), std::int64_t{ouverte && !lot.deces[i] ? ouverture[i].time_since_epoch().count() : 0},
              std::int64_t{requise[i].value()}, std::int64_t{liquidables[i].value()}, std::int64_t{duree[i].value()},
              std::int64_t{decote[i].value()}, std::int64_t{surcote[i].value()}, pension[i].value(), base[i].value(),
              montant_surcote[i].value(), sans_decote[i].value(), minimum[i].value(), traitement[i].value()}) {
            h.ajouter(v);
        }
        r.ouvertes += ouverte ? 1 : 0;
        r.actives += ouverte && lot.actifs[i] >= Jours{6'209} ? 1 : 0;
        r.decotes += ouverte && decote[i] > Trimestres{0} ? 1 : 0;
        r.surcotes += ouverte && surcote[i] > Trimestres{0} ? 1 : 0;
        r.minimums += ouverte && minimum[i] > Cents{0} ? 1 : 0;
        r.sans_pension += lot.deces[i] ? 1 : 0;
        r.anticipees += ouverte && !lot.deces[i] && lot.actifs[i] == Jours{0} &&
                                effet < lot.naissance[i] + std::chrono::days{62 * 365}
                            ? 1
                            : 0;
    }
    std::ranges::transform(e, r.empreintes.begin(), &Empreinte::valeur);
    return r;
}

}  // namespace

TEMPLATE_TEST_CASE("Fonction publique : générations déjà bien traitées, comme avant l'historique des règles",
                   "[fast][legislation][historique]", CatalaBackend, NativeBackend) {
    const Resultat r = liquider(TestType{baremes()});
    // 2020 à août 2023, jusqu'en août 2026, jusqu'en 2034, puis 2035 à 2055.
    constexpr std::array<std::uint64_t, 4> kAttendues{0x2809FC4CFB54BB75U, 0xE03485D5E44E9F70U, 0x231D0B5C8D8725FDU,
                                                      0x35577BDCD5AD521FU};
    CHECK(r.empreintes == kAttendues);
    // Les tirages passent par chacune des règles.
    INFO(r.ouvertes << " ouvertes, dont " << r.actives << " actives, " << r.decotes << " décotes, " << r.surcotes
                    << " surcotes, " << r.minimums << " minimums, " << r.anticipees << " avant 62 ans, " << r.sans_pension
                    << " après un décès");
    CHECK(r.ouvertes > 2'000);
    CHECK(r.actives > 400);
    CHECK(r.decotes > 200);
    CHECK(r.surcotes > 200);
    CHECK(r.minimums > 200);
    CHECK(r.anticipees > 20);
    CHECK(r.sans_pension > 100);
}
