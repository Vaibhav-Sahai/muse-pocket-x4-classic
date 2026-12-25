// The parts of the Wi-Fi setup page that need no network, so tests can run them on a computer:
// the form the phone sends, the names in the page, and the answer to a name lookup.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Copies one field of a submitted form ("name=Home&password=a%20b") into out, decoded.
// False if it is missing, malformed, too long for out, or contains a zero byte.
bool wifi_page_field(const char *body, const char *field, char *out, size_t size);

// What is wrong with a network typed by hand, for the person who typed it; NULL if nothing.
const char *wifi_page_problem(const char *ssid, const char *password);

// Copies text into out with the characters that mean something in HTML escaped. False if it
// doesn't fit. Six times the length always does.
bool wifi_page_escape(const char *text, char *out, size_t size);

// Whether a name typed on a phone means this network. iPhones put a curly apostrophe in
// "Ana's iPhone", which a keyboard may not type, and some keyboards add a space at the end.
bool wifi_page_same_name(const char *typed, const char *seen);

// Answers a DNS query with `address`, whatever name it asks for. That makes a phone show the
// page by itself, as it does in a hotel. Returns the answer's length, or 0 for none.
size_t wifi_page_dns_answer(const uint8_t *query, size_t len, const uint8_t address[4],
                            uint8_t *out, size_t size);
