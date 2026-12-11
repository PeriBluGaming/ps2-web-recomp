#include "manifest.hpp"

#include "ps2/system.hpp"

#include <nlohmann/json.hpp>

#include <cstdio>

namespace app {

namespace {

// ps2_manifest.inc is written by CMake from the generated game folder's manifest.json; it holds a
// raw string literal, or an empty one when the build has no manifest.
const char kEmbedded[] =
#include "ps2_manifest.inc"
    ;

std::string text(const nlohmann::json &o, const char *key, const std::string &fallback = {}) {
    const auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : fallback;
}

}

Manifest parse_manifest(const std::string &source) {
    Manifest m;
    const nlohmann::json doc = nlohmann::json::parse(source, nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded() || !doc.is_object()) {
        m.problem = "the embedded manifest is not valid JSON";
        return m;
    }
    const auto version = doc.find("format_version");
    if (version == doc.end() || !version->is_number_integer() || version->get<int>() != 1) {
        m.problem = "the embedded manifest has an unknown format version";
        return m;
    }
    m.embedded = true;
    m.title = text(doc, "title", m.title);
    m.game_id = text(doc, "game_id");
    m.boot_from_disc = text(doc, "boot", "disc") == "disc";
    m.theme = text(doc, "theme", m.theme);
    if (const auto b = doc.find("branding"); b != doc.end() && b->is_object()) {
        m.subtitle = text(*b, "subtitle");
        m.accent_color = text(*b, "accent_color");
        m.logo = text(*b, "logo");
    }
    if (const auto programs = doc.find("programs"); programs != doc.end() && programs->is_array()) {
        for (const nlohmann::json &p : *programs) {
            if (!p.is_object() || text(p, "program").empty()) continue;
            m.programs.push_back({text(p, "program"), text(p, "serial"), text(p, "sha256")});
        }
    }
    if (m.programs.empty()) m.problem = "the embedded manifest lists no programs";
    if (m.game_id.empty()) m.game_id = m.programs.empty() ? "unknown" : (m.programs[0].serial.empty() ? m.programs[0].program : m.programs[0].serial);
    return m;
}

Manifest load_manifest() {
    Manifest m;
    if (kEmbedded[0]) {
        m = parse_manifest(kEmbedded);
        if (!m.problem.empty()) std::fprintf(stderr, "[app] %s\n", m.problem.c_str());
        if (m.embedded && !m.programs.empty()) return m;
    }
    // without a manifest: the names the translated code registered, which tells games apart but
    // not revisions
    const std::string problem = m.problem;
    m = Manifest{};
    m.problem = problem;
    for (const std::string &name : ps2::translated_programs()) m.programs.push_back({name, ps2::disc_check::serial_of(name), ""});
    if (!m.programs.empty()) m.game_id = m.programs[0].serial.empty() ? m.programs[0].program : m.programs[0].serial;
    else m.game_id = "unknown";
    std::fprintf(stderr, "[app] no manifest in this build: checking disc images by program name only\n");
    return m;
}

}
