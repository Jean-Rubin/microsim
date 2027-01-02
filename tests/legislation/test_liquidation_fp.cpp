// Pension de la fonction publique (J4, tâche 6), par l'adaptateur C++.
//
//   - Cas types de legislation/fonction_publique/tests/test_fp_liquidation.catala_fr, avec les
//     barèmes publiés : les calculs à la main sont dans ce fichier ;
//   - ce que l'adaptateur ajoute à la règle : choix du barème de la génération, année du
//     dernier traitement, coefficient de revalorisation, leviers de réforme, erreurs.

#include "microsim/legislation/baremes_fp.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/macro/hypotheses.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using std::chrono::months;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

const std::filesystem::path kBaremes = std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes";

/// Coefficients des salaires de `premiere` à la dernière année, pour les effets de `de` à `a`.
TableCoefficientsRg coefficients(Date de, Date a, int premiere, std::initializer_list<std::pair<int, int>> tranches) {
    std::vector<Coefficient> c;
    for (const auto& [annees, valeur] : tranches) {
        c.insert(c.end(), static_cast<std::size_t>(annees), Coefficient{valeur});
    }
    return {de, a, Year{premiere}, c};
}

/// Barèmes publiés, plus une table de coefficients de 1,05 pour les effets de 2027, et deux
/// pour ceux de 2028 (cas 10, traitement moyen).
const BaremesRg& baremes() {
    static const BaremesRg b = [] {
        auto r = charger_baremes_rg(kBaremes);
        if (!r) {
            FAIL("barèmes : " << r.error().fichier << ":" << r.error().ligne << " " << r.error().message);
        }
        r->coefficients.push_back(TableCoefficientsRg{date(2027, 1, 1), date(2027, 12, 31), Year{2020},
                                                      std::vector<Coefficient>(7, Coefficient{1050})});
        r->coefficients.push_back(coefficients(date(2028, 1, 1), date(2028, 6, 30), 1988,
                                               {{10, 1000}, {5, 1200}, {5, 1300}, {10, 1250}, {10, 1050}}));
        r->coefficients.push_back(coefficients(date(2028, 7, 1), date(2028, 12, 31), 2008,
                                               {{16, 1000}, {1, 1100}, {1, 1080}, {1, 1050}, {1, 1020}}));
        return *std::move(r);
    }();
    return b;
}

/// Trimestres validés chaque année de `debut` à `fin`.
struct Periode {
    int debut;
    int fin;
    int services;
    int cotises_rg = 0;
    int assimiles_rg = 0;
};

/// Même traitement chaque année de `debut` à `fin`. Aucun jour : année pleine.
struct Traitements {
    int debut;
    int fin;
    std::int64_t montant;
    int jours = 0;
};

/// Un agent ; par défaut, celui du cas P1, sans traitement partiel.
struct Agent {
    Date naissance = date(1963, 11, 20);
    Date effet = date(2026, 9, 1);
    std::optional<Date> cessation;  ///< absente : la date d'effet
    std::optional<Date> deces = std::nullopt;  ///< mort sans pension
    int jours = 11'688;
    int jours_actifs = 0;
    std::optional<Date> quinze_ans_actifs = std::nullopt;
    int bonification = 0;
    int majoration = 0;
    int enfants_rg = 0;
    int eleves = 0;
    Cents traitement{2'236'932};  ///< 243 jours à 33 600 € par an
    int jours_derniere_annee = 243;
    std::vector<Periode> carriere{{1983, 1993, 0, 4}, {1994, 1994, 1}, {1995, 2025, 4}, {2026, 2026, 3}};
    std::vector<Traitements> traitements = {};  ///< vide : celui de la dernière année seulement
};

struct Pension {
    StatutLiquidation statut;
    Date ouverture;
    int requise;
    int liquidables;
    int duree;
    int decote;
    int surcote;
    std::int64_t montant;
    std::int64_t base;
    std::int64_t montant_surcote;
    std::int64_t sans_decote;
    std::int64_t minimum = 0;  ///< complément au minimum garanti

    friend bool operator==(const Pension&, const Pension&) = default;
};

/// Colonnes d'un lot et de ses résultats.
class Lot {
public:
    explicit Lot(const std::vector<Agent>& agents) {
        offsets_.push_back(0);
        for (const Agent& a : agents) {
            person_.push_back(PersonId{static_cast<std::uint32_t>(person_.size())});
            naissance_.push_back(a.naissance);
            effet_.push_back(a.effet);
            deces_.push_back(a.deces);
            debut_activite_.push_back(std::nullopt);
            annee_2023_.push_back(std::nullopt);
            cessation_.push_back(a.cessation.value_or(a.effet));
            jours_.push_back(Jours{a.jours});
            actifs_.push_back(Jours{a.jours_actifs});
            quinze_ans_.push_back(a.quinze_ans_actifs);
            bonification_.push_back(Trimestres{a.bonification});
            majoration_.push_back(Trimestres{a.majoration});
            enfants_rg_.push_back(Trimestres{a.enfants_rg});
            eleves_.push_back(NombreEnfants{a.eleves});
            traitement_.push_back(a.traitement);
            derniere_.push_back(Jours{a.jours_derniere_annee});
            for (const Periode& p : a.carriere) {
                for (int y = p.debut; y <= p.fin; ++y) {
                    annee_.push_back(Year{y});
                    salaire_.push_back(Cents{0});
                    cotises_.push_back(Trimestres{p.cotises_rg});
                    assimiles_.push_back(Trimestres{p.assimiles_rg});
                    services_.push_back(Trimestres{p.services});
                }
            }
            offsets_.push_back(static_cast<std::uint32_t>(annee_.size()));
            const auto service = [&](Year y, Cents montant, Jours jours) {
                annee_services_.push_back(y);
                traitement_services_.push_back(montant);
                jours_services_.push_back(jours);
            };
            for (const Traitements& t : a.traitements) {
                for (int y = t.debut; y <= t.fin; ++y) {
                    service(Year{y}, Cents{t.montant}, Jours{t.jours != 0 ? t.jours : Year{y}.is_leap() ? 366 : 365});
                }
            }
            if (a.traitements.empty()) {
                const std::chrono::year_month_day veille{cessation_.back() - std::chrono::days{1}};
                service(veille.year(), a.traitement, Jours{a.jours_derniere_annee});
            }
            offsets_services_.push_back(static_cast<std::uint32_t>(annee_services_.size()));
        }
        const std::size_t n = agents.size();
        statut_.resize(n);
        ouverture_.resize(n);
        requise_.resize(n);
        liquidables_.resize(n);
        duree_.resize(n);
        decote_.resize(n);
        surcote_.resize(n);
        montant_.resize(n);
        base_.resize(n);
        montant_surcote_.resize(n);
        sans_decote_.resize(n);
        minimum_.resize(n);
        traitement_mensuel_.resize(n);
    }

    [[nodiscard]] LiquidationFpIn in() const {
        return {person_, naissance_, effet_, deces_, cessation_, jours_, actifs_, bonification_, majoration_, enfants_rg_,
                eleves_, traitement_, derniere_, CarriereLongueIn{debut_activite_, annee_2023_},
                CarriereRg{offsets_, annee_, salaire_, cotises_, assimiles_, services_},
                TraitementsFp{offsets_services_, annee_services_, traitement_services_, jours_services_}, {}, quinze_ans_};
    }
    [[nodiscard]] LiquidationFpOut out() {
        return {statut_, ouverture_, requise_, liquidables_, duree_, decote_,
                surcote_, montant_, base_, montant_surcote_, sans_decote_, minimum_,
                traitement_mensuel_};
    }
    [[nodiscard]] Pension pension(std::size_t i) const {
        return {statut_[i], ouverture_[i], requise_[i].value(), liquidables_[i].value(), duree_[i].value(),
                decote_[i].value(), surcote_[i].value(), montant_[i].value(), base_[i].value(),
                montant_surcote_[i].value(), sans_decote_[i].value(), minimum_[i].value()};
    }
    [[nodiscard]] Cents traitement_mensuel(std::size_t i) const { return traitement_mensuel_[i]; }

private:
    std::vector<PersonId> person_;
    std::vector<Date> naissance_, effet_, cessation_;
    std::vector<std::optional<Date>> deces_;
    std::vector<std::optional<Date>> quinze_ans_;
    std::vector<std::optional<DebutAvant>> debut_activite_;
    std::vector<std::optional<TrimestresAnnee>> annee_2023_;
    std::vector<Jours> jours_, actifs_;
    std::vector<Trimestres> bonification_, majoration_, enfants_rg_;
    std::vector<NombreEnfants> eleves_;
    std::vector<Cents> traitement_;
    std::vector<Jours> derniere_;
    std::vector<std::uint32_t> offsets_;
    std::vector<Year> annee_;
    std::vector<Cents> salaire_;
    std::vector<Trimestres> cotises_, assimiles_, services_;
    std::vector<std::uint32_t> offsets_services_{0};
    std::vector<Year> annee_services_;
    std::vector<Cents> traitement_services_;
    std::vector<Jours> jours_services_;
    std::vector<StatutLiquidation> statut_;
    std::vector<Date> ouverture_;
    std::vector<Trimestres> requise_, liquidables_, duree_, decote_, surcote_;
    std::vector<Cents> montant_, base_, montant_surcote_, sans_decote_, minimum_, traitement_mensuel_;
};

template <class Backend>
std::vector<Pension> liquider_avec(const BaremesRg& b, const std::vector<Agent>& agents, const ReformeRg& reforme = {},
                                   const ReformeFp& reforme_fp = {}) {
    const Backend backend{b, reforme, {}, {}, reforme_fp};
    Lot lot{agents};
    const BatchResult r = backend.liquidation_fp(lot.in(), lot.out());
    REQUIRE(r.has_value());
    std::vector<Pension> out;
    for (std::size_t i = 0; i < agents.size(); ++i) {
        out.push_back(lot.pension(i));
    }
    return out;
}

template <class Backend>
std::vector<Pension> liquider(const std::vector<Agent>& agents, const ReformeRg& reforme = {},
                              const ReformeFp& reforme_fp = {}) {
    return liquider_avec<Backend>(baremes(), agents, reforme, reforme_fp);
}

constexpr StatutLiquidation kLiquidee = StatutLiquidation::Liquidee;
constexpr StatutLiquidation kFerme = StatutLiquidation::DroitNonOuvert;

/// L'active du cas P2, à la date d'effet demandée.
Agent active_p2(Date effet, int jours, int derniere_annee, int trimestres_derniere, int jours_derniere_annee) {
    return {.naissance = date(1968, 12, 15),
            .effet = effet,
            .cessation = {},
            .jours = jours,
            .jours_actifs = jours,
            .traitement = Cents{(3'000'000 * jours_derniere_annee + 182) / 365},
            .jours_derniere_annee = jours_derniere_annee,
            .carriere = {{1987, 1990, 0, 4}, {1991, 1991, 1}, {1992, derniere_annee - 1, 4},
                         {derniere_annee, derniere_annee, trimestres_derniere}}};
}

/// L'agent du cas 1 qui part le 1er janvier 2028, avec `rg` années au régime général.
Agent agent_2028(int rg) {
    return {.effet = date(2028, 1, 1),
            .cessation = {},
            .jours = 12'175,
            .traitement = Cents{3'360'000},
            .jours_derniere_annee = 365,
            .carriere = {{1983, 1982 + rg, 0, 4}, {1994, 1994, 1}, {1995, 2027, 4}}};
}

/// Services pleins de 1983 à 2025, traitement annuel donné. Effet le 1er janvier 2027 et non le
/// 1er septembre 2026, pour une dernière année pleine ; sans trimestre en 2026, ni surcote.
Agent agent_170(int jours, int bonification, std::int64_t traitement, int eleves = 0) {
    return {.effet = date(2027, 1, 1),
            .cessation = {},
            .jours = jours,
            .bonification = bonification,
            .eleves = eleves,
            .traitement = Cents{traitement},
            .jours_derniere_annee = 365,
            .carriere = {{1983, 2025, 4}}};
}

}  // namespace

TEMPLATE_TEST_CASE("Pension publique : P1, P2 et P11", "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Cas 1 : sédentaire. Le même, né le 2 décembre : ouverture au 2 septembre, un jour trop tard.
    Agent ne_en_decembre;
    ne_en_decembre.naissance = date(1963, 12, 2);
    // Cas 2 : active, dès l'ouverture, puis sans décote. 6 208 jours actifs : sédentaire.
    Agent seuil = active_p2(date(2026, 10, 1), 12'784, 2026, 3, 273);
    seuil.jours_actifs = 6'208;
    // Cas 3 : enfants nés en 1995 et 2008.
    const Agent p11{.naissance = date(1964, 3, 10),
                    .effet = date(2027, 1, 1),
                    .cessation = {},
                    .jours = 9'862,
                    .bonification = 5,
                    .majoration = 1,
                    .eleves = 2,
                    .traitement = Cents{3'000'000},
                    .jours_derniere_annee = 365,
                    .carriere = {{1990, 1999, 0, 4}, {2000, 2026, 4}}};
    // 48 mois et 14 jours jusqu'à 62 ans : 17 trimestres.
    Agent mois_entame = active_p2(date(2026, 12, 1), 12'845, 2026, 4, 334);
    mois_entame.carriere.erase(mois_entame.carriere.begin());
    const auto r = liquider<TestType>({Agent{}, ne_en_decembre, active_p2(date(2026, 10, 1), 12'784, 2026, 3, 273),
                                       active_p2(date(2030, 4, 1), 14'062, 2030, 1, 90), seuil, p11, mois_entame});
    CHECK(r[0] == Pension{kLiquidee, date(2026, 8, 20), 170, 128, 172, 0, 0, 158'118, 158'118, 0, 158'118});
    CHECK(r[1].statut == kFerme);
    CHECK(r[1].ouverture == date(2026, 9, 2));
    CHECK(r[1].montant == 0);
    CHECK(r[1].base == 0);
    CHECK(r[1].sans_decote == 0);
    CHECK(r[2] == Pension{kLiquidee, date(2026, 9, 15), 170, 140, 156, 14, 0, 127'390, 127'390, 0, 154'412});
    CHECK(r[3] == Pension{kLiquidee, date(2026, 9, 15), 170, 154, 170, 0, 0, 169'853, 169'853, 0, 169'853});
    CHECK(r[4].statut == kFerme);
    CHECK(r[4].ouverture == date(2032, 9, 15));
    CHECK(r[4].requise == 172);
    CHECK(r[5] == Pension{kLiquidee, date(2026, 12, 10), 170, 113, 154, 16, 0, 99'706, 99'706, 0, 124'632});
    CHECK(r[6].duree == 141);
    CHECK(r[6].decote == 17);
}

TEMPLATE_TEST_CASE("Pension publique : surcote et surcote parentale", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Cas 4 : cinq trimestres civils après 62 ans 9 mois ; bornés à trois par la durée. Un
    // trimestre assimilé de plus dans une année pleine de services ne compte pas.
    Agent bornee = agent_2028(10);
    bornee.carriere.back() = {1995, 2026, 4};
    bornee.carriere.push_back({2027, 2027, 4, 0, 1});
    // Cas 5 : née en 1965, un enfant ; sans enfant ; enfant pris en charge par le régime général.
    Agent mere{.naissance = date(1965, 5, 10),
               .effet = date(2028, 6, 1),
               .cessation = {},
               .jours = 15'857,
               .bonification = 4,
               .eleves = 1,
               .traitement = Cents{1'245'902},  // 152 jours sur 366 à 30 000 €
               .jours_derniere_annee = 152,
               .carriere = {{1985, 2027, 4}, {2028, 2028, 2}}};
    Agent sans_enfant = mere;
    sans_enfant.bonification = 0;
    Agent enfant_rg = sans_enfant;
    enfant_rg.enfants_rg = 4;
    // Active née en 1974 : surcote parentale dès 63 ans, avant les 64 ans du droit commun.
    const Agent active{.naissance = date(1974, 1, 15),
                       .effet = date(2038, 1, 1),
                       .cessation = {},
                       .jours = 15'706,
                       .jours_actifs = 15'706,
                       .bonification = 1,
                       .majoration = 1,
                       .eleves = 1,
                       .traitement = Cents{3'000'000},
                       .jours_derniere_annee = 365,
                       .carriere = {{1995, 2037, 4}}};
    const auto r = liquider<TestType>({agent_2028(11), bornee, mere, sans_enfant, enfant_rg, active});
    CHECK(r[0] == Pension{kLiquidee, date(2026, 8, 20), 170, 133, 177, 0, 5, 174'563, 164'294, 10'268, 164'294});
    CHECK(r[1].duree == 173);
    CHECK(r[1].surcote == 3);
    CHECK(r[2].liquidables == 178);
    CHECK(r[2].surcote == 3);
    CHECK(r[2].montant == 199'082);
    CHECK(r[3].surcote == 0);
    CHECK(r[3].montant == 187'500);
    CHECK(r[4].liquidables == 174);
    CHECK(r[4].surcote == 3);
    CHECK(r[5].ouverture == date(2033, 1, 15));
    CHECK(r[5].duree == 174);
    CHECK(r[5].surcote == 2);
}

TEMPLATE_TEST_CASE("Pension publique : décompte final, plafonds et enfants", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Cas 6 : 45 jours calendaires de reste sont négligés, 46 comptent.
    auto r = liquider<TestType>({agent_170(3'653, 0, 3'400'000), agent_170(3'698, 0, 3'400'000),
                                 agent_170(3'699, 0, 3'400'000)});
    CHECK(r[0].liquidables == 40);
    CHECK(r[1].liquidables == 40);
    CHECK(r[2].liquidables == 41);
    // 75 % pour les services, 80 % avec les bonifications.
    r = liquider<TestType>({agent_170(14'610, 16, 3'400'000), agent_170(14'610, 24, 3'400'000),
                            agent_170(16'436, 0, 3'400'000), agent_170(16'436, 4, 3'400'000)});
    CHECK(r[0].montant == 220'000);
    CHECK(r[1].montant == 226'667);
    CHECK(r[2].montant == 212'500);
    CHECK(r[3].montant == 217'500);
    // Vingt trimestres de décote au plus : 60 mois jusqu'à 62 ans.
    r = liquider<TestType>({Agent{.effet = date(2020, 12, 1),
                                  .cessation = {},
                                  .jours = 7'305,
                                  .jours_actifs = 7'305,
                                  .traitement = Cents{3'400'000},
                                  .jours_derniere_annee = 335,
                                  .carriere = {{2000, 2019, 4}}}});
    CHECK(r[0].decote == 20);
    // Cas 7 : 0, 2, 3 et 5 enfants élevés ; pension majorée ramenée au traitement.
    const auto p6 = [](int eleves) {
        Agent a = agent_170(7'305, 0, 3'420'000, eleves);
        a.carriere = {{1983, 2005, 0, 4}, {2006, 2025, 4}};
        return a;
    };
    r = liquider<TestType>({p6(0), p6(2), p6(3), p6(5), agent_170(14'610, 24, 3'600'000, 8)});
    CHECK(r[0].montant == 100'588);
    CHECK(r[1].montant == 100'588);
    CHECK(r[2].montant == 110'647);
    CHECK(r[3].montant == 120'706);
    CHECK(r[3].base == 100'588);
    CHECK(r[4].montant == 300'000);
    CHECK(r[4].base == 222'222);
    CHECK(r[4].sans_decote == 240'000);
}

TEMPLATE_TEST_CASE("Pension publique : minimum garanti", "[fast][legislation]", CatalaBackend, NativeBackend) {
    // Cas 8. Barème de 2026 : 16 396,19 € par an pour quarante ans de services. `en_1983` :
    // trimestres de la première année, pour une durée d'assurance de 168 + en_1983.
    const auto agent = [](int jours, std::int64_t traitement, int eleves = 0, int en_1983 = 4) {
        Agent a = agent_170(jours, 0, traitement, eleves);
        a.carriere = {{1983, 1983, 0, en_1983}, {1984, 2005, 0, 4}, {2006, 2025, 4}};
        return a;
    };
    const Date ouverture = date(2026, 8, 20);
    // P6 : 80 trimestres de services, 70 % ; P7 : 40 trimestres, 40/170.
    auto r = liquider<TestType>({agent(7'305, 2'280'000), agent(3'653, 2'160'000), agent(3'653, 2'280'000)});
    CHECK(r[0] == Pension{kLiquidee, ouverture, 170, 80, 172, 0, 0, 95'644, 67'059, 0, 67'059, 28'585});
    CHECK(r[1] == Pension{kLiquidee, ouverture, 170, 40, 172, 0, 0, 32'149, 31'765, 0, 31'765, 384});
    CHECK(r[2] == Pension{kLiquidee, ouverture, 170, 40, 172, 0, 0, 33'529, 33'529, 0, 33'529, 0});

    // Barème : le saut de quinze ans, puis les deux pentes, puis le plafond de quarante ans.
    std::vector<Agent> services;
    for (const int jours : {5'387, 5'479, 5'570, 10'866, 10'958, 11'049, 14'519, 14'610, 15'706}) {
        services.push_back(agent(jours, 1'200'000));
    }
    r = liquider<TestType>(services);
    const std::vector<std::int64_t> attendus{47'420, 78'565, 79'419, 128'949, 129'803, 129'974, 136'464,
                                             136'635, 136'635};
    for (std::size_t i = 0; i < attendus.size(); ++i) {
        INFO(r[i].liquidables << " trimestres");
        CHECK(r[i].montant == attendus[i]);
    }

    // Services effectifs : 56 trimestres et 4 de bonification restent sous quinze ans.
    Agent mere = agent(5'114, 1'200'000);
    mere.bonification = 4;
    // Condition : 169 trimestres donnent une décote, donc pas de minimum, sauf après 67 ans
    // (le 20/11/2030) ; 170 suffisent.
    Agent age = agent(7'305, 2'280'000, 0, 1);
    age.effet = date(2030, 12, 1);
    age.cessation = age.effet;
    Agent decote = agent(7'305, 2'280'000, 0, 1);
    decote.effet = date(2026, 9, 1);
    r = liquider<TestType>({mere, decote, age, agent(7'305, 2'280'000, 0, 2)});
    CHECK(r[0].liquidables == 60);
    CHECK(r[0].montant == 45'009);
    CHECK(r[1] == Pension{kLiquidee, ouverture, 170, 80, 169, 1, 0, 66'221, 66'221, 0, 67'059, 0});
    CHECK(r[2] == Pension{kLiquidee, ouverture, 170, 80, 169, 0, 0, 95'644, 67'059, 0, 67'059, 28'585});
    CHECK(r[3].montant == 95'644);

    // Surcote : deux trimestres, compris dans la pension que l'on compare au minimum.
    Agent surcote = agent(7'305, 2'280'000);
    surcote.effet = date(2027, 9, 1);
    surcote.carriere = {{1983, 2005, 0, 4}, {2006, 2026, 4}, {2027, 2027, 1}};
    // À 32 000 €, elle suffit à dépasser le minimum.
    Agent surcote_suffisante = surcote;
    surcote_suffisante.traitement = Cents{3'200'000};
    // Trois enfants : la majoration s'ajoute au minimum. Limite de l'article L. 18 : le minimum
    // s'il dépasse le traitement, le traitement s'il est entre le minimum et sa majoration.
    r = liquider<TestType>(
        {surcote, surcote_suffisante, agent(7'305, 2'280'000, 3), agent(14'610, 1'200'000, 3), agent(14'610, 1'700'000, 3)});
    CHECK(r[0] == Pension{kLiquidee, ouverture, 170, 80, 177, 0, 2, 95'644, 67'059, 1'676, 67'059, 26'909});
    CHECK(r[1] == Pension{kLiquidee, ouverture, 170, 80, 177, 0, 2, 96'471, 94'118, 2'353, 94'118, 0});
    CHECK(r[2].montant == 105'209);
    CHECK(r[2].minimum == 28'585);
    CHECK(r[3] == Pension{kLiquidee, ouverture, 170, 160, 172, 0, 0, 136'635, 64'171, 0, 70'588, 60'043});
    CHECK(r[4] == Pension{kLiquidee, ouverture, 170, 160, 172, 0, 0, 141'667, 94'257, 0, 100'000, 34'531});
}

TEMPLATE_TEST_CASE("Pension publique : minimum garanti absent avant septembre 1951", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Première valeur du point : le 1er septembre 1951. Avant, une erreur.
    Agent avant;
    avant.naissance = date(1885, 1, 15);
    avant.effet = date(1951, 8, 1);
    Agent apres = avant;
    apres.effet = date(1951, 9, 1);
    Lot lot{{avant, apres}};
    const BatchResult r = TestType{baremes()}.liquidation_fp(lot.in(), lot.out());
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{0}, LegislationError::MissingBareme}});
}

TEMPLATE_TEST_CASE("Pension publique : barème de la génération et de la date d'effet", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Né le 20/11/1963 : 62 ans 9 mois et 170 trimestres dans les deux rédactions. Né le
    // 10/5/1965 : 63 ans 3 mois et 172 avant le 1er septembre 2026, 63 ans et 171 après.
    const auto ne_1965 = [](Date effet) {
        Agent a;
        a.naissance = date(1965, 5, 10);
        a.effet = effet;
        return a;
    };
    // Sédentaire né en 1955, actif né en 1959 : barème d'avant 2023, même pour un effet plus tardif.
    const auto ancien = [](Date naissance, int actifs) {
        Agent a;
        a.naissance = naissance;
        a.jours_actifs = actifs;
        return a;
    };
    const auto r = liquider<TestType>({ne_1965(date(2026, 8, 1)), ne_1965(date(2026, 9, 1)),
                                       ancien(date(1955, 6, 15), 0), ancien(date(1959, 6, 15), 11'688)});
    CHECK(r[0].ouverture == date(2028, 8, 10));
    CHECK(r[0].requise == 172);
    CHECK(r[1].ouverture == date(2028, 5, 10));
    CHECK(r[1].requise == 171);
    CHECK(r[2].ouverture == date(2017, 6, 15));
    CHECK(r[2].requise == 166);
    CHECK(r[3].ouverture == date(2016, 1, 15));
    CHECK(r[3].requise == 166);
}

TEMPLATE_TEST_CASE("Pension publique : durée et décote selon la période", "[fast][legislation][historique]", CatalaBackend,
                   NativeBackend) {
    // Cas 1 et 2 de test_fp_historique.catala_fr, avec le barème publié. Aucun minimum garanti.
    BaremesRg b = baremes();
    b.minimum_garanti = {MontantDateRg{date(1950, 1, 1), Cents{0}}};
    const auto agent = [](Date naissance, Date effet, int jours, int actifs, int debut, int fin,
                          std::int64_t traitement = 2'400'000) {
        return Agent{.naissance = naissance,
                     .effet = effet,
                     .cessation = {},
                     .jours = jours,
                     .jours_actifs = actifs,
                     .traitement = Cents{traitement},
                     .jours_derniere_annee = 365,
                     .carriere = {{debut, fin, 4}}};
    };
    const Agent effet_2003 = agent(date(1941, 2, 10), date(2003, 3, 1), 12'884, 0, 1968, 2002);
    Agent effet_2008 = agent(date(1948, 2, 10), date(2008, 3, 1), 12'784, 0, 1973, 2007, 2'460'000);
    effet_2008.jours_derniere_annee = 366;  // traitement d'une année pleine, bissextile
    const auto r = liquider_avec<TestType>(
        b, {effet_2003, agent(date(1945, 2, 10), date(2005, 3, 1), 12'784, 0, 1970, 2004), effet_2008,
            agent(date(1952, 9, 10), date(2013, 7, 1), 12'784, 0, 1978, 2012),
            agent(date(1952, 9, 10), date(2013, 6, 1), 12'784, 0, 1978, 2012),
            agent(date(1948, 2, 10), date(2003, 3, 1), 10'958, 10'958, 1973, 2002),
            agent(date(1955, 2, 10), date(2010, 3, 1), 10'958, 10'958, 1980, 2009),
            agent(date(1956, 8, 10), date(2012, 1, 1), 10'958, 10'958, 1982, 2011)});
    CHECK(r[0] == Pension{kLiquidee, date(2001, 2, 10), 150, 142, 140, 0, 0, 142'000, 142'000, 0, 142'000});
    CHECK(r[1] == Pension{kLiquidee, date(2005, 2, 10), 154, 140, 140, 0, 0, 136'364, 136'364, 0, 136'364});
    CHECK(r[2] == Pension{kLiquidee, date(2008, 2, 10), 160, 140, 140, 8, 0, 130'495, 130'495, 0, 134'531});
    CHECK(r[3] == Pension{kLiquidee, date(2013, 6, 10), 164, 140, 140, 13, 0, 111'402, 111'402, 0, 128'049});
    CHECK(r[4].statut == kFerme);
    CHECK(r[5] == Pension{kLiquidee, date(2003, 2, 10), 150, 120, 120, 0, 0, 120'000, 120'000, 0, 120'000});
    CHECK(r[6] == Pension{kLiquidee, date(2010, 2, 10), 162, 120, 120, 10, 0, 104'167, 104'167, 0, 111'111});
    CHECK(r[7] == Pension{kLiquidee, date(2011, 12, 10), 163, 120, 120, 11, 0, 101'319, 101'319, 0, 110'429});
}

TEMPLATE_TEST_CASE("Pension publique : traitement revalorisé après une radiation anticipée", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Agent du cas 7, traitement annuel de 34 200 € ; table 2027 : 1,05.
    const auto p6 = [](Date cessation, Date effet, std::int64_t traitement, int jours_derniere_annee) {
        Agent a = agent_170(7'305, 0, traitement);
        a.carriere = {{1983, 2005, 0, 4}, {2006, 2025, 4}};
        a.cessation = cessation;
        a.effet = effet;
        a.jours_derniere_annee = jours_derniere_annee;
        return a;
    };
    const auto r = liquider<TestType>({
        // Cessation le 31/12/2025, effet le 1/1/2027 : 1 005,882 × 1,05 = 1 056,18 €.
        p6(date(2026, 1, 1), date(2027, 1, 1), 3'420'000, 365),
        // Cessation le 31/12/2026, effet le lendemain : la pension suit les services.
        p6(date(2027, 1, 1), date(2027, 1, 1), 3'420'000, 365),
        // Cessation le 15/12/2026, effet au premier jour du mois suivant : pas davantage.
        // 348 jours de services en 2026 : 34 200 × 348 / 365 = 32 607,12 €.
        p6(date(2026, 12, 15), date(2027, 1, 1), 3'260'712, 348),
        // Cessation le 30/11/2026, effet un mois plus tard : revalorisé au 1er janvier.
        // 334 jours : 34 200 × 334 / 365 = 31 295,34 €.
        p6(date(2026, 12, 1), date(2027, 1, 1), 3'129'534, 334),
        // Cessation et effet la même année : aucun 1er janvier entre les deux. 90 jours :
        // 34 200 × 90 / 365 = 8 432,88 €.
        p6(date(2026, 4, 1), date(2026, 9, 1), 843'288, 90),
    });
    CHECK(r[0].montant == 105'618);
    CHECK(r[1].montant == 100'588);
    CHECK(r[2].montant == 100'588);
    CHECK(r[3].montant == 105'618);
    CHECK(r[4].montant == 100'588);
}

TEMPLATE_TEST_CASE("Pension publique : traitement revalorisé comme les pensions, selon la période",
                   "[fast][legislation][historique]", CatalaBackend, NativeBackend) {
    // Né le 20 février 1940, 60 ans en 2000. Services de 1965 à 1999, 35 ans : 140 / 150 × 75 % = 70 %.
    // Traitement de 24 000 € : 1 400,00 € par mois.
    const auto agent = [](Date effet) {
        return Agent{.naissance = date(1940, 2, 20),
                     .effet = effet,
                     .cessation = date(2000, 1, 1),
                     .jours = 12'783,
                     .traitement = Cents{2'400'000},
                     .jours_derniere_annee = 365,
                     .carriere = {{1965, 1999, 4}}};
    };
    const auto r = liquider<TestType>({agent(date(2000, 3, 1)), agent(date(2003, 12, 1)), agent(date(2005, 1, 1)),
                                        agent(date(2019, 1, 1)), agent(date(2021, 1, 1))});
    // Le point passe de 50,9469 € le 1er décembre 1999 à 52,4933 € le 1er décembre 2002 : 1,030 au millième.
    CHECK(r[0].montant == 140'000);
    CHECK(r[1].montant == 144'200);
    // Puis 1,015 et 1,020 au 1er janvier 2004 et 2005 : 1,067. Durée requise : 150, droit ouvert en 2000.
    CHECK(r[2].montant == 149'380);
    // Puis 1,018 ; 1,018 ; 1,011 ; 1,008 ; 1,010 ; 1,009 ; 1,021 ; 1,021 ; 1,013 ; 1,001 ; 1,008 et 1,003 en 2019,
    // non 1,015 : 1,227. En 2021, 1,010 et 1,004, que la table donne aux salaires de 2019 : 1,014, donc 1,244.
    CHECK(r[3].montant == 171'780);
    CHECK(r[4].montant == 174'160);
}

TEMPLATE_TEST_CASE("Pension publique : réforme de l'âge légal et de la durée requise", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // L. 24 et L. 13 CPCMR renvoient à L. 161-17-2 et L. 161-17-3 CSS.
    const std::vector<Agent> agents{agent_2028(11), active_p2(date(2026, 10, 1), 12'784, 2026, 3, 273)};
    ReformeRg age;
    age.decalage_age_ouverture_droits = months{6};
    auto r = liquider<TestType>(agents, age);
    // Ouverture au 20/2/2027 : trois trimestres civils entiers en 2027, au lieu de cinq.
    CHECK(r[0].ouverture == date(2027, 2, 20));
    CHECK(r[0].surcote == 3);
    CHECK(r[1].statut == kFerme);
    CHECK(r[1].ouverture == date(2027, 3, 15));
    // Le champ de la réforme écarte l'agent de 1963, puis tous les effets antérieurs à 2028.
    age.decalage_aod_nes_a_partir_du = date(1964, 1, 1);
    r = liquider<TestType>(agents, age);
    CHECK(r[0].ouverture == date(2026, 8, 20));
    CHECK(r[0].surcote == 5);
    CHECK(r[1].statut == kFerme);
    age.decalage_aod_effet_a_partir_du = date(2028, 1, 1);
    CHECK(liquider<TestType>(agents, age)[1].statut == kLiquidee);

    ReformeRg duree;
    duree.decalage_duree_requise = Trimestres{2};
    r = liquider<TestType>(agents, duree);
    CHECK(r[0].requise == 172);
    CHECK(r[1].requise == 172);
    // 16 trimestres manquants, 17 jusqu'à 62 ans ; 30 000 × 75 % × 140/172 × 0,80 / 12.
    CHECK(r[1].decote == 16);
    CHECK(r[1].montant == 122'093);
    // La date d'effet (1er octobre 2026 ici) borne le champ du décalage, elle comprise.
    duree.decalage_duree_effet_a_partir_du = date(2026, 10, 1);
    CHECK(liquider<TestType>(agents, duree) == r);
    duree.decalage_duree_effet_a_partir_du = date(2026, 11, 1);
    CHECK(liquider<TestType>(agents, duree)[1] == liquider<TestType>(agents)[1]);

    // Les leviers propres au régime général ne changent rien.
    ReformeRg rg;
    rg.age_annulation_decote = months{65 * 12};
    rg.taux_surcote_par_trimestre = Taux{2'000};
    rg.coefficient_minoration_par_trimestre = Taux{500};
    rg.taux_majoration_enfants = Taux{20'000};
    CHECK(liquider<TestType>(agents, rg) == liquider<TestType>(agents));
}

TEMPLATE_TEST_CASE("Pension publique : fonctionnaire mort sans pension", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // Cas 9 de test_fp_liquidation.catala_fr. Né le 20/11/1970, mort le 12/11/2026 à 55 ans :
    // dix ans au régime général, puis 80 trimestres de services, durée d'assurance de 120 sur
    // 172. Pension calculée pour la réversion, au 1er décembre.
    //   34 200 € × 75 % × 80 / 172 / 12 = 994,19 €, sans décote. Traitement : 2 850 €.
    //   15 000 € : 436,05 €, sans minimum garanti ; durée atteinte : 70 % × 16 396,19 € / 12
    //   = 956,44 €, complément de 520,39 €.
    Agent mort{.naissance = date(1970, 11, 20),
               .effet = date(2026, 12, 1),
               .cessation = date(2026, 11, 12),
               .deces = date(2026, 11, 12),
               .jours = 7'305,
               .traitement = Cents{34'200'00 * 315 / 365},
               .jours_derniere_annee = 315,
               .carriere = {{1996, 2005, 0, 4}, {2006, 2025, 4}}};
    Agent vivant = mort;
    vivant.deces.reset();
    Agent petit = mort;
    petit.traitement = Cents{15'000'00 * 315 / 365};
    Agent complet = petit;
    complet.carriere = {{1980, 1989, 0, 4}, {1993, 2005, 0, 4}, {2006, 2025, 4}};
    Lot lot{{mort, vivant, petit, complet}};
    REQUIRE(TestType{baremes()}.liquidation_fp(lot.in(), lot.out()).has_value());
    CHECK(lot.pension(0) == Pension{kLiquidee, date(2034, 11, 20), 172, 80, 120, 0, 0, 99'419, 99'419, 0, 99'419});
    CHECK(lot.traitement_mensuel(0) == Cents{285'000});
    CHECK(lot.pension(1).statut == StatutLiquidation::DroitNonOuvert);
    CHECK(lot.pension(1).montant == 0);
    CHECK(lot.pension(2).montant == 43'605);
    CHECK(lot.pension(2).minimum == 0);
    CHECK(lot.pension(3).montant == 95'644);
    CHECK(lot.pension(3).minimum == 52'039);

    // Mort avant la réforme de 2023, vingt ans en catégorie active : durée de la génération qui a
    // 60 ans en 2027, l'année de ses 57 ans, donc née en 1967, dans la rédaction de 2014 : 170.
    // 34 200 € × 75 % × 80 / 170 / 12 = 1 005,88 €. Avec les 171 de la rédaction de 2023 : 1 000,00 €.
    Agent actif = mort;
    actif.effet = date(2022, 12, 1);
    actif.cessation = date(2022, 11, 12);
    actif.deces = date(2022, 11, 12);
    actif.jours_actifs = actif.jours;
    actif.carriere = {{1996, 2001, 0, 4}, {2002, 2021, 4}};
    Lot avant_2023{{actif}};
    REQUIRE(TestType{baremes()}.liquidation_fp(avant_2023.in(), avant_2023.out()).has_value());
    CHECK(avant_2023.pension(0) ==
          Pension{kLiquidee, date(2027, 11, 20), 170, 80, 104, 0, 0, 100'588, 100'588, 0, 100'588});
}

TEMPLATE_TEST_CASE("Pension publique : réforme, moyenne des 25 meilleures années", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    // Cas 10 de test_fp_liquidation.catala_fr : calculs à la main et contre-épreuves. Chaque
    // carrière compte 170 trimestres, sauf la dernière.
    const ReformeFp moyenne{.effet_a_partir_du = date(2028, 1, 1), .annees_traitement_reference = std::chrono::years{25}};
    // a. Vingt années de services : toutes comptent.
    Agent a{.effet = date(2028, 1, 1),
            .cessation = {},
            .jours = 7'305,
            .traitement = Cents{3'600'000},
            .jours_derniere_annee = 365,
            .carriere = {{1985, 1985, 0, 2}, {1986, 2007, 0, 4}, {2008, 2027, 4}},
            .traitements = {{2008, 2017, 2'400'000}, {2018, 2027, 3'600'000}}};
    // b. Trente années : les cinq moins bonnes, 2003 à 2007, ne comptent pas.
    Agent b = a;
    b.jours = 10'957;
    b.carriere = {{1985, 1985, 0, 2}, {1986, 1997, 0, 4}, {1998, 2027, 4}};
    b.traitements = {{1998, 2002, 2'500'000}, {2003, 2007, 2'000'000}, {2008, 2017, 3'200'000}, {2018, 2027, 3'600'000}};
    // c. Deux années incomplètes, dont celle de la date d'effet, ramenées à l'année pleine.
    Agent c = a;
    c.effet = date(2028, 9, 1);
    c.jours = 1'523;
    c.traitement = Cents{2'440'000};
    c.jours_derniere_annee = 244;
    c.carriere = {{1985, 1985, 0, 1}, {1986, 2023, 0, 4}, {2024, 2024, 2}, {2025, 2027, 4}, {2028, 2028, 3}};
    c.traitements = {{2024, 2024, 1'840'000, 184}, {2025, 2027, 3'000'000}, {2028, 2028, 2'440'000, 244}};
    // d. Un mois avant la date d'effet de la réforme.
    Agent d = a;
    d.effet = date(2027, 12, 1);
    d.jours = 7'274;
    d.traitement = Cents{3'294'247};
    d.jours_derniere_annee = 334;
    // e. Le minimum garanti de vingt ans amortit la perte.
    Agent e = a;
    e.traitement = Cents{3'360'000};
    e.traitements = {{2008, 2017, 2'000'000}, {2018, 2027, 3'360'000}};
    // f. Pension majorée pour huit enfants, limitée à la moyenne : 33 120 € par an.
    Agent f = a;
    f.jours = 14'610;
    f.bonification = 16;
    f.eleves = 8;
    f.carriere = {{1988, 2027, 4}};
    f.traitements = {{1988, 1997, 3'000'000}, {1998, 2002, 2'500'000}, {2003, 2007, 2'307'692},
                     {2008, 2017, 2'400'000}, {2018, 2027, 3'600'000}};
    const std::vector<Agent> agents{a, b, c, d, e, f};
    const Date ouverture = date(2026, 8, 20);
    const auto droit = liquider<TestType>(agents);
    CHECK(droit[0].montant == 105'882);
    CHECK(droit[1].montant == 158'824);
    CHECK(droit[2].montant == 22'875);
    CHECK(droit[3].montant == 105'882);
    CHECK(droit[4].montant == 98'824);
    CHECK(droit[5].montant == 300'000);
    const auto r = liquider<TestType>(agents, {}, moyenne);
    CHECK(r[0] == Pension{kLiquidee, ouverture, 170, 80, 170, 0, 0, 99'706, 99'706, 0, 99'706});
    CHECK(r[1] == Pension{kLiquidee, ouverture, 170, 120, 170, 0, 0, 163'765, 163'765, 0, 163'765});
    CHECK(r[2] == Pension{kLiquidee, ouverture, 170, 17, 170, 0, 0, 21'420, 21'420, 0, 21'420});
    CHECK(r[3] == droit[3]);
    CHECK(r[4] == Pension{kLiquidee, ouverture, 170, 80, 170, 0, 0, 95'644, 88'647, 0, 88'647, 6'997});
    CHECK(r[5].montant == 276'000);
    CHECK(r[5].surcote == 5);

    // Date d'effet comprise ; sans date, la réforme vise tout le monde.
    ReformeFp lendemain = moyenne;
    lendemain.effet_a_partir_du = date(2028, 1, 2);
    CHECK(liquider<TestType>({a}, {}, lendemain)[0] == droit[0]);
    ReformeFp sans_date = moyenne;
    sans_date.effet_a_partir_du.reset();
    CHECK(liquider<TestType>({a}, {}, sans_date)[0] == r[0]);
    // Une seule année : la meilleure, 37 800 €. 37 800 × 75 % × 80 / 170 / 12 = 1 111,76 €.
    ReformeFp une_annee = moyenne;
    une_annee.annees_traitement_reference = std::chrono::years{1};
    CHECK(liquider<TestType>({a}, {}, une_annee)[0].montant == 111'176);

    // g. Mort sans pension, liquidé pour la réversion le 1er décembre 2028, après avoir quitté
    // ses fonctions fin 2027 : moyenne de 30 000 € et de 34 200 €, dix années de chaque.
    //   32 100 × 75 % × 80 / 172 / 12 = 933,14 €. Traitement, limite de la réversion : 2 675 €.
    const Agent g{.naissance = date(1970, 11, 20),
                  .effet = date(2028, 12, 1),
                  .cessation = date(2028, 1, 1),
                  .deces = date(2028, 11, 12),
                  .jours = 7'305,
                  .traitement = Cents{3'352'941},
                  .jours_derniere_annee = 365,
                  .carriere = {{1996, 2005, 0, 4}, {2008, 2027, 4}},
                  .traitements = {{2008, 2017, 3'000'000}, {2018, 2023, 3'420'000}, {2024, 2024, 3'109'091},
                                  {2025, 2025, 3'166'667}, {2026, 2026, 3'257'143}, {2027, 2027, 3'352'941}}};
    CHECK(liquider<TestType>({g})[0].montant == 99'419);
    Lot lot{{g}};
    REQUIRE(TestType(baremes(), {}, {}, {}, moyenne).liquidation_fp(lot.in(), lot.out()).has_value());
    CHECK(lot.pension(0).montant == 93'314);
    CHECK(lot.traitement_mensuel(0) == Cents{267'500});

    // Une année de services sans coefficient : la réforme échoue, le droit en vigueur l'ignore.
    Agent sans_coefficient = a;
    sans_coefficient.traitements = {{1980, 1980, 1'000'000}, {2008, 2017, 2'400'000}, {2018, 2027, 3'600'000}};
    CHECK(liquider<TestType>({sans_coefficient})[0] == droit[0]);
    Agent trop_de_jours = a;
    trop_de_jours.traitements.front().jours = 367;
    Lot fautifs{{sans_coefficient, trop_de_jours, a}};
    const TestType backend(baremes(), {}, {}, {}, moyenne);
    const BatchResult echecs = backend.liquidation_fp(fautifs.in(), fautifs.out());
    REQUIRE_FALSE(echecs.has_value());
    CHECK(echecs.error() == std::vector<LegislationFailure>{{PersonId{0}, LegislationError::MissingBareme},
                                                            {PersonId{1}, LegislationError::AssertionFailed}});
    CHECK(fautifs.pension(2) == r[0]);
    LiquidationFpIn in = fautifs.in();
    in.traitements.jours = in.traitements.jours.first(2);
    const BatchResult taille = backend.liquidation_fp(in, fautifs.out());
    REQUIRE_FALSE(taille.has_value());
    CHECK(taille.error() == std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEMPLATE_TEST_CASE("Pension publique : erreurs", "[fast][legislation]", CatalaBackend, NativeBackend) {
    Agent milieu_de_mois;
    milieu_de_mois.effet = date(2026, 9, 2);
    // Effet de 2027 : la table commence aux salaires de 2020.
    Agent sans_coefficient;
    sans_coefficient.effet = date(2027, 1, 1);
    sans_coefficient.cessation = date(2020, 1, 1);
    Agent sans_table = sans_coefficient;
    sans_table.effet = date(2035, 1, 1);
    Agent sans_services;  // traitement d'une année pleine indéfini
    sans_services.jours_derniere_annee = 0;
    Agent trop_de_jours;
    trop_de_jours.jours_derniere_annee = 366;
    Lot lot{{Agent{}, milieu_de_mois, sans_coefficient, sans_table, sans_services, trop_de_jours, Agent{}}};
    const TestType backend{baremes()};
    const BatchResult r = backend.liquidation_fp(lot.in(), lot.out());
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{1}, LegislationError::AssertionFailed},
                                                       {PersonId{2}, LegislationError::MissingBareme},
                                                       {PersonId{3}, LegislationError::MissingBareme},
                                                       {PersonId{4}, LegislationError::DivisionByZero},
                                                       {PersonId{5}, LegislationError::AssertionFailed}});
    // Les autres lignes sont calculées.
    CHECK(lot.pension(0).montant == 158'118);
    CHECK(lot.pension(6).montant == 158'118);

    // Une colonne trop courte fait échouer le lot entier.
    LiquidationFpIn in = lot.in();
    in.jours_services_actifs = in.jours_services_actifs.first(2);
    const BatchResult taille = backend.liquidation_fp(in, lot.out());
    REQUIRE_FALSE(taille.has_value());
    CHECK(taille.error() ==
          std::vector<LegislationFailure>{{PersonId::invalid(), LegislationError::SizeMismatch}});
}

TEST_CASE("Barèmes projetés : la fonction publique garde le droit en vigueur", "[fast][legislation]") {
    const macro::HypothesesMacro h{Year{2020}, {macro::Palier{Year{2021}, Taux{2'000}, Taux{1'000}}}};
    const macro::IndicesMacro indices{h, Year{2017}, Year{2041}};
    const auto projetes = baremes_depuis_hypotheses(baremes(), indices, Year{2018}, Year{2040});
    REQUIRE(projetes.has_value());
    for (const Date naissance : {date(1950, 1, 1), date(1963, 11, 20), date(1968, 12, 15), date(1990, 1, 1)}) {
        for (const Date effet : {date(2021, 1, 1), date(2025, 6, 1), date(2039, 1, 1)}) {
            for (const CategorieFp c : {CategorieFp::Sedentaire, CategorieFp::Active}) {
                CHECK(parametres_fp(projetes->fonction_publique, c, naissance, effet) ==
                      parametres_fp(baremes().fonction_publique, c, naissance, effet));
            }
        }
    }
}

TEST_CASE("Barèmes projetés : le minimum garanti suit les prix avant 1951 et depuis 2026", "[fast][legislation]") {
    const auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    REQUIRE(h.has_value());
    const auto publies = charger_baremes_rg(kBaremes);  // sans les tables de 2027 et 2028 des cas types
    REQUIRE(publies.has_value());
    const macro::IndicesMacro indices{*h, Year{1949}, Year{2070}};
    const auto projetes = baremes_depuis_hypotheses(*publies, indices, Year{1950}, Year{2070});
    REQUIRE(projetes.has_value());
    const auto minimum = [&](int y) { return montant_en_vigueur(projetes->minimum_garanti, date(y, 1, 1)); };
    // 16 396,19 € en 2026, la valeur publiée ; celles de 2013 à 2025 en sont déduites dans le
    // fichier. 227 points d'indice jusqu'en 2004. Avant septembre 1951, la première valeur, 519,09 €, est
    // ramenée aux prix de l'année précédente : 1949 pour 1950 (EAD-015).
    CHECK(minimum(2004) == Cents{1'197'557});
    CHECK(minimum(1960) == Cents{80'839});  // 23,36 F le point : 227 × 3,56121 €
    CHECK(minimum(2026) == Cents{1'639'619});
    CHECK(minimum(2025) == Cents{1'624'998});
    CHECK(minimum(1950) == macro::en_euros_courants(Cents{51'909}, indices.prix(Year{1949}) / indices.prix(Year{1950})));
    CHECK(minimum(2050) == macro::en_euros_courants(Cents{1'639'619},
                                                    indices.prix(Year{2049}) / indices.prix(Year{2025})));
    // La projection part de la valeur de 2026, la seule lue. Sans elle, erreur.
    BaremesRg sans_2026 = *publies;
    sans_2026.minimum_garanti.pop_back();
    CHECK(sans_2026.minimum_garanti.back().effet == date(2025, 1, 1));
    CHECK_FALSE(baremes_depuis_hypotheses(sans_2026, indices, Year{1950}, Year{2070}).has_value());
}

TEMPLATE_TEST_CASE("Pension publique : surcote selon la période", "[fast][legislation][historique]", CatalaBackend,
                   NativeBackend) {
    // Cas 3 de test_fp_historique.catala_fr, avec le barème publié. Aucun minimum garanti.
    BaremesRg b = baremes();
    b.minimum_garanti = {MontantDateRg{date(1950, 1, 1), Cents{0}}};
    const auto agent = [](Date naissance, Date effet, int jours, int actifs, std::vector<Periode> carriere) {
        const Year derniere = std::chrono::year_month_day{effet - std::chrono::days{1}}.year();
        return Agent{.naissance = naissance,
                     .effet = effet,
                     .cessation = {},
                     .jours = jours,
                     .jours_actifs = actifs,
                     .traitement = Cents{2'400'000},
                     .jours_derniere_annee = derniere.is_leap() ? 366 : 365,
                     .carriere = std::move(carriere)};
    };
    const Date ne_1945 = date(1945, 2, 10);
    const Date ne_1942 = date(1942, 2, 10);
    const auto r = liquider_avec<TestType>(
        b, {agent(date(1938, 2, 10), date(2003, 12, 1), 16'436, 0, {{1958, 2002, 4}}),
            agent(ne_1945, date(2009, 2, 1), 14'975, 0, {{1968, 2008, 4}}),
            agent(ne_1945, date(2009, 2, 1), 13'880, 0, {{1968, 2005, 4}, {2006, 2008, 0, 4}}),
            agent(ne_1945, date(2009, 7, 1), 13'880, 0, {{1968, 2005, 4}, {2006, 2008, 0, 4}, {2009, 2009, 0, 2}}),
            agent(ne_1945, date(2009, 7, 1), 15'158, 0, {{1968, 2008, 4}, {2009, 2009, 2}}),
            agent(ne_1942, date(2010, 7, 1), 17'348, 0, {{1963, 2009, 4}, {2010, 2010, 2}}),
            agent(ne_1942, date(2011, 1, 1), 17'532, 0, {{1963, 2010, 4}}),
            agent(date(1950, 2, 10), date(2011, 1, 1), 14'975, 14'975, {{1970, 2010, 4}})});
    using R = std::pair<int, std::int64_t>;
    const std::vector<R> attendus{{0, 0}, {10, 11'250}, {3, 3'331}, {5, 7'032}, {12, 15'000},
                                  {20, 27'000}, {28, 37'500}, {3, 5'625}};
    for (std::size_t i = 0; i < attendus.size(); ++i) {
        CAPTURE(i);
        CHECK(R{r[i].surcote, r[i].montant_surcote} == attendus[i]);
        CHECK(r[i].base == (i == 2 || i == 3 ? 148'052 : 150'000));
        CHECK(r[i].montant - r[i].base - r[i].montant_surcote == 0);
    }
}

TEMPLATE_TEST_CASE("Pension publique : quinze à dix-sept ans de services actifs", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    // Cas 4 de test_fp_historique.catala_fr, avec le barème publié.
    struct Cas {
        Date effet;
        std::optional<Date> quinze_ans;
        int jours;
    };
    const std::vector<Cas> cas{{date(2011, 6, 1), std::nullopt, 5'478},
                               {date(2012, 3, 1), date(2011, 6, 30), 5'478},
                               {date(2012, 3, 1), date(2011, 7, 1), 5'598},
                               {date(2017, 1, 1), date(2012, 12, 31), 5'751},
                               {date(2017, 1, 1), date(2013, 12, 31), 5'903},
                               {date(2017, 1, 1), date(2014, 12, 31), 6'056},
                               {date(2017, 1, 1), date(2015, 1, 1), 6'209},
                               {date(2017, 1, 1), std::nullopt, 6'209}};
    BaremesRg b = baremes();
    b.minimum_garanti = {MontantDateRg{date(1950, 1, 1), Cents{0}}};
    for (const int manque : {0, 1}) {
        std::vector<Agent> agents;
        for (const Cas& c : cas) {
            Agent a;
            a.naissance = date(1956, 2, 10);
            a.effet = c.effet;
            a.jours = 9'131;
            a.jours_actifs = c.jours - manque;
            a.quinze_ans_actifs = c.quinze_ans;
            a.jours_derniere_annee = 100;
            a.carriere = {{1986, 2010, 4}};
            agents.push_back(a);
        }
        const auto r = liquider_avec<TestType>(b, agents);
        for (std::size_t i = 0; i < cas.size(); ++i) {
            CAPTURE(manque, i);
            CHECK(r[i].statut == (manque == 0 ? kLiquidee : kFerme));
        }
    }
}

TEMPLATE_TEST_CASE("Pension publique : minimum garanti selon la période", "[fast][legislation][historique]",
                   CatalaBackend, NativeBackend) {
    // Cas 5 de test_fp_historique.catala_fr, avec le barème publié. Traitement de 12 000 € par an.
    const auto agent = [](Date naissance, Date effet, int trimestres, int bonification, std::vector<Periode> carriere) {
        const Year derniere = std::chrono::year_month_day{effet - std::chrono::days{1}}.year();
        return Agent{.naissance = naissance,
                     .effet = effet,
                     .cessation = {},
                     .jours = trimestres * 1'461 / 16 + 1,
                     .bonification = bonification,
                     .traitement = Cents{1'200'000},
                     .jours_derniere_annee = derniere.is_leap() ? 366 : 365,
                     .carriere = std::move(carriere)};
    };
    const auto r = liquider<TestType>({
        // Avant 2004 : 22 ans, 88 % de 216 points ; avec trois ans de bonification, le montant entier.
        agent(date(1940, 2, 10), date(2003, 12, 1), 88, 0, {{1981, 2002, 4}}),
        agent(date(1940, 2, 10), date(2003, 12, 1), 88, 12, {{1981, 2002, 4}}),
        // 2004 : vingt trimestres de bonification comptent, sur 24. 2008 : quatre sur huit.
        agent(date(1944, 2, 10), date(2004, 6, 1), 80, 24, {{1984, 2003, 4}}),
        agent(date(1948, 2, 10), date(2008, 6, 1), 130, 8, {{1968, 2007, 4}}),
        // 2012, dix ans de services : droit ouvert à 60 ans en 2010, puis à 60 ans 9 mois en 2012.
        agent(date(1950, 2, 10), date(2012, 12, 1), 40, 0, {{1968, 1999, 0, 4}, {2000, 2009, 4}}),
        agent(date(1952, 2, 10), date(2012, 12, 1), 40, 0, {{1970, 2001, 0, 4}, {2002, 2011, 4}}),
        // 25 ans de services, sans la durée ni l'âge d'annulation : les mêmes.
        agent(date(1950, 2, 10), date(2012, 6, 1), 100, 0, {{1987, 2011, 4}}),
        agent(date(1952, 2, 10), date(2012, 12, 1), 100, 0, {{1987, 2011, 4}}),
        // Âge d'annulation de 63 ans 9 mois, minoré de sept trimestres : le 10 février 2014.
        agent(date(1952, 2, 10), date(2014, 2, 1), 100, 0, {{1989, 2013, 4}}),
        agent(date(1952, 2, 10), date(2014, 3, 1), 100, 0, {{1989, 2013, 4}}),
        // 2006 : douze trimestres de bonification sur 24. 2011 : âge d'annulation minoré de neuf trimestres.
        agent(date(1946, 2, 10), date(2006, 6, 1), 80, 24, {{1986, 2005, 4}}),
        agent(date(1951, 3, 10), date(2011, 8, 1), 100, 0, {{1986, 2010, 4}}),
        agent(date(1951, 3, 10), date(2011, 10, 1), 100, 0, {{1986, 2010, 4}}),
    });
    const auto montants = [&](std::size_t i) {
        return std::array<std::int64_t, 4>{r[i].decote, r[i].base, r[i].minimum, r[i].montant};
    };
    using M = std::array<std::int64_t, 4>;
    CHECK(montants(0) == M{0, 44'000, 39'149, 83'149});
    CHECK(montants(1) == M{0, 50'000, 44'488, 94'488});
    CHECK(montants(2) == M{0, 51'316, 41'890, 93'206});
    CHECK(montants(3) == M{0, 64'688, 37'659, 102'347});
    CHECK(montants(4) == M{0, 18'519, 24'874, 43'393});
    CHECK(montants(5) == M{0, 18'293, 9'317, 27'610});
    CHECK(r[6].decote == 1);
    CHECK(r[6].montant == 95'087);
    CHECK(r[7].decote > 0);
    CHECK((r[7].minimum == 0 && r[7].montant == r[7].base));
    CHECK((r[8].decote > 0 && r[8].minimum == 0));
    CHECK(montants(9) == M{7, 42'931, 52'514, 95'445});
    CHECK(r[10].montant == 86'276);
    CHECK((r[11].decote > 0 && r[11].minimum == 0));
    CHECK(r[12].montant == 93'932);
}
