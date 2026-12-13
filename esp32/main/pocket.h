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
void pocket_set_status(const char* text);
// Transient on-screen feedback line (X4 Classic footer; no-op on X4 Pro).
void pocket_toast(const char* text);
void pocket_set_frontlight(int brightness, int warmth);
// Ask the paired Muse (over /chat/stream, like the setup request) to push
// a caption. kind: 1 = current activity, 2 = activity + character redraw,
// 3 = weather, 4 = morning brief. Returns 0 when queued, 1 when not
// connected, 2 when a request is already pending or was sent too recently.
int pocket_request_caption(int kind);
const char* pocket_sdk_token(void);
#ifdef __cplusplus
}
#endif
