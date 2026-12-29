#include "microsim/legislation/ouverture.hpp"

#include "microsim/calendar.hpp"

#include <utility>

namespace microsim::legislation {

void LotOuverture::clear() noexcept {
    legal_.clear();
    anticipe_.clear();
    rang_actif_.clear();
    longue_.clear();
    rang_longue_.clear();
}

void LotOuverture::ajouter(PersonId p, Date naissance, Date effet) {
    legal_.ouvrir(p, naissance, effet, MajorationsEnfantsRg{});
    legal_.fermer();
    rang_actif_.push_back(kAucun);
    rang_longue_.push_back(kAucun);
}

void LotOuverture::ajouter_agent(PersonId p, Date naissance, Date effet, Jours actifs,
                                 std::optional<Date> quinze_ans_actifs) {
    ajouter(p, naissance, effet);
    if (actifs > Jours{0}) {
        rang_actif_.back() = static_cast<std::uint32_t>(anticipe_.size());
        anticipe_.ajouter_sans_carriere(p, naissance, effet, actifs, quinze_ans_actifs);
    }
}

void LotOuverture::carriere_longue(Date naissance, Date effet, DebutAvant debut) {
    rang_longue_.back() = static_cast<std::uint32_t>(longue_.size());
    longue_.ouvrir(legal_.person(legal_.size() - 1), naissance, effet, MajorationsEnfantsRg{},
                   FaitsCarriereLongue{debut, std::nullopt});
    for (Year y = year_of(naissance); y <= year_of(effet); y += std::chrono::years{1}) {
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
