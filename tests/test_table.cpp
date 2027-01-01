#include "microsim/calendar.hpp"
#include "microsim/population/population.hpp"
#include "microsim/population/schema.hpp"
#include "microsim/table/group_index.hpp"
#include "microsim/table/table.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

namespace {

using namespace microsim;
using namespace std::chrono;

// --- Garanties de compilation (SPEC.md § 11, plan de la tâche 3 § 2) --------

template <class T, class... Fs>
concept CanAppend = requires(T t, Fs... fs) { t.append(fs...); };

template <class T, class C>
concept HasColumn = requires(const T t) { t.template get<C>(); };

template <class V>
concept CanPushBack = requires(V v) { v.push_back(std::declval<typename V::value_type>()); };

template <class V>
concept CanResize = requires(V v) { v.resize(std::size_t{1}); };

template <class V, class I>
concept IndexableBy = requires(V v, I i) { v[i]; };

template <class V>
concept CanAssignElement = requires(V v, typename V::row_id r, typename V::value_type x) { v[r] = x; };

using FSex = Field<persons::Sex>;
using FDip = Field<persons::Diploma>;
using FBirth = Field<persons::BirthDate>;
using FDeath = Field<persons::DeathDate>;
using FHh = Field<persons::Household>;
using FPlan = Field<persons::PlannedRetirement>;
using FEffet = Field<persons::PlannedEffetRg>;
using FSearch = Field<persons::SearchSince>;
using FVersant = Field<persons::Versant>;
using FDebut = Field<persons::DebutActivite>;
using FAnticipe = Field<persons::DepartAnticipe>;
using FDepart = Field<persons::DateDepart>;
using FProgressive = Field<persons::PlannedProgressive>;
using FEffetSalaire = Field<persons::EffetSalaire>;
using FArrivee = Field<persons::Arrivee>;
using FRangAvpf = Field<persons::RangAvpf>;
using FInaptitude = Field<persons::Inaptitude>;
using FDebutInaptitude = Field<persons::DebutInaptitude>;

// Une ligne complète, dans n'importe quel ordre.
static_assert(CanAppend<PersonsTable, FSex, FDip, FBirth, FDeath, FHh, FPlan, FEffet, FSearch, FVersant, FAnticipe, FDebut, FDepart, FProgressive, FEffetSalaire, FArrivee, FRangAvpf, FInaptitude, FDebutInaptitude>);
static_assert(CanAppend<PersonsTable, FDebutInaptitude, FInaptitude, FRangAvpf, FArrivee, FDepart, FEffetSalaire, FProgressive, FHh, FPlan, FEffet, FSearch, FVersant, FAnticipe, FDebut, FBirth, FDeath, FSex, FDip>);
// Colonne manquante, en double, ou étrangère à la table : refusé.
static_assert(!CanAppend<PersonsTable, FSex, FDip, FBirth, FDeath, FHh>, "colonne manquante");
static_assert(!CanAppend<PersonsTable, FSex, FSex, FBirth, FDeath, FHh, FPlan, FEffet, FSearch>, "colonne en double");
static_assert(!CanAppend<PersonsTable, FSex, FDip, FBirth, FDeath, FPlan, FEffet, FSearch, Field<episodes::Person>>,
              "colonne d'une autre table");
static_assert(!CanAppend<PersonsTable, Sex, Diploma, Date, std::optional<Date>, HouseholdId, std::optional<Date>>,
              "valeurs nues, sans nom de colonne");
// Table sans colonne : on ajoute une ligne sans argument.
static_assert(CanAppend<HouseholdsTable>);

// Accès par type de colonne, seulement aux colonnes de la table.
static_assert(HasColumn<PersonsTable, persons::BirthDate>);
static_assert(!HasColumn<PersonsTable, episodes::Start>, "colonne absente de cette table");

// Les vues ont une longueur fixe : ni push_back ni resize.
using BirthView = decltype(std::declval<PersonsTable&>().get_mut<persons::BirthDate>());
using BirthConstView = decltype(std::declval<const PersonsTable&>().get<persons::BirthDate>());
static_assert(!CanPushBack<BirthView>);
static_assert(!CanResize<BirthView>);
static_assert(!CanPushBack<std::remove_cvref_t<decltype(std::declval<BirthView>().span())>>);
// Indexation par l'identifiant de la table seulement.
static_assert(IndexableBy<BirthView, PersonId>);
static_assert(!IndexableBy<BirthView, std::size_t>, "pas d'indice nu");
static_assert(!IndexableBy<BirthView, std::uint32_t>, "pas d'indice nu");
static_assert(!IndexableBy<BirthView, HouseholdId>, "pas d'identifiant d'une autre table");
// get() est en lecture seule, get_mut() en écriture.
static_assert(!CanAssignElement<BirthConstView>);
static_assert(CanAssignElement<BirthView>);

// Résolution des tables par étiquette et par type d'identifiant.
static_assert(std::is_same_v<table_t<Episodes>, EpisodesTable>);
static_assert(std::is_same_v<table_for<PersonId>, Persons>);
static_assert(std::is_same_v<table_for<HouseholdId>, Households>);

constexpr Date kDay = sys_days{2000y / January / 1};

PersonId add_person(PersonsTable& t, Date birth, HouseholdId hh) {
    return t.append(FSex{Sex::Female}, FDip{Diploma::Higher}, FBirth{birth}, FDeath{std::nullopt},
                    FHh{hh}, FPlan{std::nullopt}, FEffet{std::nullopt}, FSearch{std::nullopt}, FVersant{std::nullopt}, FDebut{std::nullopt}, FAnticipe{std::nullopt},
                    FDepart{std::nullopt}, FProgressive{std::nullopt}, FEffetSalaire{MilliLog{0}},
                    FArrivee{std::nullopt}, FRangAvpf{Taux{0}},
                    FInaptitude{Inaptitude::Aucune}, FDebutInaptitude{std::nullopt});
}

}  // namespace

TEST_CASE("Table : ajout de lignes et accès par type de colonne", "[fast][table]") {
    PersonsTable t;
    REQUIRE(t.empty());
    const PersonId a = add_person(t, kDay, HouseholdId{0});
    const PersonId b = t.append(FHh{HouseholdId{1}}, FDeath{kDay + days{10}}, FBirth{kDay - days{5}},
                                FSex{Sex::Male}, FDip{Diploma::None}, FPlan{std::nullopt}, FEffet{std::nullopt},
                                FSearch{std::nullopt}, FVersant{std::nullopt}, FDebut{std::nullopt}, FAnticipe{std::nullopt},
                                FDepart{std::nullopt}, FProgressive{std::nullopt}, FEffetSalaire{MilliLog{0}},
                    FArrivee{std::nullopt}, FRangAvpf{Taux{0}},
                    FInaptitude{Inaptitude::Aucune}, FDebutInaptitude{std::nullopt});
    REQUIRE(a == PersonId{0});
    REQUIRE(b == PersonId{1});
    REQUIRE(t.size() == 2);

    const auto births = t.get<persons::BirthDate>();
    REQUIRE(births.size() == 2);
    REQUIRE(births[a] == kDay);
    REQUIRE(births[b] == kDay - days{5});
    REQUIRE(t.get<persons::Sex>()[b] == Sex::Male);
    REQUIRE(t.get<persons::DeathDate>()[b] == kDay + days{10});

    t.get_mut<persons::Household>()[a] = HouseholdId{7};
    REQUIRE(t.get<persons::Household>()[a] == HouseholdId{7});

    std::vector<PersonId> ids;
    for (const PersonId p : t.row_ids()) {
        ids.push_back(p);
    }
    REQUIRE(ids == std::vector<PersonId>{a, b});
}

TEST_CASE("Table : beaucoup d'ajouts gardent toutes les colonnes alignées", "[fast][table]") {
    PersonsTable t;
    for (std::uint32_t i = 0; i < 1000; ++i) {
        add_person(t, kDay + days{i}, HouseholdId{i});
    }
    REQUIRE(t.size() == 1000);
    REQUIRE(t.get<persons::BirthDate>().size() == 1000);
    REQUIRE(t.get<persons::Household>().size() == 1000);
    REQUIRE(t.get<persons::BirthDate>()[PersonId{999}] == kDay + days{999});
    REQUIRE(t.get<persons::Household>()[PersonId{999}] == HouseholdId{999});

    HouseholdsTable h;
    REQUIRE(h.append() == HouseholdId{0});
    REQUIRE(h.append() == HouseholdId{1});
    REQUIRE(h.size() == 2);
}

TEST_CASE("Table : truncate garde les premières lignes de toutes les colonnes", "[fast][table]") {
    PersonsTable t;
    for (std::uint32_t i = 0; i < 100; ++i) {
        add_person(t, kDay + days{i}, HouseholdId{i});
    }
    t.truncate(40);
    REQUIRE(t.size() == 40);
    REQUIRE(t.get<persons::BirthDate>().size() == 40);
    REQUIRE(t.get<persons::Household>()[PersonId{39}] == HouseholdId{39});
    // La ligne suivante reprend l'identifiant libéré.
    REQUIRE(add_person(t, kDay, HouseholdId{7}) == PersonId{40});
    t.truncate(0);
    REQUIRE(t.empty());
}

TEST_CASE("Population : accès aux colonnes par type, quelle que soit la table", "[fast][table]") {
    Population pop{2020y};
    REQUIRE(pop.as_of() == sys_days{2020y / January / 1});
    const HouseholdId hh = pop.table<Households>().append();
    const PersonId p = add_person(pop.table<Persons>(), kDay, hh);
    pop.table<Episodes>().append(Field<episodes::Person>{p}, Field<episodes::Start>{add_years(kDay, years{20})},
                                 Field<episodes::End>{std::nullopt},
                                 Field<episodes::State>{EpisodeState::EmploymentPrivate},
                                 Field<episodes::Wage>{Cents{3'000'000}}, Field<episodes::Quotite>{kTempsPlein});
    REQUIRE(pop.size<Episodes>() == 1);
    REQUIRE(pop.get<episodes::Person>()[EpisodeId{0}] == p);
    pop.get_mut<episodes::Wage>()[EpisodeId{0}] = Cents{1};
    REQUIRE(pop.get<episodes::Wage>()[EpisodeId{0}] == Cents{1});
}

TEST_CASE("GroupIndex : identique à un regroupement naïf", "[fast][table]") {
    // Lignes d'unions aux partenaires arbitraires, invalides ou hors bornes compris.
    const bool ok = rc::check("group_by == regroupement naïf", [] {
        const auto n_keys = *rc::gen::inRange<std::uint32_t>(0, 12);
        const auto raw = *rc::gen::container<std::vector<std::pair<std::uint32_t, std::uint32_t>>>(
            rc::gen::pair(rc::gen::inRange<std::uint32_t>(0, 15), rc::gen::inRange<std::uint32_t>(0, 15)));

        UnionsTable t;
        const auto to_id = [](std::uint32_t v) { return v == 14 ? PersonId::invalid() : PersonId{v}; };
        for (const auto& [a, b] : raw) {
            t.append(Field<unions::PartnerA>{to_id(a)}, Field<unions::PartnerB>{to_id(b)},
                     Field<unions::Start>{kDay}, Field<unions::End>{std::nullopt},
                     Field<unions::EndReason>{UnionEndReason::Ongoing},
                     Field<unions::MarriageDate>{std::nullopt});
        }

        std::map<std::uint32_t, std::vector<UnionId>> naive;
        for (const UnionId u : t.row_ids()) {
            for (const PersonId k : {t.get<unions::PartnerA>()[u], t.get<unions::PartnerB>()[u]}) {
                if (k.is_valid() && k.value() < n_keys) {
                    naive[k.value()].push_back(u);
                }
            }
        }

        const auto index = group_by<unions::PartnerA, unions::PartnerB>(t, n_keys);
        RC_ASSERT(index.key_count() == std::size_t{n_keys});
        std::size_t total = 0;
        for (std::uint32_t k = 0; k < n_keys; ++k) {
            const auto group = index[PersonId{k}];
            const std::vector<UnionId> got(group.begin(), group.end());
            RC_ASSERT(got == naive[k]);
            total += got.size();
        }
        RC_ASSERT(index.entry_count() == total);
    });
    REQUIRE(ok);
}

TEST_CASE("GroupIndex : restreint à des clés retenues, mêmes groupes que l'index complet", "[fast][table]") {
    const bool ok = rc::check("from_keys(clés, retenues) == index complet sur les clés retenues", [] {
        const auto retenues = *rc::gen::container<std::vector<unsigned char>>(rc::gen::element<unsigned char>(0, 1));
        const auto raw = *rc::gen::container<std::vector<std::uint32_t>>(rc::gen::inRange<std::uint32_t>(0, 15));
        UnionsTable t;
        for (const std::uint32_t a : raw) {
            t.append(Field<unions::PartnerA>{a == 14 ? PersonId::invalid() : PersonId{a}},
                     Field<unions::PartnerB>{PersonId{0}}, Field<unions::Start>{kDay},
                     Field<unions::End>{std::nullopt}, Field<unions::EndReason>{UnionEndReason::Ongoing},
                     Field<unions::MarriageDate>{std::nullopt});
        }
        const UnionsTable& vue = t;
        using Index = GroupIndex<PersonId, UnionId>;
        const auto complet = Index::from_keys(vue.get<unions::PartnerA>(), retenues.size());
        const auto restreint = Index::from_keys(vue.get<unions::PartnerA>(), retenues);
        RC_ASSERT(restreint.key_count() == retenues.size());
        std::size_t total = 0;
        for (std::uint32_t k = 0; k < retenues.size(); ++k) {
            if (retenues[k] != 0) {
                const auto a = complet[PersonId{k}];
                const auto b = restreint[PersonId{k}];
                RC_ASSERT(std::vector<UnionId>(a.begin(), a.end()) == std::vector<UnionId>(b.begin(), b.end()));
                total += b.size();
            }
        }
        RC_ASSERT(restreint.entry_count() == total);

        // Limité à une plage de clés, même vide, même au-delà de la dernière.
        const auto premiere = *rc::gen::inRange<std::uint32_t>(0, 15);
        const auto n = *rc::gen::inRange<std::size_t>(0, 15);
        const auto tous = Index::from_keys(vue.get<unions::PartnerA>(), 30);
        const auto plage = Index::from_keys(vue.get<unions::PartnerA>(), PersonId{premiere}, n);
        RC_ASSERT(plage.key_count() == n);
        total = 0;
        for (std::uint32_t k = premiere; k < premiere + n; ++k) {
            const auto a = tous[PersonId{k}];
            const auto b = plage[PersonId{k}];
            RC_ASSERT(std::vector<UnionId>(a.begin(), a.end()) == std::vector<UnionId>(b.begin(), b.end()));
            total += b.size();
        }
        RC_ASSERT(plage.entry_count() == total);
    });
    REQUIRE(ok);
}
