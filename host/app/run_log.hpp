#pragma once

// The program's own log file. Started from a launcher (Steam, a desktop shortcut) its messages on
// stderr go nowhere a person can find them; with this they also land in <folder>/ps2run-<date>-<time>.log,
// and still reach stderr as before. Every write to stderr counts, the libraries' own included.

#include <string>

namespace run_log {

// Catches stderr from now on, keeping it in memory until open() names the folder. Call first thing.
void start();

// Writes what was caught so far into a new file in `folder` (created if missing) and everything from
// then on; keeps the newest `keep` logs there. Returns the file's path (empty: no log file).
std::string open(const std::string &folder, int keep = 10);

// Gives stderr back and writes the rest into the file; runs by itself at exit.
void stop();

}
