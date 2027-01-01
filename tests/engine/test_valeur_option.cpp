// Module ValeurOption (engine/departure.hpp, engine/valeur_option.hpp ; J5, tâche 11) : valeur d'un départ
// calculée à la main, préférence pour le loisir, cas limites, égalité avec un balayage naïf, effet au régime
// général, date d'annonce des réformes, threads et invariants.

#include "support/engine_support.hpp"
#include "support/essai_naif.hpp"
#include "support/population_equal.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/annual_schedule.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/engine/simulate.hpp"
#include "microsim/engine/valeur_option.hpp"
#include "microsim/engine/view.hpp"
#include "microsim/legislation/audit.hpp"
#include "microsim/legislation/droits_arretes.hpp"
#include "microsim/legislation/droits_propres.hpp"
#include "microsim/legislation/module_rg.hpp"
#include "microsim/legislation/ouverture.hpp"
#include "microsim/legislation/rafp.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/validate.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <omp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::testing;
using namespace std::chrono;
using Catch::Approx;

constexpr rng::Seed kSeed{20201};
constexpr rng::Replication kRep0{0};

constexpr Date ymd(int y, unsigned m, unsigned d) { return sys_days{year{y} / month{m} / day{d}}; }

const legislation::ContexteRg& native_legislation() {
    static const NativeTestLegislation l;
    return l.context();
}

/// Tous la même préférence, `kappa` à 60 ans.
EngineParams preference(double kappa) {
    EngineParams p;
    p.departure.module = DepartureModule::ValeurOption;
    p.departure.valeur.preference_mediane = {kappa, kappa};
    p.departure.valeur.preference_premier_centile = {kappa, kappa};
    return p;
}

Population planifier(const Population& pop, const EngineParams& params, const legislation::ContexteRg& ctx, Year annee,
                     rng::Seed seed = kSeed) {
    Population copie = pop;
    make_departure(params, ctx).run(copie, YearContext{.year = annee - years{1}, .seed = seed, .replication = kRep0});
    REQUIRE(copie.size<LegislationLog>() == pop.size<LegislationLog>());
    return copie;
}

/// Une personne née le 15 mars 1958, salariée du privé depuis le 1er janvier 1978 ; avec `fin`, inactive
/// ensuite. Droits d'avant 2020 reconstitués.
Population salariee(std::optional<Date> fin = std::nullopt, Date naissance = ymd(1958, 3, 15)) {
    Population pop{2020y};
    const PersonId p = add_person(pop, add_household(pop), naissance, std::nullopt, Sex::Female);
    add_episode(pop, p, ymd(1978, 1, 1), fin, EpisodeState::EmploymentPrivate, Cents{2'500'000});
    if (fin) {
        add_episode(pop, p, *fin, std::nullopt, EpisodeState::Inactivity, Cents{0});
    }
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, native_legislation(), EngineParams{}, kSeed, kRep0);
    REQUIRE(r.has_value());
    return std::move(*r);
}

/// Premier départ planifié, droits prolongés d'année en année par la législation elle-même.
std::optional<Date> premier_depart(Population pop, const EngineParams& params, Year derniere = 2035y) {
    for (Year y = 2020y; y <= derniere; y += years{1}) {
        pop = planifier(pop, params, native_legislation(), y);
        if (const std::optional<Date> d = pop.get<persons::PlannedRetirement>()[PersonId{0}]) {
            return d;
        }
        legislation::LegislationRg{native_legislation()}.run(View<legislation::LegislationRg::access>{pop},
                                                             YearContext{.year = y, .seed = kSeed});
    }
    return std::nullopt;
}

MortalityParams immortel() {
    MortalityParams m;
    m.gompertz_a = {0.0, 0.0};
    return m;
}

}  // namespace

TEST_CASE("valeur d'un départ : calculs à la main", "[fast][engine]") {
    ValeurOptionParams k;
    k.hausse_preference = 0.0;
    FluxPensions pensions;
    ValeurDepart v;

    SECTION("sans aversion, ni escompte, ni décès : une somme") {
        // Née le 1er janvier 1960, vue du 1er janvier 2020, morte à 115 ans le 1er janvier 2075 : 55 ans. Départ
        // dans un an et demi : 1,5 × 1 000 (la deuxième année est payée 1 000 aussi), puis 53,5 × 2 × 600.
        k.escompte = 0.0;
        k.aversion = 0.0;
        v.preparer(k, immortel(), Sex::Female, Diploma::None, ymd(1960, 1, 1), 2020y, 2.0);
        v.revenu(1'000.0);
        v.revenu(1'000.0);
        v.revenu(3'000.0);
        pensions.ajouter(1.5, 600.0);
        CHECK(v.avant(1.5) == Approx(1'500.0));
        CHECK(v.avant(2.0) == Approx(2'000.0));
        CHECK(v.avant(2.5) == Approx(3'500.0));
        CHECK(v.apres(pensions) == Approx(53.5 * 1'200.0));
        CHECK(v.valeur(1.5, pensions) == Approx(1'500.0 + 64'200.0));
        // Un second montant, du 1er juillet 2022 au 1er juillet 2025 : 3 × 2 × 100 de plus.
        pensions.ajouter(2.5, 5.5, 100.0);
        CHECK(v.apres(pensions) == Approx(64'200.0 + 600.0));
        // Ni montant nul, ni période vide.
        pensions.ajouter(2.0, 0.0);
        pensions.ajouter(3.0, 3.0, 50.0);
        CHECK(pensions.size() == 2);
    }
    SECTION("escompte seul") {
        // Aversion 1/2 : racines. ρ = ln 2 : chaque année vaut la moitié de la précédente.
        //   avant(1) = √900 × (1 − 1/2)/ln 2 ; après, de 1 à 55 : √(4 × 400) × (1/2 − 2^−55)/ln 2.
        k.escompte = std::log(2.0);
        k.aversion = 0.5;
        v.preparer(k, immortel(), Sex::Female, Diploma::None, ymd(1960, 1, 1), 2020y, 4.0);
        v.revenu(900.0);
        pensions.ajouter(1.0, 400.0);
        CHECK(v.avant(1.0) == Approx(15.0 / std::log(2.0)));
        CHECK(v.apres(pensions) == Approx(20.0 / std::log(2.0)));
    }
    SECTION("décès : risque constant par année civile") {
        // Gompertz de pente nulle, 3 % par an ; avec ρ = 2 %, 5 % par an en tout.
        MortalityParams m;
        m.gompertz_a = {0.03, 0.03};
        m.gompertz_b = 0.0;
        k.escompte = 0.02;
        k.aversion = 0.0;
        v.preparer(k, m, Sex::Male, Diploma::None, ymd(1960, 1, 1), 2020y, 1.0);
        v.revenu(1.0);
        pensions.ajouter(0.25, 1.0);
        CHECK(v.avant(0.25) == Approx((1.0 - std::exp(-0.0125)) / 0.05));
        CHECK(v.apres(pensions) == Approx((std::exp(-0.0125) - std::exp(-2.75)) / 0.05));
    }
    SECTION("la préférence croît avec l'âge") {
        // 60 ans à l'origine : κ(u) = 2 × 1,01^u. Sans escompte ni décès, ∫ 2 × 1,01^u du sur 55 ans.
        k.hausse_preference = 0.01;
        k.escompte = 0.0;
        k.aversion = 0.0;
        v.preparer(k, immortel(), Sex::Male, Diploma::None, ymd(1960, 1, 1), 2020y, 2.0);
        pensions.ajouter(0.0, 1.0);
        CHECK(v.apres(pensions) == Approx(2.0 * (std::pow(1.01, 55) - 1.0) / std::log(1.01)).epsilon(1e-5));
    }
}

TEST_CASE("préférence pour le loisir : loi, et un tirage par personne", "[fast][engine]") {
    const ValeurOptionParams k;
    constexpr std::uint32_t n = 40'000;
    for (const auto& [sexe, mediane] : {std::pair{Sex::Male, 1.5}, std::pair{Sex::Female, 1.8}}) {
        std::uint32_t sous_la_mediane = 0;
        std::uint32_t sous_un = 0;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = preference_loisir(k, kSeed, kRep0, PersonId{i}, sexe);
            sous_la_mediane += x < mediane ? 1U : 0U;
            sous_un += x < 1.0 ? 1U : 0U;
        }
        // Écarts types de la fréquence : 0,25 point et 0,05 point.
        CHECK(std::abs(sous_la_mediane / double{n} - 0.5) < 0.0125);
        CHECK(std::abs(sous_un / double{n} - 0.01) < 0.0025);
    }
    const double x = preference_loisir(k, kSeed, kRep0, PersonId{7}, Sex::Male);
    CHECK(preference_loisir(k, kSeed, kRep0, PersonId{7}, Sex::Male) == x);
    CHECK(preference_loisir(k, rng::Seed{1}, kRep0, PersonId{7}, Sex::Male) != x);
    CHECK(preference_loisir(k, kSeed, rng::Replication{1}, PersonId{7}, Sex::Male) != x);
    ValeurOptionParams nulle;
    nulle.preference_mediane = {0.0, 0.0};
    nulle.preference_premier_centile = {0.0, 0.0};
    CHECK(preference_loisir(nulle, kSeed, kRep0, PersonId{7}, Sex::Male) == 0.0);
}

TEST_CASE("ValeurOption : cas limites", "[fast][engine][omp]") {
    // Née le 15 mars 1958 : 62 ans le 15 mars 2020, droit ouvert au 1er avril 2020 ; 70 ans le 15 mars 2028,
    // dernier départ envisagé au 1er avril 2028.
    SECTION("loisir sans valeur : le départ le plus tardif") {
        CHECK(premier_depart(salariee(), preference(0.0)) == ymd(2028, 4, 1));
    }
    SECTION("loisir sans valeur, sans revenu : toutes les dates se valent, la dernière l'emporte") {
        CHECK(premier_depart(salariee(ymd(2019, 7, 1)), preference(0.0)) == ymd(2028, 4, 1));
    }
    SECTION("loisir sans prix : dès que le droit est ouvert, même avec une décote") {
        // Le futur se déprécie de 20 % par an, plus que ne rapporte aucun trimestre de plus (5 % par an).
        const std::optional<Date> d = premier_depart(salariee(), preference(1e6));
        CHECK(d == ymd(2020, 4, 1));
    }
    SECTION("aucun revenu : rien à attendre, sauf une pension qui monte plus vite que le futur ne baisse") {
        CHECK(premier_depart(salariee(ymd(2019, 7, 1)), preference(1.5)) == ymd(2020, 4, 1));
        EngineParams patient = preference(1.5);  // sans escompte : la décote pèse sur toute la retraite
        patient.departure.valeur.escompte = 0.0;
        patient.departure.valeur.aversion = 0.0;
        const std::optional<Date> d = premier_depart(salariee(ymd(2010, 1, 1)), patient);
        REQUIRE(d.has_value());
        CHECK(*d > ymd(2022, 1, 1));
    }
    SECTION("âge limite déjà dépassé quand la population commence : premier mois possible") {
        EngineParams tot = preference(0.0);
        tot.departure.valeur.age_limite = years{61};
        CHECK(premier_depart(salariee(), tot) == ymd(2020, 4, 1));
    }
}

namespace {

/// Faits de liquidation d'une population, pour toutes ses personnes.
struct Faits {
    explicit Faits(const Population& p)
        : pop{&p},
          n{p.size<Persons>()},
          droits_de{group_by<droits_rg::Person>(p.table<DroitsRg>(), n)},
          points_de{group_by<droits_agirc_arrco::Person>(p.table<DroitsAgircArrco>(), n)},
          lignes_de{group_by<droits_fp::Person>(p.table<DroitsFp>(), n)},
          episodes_de{group_by<episodes::Person>(p.table<Episodes>(), n)},
          unions{p.get<unions::PartnerA>(), p.get<unions::PartnerB>(), p.get<unions::Start>(), p.get<unions::End>(),
                 p.get<unions::MarriageDate>()},
          unions_de{GroupIndex<PersonId, UnionId>::from_keys(unions.a, unions.b, n)},
          liens{familles(p)},
          mariages{.birth = p.get<persons::BirthDate>(), .death = p.get<persons::DeathDate>(), .unions = unions,
                   .unions_de = unions_de},
          faits{.birth = p.get<persons::BirthDate>(),
                .debut_activite = p.get<persons::DebutActivite>(),
                .dr = {p.get<droits_rg::Year>(), p.get<droits_rg::SalairePorteAuCompte>(),
                       p.get<droits_rg::TrimestresCotises>(), p.get<droits_rg::TrimestresAssimiles>(),
                       p.get<droits_rg::TrimestresAvpf>()},
                .droits_de = droits_de,
                .aa = {p.get<droits_agirc_arrco::Year>(), p.get<droits_agirc_arrco::PointsTranche1>(),
                       p.get<droits_agirc_arrco::PointsTranche2>()},
                .points_de = points_de,
                .familles = liens,
                .publics = {.fp = {p.get<droits_fp::Year>(), p.get<droits_fp::Traitement>(),
                                   p.get<droits_fp::JoursSedentaires>(), p.get<droits_fp::JoursActifs>(),
                                   p.get<droits_fp::Trimestres>(), p.get<droits_fp::TraitementTempsPlein>(),
                                   p.get<droits_fp::JoursLiquidables>()},
                            .lignes_de = lignes_de,
                            .ep = {p.get<episodes::Start>(), p.get<episodes::End>(), p.get<episodes::State>(),
                                   p.get<episodes::Wage>(), p.get<episodes::Quotite>(),
                                   SalarieColumns{nullptr, p.get<episodes::Person>(), p.get<persons::BirthDate>(),
                                                  p.get<persons::Diploma>(), p.get<persons::EffetSalaire>()}},
                            .episodes_de = episodes_de,
                            .versant = p.get<persons::Versant>(),
                            .depart = p.get<persons::DateDepart>()},
                .mariages = mariages} {}
    Faits(const Faits&) = delete;
    Faits& operator=(const Faits&) = delete;

    const Population* pop;
    std::size_t n;
    GroupIndex<PersonId, DroitsRgId> droits_de;
    GroupIndex<PersonId, DroitsAgircArrcoId> points_de;
    GroupIndex<PersonId, DroitsFpId> lignes_de;
    GroupIndex<PersonId, EpisodeId> episodes_de;
    legislation::UnionsColumns unions;
    GroupIndex<PersonId, UnionId> unions_de;
    legislation::FamillesRg liens;
    legislation::FaitsMariages mariages;
    legislation::FaitsDroitsPropres faits;
};

/// Droits prolongés de `debut` à `fin` par le module LegislationRg, personne ne partant.
Population prolonger(Population pop, const legislation::ContexteRg& ctx, Year debut, Year fin) {
    std::ranges::fill(pop.get_mut<persons::PlannedRetirement>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::PlannedEffetRg>(), std::nullopt);
    std::ranges::fill(pop.get_mut<persons::PlannedProgressive>(), std::nullopt);
    for (Year y = debut; y <= fin; y += years{1}) {
        legislation::LegislationRg{ctx}.run(View<legislation::LegislationRg::access>{pop},
                                            YearContext{.year = y, .seed = kSeed});
    }
    REQUIRE(pop.size<LegislationLog>() == 0);
    return pop;
}

/// Un montant mensuel brut, en euros courants de l'année `euros`, celle de l'effet de la pension.
struct Pension {
    Date debut;
    std::optional<Date> fin;
    double montant;
    Year euros{year_of(debut)};
};

/// Choix d'une personne seule, sans rien partager avec le module hors des liquidations : droits futurs pris
/// dans une population prolongée par la législation, une date à la fois, et valeur sommée mois par mois.
class ChoixNaif {
public:
    ChoixNaif(const Population& presente, const Population& future, const legislation::ContexteRg& ctx,
              const EngineParams& params, Year annee)
        : pop_{&presente}, essais_{presente}, futur_{future}, ctx_{&ctx}, params_{&params}, annee_{annee} {}

    std::size_t publics_seuls = 0;  ///< départs essayés avant l'ouverture du régime général
    std::size_t reportes = 0;       ///< droit ouvert, meilleure date après l'année

    [[nodiscard]] std::optional<Date> depart(PersonId p) {
        if (!essais_.candidat(p, annee_, params_->departure.age_examen)) {
            return std::nullopt;
        }
        if (essais_.gouverne(p, annee_)) {
            return essais_.depart_gouverne(*ctx_, p, annee_, params_->departure.delai_inaptes, kSeed, kRep0);
        }
        const Date limite = derniere_date(pop_->get<persons::BirthDate>()[p]);
        std::optional<Date> meilleur;
        double haute = 0.0;
        const auto examiner = [&](Date d) {
            const std::optional<double> u = valeur(p, d);
            if (u && (!meilleur || *u >= haute)) {
                meilleur = d;
                haute = *u;
            }
        };
        for (int m = 0; m < 12; ++m) {
            const Date d = first_of_month_plus(first_day_of(annee_), months{m});
            if (essais_.essayer(*ctx_, p, annee_, m).ouvert && essais_.situation_commencee(p, d) &&
                (d <= limite || !meilleur)) {
                examiner(d);
            }
        }
        if (!meilleur) {
            return std::nullopt;
        }
        for (Year y = annee_ + years{1}; first_day_of(y) <= limite; y += years{1}) {
            examiner(first_day_of(y));
        }
        if (year_of(*meilleur) != annee_) {
            ++reportes;
            return std::nullopt;
        }
        return meilleur;
    }

private:
    using Liquidation = legislation::PensionsLiquidees;

    [[nodiscard]] std::optional<Liquidation> liquider(const legislation::FaitsDroitsPropres& f,
                                                      const legislation::DepartEnRetraite& d) const {
        const auto r = legislation::liquider_droits_propres(*ctx_, f, std::span{&d, 1});
        return r.pensions[0].valide ? std::optional{r.pensions[0]} : std::nullopt;
    }

    /// Premier 1er du mois à partir de l'âge limite.
    [[nodiscard]] Date derniere_date(Date naissance) const {
        Date d = add_years(naissance, params_->departure.valeur.age_limite);
        while (year_month_day{d}.day() != day{1}) {
            d += days{1};
        }
        return d;
    }

    static void ajouter_rg(const Liquidation& l, Date effet, std::vector<Pension>& out) {
        out.push_back({effet, std::nullopt, static_cast<double>(l.rg.total.value())});
        if (l.agirc_arrco) {
            const auto total = static_cast<double>(l.agirc_arrco->montants.total.value());
            const legislation::CoefficientTemporaireAcquis& c = l.agirc_arrco->pension.temporaire;
            if (c.neutre()) {
                out.push_back({effet, std::nullopt, total});
            } else {
                out.push_back({effet, c.fin, total});
                out.push_back({c.fin, std::nullopt, total / (static_cast<double>(c.valeur.value()) / 1e5),
                               year_of(effet)});
            }
        }
    }

    [[nodiscard]] std::optional<std::vector<Pension>> pensions(PersonId p, Date d) {
        using namespace legislation;
        const PersonneDatee demande{p, d};
        const DroitsArretes droits{*ctx_, futur_.faits, year_of(d), std::span{&demande, 1}};
        const FaitsDroitsPropres& f = droits.faits();
        std::vector<DroitPensionFp> public_ouvert;
        REQUIRE(droits_publics(*ctx_, f.publics, std::span{&p, 1}, std::span{&d, 1}, public_ouvert).has_value());
        const bool publique = public_ouvert[0] == DroitPensionFp::Ouvert;
        const bool prive = !publique || affilie_au_rg(f.dr, f.droits_de[p]);
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        std::vector<Pension> out;

        CentiPoints points = droits.points_rafp(p);
        for (const DroitsFpId r : futur_.lignes_de[p]) {
            if (futur_.pop->get<droits_fp::Year>()[r] < year_of(d)) {
                points += futur_.pop->get<droits_fp::PointsRafp>()[r];
            }
        }
        Cents rente{0};
        LotOuverture age;
        age.ajouter(p, naissance, d);
        REQUIRE(age.executer(*ctx_).has_value());
        if (points > CentiPoints{0} && age.atteint(0)) {
            LotLiquidationRafp lot;
            lot.ajouter(p, naissance, d, d, points);
            REQUIRE(lot.executer(*ctx_).has_value());
            rente = lot.prestation(0).rente;
            LotServiceRafp service;
            service.ajouter(p, points, lot.prestation(0).majoration);
            REQUIRE(service.executer(*ctx_, year_of(d)).has_value());
            out.push_back({d, std::nullopt, static_cast<double>(service.rente(0).value())});
        }

        DepartEnRetraite tout{.person = p, .effet_public = std::nullopt, .effet_rg = std::nullopt};
        if (publique) {
            tout.effet_public = d;
        }
        if (prive) {
            tout.effet_rg = d;
            tout.rente_rafp = rente;
        }
        std::optional<Liquidation> l = liquider(f, tout);
        if (l) {
            if (l->publique) {
                out.push_back({d, std::nullopt, static_cast<double>(l->publique->montants.total.value())});
            }
            if (prive) {
                ajouter_rg(*l, d, out);
            }
            return out;
        }
        if (!publique || !prive) {
            return std::nullopt;
        }
        l = liquider(f, {.person = p, .effet_public = d, .effet_rg = std::nullopt});
        if (!l) {
            return std::nullopt;
        }
        ++publics_seuls;
        out.push_back({d, std::nullopt, static_cast<double>(l->publique->montants.total.value())});
        // Le régime général suit, au premier 1er janvier où il donne le taux plein, ou au dernier d'avant l'âge
        // limite, sur les droits du jour du départ.
        std::vector<std::optional<Date>> departs(futur_.n);
        departs[p.value()] = d;
        FaitsDroitsPropres parti = f;
        parti.publics.depart = ColumnView<const std::optional<Date>, PersonId>{std::span<const std::optional<Date>>{departs}};
        std::optional<std::pair<Date, Liquidation>> dernier;
        for (Year y = year_of(d) + years{1}; first_day_of(y) <= derniere_date(naissance); y += years{1}) {
            dernier.reset();
            if (const auto rg = liquider(parti, {.person = p, .effet_public = std::nullopt, .effet_rg = first_day_of(y),
                                                 .publique_servie = l->publique->montants})) {
                dernier.emplace(first_day_of(y), *rg);
                if (rg->rg.base == rg->rg.base_taux_plein) {
                    break;
                }
            }
        }
        if (dernier) {
            ajouter_rg(dernier->second, dernier->first, out);
        }
        return out;
    }

    [[nodiscard]] double revenu(PersonId p, Year y) const {
        const ValeurOptionParams& k = params_->departure.valeur;
        const EpisodeColumns& ep = futur_.faits.publics.ep;
        const BilanAnnuel b = bilan(ep, futur_.episodes_de[p], annee_civile(y));
        double total = 0.0;
        for (const Emploi e : {Emploi::Prive, Emploi::FpSedentaire, Emploi::FpActive}) {
            total += k.part_nette_salaire * static_cast<double>(b.salaire_de(e).value()) +
                     k.allocation_chomage *
                         static_cast<double>(chomage_apres_emploi(ep, futur_.episodes_de[p], e, annee_civile(y))
                                                 .salaire_reference.value());
        }
        return total / 12.0 * ctx_->indices->salaire(y) / ctx_->indices->prix(y);
    }

    [[nodiscard]] std::optional<double> valeur(PersonId p, Date d) {
        const std::optional<std::vector<Pension>> ps = pensions(p, d);
        if (!ps) {
            return std::nullopt;
        }
        const ValeurOptionParams& k = params_->departure.valeur;
        const Sex sexe = pop_->get<persons::Sex>()[p];
        const Date naissance = pop_->get<persons::BirthDate>()[p];
        const double kappa = preference_loisir(k, kSeed, kRep0, p, sexe);
        const double age = static_cast<double>((first_day_of(annee_) - naissance).count()) / 365.25;
        const double croissance = (1.0 - k.aversion) * std::log(1.0 + k.hausse_preference);
        double total = 0.0;
        double log_survie = 0.0;
        for (Year y = annee_; y < year_of(add_years(naissance, params_->mortality.omega)); y += years{1}) {
            const double taux = k.escompte + params_->mortality.annual_rate(
                                                 sexe, pop_->get<persons::Diploma>()[p], naissance, first_day_of(y));
            const double w = first_day_of(y) < d ? revenu(p, y) : 0.0;
            for (int m = 0; m < 12; ++m, log_survie -= taux / 12.0) {
                const Date mois = first_of_month_plus(first_day_of(y), months{m});
                if (mois < d) {
                    total += std::pow(w, 1.0 - k.aversion) * std::exp(log_survie) * (1.0 - std::exp(-taux / 12.0)) / taux;
                    continue;
                }
                double pension = 0.0;
                for (const Pension& x : *ps) {
                    if (x.debut <= mois && (!x.fin || mois < *x.fin)) {
                        pension += k.part_nette_pension * x.montant / ctx_->indices->prix(x.euros);
                    }
                }
                const double t = taux - croissance;
                const double ecoule = static_cast<double>((y - annee_).count()) + m / 12.0;
                total += std::pow(kappa * pension, 1.0 - k.aversion) *
                         std::exp(log_survie + croissance * (age + ecoule - 60.0)) * (1.0 - std::exp(-t / 12.0)) / t;
            }
        }
        return total;
    }

    const Population* pop_;
    EssaiNaif essais_;
    Faits futur_;
    const legislation::ContexteRg* ctx_;
    const EngineParams* params_;
    Year annee_;
};

}  // namespace

TEST_CASE("ValeurOption : le module égale un balayage naïf", "[fast][long][engine][omp]") {
    const legislation::ContexteRg& ctx = native_legislation();
    Population initiale = agents_avant_rejeu(kSeed, 60);
    // Des agents de catégorie active, dont le droit public s'ouvre à 57 ans, avec ou sans passage dans le privé.
    for (int i = 0; i < 160; ++i) {
        const PersonId p = add_person(initiale, add_household(initiale), ymd(1958 + i / 20, 1U + static_cast<unsigned>(i % 12), 9), std::nullopt,
                                      i % 2 == 0 ? Sex::Male : Sex::Female);
        const Date entree = ymd(1982 + i % 17, 9, 1);
        if (i % 4 != 0) {
            add_episode(initiale, p, ymd(1980, 1, 1), entree, EpisodeState::EmploymentPrivate, Cents{1'800'000});
        }
        add_episode(initiale, p, entree, std::nullopt, EpisodeState::EmploymentFpActive, Cents{2'600'000 + 8'000 * i});
    }
    // Des chômeurs indemnisés, dont l'allocation compte dans le revenu d'avant le départ.
    for (int i = 0; i < 40; ++i) {
        const PersonId p = add_person(initiale, add_household(initiale), ymd(1955 + i / 5, 1U + static_cast<unsigned>(i % 12), 9), std::nullopt,
                                      i % 2 == 0 ? Sex::Male : Sex::Female);
        const Date perte = ymd(2017 + i % 3, 7, 1);
        add_episode(initiale, p, ymd(1978 + i % 7, 1, 1), perte, EpisodeState::EmploymentPrivate, Cents{1'800'000 + 80'000 * i});
        add_episode(initiale, p, perte, std::nullopt, EpisodeState::UnemploymentCompensated, Cents{0});
    }
    auto rejouee = rejouer_droits(PopulationSansDeparts{std::move(initiale)}, ctx, EngineParams{}, kSeed, kRep0);
    REQUIRE(rejouee.has_value());
    const Population t0 = std::move(*rejouee);
    std::size_t partis = 0;
    std::size_t publics_seuls = 0;
    std::size_t reportes = 0;
    // 2020 : coefficients temporaires de l'Agirc-Arrco, carrières longues d'avant la réforme. 2024 : après elle.
    for (const Year annee : {2020y, 2024y}) {
        const Population presente = prolonger(t0, ctx, 2020y, annee - years{1});
        const Population future = prolonger(presente, ctx, annee, annee + years{15});
        EngineParams params;
        params.departure.module = DepartureModule::ValeurOption;
        for (const bool patients : {false, true}) {  // paramètres de référence ; loisir moins prisé, escompte faible
            if (patients) {
                params.departure.valeur.preference_mediane = {1.0, 1.0};
                params.departure.valeur.preference_premier_centile = {0.5, 0.5};
                params.departure.valeur.escompte = 0.03;
                params.departure.valeur.age_limite = years{69};
            }
            const Population plan = planifier(presente, params, ctx, annee);
            ChoixNaif naif{presente, future, ctx, params, annee};
            for (const PersonId p : presente.table<Persons>().row_ids()) {
                INFO("année " << static_cast<int>(annee) << ", patients " << patients << ", personne " << p.value());
                const std::optional<Date> attendu = naif.depart(p);
                CHECK(plan.get<persons::PlannedRetirement>()[p] == attendu);
                partis += attendu ? 1U : 0U;
            }
            publics_seuls += naif.publics_seuls;
            reportes += naif.reportes;
        }
    }
    CHECK(partis > 50);
    CHECK(publics_seuls > 10);
    CHECK(reportes > 50);
}

TEST_CASE("ValeurOption : la recherche bornée égale l'examen de toutes les dates", "[fast][long][engine][omp]") {
    // Les majorants de RechercheDepart sont mesurés, non démontrés : ce test les tient. 2023 et 2026 : la loi change
    // en cours d'année. Loisir plus ou moins prisé, escompte faible : des choix loin du premier mois possible.
    const legislation::ContexteRg& ctx = native_legislation();
    Population initiale = agents_avant_rejeu(kSeed, 1'200);
    // Des agents de catégorie active, que la réforme de septembre 2023 pénalise d'un mois au suivant : une durée
    // requise plus longue, à droit déjà ouvert.
    for (int i = 0; i < 400; ++i) {
        const PersonId p = add_person(initiale, add_household(initiale),
                                      ymd(1961 + i % 5, 9U + static_cast<unsigned>(i % 4), 2U + static_cast<unsigned>(i % 27)),
                                      std::nullopt, i % 2 == 0 ? Sex::Male : Sex::Female);
        const Date entree = ymd(1984 + i % 7, 1U + static_cast<unsigned>(i % 9), 1);
        if (i % 3 == 0) {
            add_episode(initiale, p, ymd(1981, 1, 1), entree, EpisodeState::EmploymentPrivate, Cents{1'800'000});
        }
        add_episode(initiale, p, entree, std::nullopt, EpisodeState::EmploymentFpActive, Cents{2'000'000 + 4'000 * i});
    }
    auto rejouee = rejouer_droits(PopulationSansDeparts{std::move(initiale)}, ctx, EngineParams{}, kSeed, kRep0);
    REQUIRE(rejouee.has_value());
    const Population t0 = std::move(*rejouee);
    std::size_t departs = 0;
    Population presente = t0;
    Year atteinte = 2020y;
    for (const Year annee : {2020y, 2023y, 2026y, 2031y}) {
        if (annee > atteinte) {
            presente = prolonger(std::move(presente), ctx, atteinte, annee - years{1});
            atteinte = annee;
        }
        for (const double escompte : {0.20, 0.03}) {
            INFO("année " << static_cast<int>(annee) << ", escompte " << escompte);
            EngineParams params;
            params.departure.module = DepartureModule::ValeurOption;
            params.departure.valeur.escompte = escompte;
            Population bornee = presente;
            Population complete = presente;
            const YearContext y{.year = annee - years{1}, .seed = kSeed};
            using V = View<ValeurOption::access>;
            ValeurOption{params.departure, params.mortality, ctx}.run(V{bornee}, y);
            ValeurOption{params.departure, params.mortality, ctx, ValeurOption::Recherche::Complete}.run(V{complete}, y);
            INFO(first_difference(bornee, complete));
            CHECK(first_difference(bornee, complete).empty());
            for (const auto& d : bornee.get<persons::PlannedRetirement>()) {
                departs += d ? 1U : 0U;
            }
        }
    }
    CHECK(departs > 500);
}

TEST_CASE("ValeurOption : effet au régime général le jour du départ s'il y est ouvert", "[fast][engine][effet_rg][omp]") {
    // Deux agents affiliés au régime général avant 1990, nés le 15 mars 1958, sans valeur donnée à l'attente.
    // Le sédentaire a 62 ans et toutes ses pensions s'ouvrent ce jour-là, décote comprise. L'actif part dès que
    // possible : sa pension du régime général attend l'âge légal, puis le taux plein.
    Population pop{2020y};
    const PersonId sedentaire = add_person(pop, add_household(pop), ymd(1958, 3, 15), std::nullopt, Sex::Male);
    add_episode(pop, sedentaire, ymd(1982, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, sedentaire, ymd(1990, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, Cents{2'000'000});
    const PersonId actif = add_person(pop, add_household(pop), ymd(1962, 12, 15), std::nullopt, Sex::Male);
    add_episode(pop, actif, ymd(1982, 1, 1), ymd(1990, 1, 1), EpisodeState::EmploymentPrivate, Cents{2'000'000});
    add_episode(pop, actif, ymd(1990, 1, 1), std::nullopt, EpisodeState::EmploymentFpActive, Cents{2'000'000});
    auto r = rejouer_droits(PopulationBeforeReplay{std::move(pop)}, native_legislation(), EngineParams{}, kSeed, kRep0);
    REQUIRE(r.has_value());
    const Population plan = planifier(*r, preference(1e6), native_legislation(), 2020y);
    const auto depart = plan.get<persons::PlannedRetirement>();
    const auto effet = plan.get<persons::PlannedEffetRg>();
    CHECK(depart[sedentaire] == ymd(2020, 4, 1));
    CHECK(effet[sedentaire] == ymd(2020, 4, 1));
    CHECK(depart[actif] == ymd(2020, 1, 1));  // 57 ans le 15 décembre 2019
    CHECK(effet[actif] == std::nullopt);
}

TEST_CASE("ValeurOption : aucun départ ne change avant l'annonce d'une réforme", "[fast][long][engine][omp]") {
    // Âge d'ouverture relevé de deux ans au 1er janvier 2028. Annoncée le 1er juillet 2025, la réforme n'est
    // connue qu'aux décisions du 31 décembre 2025 : les départs de 2020 à 2025 sont ceux du droit en vigueur.
    // Sans date d'annonce, elle en change dès les premières années.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{24};
    reforme.decalage_aod_effet_a_partir_du = ymd(2028, 1, 1);
    const NativeTestLegislation reformee{reforme};
    legislation::ContexteRg annoncee = reformee.context();
    annoncee.avant_annonce = &native_legislation();
    annoncee.annonce = ymd(2025, 7, 1);
    CHECK(&annoncee.connu_le(ymd(2025, 6, 30)) == &native_legislation());
    CHECK(&annoncee.connu_le(ymd(2025, 7, 1)) == &annoncee);

    EngineParams params;
    params.departure.module = DepartureModule::ValeurOption;
    params.departure.valeur.escompte = 0.03;  // assez patients pour regarder à plusieurs années
    const Population initiale = replayed_population(kSeed, 1'000, params);
    const auto departs = [&](const legislation::ContexteRg& ctx) {
        Population pop = initiale;
        REQUIRE(simulate(pop, make_annual_scheduler(params, ctx),
                         SimulationOptions{.seed = kSeed, .last_year = 2028y, .validate = ValidateEachYear::No})
                    .has_value());
        CHECK(pop.size<LegislationLog>() == 0);
        const auto d = pop.get<persons::DateDepart>();
        return std::vector<std::optional<Date>>(d.begin(), d.end());
    };
    const auto reference = departs(native_legislation());
    const auto avec_annonce = departs(annoncee);
    const auto connue = departs(reformee.context());
    REQUIRE(reference.size() == avec_annonce.size());
    /// Première année où deux trajectoires de départ diffèrent.
    const auto premier_ecart = [&](const std::vector<std::optional<Date>>& autre) {
        Year y = 9999y;
        for (std::size_t i = 0; i < reference.size(); ++i) {
            if (reference[i] != autre[i]) {
                y = std::min(y, year_of(std::min(reference[i].value_or(Date::max()), autre[i].value_or(Date::max()))));
            }
        }
        return y;
    };
    CHECK(premier_ecart(avec_annonce) == 2026y);
    CHECK(premier_ecart(connue) < 2026y);
}

TEST_CASE("ValeurOption : une réforme annoncée le jour de son effet ferme les départs déjà décidés", "[fast][engine][omp]") {
    // Née en mars 1958, pressée de partir : 1er avril 2020. Âge relevé de deux ans au 1er janvier 2020,
    // annoncé ce jour-là : le 31 décembre 2019, elle l'ignore encore ; son départ attend, rien n'échoue.
    legislation::ReformeRg reforme;
    reforme.decalage_age_ouverture_droits = months{24};
    reforme.decalage_aod_effet_a_partir_du = ymd(2020, 1, 1);
    const NativeTestLegislation reformee{reforme};
    legislation::ContexteRg annoncee = reformee.context();
    annoncee.avant_annonce = &native_legislation();
    annoncee.annonce = ymd(2020, 1, 1);
    const Population pop = salariee();
    CHECK(planifier(pop, preference(1e6), native_legislation(), 2020y).get<persons::PlannedRetirement>()[PersonId{0}] ==
          ymd(2020, 4, 1));
    CHECK(planifier(pop, preference(1e6), annoncee, 2020y).get<persons::PlannedRetirement>()[PersonId{0}] == std::nullopt);
}

TEST_CASE("ValeurOption : Catala et natif, 1 et 4 threads", "[fast][long][engine][omp]") {
    EngineParams params;
    params.departure.module = DepartureModule::ValeurOption;
    const Population pop = population_avec_agents(kSeed, 150);
    const int avant = omp_get_max_threads();
    omp_set_num_threads(1);
    const Population un = planifier(pop, params, native_legislation(), 2020y);
    omp_set_num_threads(4);
    const Population quatre = planifier(pop, params, native_legislation(), 2020y);
    const Population catala = planifier(pop, params, reference_legislation(), 2020y);
    omp_set_num_threads(avant);
    INFO(first_difference(un, quatre));
    CHECK(first_difference(un, quatre).empty());
    INFO(first_difference(un, catala));
    CHECK(first_difference(un, catala).empty());
}

TEST_CASE("ValeurOption : simulation 2020-2070, invariants, audit, 1 et 4 threads", "[slow][engine][omp]") {
    const NativeTestLegislation cor{{}, cor_hypotheses()};
    const legislation::ContexteRg& ctx = cor.context();
    EngineParams params;
    params.departure.module = DepartureModule::ValeurOption;
    const Population initiale = [&] {
        SyntheticParams sp;
        sp.households = slow_test_size(4'300);
        auto g = generate_synthetic_population(kSeed, sp);
        REQUIRE(g.has_value());
        auto r = rejouer_droits(std::move(*g), ctx, params, kSeed, kRep0);
        REQUIRE(r.has_value());
        return std::move(*r);
    }();
    const auto run = [&](int threads, ValidateEachYear validate, const legislation::ContexteRg* audit) {
        const int saved = omp_get_max_threads();
        omp_set_num_threads(threads);
        Population pop = initiale;
        const auto r = simulate(pop, make_annual_scheduler(params, ctx),
                                SimulationOptions{.seed = kSeed, .last_year = 2070y, .validate = validate, .audit = audit});
        omp_set_num_threads(saved);
        INFO((r ? std::string{"ok"} : describe(r.error().violations)));
        REQUIRE(r.has_value());
        return pop;
    };
    const Population pop = run(4, ValidateEachYear::Yes, &ctx);
    CHECK(pop.size<LegislationLog>() == 0);
    const Population one = run(1, ValidateEachYear::No, nullptr);
    INFO(first_difference(one, pop));
    CHECK(first_difference(one, pop).empty());

    // Âge de départ : jamais après le mois des 70 ans, si le droit était ouvert à temps ; loi étalée.
    std::array<std::size_t, 3> classes{};  // avant 64 ans, de 64 à 66, 67 et plus
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        const std::optional<Date> d = pop.get<persons::DateDepart>()[p];
        if (!d || *d < ymd(2021, 1, 1)) {
            continue;
        }
        const int age = age_on(pop.get<persons::BirthDate>()[p], *d);
        CHECK(age <= 70);
        ++classes[age < 64 ? 0 : age < 67 ? 1 : 2];
    }
    for (const std::size_t k : classes) {
        CHECK(k > 20);
    }
}

TEST_CASE("ValeurOption : contrôle des paramètres", "[fast][engine]") {
    const auto refus = [](auto&& modifier) {
        EngineParams p;
        modifier(p.departure.valeur);
        const auto r = check_params(p);
        return r ? std::string{} : std::string{r.error().field};
    };
    CHECK(refus([](ValeurOptionParams&) {}).empty());
    CHECK(refus([](ValeurOptionParams& k) { k.age_limite = years{54}; }) == "departure.valeur.age_limite");
    CHECK(refus([](ValeurOptionParams& k) { k.age_limite = years{500}; }) == "departure.valeur.age_limite");
    CHECK(refus([](ValeurOptionParams& k) { k.preference_mediane[1] = -1.0; }) == "departure.valeur.preference_mediane");
    CHECK(refus([](ValeurOptionParams& k) { k.preference_premier_centile[0] = 2.0; }) ==
          "departure.valeur.preference_premier_centile");
    CHECK(refus([](ValeurOptionParams& k) { k.preference_premier_centile[0] = 0.0; }) ==
          "departure.valeur.preference_premier_centile");
    CHECK(refus([](ValeurOptionParams& k) { k.hausse_preference = -0.1; }) == "departure.valeur.hausse_preference");
    CHECK(refus([](ValeurOptionParams& k) { k.escompte = -0.1; }) == "departure.valeur.escompte");
    CHECK(refus([](ValeurOptionParams& k) { k.aversion = 1.0; }) == "departure.valeur.aversion");
    CHECK(refus([](ValeurOptionParams& k) { k.part_nette_salaire = 1.1; }) == "departure.valeur.part_nette_salaire");
    CHECK(refus([](ValeurOptionParams& k) { k.part_nette_pension = -0.1; }) == "departure.valeur.part_nette_pension");
    CHECK(refus([](ValeurOptionParams& k) { k.allocation_chomage = 2.0; }) == "departure.valeur.allocation_chomage");
}
