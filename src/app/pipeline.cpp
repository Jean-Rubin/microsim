#include "pipeline.hpp"

#include "microsim/engine/alignment_targets.hpp"
#include "microsim/engine/departure.hpp"
#include "microsim/legislation/baremes_transitions.hpp"
#include "microsim/io/sha256.hpp"
#include "microsim/output/parquet.hpp"
#include "microsim/population/replay.hpp"
#include "microsim/population/acces_emploi.hpp"
#include "microsim/population/synthetic.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <sstream>

namespace microsim::app::pipeline {

namespace fs = std::filesystem;
using scenario::Scenario;

std::expected<void, std::string> Legislation::build(const legislation::BaremesRg& publies,
                                                    legislation::ReformeRg reforme, legislation::ReformeAgircArrco reforme_aa, legislation::ReformeAspa reforme_aspa,
                                                    legislation::ReformeFp reforme_fp,
                                                    legislation::ReformeCumul reforme_cumul,
                                                    const legislation::PartsFp& parts_fp, const SalaireParams& salaires,
                                                    const legislation::AvpfParams& avpf,
                                                    const legislation::NonRecoursAspaParams& non_recours_aspa,
                                                    scenario::BackendKind kind) {
    salaires_ = salaires;
    avpf_ = avpf;
    non_recours_aspa_ = non_recours_aspa;
    const legislation::AvpfParams* parents_au_foyer = avpf_.actifs();
    auto b = legislation::baremes_depuis_hypotheses(publies, indices_, indices_.premiere() + std::chrono::years{1},
                                                    indices_.derniere());
    if (!b) {
        return std::unexpected(b.error().fichier.string() + " : " + b.error().message);
    }
    switch (kind) {
        case scenario::BackendKind::Catala:
            catala_ = std::make_unique<legislation::CatalaBackend>(std::move(*b), std::move(reforme), reforme_aa,
                                                                    reforme_aspa, reforme_fp, reforme_cumul);
            ctx_ = std::make_unique<legislation::ContexteRg>(legislation::LegislationBackendRef{*catala_}, &indices_,
                                                              parts_fp, &salaires_, parents_au_foyer);
            break;
        case scenario::BackendKind::Native:
            native_ = std::make_unique<legislation::NativeBackend>(std::move(*b), std::move(reforme), reforme_aa,
                                                                    reforme_aspa, reforme_fp, reforme_cumul);
            ctx_ = std::make_unique<legislation::ContexteRg>(legislation::LegislationBackendRef{*native_}, &indices_,
                                                              parts_fp, &salaires_, parents_au_foyer);
            break;
    }
    ctx_->non_recours_aspa = non_recours_aspa_.actifs();
    return {};
}

std::string describe_failure(const YearFailure& f) {
    std::ostringstream os;
    os << "année " << static_cast<int>(f.year) << " : ";
    if (!f.violations.empty()) {
        os << f.violations.size() << " violation(s) d'invariants ";
    }
    if (!f.alignment.empty()) {
        os << f.alignment.size() << " cellule(s) d'alignement impossibles (checks.alignment = \"fail\") ";
    }
    if (!f.legislation.empty()) {
        os << f.legislation.size() << " échec(s) du backend législatif ";
    }
    if (!f.audit.empty()) {
        os << f.audit.size() << " écart(s) de l'audit ";
    }
    return os.str();
}

/// create_directory échoue si le dossier existe, ce qui rend la réservation sûre
/// même entre deux exécutions simultanées.
std::expected<fs::path, std::string> claim_run_dir(const fs::path& out, const std::string& base) {
    std::error_code ec;
    fs::create_directories(out, ec);
    if (ec) {
        return std::unexpected("création de " + out.string() + " : " + ec.message());
    }
    for (int k = 1; k < 10'000; ++k) {
        const fs::path dir = out / (k == 1 ? base : base + "-" + std::to_string(k));
        if (fs::create_directory(dir, ec)) {
            return dir;
        }
        if (ec) {
            return std::unexpected("création de " + dir.string() + " : " + ec.message());
        }
    }
    return std::unexpected("trop d'exécutions de même nom dans " + out.string());
}

std::expected<void, std::string> write_text(const fs::path& file, const std::string& text) {
    std::error_code ec;
    if (fs::exists(file, ec)) {
        return std::unexpected("le fichier existe déjà : " + file.string());
    }
    std::ofstream os{file, std::ios::binary};
    os << text;
    os.close();
    if (!os) {
        return std::unexpected("écriture de " + file.string());
    }
    return {};
}

std::expected<Prepared, std::string> prepare(const Scenario& s) {
    auto h = macro::charger_hypotheses(s.legislation.hypotheses_macro.path);
    if (!h) {
        return std::unexpected(h.error().fichier.string() + ":" + std::to_string(h.error().ligne) + " : " +
                               h.error().message);
    }
    auto publies = legislation::charger_baremes_rg(s.legislation.baremes.path);
    if (!publies) {
        return std::unexpected(publies.error().fichier.string() + ":" + std::to_string(publies.error().ligne) + " : " +
                               publies.error().message);
    }
    const auto carrieres_longues = legislation::charger_carrieres_longues(
        s.legislation.carriere_longue.path, s.legislation.duree_requise_avant_2023.path);
    if (!carrieres_longues) {
        return std::unexpected(carrieres_longues.error().fichier.string() + ":" +
                               std::to_string(carrieres_longues.error().ligne) + " : " +
                               carrieres_longues.error().message);
    }
    legislation::brancher_carrieres_longues(*publies, *carrieres_longues);
    const auto cumul = legislation::charger_cumul(s.legislation.cumul_emploi_retraite.path);
    if (!cumul) {
        return std::unexpected(cumul.error().fichier.string() + ":" + std::to_string(cumul.error().ligne) + " : " +
                               cumul.error().message);
    }
    publies->cumul = *cumul;
    const auto progressive = legislation::charger_progressive(s.legislation.retraite_progressive.path);
    if (!progressive) {
        return std::unexpected(progressive.error().fichier.string() + ":" + std::to_string(progressive.error().ligne) +
                               " : " + progressive.error().message);
    }
    publies->progressive = *progressive;
    const auto parts_fp = legislation::charger_parts_fp(s.legislation.fonction_publique.path);
    if (!parts_fp) {
        return std::unexpected(parts_fp.error().fichier.string() + ":" + std::to_string(parts_fp.error().ligne) +
                               " : " + parts_fp.error().message);
    }
    // Indices de T0 − 120 (première année d'épisode des plus âgés) à la dernière
    // année simulée + 1 (départs planifiés l'année suivante), et au moins jusqu'à la
    // dernière valeur publiée dont partent les barèmes projetés.
    const Year first = s.synthetic.t0 - std::chrono::years{120};
    // ValeurOption regarde jusqu'à l'âge limite du plus jeune candidat.
    Year planifiee = s.run.last_year + std::chrono::years{1};
    if (s.departure.module == DepartureModule::ValeurOption) {
        planifiee += s.departure.valeur.age_limite - s.departure.age_examen + std::chrono::years{1};
    }
    const Year last = std::max(planifiee, legislation::kDerniereReferenceBaremes);
    Prepared p;
    p.reference = std::make_unique<Legislation>(*h, first, last);
    p.simulated = std::make_unique<Legislation>(*h, first, last);
    if (auto r = p.reference->build(*publies, {}, {}, {}, {}, {}, *parts_fp, s.engine.salaire, s.legislation.avpf,
                                      s.legislation.non_recours_aspa, s.legislation.backend);
        !r) {
        return std::unexpected(r.error());
    }
    if (auto r = p.simulated->build(*publies, s.legislation.reforme_rg, s.legislation.reforme_agirc_arrco,
                                      s.legislation.reforme_aspa, s.legislation.reforme_fp,
                                      s.legislation.reforme_cumul, *parts_fp, s.engine.salaire, s.legislation.avpf,
                                      s.legislation.non_recours_aspa, s.legislation.backend);
        !r) {
        return std::unexpected(r.error());
    }
    if (s.legislation.date_annonce) {
        p.simulated->annoncer(*s.legislation.date_annonce, p.reference->context());
    }
    p.engine = scenario::engine_params(s);
    const auto taux_emploi = charger_taux_emploi(s.legislation.taux_emploi.path);
    if (!taux_emploi) {
        return std::unexpected(taux_emploi.error().fichier.string() + ":" + std::to_string(taux_emploi.error().ligne) +
                               " : " + taux_emploi.error().message);
    }
    const auto demographie = charger_demographie(s.legislation.demographie.path);
    if (!demographie) {
        return std::unexpected(demographie.error().fichier.string() + ":" + std::to_string(demographie.error().ligne) +
                               " : " + demographie.error().message);
    }
    brancher_demographie(p.engine, *demographie);
    p.situation = demographie->situation;
    p.engine.labour.acces = regler_acces(*taux_emploi, p.engine.labour, p.engine.diplomes, maternites(*demographie, p.engine));
    if (!s.calage.params.marges.empty()) {
        std::vector<Moment> cibles;
        for (const auto& fichier : {s.calage.population.path, s.calage.moments.path}) {
            auto lues = charger_moments(fichier);
            if (!lues) {
                return std::unexpected(lues.error().fichier.string() + ":" + std::to_string(lues.error().ligne) +
                                       " : " + lues.error().message);
            }
            std::ranges::move(*lues, std::back_inserter(cibles));
        }
        auto marges = marges_de_calage(cibles, s.calage.params.marges, s.synthetic.t0);
        if (!marges) {
            return std::unexpected(marges.error());
        }
        p.marges = std::move(*marges);
    }
    if (s.immigration.source == scenario::ImmigrationSource::File) {
        const auto lues = charger_moments(s.immigration.file.path);
        if (!lues) {
            return std::unexpected(lues.error().fichier.string() + ":" + std::to_string(lues.error().ligne) + " : " +
                                   lues.error().message);
        }
        auto flux = flux_migratoires(*lues, s.synthetic.t0);
        if (!flux) {
            return std::unexpected(s.immigration.file.path + " : " + flux.error());
        }
        p.engine.immigration.flux = std::move(*flux);
    }
    switch (s.alignment.source) {
        case scenario::AlignmentSource::None:
            break;
        case scenario::AlignmentSource::Fictive:
            p.engine.alignment = fictive_alignment(p.engine, s.synthetic.t0, s.run.last_year);
            break;
        case scenario::AlignmentSource::File: {
            auto t = charger_cibles(s.alignment.file.path);
            if (!t) {
                return std::unexpected(t.error().fichier.string() + ":" + std::to_string(t.error().ligne) + " : " +
                                       t.error().message);
            }
            p.engine.alignment.targets = std::move(*t);
            break;
        }
    }
    if (auto reason = check_alignment(p.engine.alignment)) {
        return std::unexpected("alignement : " + std::string{*reason});
    }
    return p;
}

std::expected<void, std::string> Writer::table(const std::string& relative, const output::TableData& t,
                                               const std::string& table_name) {
    const fs::path file = dir_ / relative;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    output::WriterSettings ws;
    ws.compression = config_.compression;
    ws.row_group_rows = config_.row_group_rows;
    ws.metadata = {{"microsim.format_version", "1"},
                   {"microsim.scenario_sha256", config_.scenario_sha256},
                   {"microsim.table", table_name}};
    if (auto w = output::write_parquet(t, file, ws); !w) {
        return w;
    }
    return record(relative, t.rows());
}

std::expected<void, std::string> Writer::text(const std::string& relative, const std::string& content) {
    std::error_code ec;
    fs::create_directories((dir_ / relative).parent_path(), ec);
    if (auto w = write_text(dir_ / relative, content); !w) {
        return w;
    }
    return record(relative, 0);
}

std::expected<void, std::string> Writer::record(const std::string& relative, std::uint64_t rows) {
    auto h = io::sha256_file(dir_ / relative);
    if (!h) {
        return std::unexpected("relecture de " + relative);
    }
    outputs_.push_back(OutputFile{relative, rows, *h});
    return {};
}

std::string rep_suffix(std::uint32_t r) {
    std::string s = std::to_string(r);
    return std::string(s.size() < 4 ? 4 - s.size() : 0, '0') + s;
}

SimulationOptions simulation_options(const Scenario& s, const Prepared& p, rng::Replication rep) {
    SimulationOptions opts{.seed = rng::Seed{s.run.seed}, .last_year = s.run.last_year};
    switch (s.checks.validate_each_year) {
        case scenario::ValidateMode::Auto:
            opts.validate = kValidateEachYearByDefault;
            break;
        case scenario::ValidateMode::Yes:
            opts.validate = ValidateEachYear::Yes;
            break;
        case scenario::ValidateMode::No:
            opts.validate = ValidateEachYear::No;
            break;
    }
    opts.alignment_check =
        s.checks.alignment == scenario::AlignmentCheckMode::Fail ? AlignmentCheck::Fail : AlignmentCheck::Report;
    opts.audit = s.checks.audit == scenario::AuditMode::Yearly ? &p.simulated->context() : nullptr;
    opts.replication = rep;
    return opts;
}

std::expected<Population, std::string> initial_population(const Scenario& s, const Prepared& p,
                                                          rng::Replication rep,
                                                          std::optional<RapportCalage>* rapport) {
    SyntheticParams sp = s.synthetic;
    sp.households = s.run.households;
    sp.situation = p.situation;
    auto generated = generate_synthetic_population(rng::Seed{s.run.seed}, sp, p.engine, {}, rep);
    if (!generated) {
        return std::unexpected("population synthétique : " + std::string{generated.error().field} + " " +
                               std::string{generated.error().reason});
    }
    const auto message = [](const ReplayError& erreur) {
        const auto& echecs = erreur.failures;
        std::ostringstream os;
        os << "rejeu des droits : " << echecs.size() << " échec(s)";
        if (!echecs.empty()) {
            const ReplayFailure& f = echecs.front();
            os << ", le premier en " << static_cast<int>(f.year) << ", personne " << f.person.value() << ", appel "
               << static_cast<int>(f.call) << ", erreur " << static_cast<int>(f.error);
        }
        return os.str();
    };
    auto passe = rejouer_passe(std::move(*generated), p.reference->context(), p.engine, rng::Seed{s.run.seed}, rep);
    if (!passe) {
        return std::unexpected(message(passe.error()));
    }
    if (!p.marges.empty()) {
        auto calee = caler(std::move(*passe), p.marges, s.calage.params, rng::Seed{s.run.seed}, rep);
        if (!calee) {
            return std::unexpected(calee.error());
        }
        if (rapport != nullptr) {
            *rapport = std::move(calee->rapport);
        }
        *passe = std::move(calee->population);
    }
    auto pop = ouvrir_t0(std::move(*passe), p.reference->context(), p.engine, rng::Seed{s.run.seed}, rep);
    if (!pop) {
        return std::unexpected(message(pop.error()));
    }
    return std::move(*pop);
}

void JournalCalage::ajouter(rng::Replication rep, const RapportCalage& r, std::ostream& out) {
    const auto n = static_cast<std::uint32_t>(rep);
    out << "Calage, réplication " << n << " : " << r.foyers << " foyers générés, " << r.copies() << " simulés ("
        << r.personnes_avant << " puis " << r.personnes_apres << " personnes), " << r.iterations
        << " itérations ; rapports de poids de " << r.rapport_min << " à " << r.rapport_max << ", coefficient de variation "
        << r.coefficient_variation << ", " << std::llround(r.foyers_efficaces) << " foyers efficaces ("
        << std::llround(r.foyers_efficaces_copies) << " après l'arrondi) ; copies :";
    for (std::size_t k = 0; k < r.foyers_par_copies.size(); ++k) {
        out << ' ' << k << '=' << r.foyers_par_copies[k];
    }
    out << '\n';
    std::ostringstream os;
    for (const MargeObtenue& m : r.marges) {
        os << n << ';' << m.marge.nom() << ';' << m.marge.cible << ';' << m.marge.tolerance << ';' << m.avant << ';'
           << m.poids << ';' << m.copies << '\n';
    }
    lignes_ += os.str();
}

std::string JournalCalage::csv() const { return "replication;marge;cible;tolerance;avant;poids;copies\n" + lignes_; }

void replanifier_t0(Population& pop, const Scenario& s, const Prepared& p, rng::Replication rep) {
    // ValeurOption compte aussi les pensions complémentaires.
    const bool complementaire = s.departure.module == DepartureModule::ValeurOption &&
                                s.legislation.reforme_agirc_arrco != legislation::ReformeAgircArrco{};
    if (s.legislation.reforme_rg == legislation::ReformeRg{} && s.legislation.reforme_fp == legislation::ReformeFp{} &&
        !complementaire) {
        return;
    }
    make_departure(p.engine, p.simulated->context())
        .run(pop, YearContext{.year = pop.first_unsimulated_year() - std::chrono::years{1},
                              .seed = rng::Seed{s.run.seed},
                              .replication = rep});
}

}  // namespace microsim::app::pipeline
