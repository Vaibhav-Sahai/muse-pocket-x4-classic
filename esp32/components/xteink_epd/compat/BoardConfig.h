#pragma once
#include <cstdint>
#include "sdkconfig.h"
// Xteink X4 Pro pinout confirmed by FreeInk; see UPSTREAM.md.
// X4 Classic (CONFIG_POCKET_BOARD_X4_CLASSIC): same SCLK/MOSI/CS, but
// DC=14, RST=10, BUSY=18 (FreeInk XTEINK_X4_CLASSIC profile, cross-checked
// against PapyriX kX4ClassicProfile). GPIO6 is the SD power enable there,
// GPIO8/GPIO9 are Confirm/Back buttons, GPIO2 is the bottom Right key.
namespace BoardConfig {
enum class Board { XteinkX4, XteinkX4Pro, XteinkX4Classic, Sticky, WsEpaper397 };
enum class DisplayController { SSD1677, UC8179, UC8279 };
struct ActiveProfile {
    uint16_t displayWidth = 800, displayHeight = 480;
    uint32_t displaySpiHz = 10000000;
    struct { bool mirrorX = false, mirrorY = false; } orientation;
#if CONFIG_POCKET_BOARD_X4_CLASSIC
    struct { int8_t sclk = 12, mosi = 11, cs = 13, dc = 14, rst = 10, busy = 18; } display;
    Board board = Board::XteinkX4Classic;
#else
    struct { int8_t sclk = 12, mosi = 11, cs = 13, dc = 18, rst = 14, busy = 6; } display;
    Board board = Board::XteinkX4Pro;
#endif
    DisplayController displayController = DisplayController::SSD1677;
    uint8_t displayControllerVariant = 0;
};
inline ActiveProfile ACTIVE;
constexpr uint32_t MAX_FRAMEBUFFER_BYTES = 48000;
#if CONFIG_POCKET_BOARD_X4_CLASSIC
inline bool isX4Classic() { return true; }
#else
inline bool isX4Classic() { return false; }
#endif
}
