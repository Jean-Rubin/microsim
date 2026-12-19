#include "microsim/app/manifest.hpp"

#include "microsim/app/build_info.hpp"
#include "microsim/legislation/catala_backend.hpp"
#include "microsim/output/parquet.hpp"

#include <chrono>
#include <format>
#include <sstream>

namespace microsim::app {

namespace {

std::string toml_version() {
    return std::to_string(TOML_LIB_MAJOR) + "." + std::to_string(TOML_LIB_MINOR) + "." + std::to_string(TOML_LIB_PATCH);
}

std::string libstdcxx_version() {
#if defined(__GLIBCXX__)
    return "libstdc++ " + std::to_string(_GLIBCXX_RELEASE) + " (" + std::to_string(__GLIBCXX__) + ")";
#elif defined(_LIBCPP_VERSION)
    return "libc++ " + std::to_string(_LIBCPP_VERSION);
#else
    return "inconnue";
#endif
}

std::string openmp_version() {
#if defined(_OPENMP)
    return std::to_string(_OPENMP);
#else
    return "absent";
#endif
}

}  // namespace

toml::table manifest_table(const ManifestData& d) {
    toml::table m;
    m.insert("format_version", 1);
    m.insert("microsim_version", MICROSIM_VERSION);
    m.insert("status", d.status);
    if (!d.error.empty()) {
        m.insert("error", d.error);
    }
    m.insert("run", toml::table{{"directory", d.directory},
                                {"started_at", d.started_at},
                                {"finished_at", d.finished_at},
                                {"duration_seconds", d.duration_seconds},
                                {"threads", d.threads}});

    toml::array scenarios;
    for (const ManifestScenario& sc : d.scenarios) {
        const auto& r = *sc.resolved;
        toml::array chain;
        for (const auto& f : r.chain) {
            chain.push_back(toml::table{{"path", f.path}, {"sha256", f.sha256}});
        }
        toml::array sets;
        for (const auto& s : r.sets) {
            sets.push_back(s);
        }
        toml::array inputs;
        for (const auto& i : r.inputs) {
            inputs.push_back(toml::table{{"key", i.key}, {"path", i.path}, {"sha256", i.sha256}});
        }
        toml::array persons;
        for (const auto n : sc.persons_t0) {
            persons.push_back(static_cast<std::int64_t>(n));
        }
        scenarios.push_back(toml::table{{"name", r.scenario.name},
                                        {"sha256", r.sha256},
                                        {"short_hash", r.short_hash()},
                                        {"chain", std::move(chain)},
                                        {"sets", std::move(sets)},
                                        {"inputs", std::move(inputs)},
                                        {"seed", static_cast<std::int64_t>(r.scenario.run.seed)},
                                        {"replications", static_cast<std::int64_t>(r.scenario.run.replications)},
                                        {"households", static_cast<std::int64_t>(r.scenario.run.households)},
                                        {"persons_t0", std::move(persons)}});
    }
    m.insert("scenarios", std::move(scenarios));

    toml::array paired;
    for (const ManifestPaired& pa : d.paired) {
        toml::array files;
        for (const auto& f : pa.files) {
            files.push_back(f);
        }
        paired.push_back(toml::table{{"reference", pa.reference},
                                     {"scenario", pa.scenario},
                                     {"persons", pa.persons},
                                     {"diagnostics", toml::table{{"none", pa.diagnostics[0]},
                                                                 {"at_reference_departure", pa.diagnostics[1]},
                                                                 {"legislation_only", pa.diagnostics[2]},
                                                                 {"other", pa.diagnostics[3]}}},
                                     {"files", std::move(files)}});
    }
    m.insert("paired", std::move(paired));

    m.insert("code", toml::table{{"git_commit", std::string{build_info::kGitCommit}},
                                 {"git_dirty", build_info::kGitDirty},
                                 {"git_diff_sha256", std::string{build_info::kGitDiffSha256}}});
    m.insert("toolchain", toml::table{{"compiler_id", std::string{build_info::kCompilerId}},
                                      {"compiler_version", std::string{build_info::kCompilerVersion}},
                                      {"build_type", std::string{build_info::kBuildType}},
                                      {"compile_options", std::string{build_info::kCompileOptions}},
                                      {"catala", std::string{legislation::catala_version()}},
                                      {"gmp", std::string{legislation::gmp_library_version()}},
                                      {"arrow", output::arrow_version()},
                                      {"tomlplusplus", toml_version()},
                                      {"libstdcxx", libstdcxx_version()},
                                      {"openmp", openmp_version()}});

    toml::array outputs;
    for (const auto& o : d.outputs) {
        outputs.push_back(
            toml::table{{"path", o.path}, {"rows", static_cast<std::int64_t>(o.rows)}, {"sha256", o.sha256}});
    }
    m.insert("outputs", std::move(outputs));
    return m;
}

std::string manifest_json(const toml::table& manifest) {
    std::ostringstream os;
    os << toml::json_formatter{manifest} << '\n';
    return os.str();
}

std::string utc_now() {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::format("{:%Y-%m-%dT%H:%M:%SZ}", now);
}

}  // namespace microsim::app
