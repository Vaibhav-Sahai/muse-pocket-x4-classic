// Shared by the simulator's own files. The firmware never sees this.
#pragma once
#include "fake_idf.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace sim {
// --- kernel.cpp: tasks and time ---
//
// One firmware task runs at a time, the highest priority one that is ready, and
// simulated time moves only when every task is waiting. The same commands
// therefore always give the same result. All state in the simulator is guarded by one lock,
// which a firmware task holds whenever it runs.
void lock();
void unlock();
int64_t now();             // microseconds since this boot
void spend(int64_t us);    // time passes without letting another task run
void sleep_for(int64_t us); // the calling task waits
void run_for(int64_t us);  // from the command thread: let that much time pass, then stop
// From the command thread: follow the wall clock from now on. With skip_refreshes, time jumps
// ahead while the panel is busy, unless a button is down: that would make it a long press.
void run_live(double speed, bool skip_refreshes);
void wake_up();            // from the command thread, after changing something in live mode
[[noreturn]] void deep_sleep(std::function<bool()> wakes);
bool asleep();
int64_t time_left(); // what remains of the current run_for()

// --- devices.cpp: everything wired to the chip ---
struct World {
    std::string state_dir;
    int battery = 80; // percent, or -1 for no gauge
    std::string gauge = "running"; // or asleep, stuck (starting for ever) or silent
    bool charging = false;
    bool crosspoint_verified = true;
};
extern World world;
void set_gauge(const std::string &condition);
void set_button(int gpio, bool pressed);
bool any_button_down();
bool panel_busy();
void set_held_pins(uint64_t mask); // pins still latched from before a deep sleep
void load_storage();
void seed_random(uint32_t seed);
[[noreturn]] void reboot(const char *reason);

// --- main.cpp: messages to reader.py ---
void send(char type, const void *data, size_t size);
extern int warnings; // things a real panel or chip would not forgive
} // namespace sim
