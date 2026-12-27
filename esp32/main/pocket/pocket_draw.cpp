// Drawing helpers: everything here paints into `canvas`, one byte per pixel.
#include "pocket_ui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
extern "C" {
#include "pixel_font.h"
#include "happy_anim.h"
}

namespace pocket_ui {
void rect(int x, int y, int w, int h, uint8_t color) {
    int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(W, x + w), y1 = std::min(H, y + h);
    for (int row = y0; row < y1; ++row) {
        if (x1 > x0) {
            memset(canvas + row * W + x0, color, x1 - x0);
        }
    }
}

void text(const char *str, int x, int y, int scale, int max_chars) {
    for (int i = 0; str[i] && i < max_chars; ++i) {
        unsigned char ch = str[i];
        if (ch < 32 || ch > 126) {
            ch = '?';
        }
        const uint8_t *glyph = pixel_font[ch - 32];
        for (int gx = 0; gx < 5; ++gx) {
            for (int gy = 0; gy < 8; ++gy) {
                if (glyph[gx] & (1 << gy)) {
                    rect(x + (i * 6 + gx) * scale, y + gy * scale, scale, scale, 0);
                }
            }
        }
    }
}

void centred(const char *str, int y, int max_scale) {
    int len = strlen(str), scale = max_scale;
    while (scale > 2 && len * 6 * scale > W - 32) {
        --scale;
    }
    len = std::min(len, (W - 32) / (6 * scale));
    text(str, (W - len * 6 * scale) / 2, y, scale, len);
}

void wrapped(const char *str, int y) {
    // Four readable lines; preserve newlines and prefer word boundaries.
    size_t pos = 0, len = strlen(str);
    for (int line = 0; line < 4 && pos < len; ++line) {
        size_t end = std::min(pos + 35, len), newline = pos;
        while (newline < end && str[newline] != '\n') {
            ++newline;
        }
        if (newline < end) {
            end = newline;
        } else if (end < len) {
            size_t space = end;
            while (space > pos && str[space] != ' ') {
                --space;
            }
            if (space > pos) {
                end = space;
            }
        }
        char row[36] = {};
        memcpy(row, str + pos, end - pos);
        text(row, 30, y + line * 32, 2);
        pos = end;
        while (pos < len && (str[pos] == ' ' || str[pos] == '\n')) {
            ++pos;
        }
    }
}

uint8_t luma(uint16_t rgb) {
    int r = ((rgb >> 11) & 31) * 255 / 31, g = ((rgb >> 5) & 63) * 255 / 63,
        b = (rgb & 31) * 255 / 31;
    return (r * 77 + g * 150 + b * 29) >> 8;
}

namespace {
constexpr int PLUSHIE_SCALE = 5, PLUSHIE_X = (W - HAPPY_ANIM_WIDTH * PLUSHIE_SCALE) / 2,
              PLUSHIE_Y = AVATAR_Y + 70;
}

// The plushie, or the neutral icon, this far from where it stands. It has two pictures:
// awake, and with its eyes closed.
void draw_plushie(bool eyes_closed, int right, int up) {
    const uint8_t *pixels = happy_anim_frames[eyes_closed ? 1 : 0];
    for (int y = 0; y < HAPPY_ANIM_HEIGHT; ++y) {
        for (int x = 0; x < HAPPY_ANIM_WIDTH; ++x) {
            uint8_t c = pixels[y * HAPPY_ANIM_WIDTH + x];
            uint16_t be = happy_anim_palette[c];
            rect(PLUSHIE_X + right + x * PLUSHIE_SCALE, PLUSHIE_Y - up + y * PLUSHIE_SCALE,
                 PLUSHIE_SCALE, PLUSHIE_SCALE, c ? luma((be >> 8) | (be << 8)) : 255);
        }
    }
}

// How far down the canvas the top of its head is where it stands: the first row of that
// picture with ink in the middle, whatever the art.
int plushie_head_top(bool eyes_closed) {
    const uint8_t *pixels = happy_anim_frames[eyes_closed ? 1 : 0];
    constexpr int middle = HAPPY_ANIM_WIDTH / 2, reach = 4;
    for (int y = 0; y < HAPPY_ANIM_HEIGHT; ++y) {
        for (int x = middle - reach; x <= middle + reach; ++x) {
            if (pixels[y * HAPPY_ANIM_WIDTH + x]) {
                return PLUSHIE_Y + y * PLUSHIE_SCALE;
            }
        }
    }
    return PLUSHIE_Y;
}

// What it has slept: up to three Z, each bigger and higher.
void draw_zs(int count) {
    constexpr int x[] = {350, 376, 412}, y[] = {50, 10, -44}, scale[] = {3, 5, 7};
    for (int i = 0; i < count && i < 3; ++i) {
        text("Z", x[i], PLUSHIE_Y + y[i], scale[i]);
    }
}

// As the main and Sleeping screens have it. Asleep, its eyes are closed.
void default_character(bool asleep) {
    draw_plushie(asleep, 0, 0);
    draw_zs(asleep ? 3 : 0);
}

// As it is on the main screen and, eyes closed, on the Sleeping screen.
void default_character() {
    default_character(sleeping);
}

void draw_icon(pocket_icon_t icon, int x, int y, int scale, bool upside_down) {
    if (icon == POCKET_ICON_NONE) {
        return;
    }
    for (int row = 0; row < POCKET_ICON_SIZE; ++row) {
        const char *art = pocket_icons[icon - 1][upside_down ? POCKET_ICON_SIZE - 1 - row : row];
        for (int col = 0; col < POCKET_ICON_SIZE; ++col) {
            if (art[col] == '#') {
                rect(x + col * scale, y + row * scale, scale, scale, 0);
            }
        }
    }
}

// An icon beside each button, for what it does on this screen: the button bar for the bottom
// ones, and the edges for the two on the sides. No icon, no action.
void draw_controls(const controls_t &controls) {
    constexpr int scale = 2, half = POCKET_ICON_SIZE * scale / 2, bar_y = 764;
    rect(24, 756, W - 48, 1, 0);
    draw_icon(controls.back.icon, BACK_X - half, bar_y, scale);
    draw_icon(controls.confirm.icon, CONFIRM_X - half, bar_y, scale);
    draw_icon(controls.left.icon, LEFT_X - half, bar_y, scale);
    draw_icon(controls.right.icon, RIGHT_X - half, bar_y, scale);
    const control_t &side_left = left_handed ? controls.down : controls.up;
    const control_t &side_right = left_handed ? controls.up : controls.down;
    draw_icon(side_left.icon, 4, SIDE_Y - half, scale);
    draw_icon(side_right.icon, W - 4 - 2 * half, SIDE_Y - half, scale);
}

// One line below the content: a toast while there is one, otherwise `message` (may be null).
void draw_notice(const char *message) {
    if (toast[0] && esp_timer_get_time() < toast_until_us) {
        message = toast;
    }
    if (!message) {
        return;
    }
    int len = strlen(message);
    if (len <= 37) {
        centred(message, 731, 2);
    } else {
        text(message, (W - std::min(len, 74) * 6) / 2, 735, 1, 74);
    }
}

// Points at a button on the side of the reader.
void draw_edge_arrow(bool right_edge, int y) {
    constexpr int length = 44, head = 18;
    int tip = right_edge ? W - 6 : 5, inward = right_edge ? -1 : 1;
    rect(right_edge ? W - length - 12 : 0, y - head - 6, length + 12, 2 * head + 12, 255);
    for (int i = 0; i < length; ++i) {
        int half = i < head ? i : 5;
        rect(tip + inward * i, y - half, 1, 2 * half + 1, 0);
    }
}

// The top right corner: a bolt while charging, the percentage, and a battery filled to match.
// Without a reading the battery is empty and the percentage is "--%".
void draw_battery() {
    constexpr int right = W - 24, y = 18, w = 40, h = 20, border = 2, gap = 2, tip = 3;
    constexpr int left = right - tip - w, inset = border + gap, room = w - 2 * inset;
    rect(left, y, w, h, 0);
    rect(left + border, y + border, w - 2 * border, h - 2 * border, 255);
    rect(left + w, y + 6, tip, h - 12, 0);
    if (battery > 0) {
        rect(left + inset, y + inset, std::max(2, room * battery / 100), h - 2 * inset, 0);
    }
    char percent[16] = "--%";
    if (battery >= 0) {
        snprintf(percent, sizeof(percent), "%d%%", battery);
    }
    int x = left - 8 - (int)strlen(percent) * 12;
    text(percent, x, 20, 2);
    // The Sleeping screen stays up after the cable is pulled, so it never shows the bolt.
    if (charging && !sleeping) {
        draw_icon(POCKET_ICON_BOLT, x - 32, y + h / 2 - POCKET_ICON_SIZE, 2);
    }
}

// Embedded per-app graphic (480x480 1bpp, 1=white), nearest-neighbour
// scaled into a square at (x,y). Full size on the main layout; smaller
// above the content of full-screen views. Works offline; the character
// canvas is only replaced while the app is active.
void draw_app_art(pocket_art_id_t art, int x, int y, int size) {
    const uint8_t *bits = pocket_app_art[art];
    for (int row = 0; row < size; ++row) {
        int sy = row * POCKET_APP_ART_SIZE / size;
        for (int col = 0; col < size; ++col) {
            int sx = col * POCKET_APP_ART_SIZE / size;
            bool white = bits[sy * (POCKET_APP_ART_SIZE / 8) + sx / 8] & (0x80 >> (sx % 8));
            if (x + col >= 0 && x + col < W && y + row >= 0 && y + row < H) {
                canvas[(y + row) * W + x + col] = white ? 255 : 0;
            }
        }
    }
}

void disc(int cx, int cy, int radius, uint8_t color) {
    for (int row = -radius; row <= radius; ++row) {
        for (int col = -radius; col <= radius; ++col) {
            if (col * col + row * row <= radius * radius) {
                rect(cx + col, cy + row, 1, 1, color);
            }
        }
    }
}

namespace {
void bubble(int cx, int cy, int radius) {
    disc(cx, cy, radius + 4, 255); // clear of whatever the character is
    disc(cx, cy, radius, 0);
    disc(cx, cy, radius - 4, 255);
}
} // namespace

// The character is wondering: a thought bubble with a question mark, in the corner where it
// waves. Drawn over the character, never into it, like the wave.
void draw_question_mark() {
    constexpr int cx = 404, cy = AVATAR_Y + 62;
    bubble(cx - 44, cy + 86, 7);
    bubble(cx - 26, cy + 64, 12);
    bubble(cx, cy, 52);
    text("?", cx - 20, cy - 30, 8);
}

// Jolly wave: the character pixels are Muse-pushed, so the wave is an
// overlay in the canvas corner — a raised hand with motion arcs,
// alternating tilt. Drawn over a white disc so it stays readable
// whatever the character art is; the character itself is untouched.
void draw_wave_overlay() {
    int cx = 408 + (wave_phase ? 10 : -6), cy = AVATAR_Y + 62;
    for (int row = -58; row <= 58; ++row) {
        for (int col = -58; col <= 58; ++col) {
            if (col * col + row * row <= 58 * 58) {
                int px = cx + col, py = cy + row;
                if (px >= 0 && px < W && py >= 0 && py < H) {
                    canvas[py * W + px] = 255;
                }
            }
        }
    }
    // motion arcs, alternating radius with the phase
    for (int i = 0; i < 2; ++i) {
        int r = 44 + i * 16 + (wave_phase ? 5 : -5);
        for (int a = -70; a <= 30; ++a) {
            double rad = a * 3.14159265 / 180.0;
            int px = cx + int(r * cos(rad)), py = cy + int(r * sin(rad));
            rect(px - 3, py - 3, 7, 7, 0);
        }
    }
    // palm + fingers, tilted by phase
    int tilt = wave_phase ? 8 : -8;
    rect(cx - 17, cy - 6, 34, 40, 0);
    rect(cx - 13, cy + 2, 26, 26, 255);
    for (int f = 0; f < 4; ++f) {
        rect(cx - 16 + f * 9 + tilt * (f - 1) / 2, cy - 38, 7, 34, 0);
    }
    rect(cx + 16 + tilt / 2, cy - 14, 16, 8, 0); // thumb
}
} // namespace pocket_ui
