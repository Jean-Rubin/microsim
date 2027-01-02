// Début d'activité natif (J4 bis, tâche 2) : double de `DebutActivite`
// (legislation/regime_general/rg_carriere_longue.catala_fr), qui en est la source. Mêmes sorties
// (tests/legislation/test_carriere_longue.cpp). La simulation l'appelle une fois par personne, et
// le rejeu de la population initiale pour chacun de ses membres.

#include "microsim/legislation/native_backend.hpp"

#include "batch_checks.hpp"
#include "regles_carriere_longue.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace microsim::legislation {

BatchResult NativeBackend::debut_activite(const DebutActiviteIn& in, const DebutActiviteOut& out) const {
    if (!detail::debut_activite_valide(in, out)) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    constexpr std::int64_t kTrimestresParAnnee = 4;
    const CarriereRg& c = in.carriere;
    for (std::size_t i = 0; i < in.person.size(); ++i) {
        const std::chrono::year_month_day naissance{in.date_naissance[i]};
        // D. 351-1-3 CSS : quatre trimestres suffisent à qui est né d'octobre à décembre.
        const std::int64_t exiges = naissance.month() >= std::chrono::October ? 4 : 5;
        std::optional<DebutAvant> debut;
        for (const DebutAvant d : detail::kDebutsActivite) {
            const Year fin = naissance.year() + std::chrono::years{static_cast<int>(d)};
            std::int64_t duree = 0;
            for (std::size_t k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
                if (c.annee[k] <= fin) {
                    duree += std::min(kTrimestresParAnnee, std::int64_t{c.trimestres_cotises[k].value()} +
                                                               c.trimestres_autres_regimes[k].value() +
                                                               c.avpf(k).value() + c.trimestres_assimiles[k].value());
                }
            }
            if (duree >= exiges) {
                debut = d;
                break;
            }
        }
        out.debut_activite[i] = debut;
    }
    return {};
}

}  // namespace microsim::legislation
