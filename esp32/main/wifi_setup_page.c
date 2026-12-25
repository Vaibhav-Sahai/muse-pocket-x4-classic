#include "wifi_setup_page.h"

#include <string.h>

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool decode(const char *in, size_t len, char *out, size_t size) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        char c = in[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            if (len - i < 3) return false;
            int high = hex_digit(in[i + 1]);
            int low = hex_digit(in[i + 2]);
            if (high < 0 || low < 0) return false;
            c = (char)(high * 16 + low);
            i += 2;
        }
        if (c == '\0' || n + 1 >= size) return false;
        out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

bool wifi_page_field(const char *body, const char *field, char *out, size_t size) {
    size_t name_len = strlen(field);
    if (size == 0) return false;
    out[0] = '\0';
    while (*body) {
        size_t len = strcspn(body, "&");
        if (len > name_len && body[name_len] == '=' && strncmp(body, field, name_len) == 0) {
            if (decode(body + name_len + 1, len - name_len - 1, out, size)) return true;
            out[0] = '\0';
            return false;
        }
        body += len;
        if (*body == '&') body++;
    }
    return false;
}

const char *wifi_page_problem(const char *ssid, const char *password) {
    size_t length = strlen(password);
    if (!ssid[0]) return "Type the network's name.";
    if (strlen(ssid) > 32) return "That name is too long.";
    if (length == 0) return NULL; // an open network
    if (length < 8) return "A Wi-Fi password has at least 8 characters.";
    if (length > 64) return "That password is too long.";
    if (length == 64) { // 64 is the key itself, in hex
        for (size_t i = 0; i < length; i++) {
            if (hex_digit(password[i]) < 0) return "That password is too long.";
        }
    }
    return NULL;
}

bool wifi_page_escape(const char *text, char *out, size_t size) {
    size_t n = 0;
    if (size == 0) return false;
    for (; *text; text++) {
        char one[2] = {*text, '\0'};
        const char *piece = *text == '&'    ? "&amp;"
                            : *text == '<'  ? "&lt;"
                            : *text == '>'  ? "&gt;"
                            : *text == '"'  ? "&quot;"
                            : *text == '\'' ? "&#39;"
                                            : one;
        size_t len = strlen(piece);
        if (n + len >= size) {
            out[0] = '\0';
            return false;
        }
        memcpy(out + n, piece, len);
        n += len;
    }
    out[n] = '\0';
    return true;
}

// The next character, with either curly apostrophe (U+2018, U+2019) read as a straight one.
static char next_folded(const char **text) {
    const char *t = *text;
    if (t[0] == '\xe2' && t[1] == '\x80' && (t[2] == '\x98' || t[2] == '\x99')) {
        *text += 3;
        return '\'';
    }
    if (t[0]) *text += 1;
    return t[0];
}

bool wifi_page_same_name(const char *typed, const char *seen) {
    for (;;) {
        if (typed[strspn(typed, " ")] == '\0' && seen[strspn(seen, " ")] == '\0') return true;
        char a = next_folded(&typed);
        if (a != next_folded(&seen) || a == '\0') return false;
    }
}

size_t wifi_page_dns_answer(const uint8_t *query, size_t len, const uint8_t address[4],
                            uint8_t *out, size_t size) {
    enum { HEADER = 12, ANSWER = 16 };
    // One question, and not itself an answer.
    if (len < HEADER || (query[2] & 0x80) || query[4] != 0 || query[5] != 1) return 0;
    size_t end = HEADER;
    while (end < len && query[end] != 0) {
        if (query[end] > 63) return 0; // a pointer has no place in the only question
        end += (size_t)query[end] + 1;
    }
    end += 5; // the zero that ends the name, the type and the class
    if (end > len || end + ANSWER > size) return 0;
    bool wants_ipv4 = query[end - 4] == 0 && query[end - 3] == 1;

    memcpy(out, query, end);
    out[2] = (uint8_t)(0x84 | (query[2] & 0x01)); // an answer, from who knows best
    out[3] = 0;
    out[6] = 0;
    out[7] = wants_ipv4 ? 1 : 0; // for IPv6 and the rest: the name exists, with no such address
    memset(out + 8, 0, 4);
    if (!wants_ipv4) return end;
    const uint8_t answer[ANSWER] = {
        0xc0, HEADER,           // the name in the question
        0,    1,      0, 1,     // an IPv4 address
        0,    0,      0, 0,     // not to be remembered: it is wrong on every other network
        0,    4,      address[0], address[1], address[2], address[3],
    };
    memcpy(out + end, answer, ANSWER);
    return end + ANSWER;
}
