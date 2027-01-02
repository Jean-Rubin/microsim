#include "microsim/population/duplication.hpp"

#include <algorithm>
#include <cassert>
#include <concepts>
#include <numeric>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

namespace microsim {

namespace {

/// Ensembles disjoints ; la racine d'un ensemble est son plus petit élément.
class Ensembles {
public:
    explicit Ensembles(std::size_t n) : parent_(n) { std::iota(parent_.begin(), parent_.end(), std::uint32_t{0}); }

    std::uint32_t racine(std::uint32_t x) noexcept {
        while (parent_[x] != x) {
            parent_[x] = parent_[parent_[x]];
            x = parent_[x];
        }
        return x;
    }
    void unir(std::uint32_t a, std::uint32_t b) noexcept {
        const std::uint32_t ra = racine(a);
        const std::uint32_t rb = racine(b);
        parent_[std::max(ra, rb)] = std::min(ra, rb);
    }

private:
    std::vector<std::uint32_t> parent_;
};

template <class T>
inline constexpr bool kEstId = false;
template <class Tag, class Rep>
inline constexpr bool kEstId<Id<Tag, Rep>> = true;
template <class T>
inline constexpr bool kEstId<std::optional<T>> = kEstId<T>;

/// Première colonne qui désigne une personne : tout ce que porte la ligne est dans le foyer de celle-ci.
template <class... Cols>
struct PremierePersonne {
    using type = void;
};
template <class C, class... Reste>
struct PremierePersonne<C, Reste...> {
    using type = std::conditional_t<std::same_as<typename C::value_type, PersonId>, C,
                                    typename PremierePersonne<Reste...>::type>;
};

/// Identifiants d'une copie, par identifiant d'origine ; valides pour les seuls foyers copiés.
struct Renumerotation {
    std::vector<PersonId> personnes;
    std::vector<HouseholdId> menages;

    template <class V>
    [[nodiscard]] V operator()(const V& v) const noexcept {
        if constexpr (std::same_as<V, PersonId>) {
            assert(personnes[v.value()].is_valid() && "lien entre deux foyers d'origine");
            return personnes[v.value()];
        } else if constexpr (std::same_as<V, HouseholdId>) {
            assert(menages[v.value()].is_valid() && "ménage partagé par deux foyers d'origine");
            return menages[v.value()];
        } else {
            static_assert(!kEstId<V>, "référence vers une table que la duplication ne renumérote pas");
            return v;
        }
    }
};

template <class Table>
struct Copieur;

template <class Tag, class... Cols>
struct Copieur<Table<Tag, Cols...>> {
    using Personne = typename PremierePersonne<Cols...>::type;

    /// Foyer de chaque ligne ; invalide pour un ménage sans personne, que rien ne désigne.
    static std::vector<FoyerId> foyers_des_lignes(const Population& pop, const FoyersOrigine& foyers) {
        if constexpr (std::same_as<Tag, Persons>) {
            return foyers.de;
        } else if constexpr (std::same_as<Tag, Households>) {
            std::vector<FoyerId> out(pop.size<Households>());
            const auto menage = pop.get<persons::Household>();
            for (const PersonId p : pop.table<Persons>().row_ids()) {
                out[menage[p].value()] = foyers.de[p.value()];
            }
            return out;
        } else {
            static_assert(!std::is_void_v<Personne>, "table d'état sans personne");
            std::vector<FoyerId> out;
            out.reserve(pop.size<Tag>());
            for (const PersonId p : pop.get<Personne>()) {
                out.push_back(foyers.de[p.value()]);
            }
            return out;
        }
    }

    // Households n'a aucune colonne : les paramètres n'y servent pas.
    static void copier([[maybe_unused]] const Table<Tag, Cols...>& de, Table<Tag, Cols...>& vers,
                       [[maybe_unused]] typename Tag::row_id r, [[maybe_unused]] const Renumerotation& nouveau) {
        vers.append(Field<Cols>{nouveau(de.template get<Cols>()[r])}...);
    }
};

/// Lignes d'une table à recopier, avec leur foyer. À chaque tour, seules restent celles dont le foyer a
/// encore une copie à faire.
template <class T>
struct Restantes {
    using row_id = typename T::row_id;
    std::vector<std::pair<row_id, FoyerId>> lignes;

    Restantes(const Population& pop, const FoyersOrigine& foyers) {
        const auto foyer = Copieur<T>::foyers_des_lignes(pop, foyers);
        lignes.reserve(foyer.size());
        for (std::size_t r = 0; r < foyer.size(); ++r) {
            if (foyer[r].is_valid()) {
                lignes.emplace_back(row_id{static_cast<typename row_id::rep>(r)}, foyer[r]);
            }
        }
    }
    void retirer_finies(std::span<const std::uint32_t> copies, std::uint32_t k) {
        std::erase_if(lignes, [&](const auto& l) { return copies[l.second.value()] <= k; });
    }
    [[nodiscard]] std::size_t total(std::span<const std::uint32_t> copies) const {
        std::size_t n = 0;
        for (const auto& [ligne, foyer] : lignes) {
            n += copies[foyer.value()];
        }
        return n;
    }
};

/// Numéros de la copie k des personnes ou des ménages, à la suite des lignes déjà écrites.
template <class T, class IdT>
void numeroter(const Restantes<T>& restantes, std::size_t deja, std::vector<IdT>& nouveau) {
    std::ranges::fill(nouveau, IdT{});
    for (const auto& [ligne, foyer] : restantes.lignes) {
        nouveau[ligne.value()] = IdT{static_cast<typename IdT::rep>(deja++)};
    }
}

template <class... Ts>
Population dupliquer_tables(const Population& pop, const FoyersOrigine& foyers, std::span<const std::uint32_t> copies,
                            TypeList<Ts...>) {
    Population out{pop.first_unsimulated_year()};
    std::tuple<Restantes<Ts>...> restantes{Restantes<Ts>{pop, foyers}...};
    (out.table<typename Ts::tag>().reserve(std::get<Restantes<Ts>>(restantes).total(copies)), ...);
    Renumerotation nouveau{.personnes = std::vector<PersonId>(pop.size<Persons>()),
                           .menages = std::vector<HouseholdId>(pop.size<Households>())};
    const std::uint32_t n_max = copies.empty() ? 0U : *std::ranges::max_element(copies);
    for (std::uint32_t k = 0; k < n_max; ++k) {
        (std::get<Restantes<Ts>>(restantes).retirer_finies(copies, k), ...);
        numeroter(std::get<Restantes<PersonsTable>>(restantes), out.size<Persons>(), nouveau.personnes);
        numeroter(std::get<Restantes<HouseholdsTable>>(restantes), out.size<Households>(), nouveau.menages);
        (
            [&] {
                using Tag = typename Ts::tag;
                for (const auto& [ligne, foyer] : std::get<Restantes<Ts>>(restantes).lignes) {
                    Copieur<Ts>::copier(pop.table<Tag>(), out.table<Tag>(), ligne, nouveau);
                }
            }(),
            ...);
    }
    return out;
}

}  // namespace

FoyersOrigine foyers_d_origine(const Population& pop) {
    const std::size_t n = pop.size<Persons>();
    Ensembles liens{n};
    const auto relier = [&](auto a, auto b) {
        for (std::size_t r = 0; r < a.size(); ++r) {
            liens.unir(a.span()[r].value(), b.span()[r].value());
        }
    };
    relier(pop.get<unions::PartnerA>(), pop.get<unions::PartnerB>());
    relier(pop.get<filiations::Parent>(), pop.get<filiations::Child>());
    relier(pop.get<pensions::Person>(), pop.get<pensions::Origin>());
    relier(pop.get<droits_reversion::Person>(), pop.get<droits_reversion::Origin>());
    // Un ménage relie ses membres à la première personne qu'on y rencontre.
    std::vector<PersonId> premier(pop.size<Households>());
    const auto menage = pop.get<persons::Household>();
    for (const PersonId p : pop.table<Persons>().row_ids()) {
        PersonId& q = premier[menage[p].value()];
        if (!q.is_valid()) {
            q = p;
        }
        liens.unir(q.value(), p.value());
    }

    FoyersOrigine out;
    out.de.resize(n);
    for (std::uint32_t p = 0; p < n; ++p) {
        const std::uint32_t racine = liens.racine(p);  // la plus petite : son foyer est déjà numéroté
        out.de[p] = racine == p ? FoyerId{static_cast<FoyerId::rep>(out.nombre++)} : out.de[racine];
    }
    return out;
}

PopulationPasseRejoue dupliquer(PopulationPasseRejoue&& passe, const FoyersOrigine& foyers,
                                std::span<const std::uint32_t> copies) {
    const Population pop = std::move(passe).into_population();
    assert(foyers.de.size() == pop.size<Persons>() && copies.size() == foyers.nombre);
    assert(pop.size<AlignmentLog>() == 0 && pop.size<LegislationLog>() == 0 && pop.size<MatchingLog>() == 0);
    return PopulationPasseRejoue{dupliquer_tables(pop, foyers, copies, StateTables{})};
}

}  // namespace microsim
