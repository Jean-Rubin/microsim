// Carrière effective au régime général (J4, tâche 5) : coordination avec la fonction
// publique, de la règle Catala à la pension liquidée.
//
//   - Cas types de legislation/fonction_publique/tests/test_fp_coordination.catala_fr, par
//     l'adaptateur C++ ;
//   - cas P1, P2, P3 et P11 de docs/sources-J4.md, § 9, par LotCarrieresRg puis
//     LotLiquidationRg : calculs à la main dans les cas 19, 20 et 24 de
//     legislation/regime_general/tests/test_rg_liquidation.catala_fr ;
//   - fusion des deux régimes, comparée à une définition naïve sur des carrières aléatoires ;
//   - une personne sans service public ne coûte aucun appel de plus.

#include "support/engine_support.hpp"
#include "support/population_gen.hpp"
#include "support/test_scale.hpp"

#include "microsim/legislation/carriere_effective.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/legislation/native_backend.hpp"
#include "microsim/rng/philox.hpp"
#include "microsim/table/group_index.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

using namespace microsim;
using namespace microsim::legislation;
using namespace microsim::testing;

constexpr Date date(int y, unsigned m, unsigned d) {
    return std::chrono::sys_days{std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d}};
}

constexpr Cents k30000{3'000'000};
constexpr Cents kPlafond{4'806'000};

/// Plafond de 48 060 € de 1975 à 2040 ; coefficients égaux à 1 pour les effets de 2026 à 2040.
BaremesRg baremes_unite() {
    BaremesRg b;
    for (int y = 1975; y <= 2040; ++y) {
        b.annuel.push_back(ValeursAnnuellesRg{Year{y}, kPlafond, Cents{1'202}});
        if (y >= 2026) {
            b.coefficients.push_back(
                TableCoefficientsRg{date(y, 1, 1), date(y, 12, 31), Year{1960},
                                    std::vector<Coefficient>(static_cast<std::size_t>(y - 1960), Coefficient{1000})});
        }
    }
    return b;
}

struct Ligne {
    Year annee;
    Cents spc;
    Trimestres cotises;
    Trimestres assimiles;
    Trimestres autres;
    Trimestres avpf{0};

    friend bool operator==(const Ligne&, const Ligne&) = default;
};

/// Backend natif qui retient les lignes de carrière liquidées et compte les appels de la
/// coordination.
struct Espion : NativeBackend {
    using NativeBackend::NativeBackend;
    mutable std::vector<Ligne> lignes;
    mutable std::vector<std::uint32_t> offsets;
    mutable std::vector<Trimestres> publics;
    mutable int coordination = 0;

    [[nodiscard]] BatchResult liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
        const CarriereRg& c = in.carriere;
        lignes.clear();
        for (std::size_t k = 0; k < c.annee.size(); ++k) {
            lignes.push_back({c.annee[k], c.salaire_porte_au_compte[k], c.trimestres_cotises[k],
                              c.trimestres_assimiles[k], c.trimestres_autres_regimes[k], c.avpf(k)});
        }
        offsets.assign(c.offsets.begin(), c.offsets.end());
        publics.assign(in.majorations_enfants_autres_regimes.begin(), in.majorations_enfants_autres_regimes.end());
        return NativeBackend::liquidation_rg(in, out);
    }
    [[nodiscard]] BatchResult droit_pension_fp(const DroitPensionFpIn& in, const DroitPensionFpOut& out) const {
        ++coordination;
        return NativeBackend::droit_pension_fp(in, out);
    }
    [[nodiscard]] BatchResult retablissement_rg(const RetablissementRgIn& in, const RetablissementRgOut& out) const {
        ++coordination;
        return NativeBackend::retablissement_rg(in, out);
    }
    [[nodiscard]] BatchResult enfants_fp(const EnfantsFpIn& in, const EnfantsFpOut& out) const {
        ++coordination;
        return NativeBackend::enfants_fp(in, out);
    }
};

/// Droits d'une population et vues qui les lisent.
class Droits {
public:
    explicit Droits(Population pop)
        : pop_{std::move(pop)},
          dr{pop_.get<droits_rg::Year>(), pop_.get<droits_rg::SalairePorteAuCompte>(),
             pop_.get<droits_rg::TrimestresCotises>(), pop_.get<droits_rg::TrimestresAssimiles>(), pop_.get<droits_rg::TrimestresAvpf>()},
          fp{pop_.get<droits_fp::Year>(), pop_.get<droits_fp::Traitement>(), pop_.get<droits_fp::JoursSedentaires>(),
             pop_.get<droits_fp::JoursActifs>(), pop_.get<droits_fp::Trimestres>(),
             pop_.get<droits_fp::TraitementTempsPlein>(), pop_.get<droits_fp::JoursLiquidables>()},
          familles{testing::familles(pop_)},
          rg_de_{group_by<droits_rg::Person>(pop_.table<DroitsRg>(), pop_.size<Persons>())},
          fp_de_{group_by<droits_fp::Person>(pop_.table<DroitsFp>(), pop_.size<Persons>())} {}
    Droits(const Droits&) = delete;
    Droits& operator=(const Droits&) = delete;

    [[nodiscard]] std::span<const DroitsRgId> rg_de(PersonId p) const { return rg_de_[p]; }
    [[nodiscard]] std::span<const DroitsFpId> fp_de(PersonId p) const { return fp_de_[p]; }

private:
    Population pop_;

public:
    DroitsRgColumns dr;
    DroitsFpColumns fp;
    FamillesRg familles;

private:
    GroupIndex<PersonId, DroitsRgId> rg_de_;
    GroupIndex<PersonId, DroitsFpId> fp_de_;
};

PersonId personne(Population& pop, Date naissance, Sex sexe = Sex::Female) {
    return add_person(pop, add_household(pop), naissance, std::nullopt, sexe);
}

void enfant(Population& pop, PersonId parent, Date naissance) {
    add_filiation(pop, parent, personne(pop, naissance));
}

/// Années pleines au régime général.
void prive(Population& pop, PersonId p, int debut, int fin, Cents salaire = k30000) {
    for (int y = debut; y <= fin; ++y) {
        add_droits_rg(pop, p, Year{y}, salaire, Trimestres{4}, Trimestres{0});
    }
}

/// Années de services, sédentaires.
void publique(Population& pop, PersonId p, int debut, int fin, int jours, std::int32_t trimestres,
              Cents traitement = k30000) {
    for (int y = debut; y <= fin; ++y) {
        add_droits_fp(pop, p, Year{y}, traitement, Jours{jours}, Jours{0}, Trimestres{trimestres});
    }
}

const macro::IndicesMacro& indices() {
    static const macro::IndicesMacro i{test_hypotheses(), Year{1900}, Year{2100}};
    return i;
}

template <class B>
ContexteRg contexte(const B& backend) {
    return ContexteRg{LegislationBackendRef{backend}, &indices(), test_parts_fp()};
}

/// Une personne, de ses droits à sa pension au régime général.
struct Resultat {
    SortDesServices sort;
    MajorationsEnfantsRg enfants;
    Trimestres duree;
    Trimestres duree_tous_regimes;
    Trimestres decote;
    Cents pension;
};

template <class B>
Resultat liquide(const B& backend, const Droits& d, PersonId p, Date naissance, Date effet,
                 std::optional<std::pair<Date, Date>> recrutement_et_effet_public) {
    const ContexteRg ctx = contexte(backend);
    LotCarrieresRg carrieres{d.familles, d.dr};
    carrieres.ouvrir(p, effet, d.rg_de(p));
    if (recrutement_et_effet_public) {
        const auto [recrutement, public_le] = *recrutement_et_effet_public;
        carrieres.services({recrutement, public_le, public_le}, d.fp, d.fp_de(p));
    }
    REQUIRE(carrieres.executer(ctx).has_value());
    LotLiquidationRg liq;
    liq.ouvrir(p, naissance, effet, carrieres.enfants(0));
    carrieres.verser(0, liq);
    liq.fermer();
    REQUIRE(liq.executer(ctx).has_value());
    CHECK(liq.duree_assurance(0) == carrieres.duree_rg(0));
    return {carrieres.sort_des_services(0), carrieres.enfants(0),     liq.duree_assurance(0),
            liq.duree_tous_regimes(0),      liq.trimestres_decote(0), liq.pension_mensuelle(0)};
}

}  // namespace

TEMPLATE_TEST_CASE("coordination FP : droit, rétablissement et enfants, cas types", "[fast][legislation]",
                   CatalaBackend, NativeBackend) {
    const TestType backend{baremes_unite()};
    SECTION("cas 1 : deux années de services, 730 jours") {
        const std::vector<Jours> jours{Jours{729}, Jours{730}, Jours{731}, Jours{547}, Jours{0}};
        const std::vector<PersonId> person{PersonId{1}, PersonId{2}, PersonId{3}, PersonId{4}, PersonId{5}};
        const std::vector<Date> radiation(5, date(2026, 9, 1));
        std::vector<DroitPensionFp> droit(5);
        REQUIRE(backend.droit_pension_fp({person, jours, radiation}, {droit}).has_value());
        using enum DroitPensionFp;
        CHECK(droit == std::vector<DroitPensionFp>{NonOuvert, Ouvert, Ouvert, NonOuvert, NonOuvert});
    }
    SECTION("radié avant 2011 : quinze années de services, 5 478 jours") {
        // Même cas 1 : les deux derniers sont l'agent de cinq ans, sans et avec retour en 2012.
        const std::vector<Jours> jours{Jours{730}, Jours{5'477}, Jours{5'478}, Jours{5'477},
                                       Jours{730}, Jours{729},   Jours{1'827}, Jours{1'887}};
        const Date en_2010 = date(2010, 12, 31);
        const Date en_2011 = date(2011, 1, 1);
        const std::vector<Date> radiation{en_2010, en_2010, en_2010, en_2011,
                                          en_2011, en_2011, date(2005, 1, 1), date(2012, 3, 1)};
        const std::vector<PersonId> person{PersonId{1}, PersonId{2}, PersonId{3}, PersonId{4},
                                           PersonId{5}, PersonId{6}, PersonId{7}, PersonId{8}};
        std::vector<DroitPensionFp> droit(8);
        REQUIRE(backend.droit_pension_fp({person, jours, radiation}, {droit}).has_value());
        using enum DroitPensionFp;
        CHECK(droit == std::vector<DroitPensionFp>{NonOuvert, NonOuvert, Ouvert, Ouvert, Ouvert, NonOuvert, NonOuvert,
                                                   Ouvert});
    }
    SECTION("rétablissement : le plafond est celui de chaque année") {
        // Plafonds fictifs de 40 000 € en 2024 et 45 000 € en 2025 ; 30 000 € au compte plus
        // 30 000 € de traitement : 40 000 € puis 45 000 €. 2050 n'a pas de barème.
        BaremesRg baremes;
        baremes.annuel.push_back(ValeursAnnuellesRg{Year{2024}, Cents{4'000'000}, Cents{1'165}});
        baremes.annuel.push_back(ValeursAnnuellesRg{Year{2025}, Cents{4'500'000}, Cents{1'188}});
        const TestType annuel{baremes};
        const std::vector<PersonId> person{PersonId{1}, PersonId{1}};
        const std::vector<Year> annee{Year{2024}, Year{2025}};
        const std::vector<Cents> montant(2, k30000);
        const std::vector<Trimestres> aucun(2, Trimestres{0});
        const std::vector<Trimestres> quatre(2, Trimestres{4});
        std::vector<Cents> s(2);
        std::vector<Trimestres> c(2);
        std::vector<Trimestres> a(2);
        REQUIRE(annuel.retablissement_rg({person, annee, montant, aucun, aucun, montant, quatre}, {s, c, a})
                    .has_value());
        CHECK(s == std::vector<Cents>{Cents{4'000'000}, Cents{4'500'000}});
        const std::vector<Year> sans_bareme{Year{2024}, Year{2050}};
        const BatchResult r =
            annuel.retablissement_rg({person, sans_bareme, montant, aucun, aucun, montant, quatre}, {s, c, a});
        REQUIRE_FALSE(r.has_value());
        REQUIRE(r.error().size() == 1);
        CHECK(r.error()[0].error == LegislationError::MissingBareme);
    }
    SECTION("cas 2 : rétablissement d'une année, ici au plafond de 48 060 €") {
        // Semestre du cas P3 ; année mixte, 20 000 + 30 000 € ramenés à 48 060 €, 4 + 3
        // trimestres ramenés à 4 ; chômage, 1 + 2 cotisés et une place pour les 3 assimilés ;
        // somme égale au plafond ; année sans plafond connu.
        const std::vector<PersonId> person{PersonId{1}, PersonId{2}, PersonId{3}, PersonId{4}, PersonId{5}};
        const std::vector<Year> annee{Year{1989}, Year{2025}, Year{2025}, Year{2025}, Year{1974}};
        const std::vector<Cents> spc{Cents{0}, Cents{2'000'000}, Cents{300'000}, Cents{1'806'000}, Cents{0}};
        const std::vector<Trimestres> cotises{Trimestres{0}, Trimestres{4}, Trimestres{1}, Trimestres{0},
                                              Trimestres{0}};
        const std::vector<Trimestres> assimiles{Trimestres{0}, Trimestres{0}, Trimestres{3}, Trimestres{0},
                                                Trimestres{0}};
        const std::vector<Cents> traitement{Cents{1'140'000}, k30000, Cents{1'200'000}, k30000, k30000};
        const std::vector<Trimestres> services{Trimestres{2}, Trimestres{3}, Trimestres{2}, Trimestres{4},
                                               Trimestres{4}};
        std::vector<Cents> s(5, Cents{-1});
        std::vector<Trimestres> c(5, Trimestres{-1});
        std::vector<Trimestres> a(5, Trimestres{-1});
        const BatchResult r =
            backend.retablissement_rg({person, annee, spc, cotises, assimiles, traitement, services}, {s, c, a});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error() == std::vector<LegislationFailure>{{PersonId{5}, LegislationError::MissingBareme}});
        CHECK(std::vector<Cents>(s.begin(), s.begin() + 4) ==
              std::vector<Cents>{Cents{1'140'000}, kPlafond, Cents{1'500'000}, kPlafond});
        CHECK(std::vector<Trimestres>(c.begin(), c.begin() + 4) ==
              std::vector<Trimestres>{Trimestres{2}, Trimestres{4}, Trimestres{3}, Trimestres{4}});
        CHECK(std::vector<Trimestres>(a.begin(), a.begin() + 4) ==
              std::vector<Trimestres>{Trimestres{0}, Trimestres{0}, Trimestres{1}, Trimestres{0}});
    }
    SECTION("rétablissement : les services passent avant l'AVPF, puis l'AVPF avant le chômage") {
        // Deux trimestres de services : 0 + 4 → 2 et 2 ; 1 + 2 + 1 → 3, 1 et 0 ; 2 + 1 + 1 → 4, 0 et 0.
        const std::vector<PersonId> person{PersonId{1}, PersonId{2}, PersonId{3}};
        const std::vector<Year> annee(3, Year{2025});
        const std::vector<Cents> spc(3, Cents{1'000'000});
        const std::vector<Trimestres> cotises{Trimestres{0}, Trimestres{1}, Trimestres{2}};
        const std::vector<Trimestres> assimiles{Trimestres{0}, Trimestres{1}, Trimestres{1}};
        const std::vector<Trimestres> avpf{Trimestres{4}, Trimestres{2}, Trimestres{1}};
        const std::vector<Trimestres> services(3, Trimestres{2});
        std::vector<Cents> s(3);
        std::vector<Trimestres> c(3), a(3), p(3);
        REQUIRE(backend.retablissement_rg({person, annee, spc, cotises, assimiles, spc, services, avpf}, {s, c, a, p})
                    .has_value());
        CHECK(s == std::vector<Cents>(3, Cents{2'000'000}));
        CHECK(c == std::vector<Trimestres>{Trimestres{2}, Trimestres{3}, Trimestres{4}});
        CHECK(p == std::vector<Trimestres>{Trimestres{2}, Trimestres{1}, Trimestres{0}});
        CHECK(a == std::vector<Trimestres>{Trimestres{0}, Trimestres{0}, Trimestres{0}});
    }
    SECTION("cas 3 à 5 : régime de chaque enfant") {
        struct Cas {
            Date effet;
            Date naissance;
            QualiteParent qualite;
            Date recrutement;
            Trimestres selon_rg;
            std::array<std::int32_t, 3> attendu;  ///< bonification, majoration, régime général
        };
        using enum QualiteParent;
        const Trimestres huit{8};
        const Date en_2000 = date(2000, 1, 1);
        const std::vector<Cas> cas{
            {date(2027, 1, 1), date(1995, 5, 10), Mere, en_2000, huit, {4, 0, 0}},
            {date(2027, 1, 1), date(2008, 5, 10), Mere, en_2000, huit, {1, 1, 0}},
            {date(2026, 9, 1), date(2003, 12, 31), Mere, en_2000, huit, {4, 0, 0}},
            {date(2026, 9, 1), date(2004, 1, 1), Mere, en_2000, huit, {1, 1, 0}},
            {date(2026, 8, 1), date(2004, 1, 1), Mere, en_2000, huit, {0, 2, 0}},
            {date(2045, 1, 1), date(2006, 5, 10), Mere, date(2010, 9, 1), huit, {0, 0, 8}},
            {date(2045, 1, 1), date(2010, 9, 1), Mere, date(2010, 9, 1), huit, {0, 0, 8}},
            {date(2045, 1, 1), date(2010, 9, 2), Mere, date(2010, 9, 1), huit, {1, 1, 0}},
            {date(2027, 1, 1), date(1995, 5, 10), Pere, date(1990, 1, 1), Trimestres{4}, {0, 0, 4}},
            {date(2027, 3, 1), date(2027, 3, 1), Mere, en_2000, huit, {0, 0, 8}},
            // Parents de même sexe : celle qui a accouché, et l'autre, qui garde sa moitié.
            {date(2045, 1, 1), date(2015, 1, 1), MereCoupleMemeSexe, en_2000, Trimestres{6}, {1, 1, 0}},
            {date(2045, 1, 1), date(2015, 1, 1), AutreParentMemeSexe, en_2000, Trimestres{2}, {0, 0, 2}}};
        std::vector<PersonId> person;
        std::vector<Date> effet;
        std::vector<Date> naissance;
        std::vector<QualiteParent> qualite;
        std::vector<Date> recrutement;
        std::vector<Trimestres> selon_rg;
        for (const Cas& c : cas) {
            person.push_back(PersonId{static_cast<PersonId::rep>(person.size())});
            effet.push_back(c.effet);
            naissance.push_back(c.naissance);
            qualite.push_back(c.qualite);
            recrutement.push_back(c.recrutement);
            selon_rg.push_back(c.selon_rg);
        }
        std::vector<Trimestres> bonification(cas.size());
        std::vector<Trimestres> majoration(cas.size());
        std::vector<Trimestres> rg(cas.size());
        REQUIRE(backend.enfants_fp({person, effet, naissance, qualite, recrutement, selon_rg},
                                   {bonification, majoration, rg})
                    .has_value());
        for (std::size_t i = 0; i < cas.size(); ++i) {
            INFO("cas " << i);
            CHECK(bonification[i] == Trimestres{cas[i].attendu[0]});
            CHECK(majoration[i] == Trimestres{cas[i].attendu[1]});
            CHECK(rg[i] == Trimestres{cas[i].attendu[2]});
        }
    }
    SECTION("lots mal formés") {
        const std::vector<PersonId> person{PersonId{1}};
        std::vector<DroitPensionFp> droit(1);
        std::vector<Cents> cents(1);
        std::vector<Trimestres> t(1);
        const std::vector<LegislationFailure> echec{{PersonId::invalid(), LegislationError::SizeMismatch}};
        const BatchResult a = backend.droit_pension_fp({person, std::vector<Jours>(1), {}}, {droit});
        const BatchResult b = backend.retablissement_rg({person, {}, {}, {}, {}, {}, {}}, {cents, t, t});
        const BatchResult c = backend.enfants_fp({person, {}, {}, {}, {}, {}}, {t, t, t});
        REQUIRE_FALSE((a.has_value() || b.has_value() || c.has_value()));
        CHECK(a.error() == echec);
        CHECK(b.error() == echec);
        CHECK(c.error() == echec);
    }
}

TEMPLATE_TEST_CASE("coordination FP : droit selon la radiation, comparé à la règle écrite à part", "[slow][legislation]",
                   CatalaBackend, NativeBackend) {
    // Deux ans, ou quinze pour qui est radié avant 2011 (EAD-076). La moitié des tirages est à un mois
    // du 1er janvier 2011, l'autre entre 1975 et 2046 ; de même pour les seuils de 730 et 5 478 jours.
    const TestType backend{baremes_unite()};
    const std::size_t n = slow_test_size(20'000);
    constexpr rng::StreamKey kCle{rng::Seed{2'011}, rng::StreamId::PopulationSynthetique, Year{2011}};
    std::vector<PersonId> person;
    std::vector<Jours> jours;
    std::vector<Date> radiation;
    std::vector<DroitPensionFp> attendu;
    std::size_t retablis = 0;  // deux ans de services, pas quinze, radiés avant 2011
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto u = [&](std::uint32_t rang) { return rng::uniform(kCle, PersonId{i}, rng::EventRank{rang}); };
        const auto entre = [](double x, int a, int b) { return a + static_cast<int>(x * (b - a + 1)); };
        const int pres = u(1) < 0.5 ? 730 : 5'478;
        const int j = u(0) < 0.5 ? pres + entre(u(2), -2, 2) : entre(u(2), 0, 16'000);
        const Date r = date(2011, 1, 1) + std::chrono::days{u(3) < 0.5 ? entre(u(4), -30, 30) : entre(u(4), -13'000, 13'000)};
        person.push_back(PersonId{i});
        jours.push_back(Jours{j});
        radiation.push_back(r);
        const bool ouvert = j >= 5'478 || (j >= 730 && year_of(r) >= Year{2011});
        attendu.push_back(ouvert ? DroitPensionFp::Ouvert : DroitPensionFp::NonOuvert);
        retablis += !ouvert && j >= 730 ? 1U : 0U;
    }
    std::vector<DroitPensionFp> droit(n);
    REQUIRE(backend.droit_pension_fp({person, jours, radiation}, {droit}).has_value());
    CHECK(droit == attendu);
    CHECK(retablis > n / 10);
}

TEMPLATE_TEST_CASE("carrière effective : polypensionnés P1 et P2", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes_unite()};
    SECTION("P1 : taux tous régimes, prorata au régime général") {
        const Date naissance = date(1963, 11, 20);
        Population pop{Year{2027}};
        const PersonId p = personne(pop, naissance, Sex::Male);
        prive(pop, p, 1983, 1993);
        publique(pop, p, 1994, 1994, 122, 1);
        publique(pop, p, 1995, 2025, 365, 4);
        publique(pop, p, 2026, 2026, 243, 3);
        const Droits d{std::move(pop)};
        const Date effet = date(2026, 9, 1);
        const Resultat r = liquide(backend, d, p, naissance, effet, std::pair{date(1994, 9, 1), effet});
        CHECK(r.sort == SortDesServices::PensionPublique);
        CHECK(r.duree == Trimestres{44});
        CHECK(r.duree_tous_regimes == Trimestres{172});
        CHECK(r.decote == Trimestres{0});
        CHECK(r.pension == Cents{32'353});
        // Sans ses services : 17 trimestres de décote.
        const Resultat sans = liquide(backend, d, p, naissance, effet, std::nullopt);
        CHECK(sans.sort == SortDesServices::Aucun);
        CHECK(sans.duree_tous_regimes == Trimestres{44});
        CHECK(sans.decote == Trimestres{17});
        CHECK(sans.pension == Cents{25'478});
    }
    SECTION("P2 : le régime général prend effet après la pension publique") {
        const Date naissance = date(1968, 12, 15);
        Population pop{Year{2036}};
        const PersonId p = personne(pop, naissance);
        prive(pop, p, 1987, 1990);
        publique(pop, p, 1991, 1991, 92, 1);
        publique(pop, p, 1992, 2029, 365, 4);
        publique(pop, p, 2030, 2030, 90, 1);
        const Droits d{std::move(pop)};
        const std::pair publiques{date(1991, 10, 1), date(2030, 4, 1)};
        const Resultat a_l_ouverture = liquide(backend, d, p, naissance, date(2032, 10, 1), publiques);
        CHECK(a_l_ouverture.duree == Trimestres{16});
        CHECK(a_l_ouverture.duree_tous_regimes == Trimestres{170});
        CHECK(a_l_ouverture.decote == Trimestres{2});
        CHECK(a_l_ouverture.pension == Cents{11'337});
        const Resultat a_67_ans = liquide(backend, d, p, naissance, date(2036, 1, 1), publiques);
        CHECK(a_67_ans.decote == Trimestres{0});
        CHECK(a_67_ans.pension == Cents{11'628});
    }
}

TEMPLATE_TEST_CASE("carrière effective : moins de deux ans de services (P3)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    // 30 000 € par an dont 24 % de primes : traitement de 22 800 € en 1988 et de 11 400 € au
    // premier semestre de 1989. 366 + 181 = 547 jours.
    const TestType backend{baremes_unite()};
    const Date naissance = date(1959, 9, 15);
    Population pop{Year{2027}};
    const PersonId p = personne(pop, naissance, Sex::Male);
    publique(pop, p, 1988, 1988, 366, 4, traitement_du_salaire(k30000, Taux{24'000}));
    publique(pop, p, 1989, 1989, 181, 2, traitement_du_salaire(Cents{1'500'000}, Taux{24'000}));
    prive(pop, p, 1990, 2012);
    const Droits d{std::move(pop)};
    const Date effet = date(2026, 10, 1);
    const Resultat r = liquide(backend, d, p, naissance, effet, std::pair{date(1988, 1, 1), effet});
    CHECK(r.sort == SortDesServices::Retablis);
    CHECK(r.duree == Trimestres{98});
    CHECK(r.duree_tous_regimes == Trimestres{98});
    CHECK(r.pension == Cents{70'830});
}

TEMPLATE_TEST_CASE("carrière effective : enfants d'une polypensionnée (P11)", "[fast][legislation]", CatalaBackend,
                   NativeBackend) {
    const TestType backend{baremes_unite()};
    const Date naissance = date(1964, 3, 15);
    Population pop{Year{2031}};
    const PersonId fonctionnaire = personne(pop, naissance);
    prive(pop, fonctionnaire, 1990, 1999);
    publique(pop, fonctionnaire, 2000, 2026, 365, 4);
    // Mêmes enfants, 18 mois de services seulement.
    const PersonId retablie = personne(pop, naissance);
    prive(pop, retablie, 1990, 1999);
    publique(pop, retablie, 2000, 2000, 366, 4);
    publique(pop, retablie, 2001, 2001, 181, 2);
    for (const PersonId p : {fonctionnaire, retablie}) {
        enfant(pop, p, date(1995, 5, 10));
        enfant(pop, p, date(2008, 5, 10));
    }
    // Recrutée après la naissance de 2008 : le régime général garde cet enfant.
    const PersonId recrutee_tard = personne(pop, naissance);
    publique(pop, recrutee_tard, 2010, 2026, 365, 4);
    enfant(pop, recrutee_tard, date(1995, 5, 10));
    enfant(pop, recrutee_tard, date(2008, 5, 10));
    // Pension publique en 2027, régime général en 2030 : l'enfant né entre les deux est au
    // régime général.
    const PersonId apres_depart = personne(pop, naissance);
    publique(pop, apres_depart, 2000, 2026, 365, 4);
    enfant(pop, apres_depart, date(2008, 5, 10));
    enfant(pop, apres_depart, date(2028, 5, 10));
    const Droits d{std::move(pop)};

    const Date effet = date(2027, 1, 1);
    const std::pair en_2000{date(2000, 1, 1), effet};
    const Resultat f = liquide(backend, d, fonctionnaire, naissance, effet, en_2000);
    CHECK(f.enfants == MajorationsEnfantsRg{Trimestres{0}, NombreEnfants{0}, NombreEnfants{2}, Trimestres{6}});
    CHECK(f.duree == Trimestres{40});
    CHECK(f.duree_tous_regimes == Trimestres{154});
    CHECK(f.decote == Trimestres{16});
    CHECK(f.pension == Cents{23'529});

    const Resultat r = liquide(backend, d, retablie, naissance, effet, en_2000);
    CHECK(r.sort == SortDesServices::Retablis);
    CHECK(r.enfants == MajorationsEnfantsRg{Trimestres{16}, NombreEnfants{2}, NombreEnfants{2}, Trimestres{0}});
    CHECK(r.duree == Trimestres{40 + 6 + 16});
    CHECK(r.duree_tous_regimes == Trimestres{62});

    const Resultat t = liquide(backend, d, recrutee_tard, naissance, effet, std::pair{date(2010, 1, 1), effet});
    CHECK(t.enfants == MajorationsEnfantsRg{Trimestres{8}, NombreEnfants{1}, NombreEnfants{2}, Trimestres{4}});

    const Resultat a = liquide(backend, d, apres_depart, naissance, date(2030, 1, 1), en_2000);
    CHECK(a.enfants == MajorationsEnfantsRg{Trimestres{8}, NombreEnfants{1}, NombreEnfants{2}, Trimestres{2}});

    // Majoration publique : enfants nés avant l'effet public, pas ce jour-là (EAD-043).
    for (const auto& [jour, eleves] : {std::pair{date(2028, 5, 10), 1}, std::pair{date(2028, 5, 11), 2}}) {
        LotCarrieresRg carriere{d.familles, d.dr};
        carriere.ouvrir(apres_depart, jour, d.rg_de(apres_depart));
        carriere.services({date(2000, 1, 1), jour, jour}, d.fp, d.fp_de(apres_depart));
        REQUIRE(carriere.executer(contexte(backend)).has_value());
        CHECK(carriere.faits_publics(0).eleves == NombreEnfants{eleves});
    }
}

TEST_CASE("carrière effective : début des services publics", "[fast][legislation]") {
    Population pop{Year{2020}};
    const PersonId p = personne(pop, date(1970, 1, 1));
    add_episode(pop, p, date(1990, 1, 1), date(1995, 3, 1), EpisodeState::EmploymentPrivate, k30000);
    add_episode(pop, p, date(1995, 3, 1), date(2000, 1, 1), EpisodeState::EmploymentFpActive, k30000);
    add_episode(pop, p, date(2000, 1, 1), std::nullopt, EpisodeState::EmploymentFpSedentaire, k30000);
    const PersonId q = personne(pop, date(1970, 1, 1));
    add_episode(pop, q, date(1990, 1, 1), std::nullopt, EpisodeState::EmploymentPrivate, k30000);
    const EpisodeColumns ep{pop.get<episodes::Start>(), pop.get<episodes::End>(), pop.get<episodes::State>(),
                            pop.get<episodes::Wage>(), pop.get<episodes::Quotite>()};
    const auto eps = group_by<episodes::Person>(pop.table<Episodes>(), pop.size<Persons>());
    CHECK(date_de_recrutement(ep, eps[p]) == date(1995, 3, 1));
    CHECK_FALSE(date_de_recrutement(ep, eps[q]).has_value());
}

TEST_CASE("carrière effective : sans service public, aucun appel de plus", "[fast][legislation]") {
    const Espion backend{baremes_unite()};
    const ContexteRg ctx = contexte(backend);
    const Date effet = date(2027, 1, 1);
    Population pop{Year{2027}};
    const PersonId p = personne(pop, date(1964, 3, 15));
    prive(pop, p, 1990, 1991);
    enfant(pop, p, date(1995, 5, 10));
    // Ses services existent, mais l'appelant ne les donne pas.
    publique(pop, p, 1992, 2000, 365, 4);
    const Droits d{std::move(pop)};
    LotCarrieresRg carrieres{d.familles, d.dr};
    LotLiquidationRg liq;
    for (int passe = 0; passe < 2; ++passe) {  // le lot se vide et se réutilise
        carrieres.clear();
        carrieres.ouvrir(p, effet, d.rg_de(p));
        carrieres.ligne_rg(Year{2027}, Cents{100}, Trimestres{1}, Trimestres{2});
        REQUIRE(carrieres.executer(ctx).has_value());
        liq.clear();
        liq.ouvrir(p, date(1964, 3, 15), effet, carrieres.enfants(0));
        carrieres.verser(0, liq);
        liq.fermer();
        REQUIRE(liq.executer(ctx).has_value());
        CHECK(backend.coordination == 0);
        CHECK(carrieres.size() == 1);
        CHECK(carrieres.sort_des_services(0) == SortDesServices::Aucun);
        CHECK(carrieres.enfants(0) == majorations_enfants(ctx, d.familles, p, effet));
        CHECK(carrieres.cotises_rg(0) == Trimestres{9});
        CHECK(carrieres.duree_rg(0) == Trimestres{9 + 2 + 8});
        CHECK((backend.lignes ==
               std::vector<Ligne>{{Year{1990}, k30000, Trimestres{4}, Trimestres{0}, Trimestres{0}},
                                  {Year{1991}, k30000, Trimestres{4}, Trimestres{0}, Trimestres{0}},
                                  {Year{2027}, Cents{100}, Trimestres{1}, Trimestres{2}, Trimestres{0}}}));
    }
}

TEST_CASE("carrière effective : un échec par personne, sans effet sur les autres", "[fast][legislation]") {
    const NativeBackend backend{baremes_unite()};
    const ContexteRg ctx = contexte(backend);
    const Date effet = date(2027, 1, 1);
    Population pop{Year{2027}};
    const PersonId sans_plafond = personne(pop, date(1950, 1, 1));
    publique(pop, sans_plafond, 1973, 1974, 180, 2);  // plafonds connus à partir de 1975
    const PersonId saine = personne(pop, date(1964, 1, 1));
    publique(pop, saine, 1990, 1990, 365, 4);
    const Droits d{std::move(pop)};
    LotCarrieresRg carrieres{d.familles, d.dr};
    for (const PersonId p : {sans_plafond, saine}) {
        carrieres.ouvrir(p, effet, d.rg_de(p));
        carrieres.services({date(1973, 1, 1), effet, effet}, d.fp, d.fp_de(p));
    }
    const BatchResult r = carrieres.executer(ctx);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::vector<LegislationFailure>{{sans_plafond, LegislationError::MissingBareme}});
    CHECK(carrieres.sort_des_services(1) == SortDesServices::Retablis);
    CHECK(carrieres.duree_rg(1) == Trimestres{4});
}

TEST_CASE("carrière effective : fusion des régimes, comparée à une définition naïve", "[fast][legislation]") {
    // Une à quatre personnes ; années du régime général et années de services tirées de
    // 1985 à 2026, souvent communes ; de 1 à 400 jours de services par an, pour que la durée
    // totale tombe de part et d'autre de 730 jours. La définition naïve suit les règles une
    // année à la fois, dans une table indexée par l'année.
    const Espion backend{baremes_unite()};
    const ContexteRg ctx = contexte(backend);
    const Date effet = date(2027, 1, 1);
    const Date naissance = date(1964, 3, 15);
    int retablis = 0;
    int pensionnes = 0;
    int communes = 0;
    const bool ok = rc::check("LotCarrieresRg = définition naïve", [&] {
        Population pop{Year{2027}};
        std::vector<PersonId> ps;
        std::vector<std::map<int, Ligne>> attendus;
        std::vector<bool> projetee;
        const int n = *rc::gen::inRange(1, 5);
        for (int i = 0; i < n; ++i) {
            const PersonId p = personne(pop, naissance);
            std::map<int, Ligne> rg;
            const int frequence_rg = *rc::gen::inRange(1, 6);
            const int frequence_fp = *rc::gen::inRange(1, 25);
            const auto une_ligne = [&](int y) {
                const std::int32_t cotises = *rc::gen::inRange<std::int32_t>(0, 5);
                const std::int32_t avpf =
                    *rc::gen::inRange(0, 3) == 0 ? *rc::gen::inRange<std::int32_t>(0, 5 - cotises) : 0;
                const std::int32_t assimiles = *rc::gen::inRange<std::int32_t>(0, 5 - cotises - avpf);
                rg[y] = Ligne{Year{y}, Cents{*rc::gen::inRange<std::int64_t>(0, kPlafond.value() + 1)},
                              Trimestres{cotises}, Trimestres{assimiles}, Trimestres{0}, Trimestres{avpf}};
            };
            struct Service {
                Cents traitement;
                Trimestres trimestres;
            };
            std::map<int, Service> fp;
            int jours = 0;
            for (int y = 1985; y <= 2025; ++y) {
                if (*rc::gen::inRange(0, frequence_rg) == 0) {
                    une_ligne(y);
                    const Ligne& l = rg[y];
                    add_droits_rg(pop, p, l.annee, l.spc, l.cotises, l.assimiles, l.avpf);
                }
                if (*rc::gen::inRange(0, frequence_fp) == 0) {
                    const int j = *rc::gen::inRange(1, 366);
                    const Service s{Cents{*rc::gen::inRange<std::int64_t>(0, 6'000'000)},
                                    Trimestres{std::min((j + 45) / 90, 4)}};
                    fp[y] = s;
                    jours += j;
                    const int actifs = *rc::gen::inRange(0, j + 1);
                    add_droits_fp(pop, p, Year{y}, s.traitement, Jours{j - actifs}, Jours{actifs}, s.trimestres);
                    communes += rg.contains(y) ? 1 : 0;
                }
            }
            projetee.push_back(*rc::gen::inRange(0, 2) == 0);
            if (projetee.back()) {
                une_ligne(2026);
            }
            std::map<int, Ligne> carriere = rg;
            for (const auto& [y, s] : fp) {
                Ligne& l = carriere.try_emplace(y, Ligne{Year{y}, Cents{0}, Trimestres{0}, Trimestres{0}, Trimestres{0}})
                               .first->second;
                if (jours >= 730) {
                    l.autres = s.trimestres;
                } else {
                    l.spc = std::min(l.spc + s.traitement, kPlafond);
                    l.cotises = std::min(l.cotises + s.trimestres, Trimestres{4});
                    l.avpf = std::min(l.avpf, Trimestres{4} - l.cotises);
                    l.assimiles = std::min(l.assimiles, Trimestres{4} - l.cotises - l.avpf);
                }
            }
            if (!fp.empty()) {
                ++(jours >= 730 ? pensionnes : retablis);
            }
            ps.push_back(p);
            attendus.push_back(std::move(carriere));
        }
        const Droits d{std::move(pop)};
        LotCarrieresRg carrieres{d.familles, d.dr};
        for (std::size_t i = 0; i < ps.size(); ++i) {
            carrieres.ouvrir(ps[i], effet, d.rg_de(ps[i]));
            if (projetee[i]) {
                const Ligne& l = attendus[i].at(2026);
                carrieres.ligne_rg(l.annee, l.spc, l.cotises, l.assimiles, l.avpf);
            }
            carrieres.services({date(1985, 1, 1), effet, effet}, d.fp, d.fp_de(ps[i]));
        }
        RC_ASSERT(carrieres.executer(ctx).has_value());
        LotLiquidationRg liq;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            liq.ouvrir(ps[i], naissance, effet, carrieres.enfants(i));
            carrieres.verser(i, liq);
            liq.fermer();
        }
        RC_ASSERT(liq.executer(ctx).has_value());
        for (std::size_t i = 0; i < ps.size(); ++i) {
            const std::vector<Ligne> lignes(backend.lignes.begin() + backend.offsets[i],
                                            backend.lignes.begin() + backend.offsets[i + 1]);
            std::vector<Ligne> attendu;
            Trimestres cotises{0};
            for (const auto& [y, l] : attendus[i]) {
                attendu.push_back(l);
                cotises += l.cotises;
            }
            RC_ASSERT(lignes.size() == attendu.size());
            RC_ASSERT(std::ranges::equal(lignes, attendu));
            RC_ASSERT(carrieres.duree_rg(i) == liq.duree_assurance(i));
            RC_ASSERT(carrieres.cotises_rg(i) == cotises);
        }
    });
    CHECK(ok);
    // Les trois situations se présentent.
    CHECK(retablis > 10);
    CHECK(pensionnes > 10);
    CHECK(communes > 10);
}

TEST_CASE("services actifs : le jour des quinze ans", "[fast][legislation][fonction_publique]") {
    // 5 478 jours : quinze années entières depuis le 1/1/1995 en font 5 479, dont quatre bissextiles.
    CumulActifs entiers;
    for (int y = 1995; y <= 2012; ++y) {
        CHECK(entiers.quinze_ans().has_value() == (y > 2009));
        entiers.ajouter(Year{y}, Jours{Year{y}.is_leap() ? 366 : 365});
    }
    CHECK(entiers.quinze_ans() == date(2009, 12, 30));
    CHECK(entiers.total() == Jours{6'575});
    // Exactement 5 478 jours à la fin de 2010 : le 31 décembre. Il en manque 100 au 1er janvier 2011 :
    // le centième jour, même si les services de l'année ont commencé plus tard.
    CumulActifs juste;
    juste.ajouter(Year{2009}, Jours{5'113});
    juste.ajouter(Year{2010}, Jours{365});
    CHECK(juste.quinze_ans() == date(2010, 12, 31));
    CumulActifs partiel;
    partiel.ajouter(Year{2010}, Jours{5'378});
    CHECK_FALSE(partiel.quinze_ans().has_value());
    partiel.ajouter(Year{2011}, Jours{150});
    CHECK(partiel.quinze_ans() == date(2011, 4, 10));
}
