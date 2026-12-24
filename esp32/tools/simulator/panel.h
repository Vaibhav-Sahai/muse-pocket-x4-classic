// Models of the three e-paper controllers an X4 Classic can have, at the level of the wires:
// they see reset, command and data bytes, and answer with BUSY and the glass.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sim {
constexpr int GLASS_W = 800, GLASS_H = 480; // the panel's own landscape layout
constexpr int GLASS_PIXELS = GLASS_W * GLASS_H;

// The ink itself. It keeps its picture without power. 0 is black, 1 is white.
class Glass {
  public:
    enum Waveform {
        CLEAR,  // flashes every pixel, leaves nothing behind
        CHANGE, // moves only the pixels that differ, and not quite all the way
    };
    std::vector<float> ink = std::vector<float>(GLASS_PIXELS, 1.0f);

    void start(Waveform waveform, int64_t now, int64_t length);
    void drive(int pixel, bool white); // between start() and the first settle()
    void settle(int64_t now);          // bring `ink` up to date
    bool moving() const {
        return moving_;
    }
    int cleared = 0, changed = 0; // refreshes so far, by waveform

  private:
    float level(int pixel, float progress) const;
    std::vector<float> from_ = ink;
    std::vector<int8_t> target_ = std::vector<int8_t>(GLASS_PIXELS, -1); // -1: not driven
    Waveform waveform_ = CLEAR;
    int64_t started_ = 0, length_ = 1;
    bool moving_ = false;
};

class Panel {
  public:
    virtual ~Panel() = default;
    void reset(); // the reset line went high
    void byte(bool is_data, uint8_t value);
    virtual int busy_level() = 0;
    // One bit read back over the data line; -1 when the panel leaves the line alone.
    virtual int read_bit() {
        return -1;
    }
    Glass glass;

  protected:
    virtual void on_reset() = 0;
    virtual void on_command(uint8_t command) = 0;
    virtual void on_data(uint8_t value) = 0;
    bool busy() const;
    void stay_busy(int64_t us);
    void complain(const char *format, ...) __attribute__((format(printf, 2, 3)));

    uint8_t command_ = 0;
    std::vector<uint8_t> args_; // data bytes since the command, for short commands
    bool asleep_ = true;        // until the first reset, as after deep sleep

  private:
    int64_t busy_until_ = 0;
};

// `name` is ssd1677, uc8179 or uc8279.
std::unique_ptr<Panel> make_panel(const std::string &name);
} // namespace sim
