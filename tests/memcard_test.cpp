#include "iop/sio2.hpp"
#include "ps2/files.hpp"
#include "ps2/system.hpp"

#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <random>
#include <string>
#include <vector>

// Saving the memory card, driven through the SIO2 registers the way the IOP's card driver does it
// (no game needed): nothing is written while the card is unchanged, a write command makes it dirty,
// the debounced flush waits for a quiet spell, save_cards writes at once (the main menu's return
// path), a card file that cannot be replaced keeps the card dirty with a reason and the old file,
// and the next try succeeds. Paths hold spaces and non-ASCII characters.

namespace fs = std::filesystem;
namespace files = ps2::files;
namespace sio2 = ps2::iop::sio2;

namespace {

constexpr std::size_t kPageBytes = 528, kCardBytes = kPageBytes * 0x4000;

// One SIO2 command to the memory card port: <in> bytes go out, as many bytes come back.
void command(std::initializer_list<std::uint8_t> in) {
    sio2::write(0x1F808268u, 0xC);  // reset the queue
    const std::uint32_t size = static_cast<std::uint32_t>(in.size());
    sio2::write(0x1F808200u, 2u | (size << 8) | (size << 18));
    for (std::uint8_t b : in) sio2::write(0x1F808260u, b);
}

void write_page_bytes(std::uint32_t page, std::initializer_list<std::uint8_t> bytes) {
    command({0x81, 0x22, static_cast<std::uint8_t>(page), static_cast<std::uint8_t>(page >> 8), 0, 0, 0, 0, 0});
    std::vector<std::uint8_t> in{0x81, 0x42, static_cast<std::uint8_t>(bytes.size())};
    in.insert(in.end(), bytes.begin(), bytes.end());
    in.push_back(0);
    in.push_back(0);
    sio2::write(0x1F808268u, 0xC);
    const std::uint32_t size = static_cast<std::uint32_t>(in.size());
    sio2::write(0x1F808200u, 2u | (size << 8) | (size << 18));
    for (std::uint8_t b : in) sio2::write(0x1F808260u, b);
}

std::vector<std::uint8_t> read_file(const std::string &path) {
    std::vector<std::uint8_t> out;
    files::read_all(path, out, 16u << 20);
    return out;
}

void remove_tree(const fs::path &dir) {
    std::error_code ec;
#ifdef _WIN32
    fs::remove_all(fs::path(L"\\\\?\\" + fs::absolute(dir, ec).native()), ec);
#else
    fs::remove_all(dir, ec);
#endif
}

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
    const fs::path base = fs::temp_directory_path() / ("ps2 memcard " + std::to_string(std::random_device{}()));
    const std::string dir = files::utf8(base) + "/Memory Cards \xC3\xA9t\xC3\xA9 \xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x89";
    fs::create_directories(files::native(dir), ec);
    const std::string card = dir + "/slot1.ps2";
    ps2::g_options.memcard_path = card;
    sio2::reset();  // inserts the card: a new, unformatted one

    std::string error;
    check(!sio2::cards_unsaved(), "a new card has nothing to save");
    check(sio2::save_cards(error) && !files::exists(card), "and saving it writes nothing");

    write_page_bytes(5, {0xDE, 0xAD, 0xBE, 0xEF});
    check(sio2::cards_unsaved(), "a write command makes the card dirty");
    for (int i = 0; i < 49; ++i) sio2::flush_cards();
    check(sio2::cards_unsaved() && !files::exists(card), "the debounced flush waits for 50 quiet frames");
    sio2::flush_cards();
    check(!sio2::cards_unsaved() && files::exists(card), "and then writes the card");
    std::vector<std::uint8_t> data = read_file(card);
    check(data.size() == kCardBytes, "a whole card");
    check(data.size() == kCardBytes && data[5 * kPageBytes] == 0xDE && data[5 * kPageBytes + 3] == 0xEF && data[5 * kPageBytes + 4] == 0xFF,
          "with the written bytes in place");

    write_page_bytes(9, {0x11, 0x22});
    check(sio2::save_cards(error) && !sio2::cards_unsaved(), "save_cards writes at once");
    data = read_file(card);
    check(data.size() == kCardBytes && data[9 * kPageBytes] == 0x11 && data[5 * kPageBytes] == 0xDE, "both changes are in the file");
    check(!files::exists(card + ".tmp"), "no temporary file is left");

    // the card file cannot be replaced (a folder in its place): the card stays dirty, the error says
    // why, and nothing is lost
    const std::string blocked = dir + "/blocked.ps2";
    fs::create_directories(files::native(blocked + "/inside"), ec);
    ps2::g_options.memcard_path = blocked;
    write_page_bytes(12, {0x33});
    error.clear();
    check(!sio2::save_cards(error) && !error.empty(), "a failed save reports a reason");
    check(sio2::cards_unsaved(), "and the card stays dirty");
    for (int i = 0; i < 60; ++i) sio2::flush_cards();
    check(sio2::cards_unsaved(), "the flush keeps trying without losing the change");
    ps2::g_options.memcard_path = card;
    check(sio2::save_cards(error) && !sio2::cards_unsaved(), "the next save succeeds");
    data = read_file(card);
    check(data.size() == kCardBytes && data[12 * kPageBytes] == 0x33 && data[9 * kPageBytes] == 0x11, "with every change");

    remove_tree(base);
    if (failures) return 1;
    std::puts("memory card saving PASS");
    return 0;
}
