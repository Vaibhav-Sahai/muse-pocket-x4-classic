// Refresh and power times are what owners of an X4 or X4 Pro with the same controller
// measured at the panel's BUSY pin; docs/simulator.md lists the sources. Everything marked
// "estimate" is a plausible value nobody measured.
#include "panel.h"
#include "simulator.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <random>

namespace sim {
namespace {
constexpr int64_t MS = 1000;
constexpr int64_t RESET_US = 10 * MS; // estimate

struct Times {
    int64_t full, fast, power_on, power_off;
};
constexpr Times SSD1677 = {3800 * MS, 500 * MS, 84 * MS, 139 * MS};
constexpr Times UC8179 = {1500 * MS, 560 * MS, 127 * MS, 82 * MS};
constexpr Times UC8279 = {1327 * MS, 483 * MS, 40 * MS, 77 * MS};
constexpr int64_t SSD1677_HALF_US = 1690 * MS; // a clear with a faked temperature

constexpr float GHOST = 0.08f; // estimate: how much of the old picture a CHANGE refresh leaves

using Plane = std::vector<uint8_t>;

bool bit_at(const Plane &plane, int row, int x) {
    return plane[row * (GLASS_W / 8) + x / 8] & (0x80 >> (x % 8));
}

// Controller memory holds noise until something writes it.
void fill_with_noise(Plane &plane) {
    static std::mt19937 noise(1677);
    for (uint8_t &byte : plane) {
        byte = uint8_t(noise());
    }
}
} // namespace

void Glass::start(Waveform waveform, int64_t now, int64_t length) {
    settle(now);
    from_ = ink;
    std::fill(target_.begin(), target_.end(), int8_t(-1));
    waveform_ = waveform;
    started_ = now;
    length_ = length;
    moving_ = true;
    ++(waveform == CLEAR ? cleared : changed);
}

void Glass::drive(int pixel, bool white) {
    target_[pixel] = white;
}

float Glass::level(int pixel, float progress) const {
    float target = target_[pixel], from = from_[pixel];
    auto between = [](float a, float b, float t) { return a + (b - a) * t * t * (3 - 2 * t); };
    if (waveform_ == CHANGE) {
        return between(from, target + (from - target) * GHOST, progress);
    }
    // The flashes of a clearing refresh: negative, black, white, picture. Order is an estimate.
    const float stops[] = {from, 1 - target, 0, 1, target};
    int step = std::min(int(progress * 4), 3);
    return between(stops[step], stops[step + 1], progress * 4 - step);
}

void Glass::settle(int64_t now) {
    if (!moving_) {
        return;
    }
    float progress = std::clamp(float(now - started_) / float(length_), 0.0f, 1.0f);
    for (int pixel = 0; pixel < GLASS_PIXELS; ++pixel) {
        if (target_[pixel] >= 0) {
            ink[pixel] = level(pixel, progress);
        }
    }
    moving_ = progress < 1;
}

bool Panel::busy() const {
    return now() < busy_until_;
}

void Panel::stay_busy(int64_t us) {
    busy_until_ = now() + us;
}

void Panel::complain(const char *format, ...) {
    char text[200];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    ++warnings;
    sim_log('W', "sim.panel", "%s", text);
}

void Panel::reset() {
    asleep_ = false;
    command_ = 0;
    args_.clear();
    on_reset();
    stay_busy(RESET_US);
}

void Panel::byte(bool is_data, uint8_t value) {
    if (asleep_) {
        complain("%s 0x%02x sent to a panel in deep sleep", is_data ? "data" : "command", value);
        return;
    }
    if (busy()) {
        complain("%s 0x%02x sent while the panel is busy", is_data ? "data" : "command", value);
        return;
    }
    if (is_data) {
        if (args_.size() < 64) {
            args_.push_back(value);
        }
        on_data(value);
    } else {
        command_ = value;
        args_.clear();
        on_command(value);
    }
}

namespace {
// --- SSD1677 ---------------------------------------------------------------

class Ssd1677 : public Panel {
  public:
    Ssd1677() {
        fill_with_noise(new_);
        fill_with_noise(old_);
    }

    int busy_level() override {
        return asleep_ || busy();
    }

  protected:
    void on_reset() override {
        x_ = x_start_ = 0;
        x_end_ = GLASS_W - 1;
        y_ = y_start_ = 0;
        y_end_ = GLASS_H - 1;
        entry_mode_ = 3;
        scan_ = 0;
        powered_ = false;
        source_options_ = 0;
        sequence_ = 0xFF;
    }

    void on_command(uint8_t command) override {
        switch (command) {
        case 0x12: // software reset
            on_reset();
            stay_busy(5 * MS); // estimate
            break;
        case 0x20:
            activate();
            break;
        case 0x01: case 0x0C: case 0x10: case 0x11: case 0x18: case 0x1A: case 0x21: case 0x22:
        case 0x24: case 0x26: case 0x3C: case 0x44: case 0x45: case 0x46: case 0x47: case 0x4E:
        case 0x4F:
            break; // handled as their data arrives
        case 0x70: // the firmware asking whether this is a UC81xx; no answer means it is not
            break;
        default:
            complain("SSD1677 command 0x%02x is not simulated", command);
        }
    }

    void on_data(uint8_t value) override {
        size_t n = args_.size();
        auto word = [&](size_t i) { return args_[i] | args_[i + 1] << 8; };
        switch (command_) {
        case 0x24:
            write(new_, value);
            break;
        case 0x26:
            write(old_, value);
            break;
        case 0x01:
            if (n == 3) {
                if (word(0) != GLASS_H - 1) {
                    complain("SSD1677 set to %d rows, the glass has %d", word(0) + 1, GLASS_H);
                }
                scan_ = value;
            }
            break;
        case 0x10:
            asleep_ = value & 1;
            if ((value & 3) == 3) { // mode 2 also drops the memory
                fill_with_noise(new_);
                fill_with_noise(old_);
            }
            break;
        case 0x11:
            entry_mode_ = value;
            if (value & 4) {
                complain("SSD1677 column-first writing is not simulated");
            }
            break;
        case 0x21:
            if (n == 1) {
                source_options_ = value;
            }
            break;
        case 0x22:
            sequence_ = value;
            break;
        case 0x44:
            if (n == 4) {
                x_start_ = word(0);
                x_end_ = word(2);
            }
            break;
        case 0x45:
            if (n == 4) {
                y_start_ = word(0);
                y_end_ = word(2);
            }
            break;
        case 0x46: // fill the red (old) memory
        case 0x47: // fill the black and white (new) memory
        {
            Plane &plane = command_ == 0x46 ? old_ : new_;
            std::fill(plane.begin(), plane.end(), value & 0x80 ? 0xFF : 0x00);
            stay_busy(5 * MS); // estimate
            break;
        }
        case 0x4E:
            if (n == 2) {
                x_ = word(0);
            }
            break;
        case 0x4F:
            if (n == 2) {
                y_ = word(0);
            }
            break;
        }
    }

  private:
    void write(Plane &plane, uint8_t value) {
        if (x_ < 0 || x_ >= GLASS_W || y_ < 0 || y_ >= GLASS_H) {
            complain("SSD1677 write outside its memory, at %d,%d", x_, y_);
            return;
        }
        plane[y_ * (GLASS_W / 8) + x_ / 8] = value;
        bool x_up = entry_mode_ & 1, y_up = entry_mode_ & 2;
        x_ += x_up ? 8 : -8;
        if (x_up ? x_ > x_end_ : x_ < x_end_) {
            x_ = x_start_;
            bool last = y_ == y_end_;
            y_ = last ? y_start_ : y_ + (y_up ? 1 : -1);
        }
    }

    void activate() {
        bool starts_power = (sequence_ & 0xC0) == 0xC0;
        powered_ = powered_ || starts_power;
        if (!(sequence_ & 0x04)) { // power only, no picture
            stay_busy(sequence_ & 0x03 ? SSD1677.power_off : SSD1677.power_on);
        } else if (!powered_) {
            complain("SSD1677 refresh 0x%02x with the panel power off", sequence_);
        } else {
            refresh();
        }
        if (sequence_ & 0x03) {
            powered_ = false;
        }
    }

    void refresh() {
        bool change_only = sequence_ & 0x08; // display mode 2
        bool ignore_old = source_options_ & 0x40;
        bool own_temperature = sequence_ & 0x20; // clear: the shorter "half" refresh
        int64_t length = change_only       ? SSD1677.fast
                         : own_temperature ? SSD1677.full
                                           : SSD1677_HALF_US;
        glass.start(change_only ? Glass::CHANGE : Glass::CLEAR, now(), length);
        for (int row = 0; row < GLASS_H; ++row) {
            // Rows are wired in reverse on this glass; scan bit 0 reverses them again.
            int glass_row = scan_ & 1 ? row : GLASS_H - 1 - row;
            for (int x = 0; x < GLASS_W; ++x) {
                bool white = bit_at(new_, row, x);
                bool was_white = !ignore_old && bit_at(old_, row, x);
                if (!change_only || white != was_white) {
                    glass.drive(glass_row * GLASS_W + x, white);
                }
            }
        }
        stay_busy(length);
    }

    Plane new_ = Plane(GLASS_PIXELS / 8), old_ = Plane(GLASS_PIXELS / 8);
    int x_, y_, x_start_, x_end_, y_start_, y_end_;
    uint8_t entry_mode_, scan_, source_options_, sequence_;
    bool powered_ = false;
};

// --- UC8179 and UC8279 -----------------------------------------------------

class Uc81xx : public Panel {
  public:
    explicit Uc81xx(bool is_8279) : is_8279_(is_8279), times_(is_8279 ? UC8279 : UC8179) {
        fill_with_noise(old_);
        fill_with_noise(new_);
    }

    int busy_level() override {
        return !(asleep_ || busy()); // this family pulls BUSY low
    }

    int read_bit() override {
        if (command_ != 0x70 || asleep_) {
            return -1;
        }
        // Byte 2 is the one the driver selection uses.
        const uint8_t version[5] = {0x00, 0x00, uint8_t(is_8279_ ? 0x02 : 0x01), 0xFF, 0xFF};
        int bit = read_position_++;
        return bit < 40 ? (version[bit / 8] >> (7 - bit % 8)) & 1 : 1;
    }

  protected:
    static constexpr int ROWS = 600; // the controller scans more rows than the glass shows

    void on_reset() override {
        settings_ = 0x0F;
        temperature_ = 0;
        powered_ = partial_ = has_window_ = false;
        size_set_ = false;
    }

    void on_command(uint8_t command) override {
        position_ = 0;
        read_position_ = 0;
        switch (command) {
        case 0x02:
            powered_ = false;
            stay_busy(times_.power_off);
            break;
        case 0x04:
            powered_ = true;
            stay_busy(times_.power_on);
            break;
        case 0x12:
            refresh();
            break;
        case 0x91:
            partial_ = true;
            break;
        case 0x92:
            partial_ = false;
            break;
        case 0x00: case 0x03: case 0x06: case 0x07: case 0x10: case 0x13: case 0x50: case 0x61:
        case 0x65: case 0x70: case 0x90: case 0xE0: case 0xE1: case 0xE3: case 0xE5:
            break; // handled as their data arrives
        default:
            complain("%s command 0x%02x is not simulated", name(), command);
        }
    }

    void on_data(uint8_t value) override {
        size_t n = args_.size();
        auto word = [&](size_t i) { return args_[i] << 8 | args_[i + 1]; };
        switch (command_) {
        case 0x00:
            if (n == 1) {
                settings_ = value;
            }
            break;
        case 0x07:
            if (value == 0xA5) {
                asleep_ = true;
                fill_with_noise(old_);
                fill_with_noise(new_);
            }
            break;
        case 0x10:
        case 0x13:
            if (position_ < old_.size()) {
                (command_ == 0x10 ? old_ : new_)[position_++] = value;
            } else {
                complain("%s got more picture data than it has memory", name());
            }
            break;
        case 0x61:
            if (n == 4) {
                size_set_ = word(0) == GLASS_W && word(2) == ROWS;
                if (!size_set_) {
                    complain("%s set to %dx%d, expected %dx%d", name(), word(0), word(2), GLASS_W,
                             ROWS);
                }
            }
            break;
        case 0x90:
            if (n == 9) {
                x_first_ = word(0);
                x_last_ = word(2);
                row_first_ = word(4);
                row_last_ = word(6);
                has_window_ = true;
            }
            break;
        case 0xE5:
            temperature_ = value;
            break;
        }
    }

  private:
    const char *name() const {
        return is_8279_ ? "UC8279" : "UC8179";
    }

    void refresh() {
        if (!powered_) {
            complain("%s refresh with the panel power off", name());
            return;
        }
        if (settings_ & 0x20) {
            complain("%s refresh with loaded waveform tables is not simulated", name());
            return;
        }
        if (!size_set_) {
            complain("%s refresh before its size was set", name());
            return;
        }
        // The driver picks the quick waveform by faking a hot panel.
        bool change_only = partial_ || temperature_ == 0x5A;
        int64_t length = change_only ? times_.fast : times_.full;
        stay_busy(length);
        if (is_8279_ && partial_ && !has_window_) {
            complain("UC8279 partial refresh without a window shows nothing");
            return;
        }
        glass.start(change_only ? Glass::CHANGE : Glass::CLEAR, now(), length);
        bool scan_up = settings_ & 0x08, shift_right = settings_ & 0x04;
        for (int row = 0; row < ROWS; ++row) {
            // The UC8179 glass shows the first 480 rows, bottom one first. The UC8279
            // glass shows the last 480, top one first.
            int glass_row = is_8279_ ? (scan_up ? ROWS - 1 - row : row) - (ROWS - GLASS_H)
                                     : GLASS_H - 1 - (scan_up ? row : ROWS - 1 - row);
            if (glass_row < 0 || glass_row >= GLASS_H) {
                continue;
            }
            for (int x = 0; x < GLASS_W; ++x) {
                if (partial_ && has_window_ &&
                    (row < row_first_ || row > row_last_ || x < x_first_ || x > x_last_)) {
                    continue;
                }
                bool white = bit_at(new_, row, x);
                if (!change_only || white != bit_at(old_, row, x)) {
                    int glass_x = shift_right ? x : GLASS_W - 1 - x;
                    glass.drive(glass_row * GLASS_W + glass_x, white);
                }
            }
        }
    }

    const bool is_8279_;
    const Times times_;
    Plane old_ = Plane(GLASS_W / 8 * ROWS), new_ = Plane(GLASS_W / 8 * ROWS);
    size_t position_ = 0;
    int read_position_ = 0;
    uint8_t settings_ = 0, temperature_ = 0;
    bool powered_ = false, partial_ = false, has_window_ = false, size_set_ = false;
    int x_first_ = 0, x_last_ = 0, row_first_ = 0, row_last_ = 0;
};
} // namespace

std::unique_ptr<Panel> make_panel(const std::string &name) {
    if (name == "ssd1677") {
        return std::make_unique<Ssd1677>();
    }
    if (name == "uc8179" || name == "uc8279") {
        return std::make_unique<Uc81xx>(name == "uc8279");
    }
    return nullptr;
}
} // namespace sim
