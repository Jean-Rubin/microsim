#include "microsim/legislation/module_aspa.hpp"

#include "microsim/calendar.hpp"
#include "microsim/engine/bilan.hpp"
#include "microsim/legislation/aspa.hpp"
#include "microsim/legislation/cumul.hpp"
#include "microsim/table/group_index.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace microsim::legislation {

void AllocationsAspa::run(View<access> v, const YearContext& yctx) const noexcept {
    const Year t = yctx.year;
    const Date calcul = first_day_of(t + std::chrono::years{1});
    const auto birth = v.read<persons::BirthDate>();
    const auto death = v.read<persons::DeathDate>();
    const auto voie = v.read<persons::DepartAnticipe>();
    const auto depart = v.read<persons::DateDepart>();
    const std::size_t n = birth.size();

    // Partenaire de chacun le jour du calcul. Une union s'éteint au décès d'un de ses
    // membres : un partenaire est donc vivant.
    std::vector<PersonId> partenaire(n, PersonId::invalid());
    for (const UnionId u : v.rows<Unions>()) {
        const std::optional<Date> fin = v.read<unions::End>()[u];
        if (v.read<unions::Start>()[u] < calcul && (!fin || *fin > calcul)) {
            const PersonId a = v.read<unions::PartnerA>()[u];
            const PersonId b = v.read<unions::PartnerB>()[u];
            partenaire[a.value()] = b;
            partenaire[b.value()] = a;
        }
    }

    // Foyers examinés, désignés par leur membre de plus petit identifiant.
    std::vector<PersonId> foyers;
    std::vector<unsigned char> membres(n, 0);
    for (const PersonId p : v.rows<Persons>()) {
        const PersonId q = partenaire[p.value()];
        if (!vivant_le(death[p], calcul) || (q.is_valid() && q < p) ||
            !(age_examen_aspa(birth[p], calcul) || (q.is_valid() && age_examen_aspa(birth[q], calcul)))) {
            continue;
        }
        foyers.push_back(p);
        membres[p.value()] = 1;
        if (q.is_valid()) {
            membres[q.value()] = 1;
        }
    }

    // Une pension suspendue compte pour zéro dès le premier du mois qui suit (R. 815-42, al. 2 CSS).
    std::vector<unsigned char> suspendue(n, 0);
    for (const ReductionCumulId r : v.rows<ReductionsCumul>()) {
        if (v.read<reductions_cumul::Year>()[r] == t &&
            v.read<reductions_cumul::MoisSuspendus>()[r].contient(std::chrono::December)) {
            suspendue[v.read<reductions_cumul::Person>()[r].value()] = 1;
        }
    }
    std::vector<Cents> pensions(n, Cents{0});
    std::vector<std::optional<Date>> effet_rg(n);  // pension propre du régime général
    for (const PensionId r : v.rows<Pensions>()) {
        const std::size_t p = v.read<pensions::Person>()[r].value();
        if (v.read<pensions::Regime>()[r] == Regime::Rg && v.read<pensions::Kind>()[r] == PensionKind::DroitPropre) {
            effet_rg[p] = v.read<pensions::Start>()[r];
        }
        if (suspendue[p] == 0 || !pension_suspendable(v.read<pensions::Regime>()[r], v.read<pensions::Kind>()[r])) {
            pensions[p] += v.read<pensions::MonthlyAmount>()[r];
        }
    }
    const auto episodes_de = GroupIndex<PersonId, EpisodeId>::from_keys(v.read<episodes::Person>(), std::move(membres));
    const EpisodeColumns ep{v.read<episodes::Start>(), v.read<episodes::End>(), v.read<episodes::State>(),
                            v.read<episodes::Wage>(), v.read<episodes::Quotite>(),
                            SalarieColumns{ctx_->salaires, v.read<episodes::Person>(), v.read<persons::BirthDate>()}};
    const auto inaptitude = [&](PersonId p) {
        return effet_inaptitude(v.read<persons::DebutInaptitude>()[p], voie[p], effet_rg[p.value()]);
    };
    LotAspa lot{calcul};
    for (const PersonId p : foyers) {
        const PersonId q = partenaire[p.value()];
        FoyerAspa f{.person = p,
                    .partenaire = q,
                    .naissance = birth[p],
                    .naissance_partenaire = std::nullopt,
                    .carriere_longue = effet_carriere_longue(voie[p], depart[p]),
                    .carriere_longue_partenaire = std::nullopt,
                    .inaptitude = inaptitude(p),
                    .inaptitude_partenaire = std::nullopt,
                    .pensions = pensions[p.value()],
                    .revenus_activite = revenus_activite_aspa(*ctx_, ep, episodes_de[p], t)};
        if (q.is_valid()) {
            f.naissance_partenaire = birth[q];
            f.carriere_longue_partenaire = effet_carriere_longue(voie[q], depart[q]);
            f.inaptitude_partenaire = inaptitude(q);
            f.pensions += pensions[q.value()];
            f.revenus_activite += revenus_activite_aspa(*ctx_, ep, episodes_de[q], t);
        }
        lot.ajouter(f);
    }

    std::vector<unsigned char> echec(n, 0);
    if (const BatchResult r = lot.executer(*ctx_, {yctx.seed, yctx.replication}); !r) {
        for (const LegislationFailure& f : r.error()) {
            if (f.person.is_valid() && f.person.value() < n) {
                echec[f.person.value()] = 1;
            } else {
                echec.assign(n, 1);
            }
            v.append<LegislationLog>(Field<legislation_log::Year>{t}, Field<legislation_log::Person>{f.person},
                                     Field<legislation_log::Call>{LegislationCall::Aspa},
                                     Field<legislation_log::Error>{f.error});
        }
    }

    // Montant dû à chacun ; absent : foyer en échec, allocation inchangée.
    std::vector<std::optional<Cents>> du(n, Cents{0});
    for (std::size_t i = 0; i < lot.size(); ++i) {
        const PersonId p = lot.person(i);
        const PersonId q = partenaire[p.value()];
        const bool ok = echec[p.value()] == 0;
        du[p.value()] = ok ? std::optional<Cents>{lot.allocation(i)} : std::nullopt;
        if (q.is_valid()) {
            du[q.value()] = ok ? std::optional<Cents>{lot.allocation_partenaire(i)} : std::nullopt;
        }
    }

    // Allocations en cours d'abord : un ajout peut déplacer les colonnes.
    std::vector<unsigned char> servie(n, 0);
    {
        const auto person = v.read<allocations::Person>();
        auto montant = v.write<allocations::MonthlyAmount>();
        auto fin = v.write<allocations::End>();
        for (const AllocationId r : v.rows<Allocations>()) {
            const PersonId p = person[r];
            const std::optional<Cents> m = du[p.value()];
            if (fin[r] || !vivant_le(death[p], calcul)) {
                continue;
            }
            servie[p.value()] = 1;
            if (m) {
                montant[r] = *m;
                fin[r] = *m > Cents{0} ? std::nullopt : std::optional<Date>{calcul};
            }
        }
    }
    const auto ouvrir = [&](PersonId p) {
        const std::optional<Cents> m = du[p.value()];
        if (servie[p.value()] == 0 && m && *m > Cents{0}) {
            v.append<Allocations>(Field<allocations::Person>{p}, Field<allocations::Start>{calcul},
                                  Field<allocations::End>{std::nullopt}, Field<allocations::MonthlyAmount>{*m});
        }
    };
    for (const PersonId p : foyers) {
        ouvrir(p);
        if (const PersonId q = partenaire[p.value()]; q.is_valid()) {
            ouvrir(q);
        }
    }
}

}  // namespace microsim::legislation
