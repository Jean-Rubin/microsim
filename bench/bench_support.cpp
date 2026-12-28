#include "bench_support.hpp"

#include "microsim/legislation/baremes_transitions.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace microsim::bench {

using namespace microsim::legislation;

void die(const std::string& message) {
    std::fprintf(stderr, "microsim bench : %s\n", message.c_str());
    std::exit(1);
}

macro::HypothesesMacro cor_hypotheses() {
    auto h = macro::charger_hypotheses(std::filesystem::path{MICROSIM_PARAMS_DIR} / "hypotheses_macro.csv");
    if (!h) {
        die("hypothèses macro : " + h.error().message);
    }
    return std::move(*h);
}

BaremesRg bench_baremes(const macro::IndicesMacro& indices) {
    auto publies = charger_baremes_rg(std::filesystem::path{MICROSIM_LEGISLATION_DIR} / "baremes");
    if (!publies) {
        die("barèmes : " + publies.error().message);
    }
    const std::filesystem::path params{MICROSIM_PARAMS_DIR};
    const auto carrieres_longues =
        charger_carrieres_longues(params / "carriere_longue.csv", params / "duree_requise_avant_2023.csv");
    if (!carrieres_longues) {
        die("carrières longues : " + carrieres_longues.error().message);
    }
    brancher_carrieres_longues(*publies, *carrieres_longues);
    const auto cumul = charger_cumul(params / "cumul_emploi_retraite.csv");
    if (!cumul) {
        die("cumul d'un emploi et d'une retraite : " + cumul.error().message);
    }
    publies->cumul = *cumul;
    const auto progressive = charger_progressive(params / "retraite_progressive.csv");
    if (!progressive) {
        die("retraite progressive : " + progressive.error().message);
    }
    publies->progressive = *progressive;
    auto b = baremes_depuis_hypotheses(*publies, indices, Year{1901}, Year{2100});
    if (!b) {
        die("barèmes prolongés : " + b.error().message);
    }
    return std::move(*b);
}

PartsFp bench_parts_fp() {
    const auto parts = charger_parts_fp(std::filesystem::path{MICROSIM_PARAMS_DIR} / "fonction_publique.csv");
    if (!parts) {
        die("parts de la fonction publique : " + parts.error().message);
    }
    return *parts;
}

BenchLegislation::BenchLegislation(ReformeRg reforme, ReformeAgircArrco reforme_aa, ReformeAspa reforme_aspa,
                                   ReformeFp reforme_fp, ReformeCumul reforme_cumul)
    : indices_{cor_hypotheses(), Year{1900}, Year{2100}},
      backend_{std::make_unique<CatalaBackend>(bench_baremes(indices_), std::move(reforme), reforme_aa, reforme_aspa,
                                               reforme_fp, reforme_cumul)},
      native_{std::make_unique<NativeBackend>(backend_->baremes(), backend_->reforme(), reforme_aa, reforme_aspa,
                                              reforme_fp, reforme_cumul)},
      ctx_{LegislationBackendRef{*backend_}, &indices_, bench_parts_fp()} {}

std::uint32_t env_uint(const char* name, std::uint32_t fallback) {
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe) : lu au démarrage, en série
    if (v == nullptr || *v == '\0') {
        return fallback;
    }
    return static_cast<std::uint32_t>(std::stoul(v));
}

// --- Enregistrement ---------------------------------------------------------------------

void LiquidationRows::push(const LiquidationRows& from, std::size_t i) {
    person.push_back(from.person[i]);
    naissance.push_back(from.naissance[i]);
    effet.push_back(from.effet[i]);
    trimestres_enfants.push_back(from.trimestres_enfants[i]);
    nombre_enfants.push_back(from.nombre_enfants[i]);
    enfants_eus.push_back(from.enfants_eus[i]);
    enfants_autres_regimes.push_back(from.enfants_autres_regimes[i]);
    deces.push_back(from.deces[i]);
    debut_activite.push_back(from.debut_activite[i]);
    annee_2023.push_back(from.annee_2023[i]);
    for (std::size_t k = from.offsets[i]; k < from.offsets[i + 1]; ++k) {
        annee.push_back(from.annee[k]);
        spc.push_back(from.spc[k]);
        cotises.push_back(from.cotises[k]);
        assimiles.push_back(from.assimiles[k]);
        autres_regimes.push_back(from.autres_regimes[k]);
    }
    offsets.push_back(static_cast<std::uint32_t>(annee.size()));
}

LiquidationRgIn LiquidationRows::view() const noexcept {
    return LiquidationRgIn{person, naissance, effet, trimestres_enfants, nombre_enfants, enfants_eus,
                           enfants_autres_regimes, deces, CarriereLongueIn{debut_activite, annee_2023},
                           CarriereRg{offsets, annee, spc, cotises, assimiles, autres_regimes}};
}

BatchResult RecordingBackend::acquisition_rg(Year annee, const AcquisitionRgIn& in,
                                             const AcquisitionRgOut& out) const {
    for (std::size_t i = 0; i < in.person.size() && acq_.person.size() < limit_; ++i) {
        acq_.annee.push_back(annee);
        acq_.person.push_back(in.person[i]);
        acq_.salaire.push_back(in.salaire_annuel[i]);
        acq_.chomage.push_back(in.jours_chomage_indemnise[i]);
        acq_.avant_arret.push_back(in.trimestres_avant_arret[i]);
    }
    return backend_->acquisition_rg(annee, in, out);
}

BatchResult RecordingBackend::liquidation_rg(const LiquidationRgIn& in, const LiquidationRgOut& out) const {
    const CarriereRg& c = in.carriere;
    // Aucun scénario mesuré n'a de liquidation provisoire (retraite progressive) : ses colonnes, vides,
    // ne sont pas enregistrées.
    for (std::size_t i = 0; i < in.person.size() && liq_.size() < limit_; ++i) {
        liq_.person.push_back(in.person[i]);
        liq_.naissance.push_back(in.date_naissance[i]);
        liq_.effet.push_back(in.date_effet[i]);
        liq_.trimestres_enfants.push_back(in.trimestres_enfants[i]);
        liq_.nombre_enfants.push_back(in.nombre_enfants_majoration[i]);
        liq_.enfants_eus.push_back(in.nombre_enfants_eus[i]);
        liq_.enfants_autres_regimes.push_back(in.majorations_enfants_autres_regimes[i]);
        liq_.deces.push_back(in.date_deces[i]);
        liq_.debut_activite.push_back(in.carriere_longue.debut_activite[i]);
        liq_.annee_2023.push_back(in.carriere_longue.annee_2023_avant_reforme[i]);
        for (std::size_t k = c.offsets[i]; k < c.offsets[i + 1]; ++k) {
            liq_.annee.push_back(c.annee[k]);
            liq_.spc.push_back(c.salaire_porte_au_compte[k]);
            liq_.cotises.push_back(c.trimestres_cotises[k]);
            liq_.assimiles.push_back(c.trimestres_assimiles[k]);
            liq_.autres_regimes.push_back(c.trimestres_autres_regimes[k]);
        }
        liq_.offsets.push_back(static_cast<std::uint32_t>(liq_.annee.size()));
    }
    return backend_->liquidation_rg(in, out);
}

BatchResult RecordingBackend::service_rg(Year annee, const ServiceRgIn& in, const ServiceRgOut& out) const {
    for (std::size_t i = 0; i < in.person.size() && srv_.person.size() < limit_; ++i) {
        srv_.annee.push_back(annee);
        srv_.person.push_back(in.person[i]);
        srv_.pension.push_back(in.pension_mensuelle[i]);
        srv_.effet.push_back(in.date_effet[i]);
    }
    return backend_->service_rg(annee, in, out);
}

}  // namespace microsim::bench
