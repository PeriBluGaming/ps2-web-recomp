#include "ps2/files.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

// The UTF-8 file helpers: paths with spaces, non-ASCII characters and more than 260 characters,
// whole-file reads with a size limit, and atomic replacement (the old contents stay when writing
// fails, and no temporary file is left behind).

namespace fs = std::filesystem;
namespace files = ps2::files;

// remove_all does not add \\?\ for the long paths below the folder
void remove_tree(const fs::path &dir) {
    std::error_code ec;
#ifdef _WIN32
    fs::remove_all(fs::path(L"\\\\?\\" + fs::absolute(dir, ec).native()), ec);
#else
    fs::remove_all(dir, ec);
#endif
}

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char *message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };

    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / ("ps2 files " + std::to_string(std::random_device{}()));
    const std::string dir = files::utf8(base) + "/caf\xC3\xA9 \xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88 \xF0\x9F\x8E\xAE";
    fs::create_directories(files::native(dir), ec);
    check(!ec, "folder with spaces, accents, CJK and an emoji created");

    const std::string file = dir + "/saved game.bin";
    const std::string first = "first contents";
    check(files::write_atomic(file, first.data(), first.size()), "a new file is written");
    check(files::exists(file), "the file exists");
    check(!files::exists(file + ".tmp"), "no temporary file is left");
    std::vector<std::uint8_t> got;
    check(files::read_all(file, got, 1024) && std::string(got.begin(), got.end()) == first, "it reads back");
    std::string error;
    check(!files::read_all(file, got, 4, &error) && error == "file too large", "the size limit holds");

    const std::vector<std::uint8_t> big(3u << 20, 0xA5);
    check(files::write_atomic(file, big.data(), big.size()), "a larger file replaces it");
    check(files::read_all(file, got, 8u << 20) && got == big, "the larger file reads back whole");
    check(files::write_atomic(file, "", 0) && files::read_all(file, got, 16) && got.empty(), "an empty file");

    std::FILE *f = files::open(file, "wb");
    check(f != nullptr, "fopen through the helper");
    if (f) {
        std::fputs("via open", f);
        std::fclose(f);
    }
    check(files::read_all(file, got, 64) && std::string(got.begin(), got.end()) == "via open", "contents written via open");

    // a target that cannot be replaced: the old contents stay and the error says why
    const std::string locked = dir + "/locked";
    fs::create_directories(files::native(locked + "/child"), ec);  // a non-empty folder in the file's place
    error.clear();
    check(!files::write_atomic(locked, "x", 1, &error), "replacing a folder fails");
    check(!error.empty(), "with a reason");
    check(fs::is_directory(files::native(locked), ec), "the folder is untouched");
    check(!files::exists(locked + ".tmp"), "no temporary file is left after a failure");
    check(!files::write_atomic(dir + "/no such folder/file", "x", 1, &error), "writing into a missing folder fails");

    // more than 260 characters
    std::string long_dir = dir;
    while (long_dir.size() < 320) long_dir += "/a rather long folder name";
    fs::create_directories(files::native(long_dir), ec);
    check(!ec, "long folder created");
    const std::string long_file = long_dir + "/memory card.ps2";
    check(long_file.size() > 260, "the path is longer than MAX_PATH");
    check(files::write_atomic(long_file, first.data(), first.size()), "a file under a long path is written");
    check(files::read_all(long_file, got, 1024) && std::string(got.begin(), got.end()) == first, "and reads back");
    f = files::open(long_file, "rb");
    check(f != nullptr, "and opens with fopen");
    if (f) std::fclose(f);

    // utf8() undoes native()
    check(files::utf8(files::native(file)) == files::utf8(fs::path(files::native(file))), "utf8 round trip");
#ifdef _WIN32
    check(files::native(long_file).native().rfind(L"\\\\?\\", 0) == 0, "long paths get the \\\\?\\ prefix");
    check(files::utf8(files::native(long_file)).rfind("\\\\?\\", 0) != 0, "and utf8 drops it again");
#endif

    remove_tree(base);
    if (failures) return 1;
    std::puts("files PASS");
    return 0;
}
