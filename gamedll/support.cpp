// The few symbols the game library needs that no library provides here: on Windows _fltused (any
// floating point use asks for it), and on every system the two names the program looks the
// translated code up by.
#ifdef _WIN32
extern "C" int _fltused = 0;
#define PS2_EXPORT __declspec(dllexport)
#else
#define PS2_EXPORT __attribute__((visibility("default")))
#endif
void register_generated_code();
void register_generated_vu();
extern "C" PS2_EXPORT void ps2_register_generated_code() { register_generated_code(); }
extern "C" PS2_EXPORT void ps2_register_generated_vu() { register_generated_vu(); }
