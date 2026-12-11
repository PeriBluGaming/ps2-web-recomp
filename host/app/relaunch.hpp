#pragma once

// Starting the program again, for the return to the main menu: the runtime cannot reset a running
// game in place, so a fresh process starts with --menu instead.
//
// POSIX: the process image is replaced (execv): same process, same terminal, no second process.
// Windows: a new process starts, inheriting only the standard handles, and the caller exits at
// once without waiting for it.

#include <string>
#include <vector>

namespace app {

// args excludes the program itself. True on Windows when the new process runs (the caller must exit
// now); on POSIX it returns only when it failed.
bool relaunch(const std::vector<std::string> &args, std::string &error);

}
