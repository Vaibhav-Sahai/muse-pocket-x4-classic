// Drawing helpers: everything here paints into `canvas`, one byte per pixel.
#include "pocket_ui.h"
#include <algorithm>
#include <cmath>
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

// The neutral icon, or your own plushie. On the Sleeping screen its eyes are closed.
void default_character() {
    constexpr int scale = 5, x0 = (W - HAPPY_ANIM_WIDTH * scale) / 2, y0 = AVATAR_Y + 70;
    const uint8_t *pixels = happy_anim_frames[sleeping ? 1 : 0];
    for (int y = 0; y < HAPPY_ANIM_HEIGHT; ++y) {
        for (int x = 0; x < HAPPY_ANIM_WIDTH; ++x) {
            uint8_t c = pixels[y * HAPPY_ANIM_WIDTH + x];
            uint16_t be = happy_anim_palette[c];
            rect(x0 + x * scale, y0 + y * scale, scale, scale,
                 c ? luma((be >> 8) | (be << 8)) : 255);
        }
    }
    if (sleeping) {
        text("Z", 350, y0 + 50, 3);
        text("Z", 376, y0 + 10, 5);
        text("Z", 412, y0 - 44, 7);
    }
}

// Consistent footer hint bar (Apple HIG, adapted to button-only e-ink):
// Clarity — the primary action and its button are named in plain verbs;
// Discoverability — long-press paths are hinted, never the only path;
// Consistency — BACK always exits, CONFIRM always opens/confirms, the
// bottom pair always moves previous/next in lists; Feedback — a toast
// takes the primary slot so every press visibly answers; Deference —
// hints stay in this small footer, below the character and caption.
// Primary line is scale 2 (<=37 chars), secondary scale 1 (<=74 chars),
// both inside the 480px width with margins.
void draw_footer(const char *primary, const char *secondary) {
    rect(24, 742, W - 48, 2, 0);
    if (toast[0] && esp_timer_get_time() < toast_until_us) {
        int len = strlen(toast);
        if (len <= 37) {
            centred(toast, 752, 2);
        } else {
            text(toast, (W - std::min(len, 74) * 6) / 2, 756, 1, 74);
        }
    } else {
        centred(primary, 752, 2);
    }
    if (secondary) {
        int len = strlen(secondary);
        text(secondary, (W - std::min(len, 74) * 6) / 2, 780, 1, 74);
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
