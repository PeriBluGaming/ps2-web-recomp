#pragma once

#include "cpu.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ps2 {

inline constexpr std::uint64_t kEeClock = 294912000ull;
inline constexpr std::uint32_t kHandlerReturn = 0x00001000u;
inline constexpr std::uint32_t kIdle = 0x00001010u;

extern Cpu g_cpu;

struct Press {
    std::uint64_t frame;
    std::uint32_t frames;
    std::uint16_t buttons;
    std::uint8_t stick = 0;
};

struct Patch {
    std::uint8_t place;
    std::uint8_t bytes;
    std::uint32_t address;
    std::uint64_t value;
    // 0: always applied; 1 to 64: a switchable group (a cheat), applied while its bit of
    // set_patch_groups is on
    std::uint8_t group = 0;
    // not 0: no write but a condition (PCSX2's extended D and E codes): 1 the halfword at
    // `address` equals `value`, 2 it differs; when it does not hold, the next `bytes` patches of
    // the list are left out
    std::uint8_t test = 0;
    // not 0: `address` holds a pointer (PCSX2's extended 6 code), and the write goes to where it
    // points plus `offset`; while it does not point into main memory, nothing is written
    std::uint8_t pointer = 0;
    // not 0, in a group: when the group is switched off, the bytes the write found when the group
    // was switched on are put back (a game's own switch a cheat turned on goes off again)
    std::uint8_t restore = 0;
    std::uint32_t offset = 0;
};

struct AxisPress {
    std::uint64_t frame;
    std::uint32_t frames;
    int axis;
    std::uint8_t value;
};

struct Options {
    bool trace_syscalls = false;
    bool trace_io = false;
    bool trace_threads = false;
    bool pal = true;
    bool widescreen = false;
    // internal resolution of the GPU renderer (1 to 3), read when graphics start; PS2_SCALE wins
    std::uint32_t render_scale = 1;
    bool rate_forced = false;
    std::uint64_t max_frames = 0;
    std::string misses_path;
    // Exploring runs: where the calls and jumps the game rewrote in its own code are listed
    // (eerecomp --dynamic), compared with the words loaded from its executable
    std::string code_patches_path;
    std::string disc_path;
    // read the disc image ahead on a thread of its own (interactive runs): a slow drive then stalls
    // neither picture nor sound, but read timing follows the drive, so exact runs leave it off.
    // PS2_DISC_THREAD=0 or 1 overrides it.
    bool background_disc = false;
    bool trace_iop_modules = false;
    bool trace_iop_hle = false;
    std::string frames_dir;
    std::uint32_t frame_every = 60;
    std::vector<Press> presses;
    std::vector<AxisPress> axis_presses;
    std::vector<Patch> patches;
    std::function<void()> on_vblank;
    std::function<void(const std::string &name, const std::uint8_t *code, std::size_t size)> on_vu_program;
    std::string vu_record_dir;
    std::function<void(const std::string &token)> on_miss;
    bool interpret = false;
    std::string memcard_path;
    std::function<void()> on_memcard_saved;
    std::string save_state_path;
    std::uint64_t save_state_frame = 0;
    // Called on the emulation thread when it stops for a pause (true) and before it goes on (false);
    // a halt during the pause ends it without the second call.
    std::function<void(bool paused)> on_pause;
    // For hosts without a separate presenting thread: called over and over on the emulation thread
    // while it is paused, in place of sleeping, so the host can keep its window and UI alive.
    std::function<void()> while_paused;
};

extern Options g_options;

struct ThreadContext {
    Reg128 r[32];
    Reg128 hi, lo;
    std::uint32_t sa, pc;
    std::uint32_t f[32];
    std::uint32_t facc, fcr31;
};

void save_context(const Cpu &c, ThreadContext &t);
void load_context(Cpu &c, const ThreadContext &t);

std::uint64_t now();
std::uint64_t hblank_cycles();
void set_budget(Cpu &c, std::int64_t cycles);
void schedule(int event, std::uint64_t at, std::function<void()> action);
std::uint64_t scheduled_at(int event);
bool preempt(Cpu &c);

bool has_code(std::uint32_t pc);
void raise_intc(unsigned cause);
void request_reschedule();
void request_iop_sync();
void sync_iop();

bool load_elf(const std::string &path, std::uint32_t &entry);
// The same for an executable already in memory, e.g. read from a disc image.
bool load_elf_data(const std::vector<std::uint8_t> &data, std::uint32_t &entry);
void boot(std::uint32_t entry, const std::vector<std::string> &args);
int run();
void halt(const std::string &reason);
bool save_state(const std::string &path);
bool load_state(const std::string &path);
bool load_state(const std::uint8_t *data, std::size_t size);
bool halted();
const std::string &halt_reason();

// Pausing the emulated machine. request_pause() asks the emulation thread to stop at its next safe
// point, the one savestates use: EE and IOP stand still, the VU thread has drained, emulated time
// (cycles, timers, DMA, interrupts) does not advance. Each caller holds the pause with its own bit
// and resume() lets go of that bit only: the machine goes on once nobody holds it any more, so an
// open menu stays paused when something else resumes. Both return at once, may be called from any
// thread and may be repeated; halt() also ends a pause, so a paused program can quit.
// pause_state() is paused once the emulation thread has really stopped.
enum PauseHolder : std::uint32_t {
    pause_menu = 1u << 0,  // the in-game menu
    pause_host = 1u << 1,  // free for the host program itself (not used yet)
    pause_test = 1u << 2,  // automatic tests
};
enum class PauseState { running, pausing, paused };
void request_pause(std::uint32_t holder);
void resume(std::uint32_t holder);
PauseState pause_state();
std::uint64_t frame_count();

bool display_frame(std::vector<std::uint32_t> &rgba, std::uint32_t &width, std::uint32_t &height);

struct WindowTarget {
    // Windows: display is the HINSTANCE, surface the HWND
    enum Kind { X11, Wayland, Canvas, Metal, Windows } kind = X11;
    void *display = nullptr;
    std::uint64_t window = 0;
    void *surface = nullptr;
    const char *selector = nullptr;
    std::uint32_t width = 0, height = 0;
};

// Lets the WebGPU renderer present straight to a window or canvas instead of handing frames back.
bool attach_window(const WindowTarget &target);
void resize_window(std::uint32_t width, std::uint32_t height);
// The window waits for the display's refresh before showing a frame (no tearing, a little more
// latency). Off by default; any thread, from the next frame on, also before attach_window.
void set_vsync(bool on);

// The renderer's own WebGPU objects, for a host that draws over the picture with the same
// device (an overlay UI). The pointers are the WGPUInstance, WGPUAdapter, WGPUDevice and WGPUQueue
// handles, surface_format a WGPUTextureFormat. False until attach_window has succeeded.
struct GpuHandles {
    void *instance = nullptr, *adapter = nullptr, *device = nullptr, *queue = nullptr;
    std::uint32_t surface_format = 0;
    std::uint32_t backend = 0;  // WGPUBackendType
};
bool gpu_handles(GpuHandles &out);

// Called inside the render pass that puts a frame on the window, after the game's picture, on the
// thread that presents. pass is the WGPURenderPassEncoder; width and height are the surface size.
// Set it before the emulation starts and clear it (nullptr) before the device goes away.
using PresentOverlay = void (*)(void *pass, std::uint32_t width, std::uint32_t height, void *user);
void set_present_overlay(PresentOverlay overlay, void *user);
bool present_frame();
// Puts the last frame the game presented on the window again, overlay included, without running
// the emulation. For the presenting thread while paused; false when there is no window.
bool present_paused_frame();
// Writes a changed memory card at once, through a temporary file. Call it only while the emulation
// is paused or has stopped. False, with the reason, when it cannot be written.
bool save_memory_cards(std::string &error);
void init_graphics();
void start_render_thread();
void start_vu_thread();
void run_vu_thread();
void flush_vu_thread();
bool select_program(const std::string &name);
// With code_patches_path set: keep the main program's code words as loaded, and at the end list
// the jumps and calls among them that the game rewrote while it ran.
void snapshot_code();
void report_code_patches();
// The executables this build translated by name (as register_program named them).
std::vector<std::string> translated_programs();
bool load_exec(Cpu &c, const std::string &path, const std::vector<std::string> &args);
const std::string &active_program();
double vu_thread_idle_ms();
double thread_waited_ms(int role);
std::uint64_t vu1_interpreted_calls();
void post_present();
enum class Rendered { idle, presented, busy };
Rendered render_pending(bool surface, const std::function<void(const std::uint32_t *rgba, std::uint32_t width, std::uint32_t height)> &copy,
                        const std::function<void()> &before_present, double budget_ms);
void wait_render_work(int timeout_ms);
void wake_render_thread();
bool copy_frame(std::vector<std::uint32_t> &rgba, std::uint32_t &width, std::uint32_t &height);
bool parse_press(const std::string &spec, Press &press);
bool parse_axis(const std::string &spec, AxisPress &press);
bool load_patches(const std::string &path);
// The switchable patch groups that are on: bit n for group n + 1. Any thread; the next frame's
// patches follow it. A group switched off leaves memory as the game keeps it from then on.
void set_patch_groups(std::uint64_t on);
// Whether the address lies in code this build translated (the boot program or a code window the
// game rewrites). Writing there changes memory, not the translated code: a patch of such a word
// needs a new translation to take effect.
bool translated_address(std::uint32_t address);
// Picture effects a port lets the player turn down (a game's effects file, host/app/effects.hpp):
// a GS draw that matches a rule is drawn with half its FIX blend factor at level 1 and left out
// at level 2; level 0 draws everything as the game asks. A field of -1 matches any value.
struct EffectRule {
    int prim = -1;            // PRIM's type, 0 to 7 (6: sprite)
    int frame = -1;           // FRAME's FBP
    int frame_width = -1;     // FRAME's FBW
    int texture = -1;         // TEX0's TBP0 (the draw must be textured)
    int texture_format = -1;  // TEX0's PSM (the draw must be textured)
    int blend = -1;           // ALPHA's low byte: A, B, C and D (the draw must blend)
};
// Before the game starts.
void set_effect_rules(const std::vector<EffectRule> &rules);
// Any thread; the next draw follows it.
void set_effect_level(int level);
double gpu_busy_ms();
void browser_yield();
std::uint64_t frames_run();
std::uint64_t primitives_drawn();
// pad 0 is the first controller port, pad 1 the second, which starts unplugged
void set_pad_buttons(std::uint16_t pressed, int pad = 0);
void set_pad_axis(int axis, std::uint8_t value, int pad = 0);
void set_pad_pressure(int button, std::uint8_t value, int pad = 0);
void set_pad_connected(int pad, bool connected);
std::uint16_t pad_rumble(int pad = 0);
void set_audio_sink(std::function<void(const std::int16_t *samples, std::size_t frames)> sink);

}
