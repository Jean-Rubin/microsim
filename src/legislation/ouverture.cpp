#include "microsim/legislation/ouverture.hpp"

#include "microsim/calendar.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace microsim::legislation {

void LotOuverture::clear() noexcept {
    legal_.clear();
    anticipe_.clear();
    rang_actif_.clear();
    longue_.clear();
    rang_longue_.clear();
}

void LotOuverture::ajouter(PersonId p, Date naissance, Date effet, std::optional<Date> debut_inaptitude) {
    legal_.ouvrir(p, naissance, effet, MajorationsEnfantsRg{}, {.debut = {}, .annee_2023 = {}, .debut_inaptitude = debut_inaptitude});
    legal_.fermer();
    rang_actif_.push_back(kAucun);
    rang_longue_.push_back(kAucun);
}

void LotOuverture::ajouter_agent(PersonId p, Date naissance, Date effet, Jours actifs,
                                 std::optional<Date> quinze_ans_actifs, std::optional<Date> debut_inaptitude) {
    ajouter(p, naissance, effet, debut_inaptitude);
    if (actifs > Jours{0}) {
        rang_actif_.back() = static_cast<std::uint32_t>(anticipe_.size());
        anticipe_.ajouter_sans_carriere(p, naissance, effet, actifs, quinze_ans_actifs);
    }
}

void LotOuverture::carriere_longue(const ContexteRg& ctx, Date naissance, Date effet, DebutAvant debut) {
    rang_longue_.back() = static_cast<std::uint32_t>(longue_.size());
    longue_.ouvrir(legal_.person(legal_.size() - 1), naissance, effet, MajorationsEnfantsRg{},
                   FaitsDepart{debut, std::nullopt});
    // Les barèmes commencent un an après les indices, dont ils lisent l'année précédente
    // (baremes_depuis_hypotheses).
    const Year premiere = std::max(year_of(naissance), ctx.indices->premiere() + std::chrono::years{1});
    for (Year y = premiere; y <= year_of(effet); y += std::chrono::years{1}) {
        longue_.ligne(y, Cents{0}, Trimestres{4}, Trimestres{0});
    }
    longue_.fermer();
}

BatchResult LotOuverture::executer(const ContexteRg& ctx) {
    BatchResult r = legal_.executer(ctx);
    for (const BatchResult& a : {anticipe_.executer(ctx), longue_.executer(ctx)}) {
        if (a) {
            continue;
        }
        if (r) {
            r = a;
        } else {
            r.error().insert(r.error().end(), a.error().begin(), a.error().end());
        }
    }
    return r;
}

}  // namespace microsim::legislation
