// Muse Pocket: small caption history ring for the X4 Classic, so the
// Bottom Left button can cycle back through recent Muse captions.
// Pure logic, host-testable; storage is caller-owned (no allocation).
#pragma once
#include <stddef.h>
#include <string.h>

#define POCKET_CAPTION_HISTORY_SIZE 5
#define POCKET_CAPTION_MAX 241

typedef struct {
    char entries[POCKET_CAPTION_HISTORY_SIZE][POCKET_CAPTION_MAX];
    int count; // entries stored, 0..POCKET_CAPTION_HISTORY_SIZE
    int head;  // index of the newest entry, valid when count > 0
} pocket_caption_history_t;

static inline void pocket_caption_history_init(pocket_caption_history_t *h) {
    h->count = 0;
    h->head = 0;
}

// Push a caption; consecutive duplicates are ignored.
static inline void pocket_caption_history_push(pocket_caption_history_t *h, const char *text) {
    if (!text || !text[0]) {
        return;
    }
    if (h->count > 0 && strcmp(h->entries[h->head], text) == 0) {
        return;
    }
    h->head = h->count == 0 ? 0 : (h->head + 1) % POCKET_CAPTION_HISTORY_SIZE;
    size_t len = strlen(text);
    if (len > POCKET_CAPTION_MAX - 1) {
        len = POCKET_CAPTION_MAX - 1;
    }
    memcpy(h->entries[h->head], text, len);
    h->entries[h->head][len] = '\0';
    if (h->count < POCKET_CAPTION_HISTORY_SIZE) {
        h->count++;
    }
}

// age 0 = newest, 1 = previous, ... Returns NULL when out of range.
static inline const char *pocket_caption_history_get(const pocket_caption_history_t *h, int age) {
    if (age < 0 || age >= h->count) {
        return NULL;
    }
    int idx = (h->head - age) % POCKET_CAPTION_HISTORY_SIZE;
    if (idx < 0) {
        idx += POCKET_CAPTION_HISTORY_SIZE;
    }
    return h->entries[idx];
}
