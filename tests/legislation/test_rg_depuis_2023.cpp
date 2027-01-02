// Pensions du régime général prenant effet à compter du 1er septembre 2023 : la reconstitution des
// règles passées (J5, tâche 3) ne les change pas, à carrière égale. Les empreintes attendues ont été
// calculées par ce même programme sur le code d'avant cette tâche (commit 0777bde), pour des
// carrières tirées au sort et les barèmes publiés, puis projetés.
//
// Générations nées à compter de 1958. Les nées en 1955 à 1957 ont désormais leur propre durée requise,
// 166 trimestres au lieu de 167 : c'est le droit, et la seule différence attendue.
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

Date date(int y, int m, int d) {
    return std::chrono::sys_days{std::chrono::year{y} / m / d};
}

int ne_en(Date d) {
    return static_cast<int>(std::chrono::year_month_day{d}.year());
}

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

/// Départs de septembre 2023 à 2050, entre 60 et 70 ans, après des carrières de tous niveaux et de
/// toutes longueurs, avec ou sans chômage, autre régime, enfants et début précoce.
struct Lot {
    std::vector<PersonId> person;
    std::vector<Date> naissance, effet;
    std::vector<Trimestres> enfants, zero;
    std::vector<NombreEnfants> majorants, eus;
    std::vector<std::optional<Date>> deces;
    std::vector<std::optional<DebutAvant>> debut;
    std::vector<std::optional<TrimestresAnnee>> annee_2023;
    std::vector<std::uint32_t> offsets{0};
    std::vector<Year> annee;
    std::vector<Cents> salaire, complementaire, aucun;
    std::vector<Trimestres> cotises, assimiles, autres, cotises_rg;

    Lot() {
        constexpr rng::StreamKey kCle{rng::Seed{2'023}, rng::StreamId::PopulationSynthetique, Year{2023}};
        for (std::uint32_t i = 0; i < kPersonnes; ++i) {
            std::uint32_t rang = 0;
            const auto entre = [&](int min, int max) {
                const double u = rng::uniform(kCle, PersonId{i}, rng::EventRank{rang++});
                return min + std::min(max - min, static_cast<int>(u * (max - min + 1)));
            };
            const int ne = entre(1958, 1985);
            const int mois_ne = entre(1, 12);
            const Date naissance_i = date(ne, mois_ne, entre(1, 28));
            const int mois = std::max(12 * 2023 + 8, 12 * (ne + entre(60, 69)) + entre(0, 11));
            const int fin = mois / 12;
            const Date effet_i = date(fin, mois % 12 + 1, 1);
            const int debut_carriere = ne + entre(15, 26);
            const int niveau = entre(300'000, 7'000'000);
            const int trou = entre(0, 3) == 0 ? entre(debut_carriere, fin) : 0;
            const int autre_regime = entre(0, 4) == 0 ? entre(debut_carriere, fin) : 0;
            int total = 0;
            for (int y = debut_carriere; y <= fin; ++y) {
                const int maximum = y == fin ? (mois % 12) / 3 : 4;
                const bool ailleurs = autre_regime != 0 && y >= autre_regime && y < autre_regime + 8;
                const bool vide = trou != 0 && y >= trou && y < trou + 3;
                const int t = vide ? 0 : maximum;
                const int chomage = !ailleurs && t == 4 && entre(0, 19) == 0 ? 3 : 0;
                annee.push_back(Year{y});
                salaire.push_back(Cents{ailleurs || t == 0 || y == fin ? 0 : niveau / 100 * entre(50, 130)});
                cotises.push_back(Trimestres{ailleurs ? 0 : t - chomage});
                assimiles.push_back(Trimestres{chomage});
                autres.push_back(Trimestres{ailleurs ? t : 0});
                total += ailleurs ? 0 : t - chomage;
            }
            offsets.push_back(static_cast<std::uint32_t>(annee.size()));
            const int nombre = std::max(0, entre(-2, 4));
            person.push_back(PersonId{i});
            naissance.push_back(naissance_i);
            effet.push_back(effet_i);
            enfants.push_back(Trimestres{8 * nombre});
            majorants.push_back(NombreEnfants{nombre});
            eus.push_back(NombreEnfants{nombre});
            zero.push_back(Trimestres{0});
            aucun.push_back(Cents{0});
            complementaire.push_back(Cents{entre(0, 80'000)});
            cotises_rg.push_back(Trimestres{total});
            const int age_debut = debut_carriere - ne;
            debut.push_back(age_debut < 16   ? std::optional{DebutAvant::Ans16}
                            : age_debut < 18 ? std::optional{DebutAvant::Ans18}
                            : age_debut < 20 ? std::optional{DebutAvant::Ans20}
                                             : std::nullopt);
            annee_2023.push_back(TrimestresAnnee{Trimestres{2}, Trimestres{0}});
            deces.push_back(std::nullopt);
        }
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
    int ouvertes = 0, decotes = 0, surcotes = 0, minimums = 0, anticipees = 0;
};

template <class B>
Resultat liquider(const B& backend) {
    static const Lot lot;
    constexpr std::size_t n = kPersonnes;
    std::vector<StatutLiquidation> statut(n);
    std::vector<Date> ouverture(n);
    std::vector<Trimestres> requise(n), duree(n), tous_regimes(n), cotises(n), decote(n), surcote(n);
    std::vector<Taux> taux(n);
    std::vector<Cents> sam(n), pension(n), base(n), montant_surcote(n), taux_plein(n), complement(n), servi(n);
    LiquidationRgOut out;
    out.statut = statut;
    out.date_ouverture_droits = ouverture;
    out.duree_requise = requise;
    out.duree_assurance = duree;
    out.duree_tous_regimes = tous_regimes;
    out.trimestres_cotises_tous_regimes = cotises;
    out.sam = sam;
    out.trimestres_decote = decote;
    out.trimestres_surcote = surcote;
    out.taux = taux;
    out.pension_mensuelle = pension;
    out.pension_base = base;
    out.montant_surcote = montant_surcote;
    out.pension_base_taux_plein = taux_plein;
    REQUIRE(backend
                .liquidation_rg(LiquidationRgIn{lot.person, lot.naissance, lot.effet, lot.enfants, lot.majorants, lot.eus,
                                                lot.zero, lot.deces, CarriereLongueIn{lot.debut, lot.annee_2023},
                                                CarriereRg{lot.offsets, lot.annee, lot.salaire, lot.cotises,
                                                           lot.assimiles, lot.autres}},
                                out)
                .has_value());
    REQUIRE(backend
                .minimum_rg(MinimumRgIn{lot.person, lot.effet, base, lot.complementaire, lot.aucun, lot.aucun, lot.aucun,
                                        lot.aucun, lot.aucun, decote, duree, tous_regimes, requise,
                                        lot.cotises_rg, cotises, lot.eus},
                            MinimumRgOut{complement, servi})
                .has_value());
    Resultat r;
    std::array<Empreinte, 4> e;
    for (std::size_t i = 0; i < n; ++i) {
        const Date effet = lot.effet[i];
        Empreinte& h = e[effet < date(2026, 1, 1) ? 0 : effet < date(2026, 9, 1) ? 1 : effet < date(2035, 1, 1) ? 2 : 3];
        for (const std::int64_t v :
             {static_cast<std::int64_t>(statut[i]), std::int64_t{ouverture[i].time_since_epoch().count()},
              std::int64_t{requise[i].value()}, std::int64_t{duree[i].value()}, std::int64_t{tous_regimes[i].value()},
              std::int64_t{cotises[i].value()}, std::int64_t{decote[i].value()}, std::int64_t{surcote[i].value()},
              std::int64_t{taux[i].value()}, sam[i].value(), pension[i].value(), base[i].value(),
              montant_surcote[i].value(), taux_plein[i].value(), complement[i].value(), servi[i].value()}) {
            h.ajouter(v);
        }
        const bool ouverte = statut[i] == StatutLiquidation::Liquidee;
        r.ouvertes += ouverte ? 1 : 0;
        r.decotes += ouverte && decote[i] > Trimestres{0} ? 1 : 0;
        r.surcotes += ouverte && surcote[i] > Trimestres{0} ? 1 : 0;
        r.minimums += ouverte && complement[i] > Cents{0} ? 1 : 0;
        r.anticipees += ouverte && effet < date(ne_en(lot.naissance[i]) + 62, 1, 1) ? 1 : 0;
    }
    std::ranges::transform(e, r.empreintes.begin(), &Empreinte::valeur);
    return r;
}

}  // namespace

TEMPLATE_TEST_CASE("Régime général : pensions prises depuis septembre 2023, comme avant l'historique des règles",
                   "[fast][legislation][historique]", CatalaBackend, NativeBackend) {
    const Resultat r = liquider(TestType{baremes()});
    // Septembre 2023 à 2025, janvier à août 2026, septembre 2026 à 2034, puis 2035 à 2055.
    constexpr std::array<std::uint64_t, 4> kAttendues{0xD188F0DECBE3C324U, 0x9088110722D69892U, 0xB5A0D6152EBCDEC1U,
                                                      0x3AD0EFE94F1A74E6U};
    CHECK(r.empreintes == kAttendues);
    // Les tirages passent par chacune des règles.
    INFO(r.ouvertes << " ouvertes, " << r.decotes << " décotes, " << r.surcotes << " surcotes, " << r.minimums
                    << " minimums, " << r.anticipees << " avant 62 ans");
    CHECK(r.ouvertes > 2'000);
    CHECK(r.decotes > 200);
    CHECK(r.surcotes > 200);
    CHECK(r.minimums > 200);
    CHECK(r.anticipees > 20);
}
