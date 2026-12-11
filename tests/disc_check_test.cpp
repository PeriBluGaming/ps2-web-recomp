#include "ps2/disc_check.hpp"
#include "ps2/files.hpp"
#include "ps2/sha256.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

// The disc image check of the main menu, on synthetic ISO 9660 images built here (no game data):
// a good image, other games, regions and revisions, images that are not PS2 discs, cut short or
// damaged, paths with spaces, non-ASCII characters and more than 260 characters, and random
// damage, which must give a result and never a crash.

namespace {

namespace fs = std::filesystem;
namespace dc = ps2::disc_check;
constexpr std::size_t kSector = 2048;

struct File {
    std::string name;  // upper case, in the root or in folder "GAME"
    std::vector<std::uint8_t> data;
    bool in_folder = false;
};

void put32(std::vector<std::uint8_t> &img, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) img[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    for (int i = 0; i < 4; ++i) img[at + 4 + i] = static_cast<std::uint8_t>(v >> (24 - 8 * i));  // big-endian half
}

std::size_t record(std::vector<std::uint8_t> &img, std::size_t at, const std::string &name, std::uint32_t lba, std::uint32_t size, bool dir) {
    const std::size_t len = 33 + name.size() + ((33 + name.size()) & 1);
    img[at] = static_cast<std::uint8_t>(len);
    put32(img, at + 2, lba);
    put32(img, at + 10, size);
    img[at + 25] = dir ? 2 : 0;
    img[at + 32] = static_cast<std::uint8_t>(name.size());
    std::memcpy(&img[at + 33], name.data(), name.size());
    return at + len;
}

// Sectors: 16 volume descriptor, 17 terminator, 18 root folder, 19 folder GAME, files from 20.
std::vector<std::uint8_t> make_iso(const std::vector<File> &files) {
    std::size_t sectors = 20;
    std::vector<std::uint32_t> lba;
    for (const File &f : files) {
        lba.push_back(static_cast<std::uint32_t>(sectors));
        sectors += (f.data.size() + kSector - 1) / kSector + 1;
    }
    std::vector<std::uint8_t> img(sectors * kSector, 0);
    std::uint8_t *pvd = &img[16 * kSector];
    pvd[0] = 1;
    std::memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    put32(img, 16 * kSector + 80, static_cast<std::uint32_t>(sectors));
    record(img, 16 * kSector + 156, std::string(1, '\0'), 18, kSector, true);
    img[17 * kSector] = 255;
    std::memcpy(&img[17 * kSector + 1], "CD001", 5);
    std::size_t root = record(img, 18 * kSector, std::string(1, '\0'), 18, kSector, true);
    root = record(img, root, std::string(1, '\1'), 18, kSector, true);
    root = record(img, root, "GAME", 19, kSector, true);
    std::size_t sub = record(img, 19 * kSector, std::string(1, '\0'), 19, kSector, true);
    sub = record(img, sub, std::string(1, '\1'), 18, kSector, true);
    for (std::size_t i = 0; i < files.size(); ++i) {
        const File &f = files[i];
        std::size_t &at = f.in_folder ? sub : root;
        at = record(img, at, f.name + ";1", lba[i], static_cast<std::uint32_t>(f.data.size()), false);
        std::memcpy(&img[lba[i] * kSector], f.data.data(), f.data.size());
    }
    return img;
}

std::vector<std::uint8_t> bytes(const std::string &s) { return {s.begin(), s.end()}; }

std::vector<std::uint8_t> program(std::uint8_t seed) {
    std::vector<std::uint8_t> p(70000);
    p[0] = 0x7f, p[1] = 'E', p[2] = 'L', p[3] = 'F';
    for (std::size_t i = 4; i < p.size(); ++i) p[i] = static_cast<std::uint8_t>(i * 31 + seed);
    return p;
}

void remove_tree(const fs::path &dir) {
    std::error_code ec;
#ifdef _WIN32
    fs::remove_all(fs::path(L"\\\\?\\" + fs::absolute(dir, ec).native()), ec);
#else
    fs::remove_all(dir, ec);
#endif
}

bool write(const std::string &path, const std::vector<std::uint8_t> &data) { return ps2::files::write_atomic(path, data.data(), data.size()); }

}

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char *message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };

    // SHA-256 test vectors (FIPS 180-4 examples)
    check(ps2::sha256_hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 of abc");
    check(ps2::sha256_hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 of nothing");
    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(ps2::sha256_hex(two, std::strlen(two)) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256 of two blocks");

    // SYSTEM.CNF and names
    check(dc::boot_line("BOOT2 = cdrom0:\\SLUS_123.45;1\r\nVER = 1.00\r\n") == "cdrom0:\\SLUS_123.45;1", "boot line with spaces");
    check(dc::boot_line("BOOT2\t=\tcdrom0:\\SLES_500.01;1\n") == "cdrom0:\\SLES_500.01;1", "boot line with tabs");
    check(dc::boot_line("  boot2 =  cdrom0:\\GAME\\MAIN.ELF;1  \n") == "cdrom0:\\GAME\\MAIN.ELF;1", "boot line in lower case");
    check(dc::boot_line("BOOT = cdrom0:\\PSX.EXE;1\n").empty(), "a PS1 disc names no BOOT2");
    check(dc::program_of("cdrom0:\\GAME\\MAIN.ELF;1") == "GAME/MAIN.ELF", "program in a folder");
    check(dc::serial_of("SLUS_123.45") == "SLUS-12345", "serial of a program name");
    check(dc::serial_of("GAME/MAIN.ELF").empty(), "no serial for other names");
    check(dc::region_of("SLES-50001") == "PAL" && dc::region_of("SLPM-65001") == "NTSC-J" && dc::region_of("SCUS-97101") == "NTSC-U/C", "regions");

    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / ("ps2 disc check " + std::to_string(std::random_device{}()));
    // spaces and characters outside any ANSI code page in the folder name
    const std::string dir = ps2::files::utf8(base) + "/\xC3\x84rger \xE6\xB8\xAC\xE8\xA9\xA6 disc";
    fs::create_directories(ps2::files::native(dir), ec);
    check(!ec, "test folder created");

    const std::vector<std::uint8_t> exe = program(1);
    const std::string cnf = "BOOT2 = cdrom0:\\SLUS_123.45;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n";
    const std::vector<dc::Expected> expected{{"SLUS_123.45", "SLUS-12345", ps2::sha256_hex(exe.data(), exe.size())}};
    const auto inspect = [&](const std::string &name, const std::vector<std::uint8_t> &image, const std::vector<dc::Expected> &want) {
        const std::string path = dir + "/" + name;
        write(path, image);
        return dc::inspect(path, want);
    };

    const std::vector<std::uint8_t> good = make_iso({{"SYSTEM.CNF", bytes(cnf)}, {"SLUS_123.45", exe}});
    dc::Report r = inspect("good image.iso", good, expected);
    check(r.result == dc::Result::ok, "a good image is accepted");
    check(r.executable == exe, "the program's bytes come with it");
    check(r.serial == "SLUS-12345" && r.region == "NTSC-U/C" && r.boot == "cdrom0:\\SLUS_123.45;1", "serial, region and boot line");
    check(dc::inspect(dir + "/good image.iso", {{"SLUS_123.45", "SLUS-12345", ""}}).result == dc::Result::ok, "name only, without a checksum");

    r = inspect("good image.iso", good, {{"SLUS_123.45", "SLUS-12345", std::string(64, '0')}});
    check(r.result == dc::Result::wrong_revision, "another revision is told apart");
    r = inspect("good image.iso", good, {{"SLES_500.01", "SLES-50001", ""}});
    check(r.result == dc::Result::wrong_game, "another game or region is told apart");
    check(dc::describe(r, {{"SLES_500.01", "SLES-50001", ""}}).find("PAL") != std::string::npos, "the message names the build's region");
    // a build with two programs accepts either
    check(dc::inspect(dir + "/good image.iso", {{"SLES_500.01", "SLES-50001", ""}, expected[0]}).match == 1, "the second of two programs matches");

    check(inspect("folder program.iso", make_iso({{"SYSTEM.CNF", bytes("BOOT2 = cdrom0:\\GAME\\MAIN.ELF;1\n")}, {"MAIN.ELF", exe, true}}),
                  {{"GAME/MAIN.ELF", "", ""}}).result == dc::Result::ok,
          "a program in a folder is found");
    check(inspect("no cnf.iso", make_iso({{"SLUS_123.45", exe}}), expected).result == dc::Result::no_system_cnf, "no SYSTEM.CNF");
    check(inspect("no boot2.iso", make_iso({{"SYSTEM.CNF", bytes("BOOT = cdrom0:\\PSX.EXE;1\n")}}), expected).result == dc::Result::no_boot2, "no BOOT2");
    check(inspect("missing program.iso", make_iso({{"SYSTEM.CNF", bytes(cnf)}}), expected).result == dc::Result::program_missing, "the program is missing");

    std::vector<std::uint8_t> cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(good.size() - 3 * kSector));
    check(inspect("cut.iso", cut, expected).result == dc::Result::incomplete, "an image cut short");

    std::vector<std::uint8_t> bad = good;
    put32(bad, 16 * kSector + 158, 1u << 30);  // root folder far past the end
    check(inspect("bad root.iso", bad, expected).result == dc::Result::damaged, "a root folder outside the image");
    bad = good;
    bad[18 * kSector] = 20;  // a folder record shorter than possible
    check(inspect("bad record.iso", bad, expected).result == dc::Result::damaged, "a broken folder record");
    bad = good;
    put32(bad, 16 * kSector + 166, 0xFFFFFFF0u);  // a huge root folder
    check(inspect("huge folder.iso", bad, expected).result == dc::Result::damaged, "a root folder of 4 GB");
    bad = good;
    {
        // the program's size reaching past the end of the image (and the volume size made to fit)
        const std::size_t rec = 18 * kSector + 34 + 34 + 38 + 46;  // ".", "..", "GAME", "SYSTEM.CNF;1", then the program
        put32(bad, rec + 10, 30u << 20);
        check(inspect("long program.iso", bad, expected).result == dc::Result::damaged, "a program reaching past the end");
    }

    check(inspect("random.iso", std::vector<std::uint8_t>(40 * kSector, 0x5A), expected).result == dc::Result::not_iso, "not an ISO");
    std::vector<std::uint8_t> raw(40 * 2352, 0);
    std::memcpy(&raw[16 * 2352 + 16 + 1], "CD001", 5);
    check(inspect("raw.bin", raw, expected).result == dc::Result::raw_sectors, "a raw 2352-byte image");
    check(inspect("empty.iso", {}, expected).result == dc::Result::not_iso, "an empty file");
    check(dc::inspect(dir + "/not there.iso", expected).result == dc::Result::not_found, "a missing file");
    check(dc::inspect(dir, expected).result == dc::Result::unreadable, "a folder instead of a file");
    check(dc::inspect("", expected).result == dc::Result::not_found, "no path");

    // more than 260 characters
    std::string long_dir = dir;
    while (long_dir.size() < 300) long_dir += "/a folder with a long name";
    fs::create_directories(ps2::files::native(long_dir), ec);
    check(!ec, "long folder created");
    write(long_dir + "/good.iso", good);
    check(dc::inspect(long_dir + "/good.iso", expected).result == dc::Result::ok, "an image under a path of more than 260 characters");

    // random damage: always a result, never a crash or a hang
    std::mt19937 rng(12345);
    int accepted = 0;
    for (int round = 0; round < 400; ++round) {
        std::vector<std::uint8_t> img = good;
        const int flips = 1 + static_cast<int>(rng() % 24);
        for (int i = 0; i < flips; ++i) img[16 * kSector + rng() % (5 * kSector)] = static_cast<std::uint8_t>(rng());
        if (round % 3 == 0) img.resize(rng() % img.size());
        const dc::Report fuzz = inspect("fuzz.iso", img, expected);
        if (fuzz.result == dc::Result::ok) {
            ++accepted;
            check(fuzz.executable == exe, "an accepted damaged image still carries the exact program");
        }
        (void)dc::describe(fuzz, expected);
    }
    std::printf("random damage: %d of 400 images still accepted (unharmed structures), none crashed\n", accepted);

    remove_tree(base);
    if (failures) return 1;
    std::puts("disc image check PASS");
    return 0;
}
