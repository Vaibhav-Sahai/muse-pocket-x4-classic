#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Call before storage/network initialization so recovery works without either.
void pocket_boot_guard(void);
bool pocket_recovery_available(void);
bool pocket_return_to_crosspoint(void);
// Local OTA health: initialized controls, first panel refresh, verified recovery.
bool pocket_local_boot_ready(void);
void pocket_image_begin(void);
void pocket_image_abort(void);
bool pocket_image_complete(void);
void pocket_set_status(const char *text);
// Transient on-screen feedback line above the button icons.
void pocket_toast(const char *text);
// Whether the last press of Side Left was for the screen: it began in a menu or an app, or it
// was a left-handed long press, which is Confirm. Then it must not open or reset the setup.
bool pocket_uses_side_left(void);
// Seconds on the reader's own clock. It runs on through sleep and restarts, and starts
// again from zero when the battery has been empty. It is not the time of day.
uint32_t pocket_clock_seconds(void);

// What pocket_request_caption() can ask the paired Muse for.
enum {
    POCKET_ASK_STATUS = 1,               // a caption saying what it is working on
    POCKET_ASK_STATUS_AND_CHARACTER = 2, // the same, plus a redrawn character
    POCKET_ASK_WEATHER = 3,
    POCKET_ASK_BRIEF = 4, // morning brief
};

// What it answers.
enum {
    POCKET_ASK_QUEUED = 0,
    POCKET_ASK_NOT_CONNECTED = 1,
    POCKET_ASK_BUSY = 2, // one is already pending, or the last was sent too recently
};

// Ask the paired Muse (over /chat/stream, like the setup request) to push a
// caption. The request is queued; the connection loop sends it.
int pocket_request_caption(int kind);

// A yes or no question from Muse (its pocket.ask command). It takes over the screen until
// Yes, No or Back is pressed; empty text takes it away. False if the reader is going to sleep.
bool pocket_question(const char *text);
// Tell the paired Muse, in its chat, which answer was pressed. Queued like
// pocket_request_caption(), and it answers the same, but there is no shortest gap.
int pocket_answer(bool yes, const char *question);
const char *pocket_sdk_token(void);

// Settings > Wi-Fi. The screen asks with pocket_wifi_request(); the app does it on a task of
// its own and says how things stand with pocket_wifi_show().
enum {
    POCKET_WIFI_LIST = 1, // show the saved networks
    POCKET_WIFI_JOIN = 2, // join the saved network `name`
    POCKET_WIFI_FORGET = 3,
    POCKET_WIFI_ADD = 4, // open the reader's own Wi-Fi, where a phone enters a new one
};

enum {
    POCKET_WIFI_OK = 0,
    POCKET_WIFI_NOT_PAIRED = 1,
    POCKET_WIFI_BUSY = 2,
};

typedef enum {
    POCKET_WIFI_IDLE = 0,
    POCKET_WIFI_WORKING,
    POCKET_WIFI_CAN_STOP, // working, and pocket_wifi_stop() ends it early
} pocket_wifi_stage_t;

#define POCKET_WIFI_MAX 8
#define POCKET_WIFI_SETUP_NAME "Muse Pocket" // the reader's own Wi-Fi
#define POCKET_WIFI_SETUP_ADDRESS "192.168.4.1"

typedef struct {
    pocket_wifi_stage_t stage;
    int count;
    char names[POCKET_WIFI_MAX][33]; // the last one joined comes first
    char current[33];                // empty when there is no Wi-Fi
    char line[64];                   // what is happening, or how the last request ended
    char password[16];               // of the reader's own Wi-Fi while it is open, else empty
} pocket_wifi_t;

int pocket_wifi_request(int request, const char *name);
void pocket_wifi_stop(void);
void pocket_wifi_show(const pocket_wifi_t *wifi);
#ifdef __cplusplus
}
#endif
