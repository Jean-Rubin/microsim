#include "microsim/legislation/ouverture.hpp"

#include <utility>

namespace microsim::legislation {

void LotOuverture::clear() noexcept {
    legal_.clear();
    anticipe_.clear();
    rang_actif_.clear();
}

void LotOuverture::ajouter(PersonId p, Date naissance, Date effet) {
    legal_.ouvrir(p, naissance, effet, MajorationsEnfantsRg{});
    legal_.fermer();
    rang_actif_.push_back(kAucun);
}

void LotOuverture::ajouter_agent(PersonId p, Date naissance, Date effet, Jours actifs) {
    ajouter(p, naissance, effet);
    if (actifs > Jours{0}) {
        rang_actif_.back() = static_cast<std::uint32_t>(anticipe_.size());
        anticipe_.ajouter_sans_carriere(p, naissance, effet, actifs);
    }
}

BatchResult LotOuverture::executer(const ContexteRg& ctx) {
    BatchResult r = legal_.executer(ctx);
    BatchResult a = anticipe_.executer(ctx);
    if (r) {
        return a;
    }
    if (!a) {
        r.error().insert(r.error().end(), a.error().begin(), a.error().end());
    }
    return r;
}

}  // namespace microsim::legislation
