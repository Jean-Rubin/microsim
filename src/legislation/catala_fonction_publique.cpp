// Backend Catala, fonction publique : trimestres de services d'une année
// (legislation/fonction_publique/fp_acquisition.catala_fr ; J4, tâche 3).

#include "microsim/legislation/catala_backend.hpp"

#include "batch_checks.hpp"
#include "catala_glue.hpp"

extern "C" {
#include <Fp_acquisition.h>
}

#include <cstddef>
#include <optional>

namespace microsim::legislation {

namespace {

using detail::to_catala;

struct ServicesBatch {
    const AcquisitionFpIn* in;
    const AcquisitionFpOut* out;
    Jours jours_de_l_annee;
};

// Appelée sous catala_do : aucun objet non trivialement destructible.
std::optional<LegislationError> services_row(const void* context, std::size_t i) {
    const auto& b = *static_cast<const ServicesBatch*>(context);
    FpAcquisition__TrimestresDeServices_in in{};
    in.FpAcquisition__jours_services_in = to_catala(b.in->jours_services[i]);
    in.FpAcquisition__jours_de_l_annee_in = to_catala(b.jours_de_l_annee);
    const FpAcquisition__TrimestresDeServices* r = FpAcquisition__trimestres_de_services(&in);
    const auto trimestres = detail::to_trimestres(r->FpAcquisition__trimestres);
    if (!trimestres) {
        return LegislationError::NonRepresentable;
    }
    b.out->trimestres[i] = *trimestres;
    return std::nullopt;
}

}  // namespace

BatchResult CatalaBackend::acquisition_fp(Year annee, const AcquisitionFpIn& in, const AcquisitionFpOut& out) const {
    const std::size_t n = in.person.size();
    if (in.jours_services.size() != n || out.trimestres.size() != n) {
        return detail::whole_batch_failure(LegislationError::SizeMismatch, in.person);
    }
    const ServicesBatch batch{&in, &out, Jours{annee.is_leap() ? 366 : 365}};
    return detail::to_batch_result(detail::run_rows(n, &services_row, &batch, detail::kRowsPerFreeLight), in.person);
}

}  // namespace microsim::legislation
