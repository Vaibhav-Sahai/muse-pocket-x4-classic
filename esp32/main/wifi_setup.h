// The reader's own temporary Wi-Fi, with the page where a phone enters a network's name and
// password. It is the only way to type them: the reader has no keyboard.
#pragma once

#include <stdatomic.h>
#include <stdbool.h>

#include "pocket/pocket.h"
#include "wifi_mgr.h"

#define WIFI_SETUP_PASSWORD_SIZE 11 // ten characters, new each time

typedef enum {
    WIFI_SETUP_ENTERED,   // ssid and password are filled in
    WIFI_SETUP_STOPPED,   // *stop became true
    WIFI_SETUP_TIMED_OUT, // nobody finished the page
    WIFI_SETUP_FAILED,    // the Wi-Fi or the page couldn't start
} wifi_setup_result_t;

// Opens the Wi-Fi, waits for the page to be filled in, and closes it again. Disconnect from
// any network first. `opened` gets the password to show on the screen; never log it. nearby
// are names to offer on the page. ssid takes 33 bytes and password 65. Nothing is saved here.
wifi_setup_result_t wifi_setup_run(const wifi_scan_entry_t *nearby, int nearby_count,
                                   int timeout_ms, const atomic_bool *stop,
                                   void (*opened)(const char *password), char *ssid,
                                   char *password);
