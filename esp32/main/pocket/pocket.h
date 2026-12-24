#pragma once
#include <stdbool.h>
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
const char *pocket_sdk_token(void);
#ifdef __cplusplus
}
#endif
