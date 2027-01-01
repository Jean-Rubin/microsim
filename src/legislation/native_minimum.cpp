// Tri natif avant le minimum contributif (legislation/regime_general/rg_minimum.catala_fr) : une pension avec
// décote, ou qui atteint déjà le montant majoré entier, n'a pas de complément, quelles que soient les durées.
// Les autres lignes, et toutes celles dont une entrée sort du domaine de la règle, vont à Catala.

#include "microsim/legislation/native_backend.hpp"

#include "batch_checks.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace microsim::legislation {
namespace {

using std::chrono::sys_days;
using std::chrono::year;

// Avant avril 2009, la surcote compte dans la pension comparée ; avant 2012, aucun plafond.
constexpr Date kRegleStable = sys_days{year{2012} / 1 / 1};

/// Assertions de MinimumRg : une ligne qui en viole une est une erreur, que Catala doit signaler.
bool dans_le_domaine(const MinimumRgIn& in, std::size_t i) noexcept {
    constexpr Cents kZero{0};
    return in.pension_base[i] >= kZero && (in.surcote.empty() || in.surcote[i] >= kZero) &&
           in.pension_complementaire[i] >= kZero && in.pension_publique[i] >= kZero &&
           in.pension_publique_base[i] >= kZero && in.surcote_publique[i] >= kZero &&
           in.complement_minimum_garanti[i] >= kZero && in.rente_additionnelle[i] >= kZero &&
           in.trimestres_decote[i] >= Trimestres{0} && in.duree_proratisation[i] > Trimestres{0} &&
           in.trimestres_cotises[i] >= Trimestres{0} && in.trimestres_cotises[i] <= in.duree_assurance[i] &&
           in.duree_tous_regimes[i] >= in.duree_assurance[i] &&
           in.trimestres_cotises_tous_regimes[i] >= in.trimestres_cotises[i] &&
           in.nombre_enfants_eus[i] >= NombreEnfants{0};
}

bool sans_complement(const MinimumRgIn& in, std::size_t i, const BaremesRg& b, const ReformeRg& reforme) {
    const Date effet = in.date_effet[i];
    if (effet < kRegleStable || !dans_le_domaine(in, i)) {
        return false;
    }
    const auto montants = minimum_en_vigueur(b.minimum_contributif, effet);
    const auto plafond = montant_en_vigueur(b.minimum_contributif_plafond, effet);
    if (!montants || !plafond || *plafond <= Cents{0} || montants->simple <= Cents{0} ||
        montants->majore < montants->simple) {
        return false;
    }
    if (in.trimestres_decote[i] > Trimestres{0}) {
        return true;
    }
    // Un levier qui change ces montants laisse la ligne à Catala.
    return !reforme.coefficient_minimum_simple && !reforme.coefficient_minimum_majore &&
           in.pension_base[i].value() >= (montants->majore.value() + 11) / 12;
}

MinimumRgIn partie(const MinimumRgIn& in, std::size_t debut, std::size_t n) {
    const auto s = [&](const auto& c) { return c.empty() ? c : c.subspan(debut, n); };
    return {.person = s(in.person),
            .date_effet = s(in.date_effet),
            .pension_base = s(in.pension_base),
            .pension_complementaire = s(in.pension_complementaire),
            .pension_publique = s(in.pension_publique),
            .pension_publique_base = s(in.pension_publique_base),
            .surcote_publique = s(in.surcote_publique),
            .complement_minimum_garanti = s(in.complement_minimum_garanti),
            .rente_additionnelle = s(in.rente_additionnelle),
            .trimestres_decote = s(in.trimestres_decote),
            .duree_assurance = s(in.duree_assurance),
            .duree_tous_regimes = s(in.duree_tous_regimes),
            .duree_proratisation = s(in.duree_proratisation),
            .trimestres_cotises = s(in.trimestres_cotises),
            .trimestres_cotises_tous_regimes = s(in.trimestres_cotises_tous_regimes),
            .nombre_enfants_eus = s(in.nombre_enfants_eus),
            .surcote = s(in.surcote)};
}

}  // namespace

BatchResult NativeBackend::minimum_rg(const MinimumRgIn& in, const MinimumRgOut& out) const {
    const std::size_t n = in.person.size();
    if (!detail::tailles_coherentes(in, out)) {
        return catala_.minimum_rg(in, out);
    }
    std::vector<LegislationFailure> echecs;
    // Suites de lignes que Catala doit calculer, dans leur ordre : celui des échecs.
    std::size_t debut = 0;
    const auto vider = [&](std::size_t fin) {
        if (debut < fin) {
            const BatchResult r = catala_.minimum_rg(partie(in, debut, fin - debut),
                                                     {.complement = out.complement.subspan(debut, fin - debut),
                                                      .complement_servi = out.complement_servi.subspan(debut, fin - debut)});
            if (!r) {
                echecs.insert(echecs.end(), r.error().begin(), r.error().end());
            }
        }
    };
    for (std::size_t i = 0; i < n; ++i) {
        if (sans_complement(in, i, baremes(), reforme())) {
            vider(i);
            out.complement[i] = Cents{0};
            out.complement_servi[i] = Cents{0};
            debut = i + 1;
        }
    }
    vider(n);
    if (!echecs.empty()) {
        return std::unexpected(std::move(echecs));
    }
    return {};
}

}  // namespace microsim::legislation
