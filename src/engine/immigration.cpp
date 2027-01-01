#include "microsim/engine/immigration.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/draws.hpp"
#include "microsim/population/inaptitude.hpp"
#include "microsim/population/rang_avpf.hpp"
#include "microsim/rng/philox.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace microsim {

namespace {

using std::chrono::days;
using std::chrono::years;

/// Un arrivant, avant son ajout aux tables. Son rang dans l'année est sa clé de tirage.
struct Arrivant {
    Sex sexe{};
    Date naissance;
    std::optional<std::size_t> partenaire{};  // rang d'un autre arrivant
    PersonId id = PersonId::invalid();
    HouseholdId menage = HouseholdId::invalid();
};

/// Date de l'intervalle [debut, fin), non vide, pour u dans ]0, 1[.
[[nodiscard]] Date date_uniforme(double u, Date debut, Date fin) noexcept {
    assert(debut < fin);
    const auto n = (fin - debut).count();
    const auto k = static_cast<days::rep>(u * static_cast<double>(n));
    return debut + days{std::min<days::rep>(k, n - 1)};
}

/// Élément de `v` pour u dans ]0, 1[.
[[nodiscard]] std::size_t au_hasard(double u, const std::vector<std::size_t>& v) noexcept {
    return v[std::min(static_cast<std::size_t>(u * static_cast<double>(v.size())), v.size() - 1)];
}

class Arrivees {
public:
    Arrivees(View<NetImmigration::access> v, const EngineParams& params, const ValidationBounds& bounds,
             const YearContext& ctx)
        : v_{v},
          lois_{params},
          p_{params.immigration},
          bounds_{bounds},
          annee_{ctx.year},
          arrivee_{first_day_of(ctx.year + years{1})},
          ctx_{ctx},
          cle_{ctx.seed, rng::StreamId::Immigration, ctx.year, ctx.replication} {}

    void run() {
        tirer_effectifs();
        if (arrivants_.empty()) {
            return;
        }
        former_couples();
        ajouter_adultes();
        ajouter_mineurs();
    }

private:
    [[nodiscard]] double tirage(std::size_t rang, std::uint8_t risque, std::uint8_t sous = 0) const noexcept {
        return rng::uniform(cle_, PersonId{static_cast<PersonId::rep>(rang)}, rng::EventRank{0},
                            draws::draw_index(risque, sous));
    }

    [[nodiscard]] bool a_l_age(Date naissance, years age) const noexcept {
        return add_years(naissance, age) <= arrivee_;
    }

    [[nodiscard]] bool majeur(const Arrivant& a) const noexcept { return a_l_age(a.naissance, bounds_.min_union_age); }

    /// Population simulée à T0, rapportée à celle de l'Insee.
    [[nodiscard]] double echelle() const {
        const Date t0 = first_day_of(p_.flux.t0());
        const auto naissance = v_.read<persons::BirthDate>();
        const auto deces = v_.read<persons::DeathDate>();
        const auto arrivee = v_.read<persons::Arrivee>();
        Count vivants{0};
        for (const PersonId p : v_.rows<Persons>()) {
            if (!arrivee[p] && naissance[p] <= t0 && (!deces[p] || *deces[p] > t0)) {
                vivants += Count{1};
            }
        }
        return static_cast<double>(vivants.value()) / p_.flux.population_t0();
    }

    /// Effectifs par sexe et âge, puis naissance de chacun.
    void tirer_effectifs() {
        const double k = echelle();
        const double u = tirage(0, draws::immigration::kVolume);
        const FluxMigratoires::Annee& flux = p_.flux.de(annee_);
        double cumul = 0.0;
        for (const Sex s : {Sex::Male, Sex::Female}) {
            for (std::size_t age = 0; age < FluxMigratoires::kAges; ++age) {
                cumul += k * flux[sex_index(s)][age];
                const Year ne = annee_ - years{static_cast<int>(age)};
                while (static_cast<double>(arrivants_.size()) + u < cumul) {
                    arrivants_.push_back(Arrivant{
                        .sexe = s,
                        .naissance = date_uniforme(tirage(arrivants_.size(), draws::immigration::kNaissance),
                                                   first_day_of(ne), first_day_of(ne + years{1}))});
                }
            }
        }
    }

    /// Hommes et femmes en couple, appariés entre arrivants du plus jeune au plus âgé.
    void former_couples() {
        std::array<std::vector<std::size_t>, 2> en_couple;
        for (std::size_t i = 0; i < arrivants_.size(); ++i) {
            const Arrivant& a = arrivants_[i];
            // Strictement majeur : l'union commence avant l'arrivée.
            if (add_years(a.naissance, bounds_.min_union_age) >= arrivee_) {
                continue;
            }
            const auto& e = p_.situation.de(a.sexe, age_on(a.naissance, arrivee_));
            if (tirage(i, draws::immigration::kCouple) * e.total() < e.en_couple()) {
                en_couple[sex_index(a.sexe)].push_back(i);
            }
        }
        for (auto& v : en_couple) {
            std::ranges::sort(v, [&](std::size_t i, std::size_t j) {
                return arrivants_[i].naissance != arrivants_[j].naissance
                           ? arrivants_[i].naissance > arrivants_[j].naissance
                           : i < j;
            });
        }
        const bool hommes_moins = en_couple[0].size() < en_couple[1].size();
        const auto& courte = en_couple[hommes_moins ? 0 : 1];
        const auto& longue = en_couple[hommes_moins ? 1 : 0];
        for (std::size_t k = 0; k < courte.size(); ++k) {
            // Rang de même quantile dans la liste longue : (k + 1/2) / |courte|, croissant strictement.
            const std::size_t i = courte[k];
            const std::size_t j = longue[(2 * k + 1) * longue.size() / (2 * courte.size())];
            const auto [jeune, vieux] = std::minmax(arrivants_[i].naissance, arrivants_[j].naissance,
                                                    [](Date x, Date y) { return x > y; });
            if (add_years(vieux, lois_.matching.max_age_gap) >= jeune) {
                arrivants_[i].partenaire = j;
                arrivants_[j].partenaire = i;
            }
        }
    }

    PersonId ajouter(std::size_t i, HouseholdId menage) {
        Arrivant& a = arrivants_[i];
        const auto& poids = a_l_age(a.naissance, p_.age_diplome)
                                ? p_.diplomes
                                : lois_.diplomes.de(a.sexe, static_cast<int>(year_of(a.naissance)));
        const MilliLog effet = lois_.salaire.effet(tirer_normale(tirage(i, draws::immigration::kEffetSalaire, 0),
                                                                 tirage(i, draws::immigration::kEffetSalaire, 1)));
        a.menage = menage;
        const Diploma diplome = tirer_diplome(poids, tirage(i, draws::immigration::kDiplome));
        const PersonId nouveau{static_cast<PersonId::rep>(v_.rows<Persons>().size())};
        // Les poids de leur génération, et non ceux des arrivants : la part des inaptes ne dépend que de la leur.
        const EtatInaptitude sante =
            tirer_inaptitude(lois_.labour.inaptitude, ctx_.seed, ctx_.replication, nouveau, a.sexe, diplome, a.naissance,
                             lois_.diplomes.de(a.sexe, static_cast<int>(year_of(a.naissance))));
        a.id = v_.append<Persons>(
            Field<persons::Sex>{a.sexe}, Field<persons::Diploma>{diplome},
            Field<persons::BirthDate>{a.naissance}, Field<persons::DeathDate>{std::nullopt},
            Field<persons::Household>{menage}, Field<persons::PlannedRetirement>{std::nullopt},
            Field<persons::PlannedEffetRg>{std::nullopt}, Field<persons::SearchSince>{std::nullopt},
            Field<persons::Versant>{std::nullopt}, Field<persons::DebutActivite>{std::nullopt},
            Field<persons::DepartAnticipe>{std::nullopt}, Field<persons::DateDepart>{std::nullopt},
            Field<persons::PlannedProgressive>{std::nullopt}, Field<persons::EffetSalaire>{effet},
            Field<persons::Arrivee>{arrivee_},
            Field<persons::RangAvpf>{tirer_rang_avpf(ctx_.seed, ctx_.replication, nouveau)},
            Field<persons::Inaptitude>{sante.etat}, Field<persons::DebutInaptitude>{sante.debut});
        // Avant l'âge d'entrée dans l'historique, Transitions l'ouvrira.
        if (a_l_age(a.naissance, lois_.history_start_age)) {
            EpisodeState etat = EpisodeState::Studies;
            Cents salaire{0};
            if (a_l_age(a.naissance, p_.age_fin_etudes)) {
                etat = EpisodeState::Inactivity;
                if (!a_l_age(a.naissance, p_.age_emploi_max) &&
                    tirage(i, draws::immigration::kEmploi) < p_.part_en_emploi[sex_index(a.sexe)]) {
                    etat = EpisodeState::EmploymentPrivate;
                    salaire = lois_.salaire.nouvel_emploi(a.sexe, diplome, effet, std::nullopt, etat,
                                                          tirer_normale(tirage(i, draws::immigration::kSalaire, 0),
                                                                        tirage(i, draws::immigration::kSalaire, 1)));
                }
            }
            v_.append<Episodes>(Field<episodes::Person>{a.id}, Field<episodes::Start>{arrivee_},
                                Field<episodes::End>{std::nullopt}, Field<episodes::State>{etat},
                                Field<episodes::Wage>{salaire}, Field<episodes::Quotite>{kTempsPlein});
        }
        return a.id;
    }

    void ajouter_adultes() {
        for (std::size_t i = 0; i < arrivants_.size(); ++i) {
            const Arrivant& a = arrivants_[i];
            if (!majeur(a) || a.id.is_valid()) {
                continue;
            }
            const HouseholdId menage = v_.append<Households>();
            ajouter(i, menage);
            if (!a.partenaire) {
                continue;
            }
            const std::size_t j = *a.partenaire;
            const Arrivant& b = arrivants_[j];
            ajouter(j, menage);
            const Date majorite =
                add_years(std::max(a.naissance, b.naissance), bounds_.min_union_age);
            const Date debut = date_uniforme(tirage(i, draws::immigration::kUnion), majorite, arrivee_);
            const auto& e = p_.situation.de(a.sexe, age_on(a.naissance, arrivee_));
            const bool maries = tirage(i, draws::immigration::kMariage) * e.en_couple() < e.maries;
            v_.append<Unions>(Field<unions::PartnerA>{a.id}, Field<unions::PartnerB>{b.id},
                              Field<unions::Start>{debut}, Field<unions::End>{std::nullopt},
                              Field<unions::EndReason>{UnionEndReason::Ongoing},
                              Field<unions::MarriageDate>{maries ? std::optional<Date>{debut} : std::nullopt});
        }
    }

    void lier(PersonId parent, PersonId enfant) {
        v_.append<Filiations>(Field<filiations::Parent>{parent}, Field<filiations::Child>{enfant},
                              Field<filiations::Upbringing>{Upbringing::Raised});
    }

    void ajouter_mineurs() {
        std::vector<std::size_t> parents;
        for (std::size_t i = 0; i < arrivants_.size(); ++i) {
            const Arrivant& a = arrivants_[i];
            if (majeur(a)) {
                continue;
            }
            // Une arrivante, à défaut un arrivant, d'un âge plausible à la naissance.
            const auto a_l_age_de = [&](Date parent, YearRange r) {
                return add_years(parent, r.min) <= a.naissance && a.naissance <= add_years(parent, r.max);
            };
            parents.clear();
            for (const Sex s : {Sex::Female, Sex::Male}) {
                for (std::size_t j = 0; j < arrivants_.size(); ++j) {
                    const Arrivant& b = arrivants_[j];
                    if (b.sexe == s && majeur(b) && a_l_age_de(b.naissance, p_.age_parent)) {
                        parents.push_back(j);
                    }
                }
                if (!parents.empty()) {
                    break;
                }
            }
            const double u = tirage(i, draws::immigration::kParent);
            if (parents.empty()) {
                ajouter(i, hote(u));
                continue;
            }
            const Arrivant& parent = arrivants_[au_hasard(u, parents)];
            const PersonId enfant = ajouter(i, parent.menage);
            lier(parent.id, enfant);
            if (parent.partenaire) {
                const Arrivant& autre = arrivants_[*parent.partenaire];
                if (a_l_age_de(autre.naissance, YearRange{bounds_.min_parent_gap, bounds_.max_parent_gap})) {
                    lier(autre.id, enfant);
                }
            }
        }
    }

    /// Ménage d'un habitant d'âge à élever un enfant ; à défaut, un nouveau ménage.
    [[nodiscard]] HouseholdId hote(double u) {
        if (!hotes_) {
            hotes_.emplace();
            const auto naissance = v_.read<persons::BirthDate>();
            const auto deces = v_.read<persons::DeathDate>();
            const auto arrivee = v_.read<persons::Arrivee>();
            for (const PersonId p : v_.rows<Persons>()) {
                if (!deces[p] && arrivee[p] != arrivee_ && a_l_age(naissance[p], p_.age_hote.min) &&
                    !a_l_age(naissance[p], p_.age_hote.max)) {
                    hotes_->push_back(p.value());
                }
            }
        }
        if (hotes_->empty()) {
            return v_.append<Households>();
        }
        return v_.read<persons::Household>()[PersonId{static_cast<PersonId::rep>(au_hasard(u, *hotes_))}];
    }

    View<NetImmigration::access> v_;
    const EngineParams& lois_;
    const ImmigrationParams& p_;
    const ValidationBounds& bounds_;
    Year annee_;
    Date arrivee_;
    const YearContext& ctx_;
    rng::StreamKey cle_;
    std::vector<Arrivant> arrivants_;
    std::optional<std::vector<std::size_t>> hotes_;  // numéros des personnes, à la première demande
};

}  // namespace

void NetImmigration::run(View<access> v, const YearContext& ctx) const noexcept {
    if (params_->immigration.flux.vide() || ctx.year < params_->immigration.flux.t0()) {
        return;
    }
    Arrivees{v, *params_, bounds_, ctx}.run();
}

}  // namespace microsim
