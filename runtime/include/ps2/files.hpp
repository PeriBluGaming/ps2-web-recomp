#pragma once

// Files named by UTF-8 strings, on every platform.
//
// On Windows the C runtime reads narrow paths in the ANSI code page, so a path with characters
// outside it (or longer than MAX_PATH) cannot be opened with fopen or std::ifstream. These
// helpers turn a UTF-8 path into the native form first, with the \\?\ prefix for long absolute
// paths. Elsewhere they pass the path through unchanged.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace ps2::files {

std::filesystem::path native(const std::string &utf8);
std::string utf8(const std::filesystem::path &path);

std::FILE *open(const std::string &utf8, const char *mode);
bool exists(const std::string &utf8);
// Reads at most max_bytes; false when the file cannot be opened or is larger.
bool read_all(const std::string &utf8, std::vector<std::uint8_t> &out, std::size_t max_bytes, std::string *error = nullptr);

// Writes a whole file so that a crash or a full disk leaves either the old or the new contents,
// never a mix: the data goes to <file>.tmp, is flushed to the disk, and then replaces the file.
bool write_atomic(const std::string &utf8, const void *data, std::size_t size, std::string *error = nullptr);

// The last system error as text (errno, or GetLastError on Windows).
std::string last_error();

}
