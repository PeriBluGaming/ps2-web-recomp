// ps2prepare: builds a game's translated code on the player's machine, from the player's own disc.
//
//   ps2prepare --disc <image.iso> --data <folder> [--kit <folder>] [--jobs N] [--keep]
//
// The kit (by default the folder of this program) holds what a port ships and what contains no
// game data: the recompilers (eerecomp, vurecomp), a compiler and linker (clang, lld-link), the
// headers the translated code needs, the import libraries it links against, and the port's own
// description in kit/game/: manifest.json (program names and checksums), entries.txt and
// dynamic.txt (addresses), vu1.recipe (where the vector unit programs sit in the executable).
//
// Everything made from the disc stays in <data>/game: the library game.dll (game.so elsewhere)
// and, while it is built, the translated sources in <data>/game/work, removed at the end.
//
// It prints the progress lines RecompLauncher shows ("progress 0.4 text"), "wrong-input game
// <reason>" when the disc is not the expected one, and exits with 0 on success.

#include "ps2/disc_check.hpp"
#include "ps2/files.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr const char *kExe = ".exe";
constexpr const char *kLibrary = "game.dll";
constexpr const char *kLinker = "lld-link.exe";
constexpr const char *kOutput = " /OUT:";
#else
constexpr const char *kExe = "";
constexpr const char *kLibrary = "game.so";
constexpr const char *kLinker = "ld.lld";
constexpr const char *kOutput = " -o ";
#endif

// Bump when the build of the library changes, so an older library is built again.
constexpr const char *kBuildVersion = "ps2prepare 1";

std::mutex g_print;

void progress(double fraction, const std::string &text) {
    std::lock_guard<std::mutex> lock(g_print);
    std::printf("progress %.3f %s\n", fraction, text.c_str());
    std::fflush(stdout);
}

[[noreturn]] void fail(const std::string &text, int code = 1) {
    std::fprintf(stderr, "%s\n", text.c_str());
    std::exit(code);
}

// One argument for the shell, quoted where it needs it.
#ifdef _WIN32
std::string quote_text(const std::string &t) { return "\"" + t + "\""; }
#else
// single quotes for sh: nothing inside them is special but the quote itself
std::string quote_text(const std::string &t) {
    std::string out = "'";
    for (const char c : t) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}
#endif
std::string quote(const fs::path &p) { return quote_text(ps2::files::utf8(p)); }

// Runs a command line through the shell; its output goes to the log file.
int run(const std::string &command, const fs::path &log) {
    std::string line = command + " > " + quote(log) + " 2>&1";
#ifdef _WIN32
    line = "\"" + line + "\"";  // cmd /c strips one pair of quotes around the whole line
#endif
    return std::system(line.c_str());
}

// A flags file of the kit as shell arguments: {kit} becomes the kit folder, and an argument that
// then holds a space is quoted (a flag already in double quotes stays as it is).
std::string expand_flags(const std::string &text, const fs::path &kit) {
    std::string out;
    std::istringstream in(text);
    for (std::string f; in >> f;) {
        for (std::size_t at; (at = f.find("{kit}")) != std::string::npos;) f.replace(at, 5, ps2::files::utf8(kit));
        const bool quoted = !f.empty() && f.front() == '"';
        out += " " + (!quoted && f.find(' ') != std::string::npos ? quote_text(f) : f);
    }
    return out;
}

std::string read_text(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

std::vector<ps2::disc_check::Expected> expected_programs(const fs::path &manifest) {
    const nlohmann::json doc = nlohmann::json::parse(read_text(manifest), nullptr, false);
    std::vector<ps2::disc_check::Expected> out;
    if (!doc.is_object() || !doc.contains("programs")) return out;
    for (const auto &p : doc["programs"])
        out.push_back({p.value("program", ""), p.value("serial", ""), p.value("sha256", "")});
    return out;
}

// --- vector unit programs from the recipe -------------------------------------------------------
// Each line: <key> <entry> then pieces <vu address>:<offset in the executable>:<length>, all hex.
// The pieces rebuild the 16 KiB code image the program ran from; vurecomp checks every key.
int build_vu_images(const fs::path &recipe, const std::vector<std::uint8_t> &elf, const fs::path &out) {
    fs::create_directories(out);
    std::ifstream in(recipe);
    std::string line;
    int count = 0;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string key, entry, piece;
        if (!(s >> key >> entry)) continue;
        std::vector<std::uint8_t> code(16384, 0);
        while (s >> piece) {
            unsigned long vu = 0, off = 0, n = 0;
            if (std::sscanf(piece.c_str(), "%lx:%lx:%lx", &vu, &off, &n) != 3) fail("vu1.recipe: bad piece " + piece);
            if (vu + n > code.size() || off + n > elf.size()) fail("vu1.recipe: piece outside the program: " + piece);
            std::memcpy(code.data() + vu, elf.data() + off, n);
        }
        char name[64];
        std::snprintf(name, sizeof name, "%s_%04lX.bin", key.c_str(), std::strtoul(entry.c_str(), nullptr, 16));
        std::ofstream(out / name, std::ios::binary).write(reinterpret_cast<const char *>(code.data()), static_cast<std::streamsize>(code.size()));
        ++count;
    }
    return count;
}

}  // namespace

int main(int argc, char **argv) {
    fs::path disc, data, kit = fs::path(argv[0]).parent_path();
    unsigned jobs = std::max(1u, std::thread::hardware_concurrency());
    bool keep = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--disc" && i + 1 < argc) disc = ps2::files::native(argv[++i]);
        else if (a == "--data" && i + 1 < argc) data = ps2::files::native(argv[++i]);
        else if (a == "--kit" && i + 1 < argc) kit = ps2::files::native(argv[++i]);
        else if (a == "--jobs" && i + 1 < argc) jobs = std::max(1, std::atoi(argv[++i]));
        else if (a == "--keep") keep = true;
        else fail("usage: ps2prepare --disc <image.iso> --data <folder> [--kit <folder>] [--jobs N] [--keep]");
    }
    if (disc.empty() || data.empty()) fail("usage: ps2prepare --disc <image.iso> --data <folder> [--kit <folder>] [--jobs N] [--keep]");
    kit = fs::absolute(kit);
    data = fs::absolute(data);
    const fs::path port = kit / "game", tools = kit / "tools";
    const auto started = std::chrono::steady_clock::now();

    progress(0.01, "Checking the disc");
    const auto expected = expected_programs(port / "manifest.json");
    if (expected.empty()) fail("the kit has no game/manifest.json");
    ps2::disc_check::Report report = ps2::disc_check::inspect(ps2::files::utf8(disc), expected);
    if (report.result != ps2::disc_check::Result::ok) {
        std::printf("wrong-input game %s\n", ps2::disc_check::describe(report, expected).c_str());
        return 2;
    }

    const fs::path game = data / "game", work = game / "work", library = game / kLibrary;
    const std::string stamp = std::string(kBuildVersion) + " " + report.sha256 + " " + read_text(kit / "kit-version.txt");
    if (fs::exists(library) && read_text(game / "stamp.txt") == stamp) {
        progress(1, "Already built");
        return 0;
    }
    std::error_code ec;
    fs::remove_all(work, ec);
    fs::create_directories(work / "src");

    progress(0.03, "Translating the game's program");
    // under its name on the disc: the translated code registers the program by its file name
    const fs::path elf = work / ps2::files::native(report.program).filename();
    std::ofstream(elf, std::ios::binary).write(reinterpret_cast<const char *>(report.executable.data()), static_cast<std::streamsize>(report.executable.size()));
    std::string translate = quote(tools / (std::string("eerecomp") + kExe)) + " " + quote(elf) + " --out " + quote(work / "src");
    for (const char *list : {"entries", "dynamic"})
        if (fs::exists(port / (std::string(list) + ".txt"))) translate += std::string(" --") + list + " " + quote(port / (std::string(list) + ".txt"));
    if (run(translate, work / "eerecomp.log") != 0) fail("translating failed, see " + ps2::files::utf8(work / "eerecomp.log"));

    if (fs::exists(port / "vu1.recipe")) {
        progress(0.06, "Translating the vector unit programs");
        const int images = build_vu_images(port / "vu1.recipe", report.executable, work / "vu1");
        if (run(quote(tools / (std::string("vurecomp") + kExe)) + " " + quote(work / "vu1") + " " + quote(work / "src"), work / "vurecomp.log") != 0)
            fail("vector unit programs failed, see " + ps2::files::utf8(work / "vurecomp.log"));
        if (read_text(work / "vurecomp.log").find("mismatch") != std::string::npos)
            fail("a vector unit program did not match its recipe (" + std::to_string(images) + " in the recipe)");
    }
    report.executable.clear();
    report.executable.shrink_to_fit();
    fs::remove(elf, ec);

    // compile every translated file, the largest first so the long ones do not end the build alone
    std::vector<fs::path> sources;
    for (const auto &e : fs::directory_iterator(work / "src"))
        if (e.path().extension() == ".cpp") sources.push_back(e.path());
    std::sort(sources.begin(), sources.end(), [](const fs::path &a, const fs::path &b) { return fs::file_size(a) > fs::file_size(b); });
    const fs::path cxx = tools / "bin" / (std::string("clang") + kExe);
    const std::string flags = read_text(kit / "compile-flags.txt");
    std::string common = quote(cxx) + expand_flags(flags, kit);
    common += " -I" + quote(work / "src");
    std::atomic<std::size_t> next{0}, done{0};
    std::atomic<bool> failed{false};
    std::string failed_file;
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < std::min<std::size_t>(jobs, sources.size()); ++t)
        pool.emplace_back([&] {
            for (std::size_t i; !failed && (i = next++) < sources.size();) {
                const fs::path &src = sources[i];
                const fs::path obj = fs::path(src).replace_extension(".obj"), log = fs::path(src).replace_extension(".log");
                if (run(common + " -c " + quote(src) + " -o " + quote(obj), log) != 0) {
                    std::lock_guard<std::mutex> lock(g_print);
                    if (!failed.exchange(true)) failed_file = ps2::files::utf8(log);
                    continue;
                }
                const std::size_t n = ++done;
                progress(0.08 + 0.87 * static_cast<double>(n) / static_cast<double>(sources.size()),
                         "Compiling the game (" + std::to_string(n) + " of " + std::to_string(sources.size()) + ")");
            }
        });
    for (auto &t : pool) t.join();
    if (failed) fail("compiling failed, see " + failed_file);

    progress(0.96, "Linking");
    {
        std::ofstream rsp(work / "link.rsp");
        for (const auto &s : sources) rsp << quote(fs::path(s).replace_extension(".obj")) << "\n";
    }
    std::string link = quote(tools / "bin" / kLinker) + expand_flags(read_text(kit / "link-flags.txt"), kit);
    link += " @" + quote(work / "link.rsp") + kOutput + quote(work / kLibrary);
    for (char &c : link) if (c == '\n' || c == '\r') c = ' ';
    if (run(link, work / "link.log") != 0) fail("linking failed, see " + ps2::files::utf8(work / "link.log"));

    fs::remove(library, ec);
    fs::rename(work / kLibrary, library, ec);
    if (ec) fail("cannot put the library in place: " + ec.message());
    std::ofstream(game / "stamp.txt", std::ios::binary) << stamp;
    if (!keep) fs::remove_all(work, ec);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    progress(1, "Ready (" + std::to_string(static_cast<int>(seconds)) + " s)");
    return 0;
}
