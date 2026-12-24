// Muse Pocket: built-in cute/ironic reading quotes for the X4 Classic
// quote button. Pure data + rotation logic, host-testable. ASCII only;
// each quote fits the caption area (4 lines x 35 chars after wrapping).
#pragma once
#include <stddef.h>
#include <stdint.h>

static const char *const pocket_quotes[] = {
    "One more chapter. Famous last words since forever.",
    "My TBR pile is not a list. It is a lifestyle.",
    "The cat is asleep on the book. Reading is cancelled.",
    "Hydrated. Caffeinated. Still not reading.",
    "Winter arc: reading under a blanket, undefeated.",
    "Just one more chapter, said me at 2 a.m., lying.",
    "Frong weather. Perfect for a book and a puddle.",
    "The axolotl believes in you. Finish the chapter.",
    "Books: cheaper than therapy, better smelling.",
    "I paused my book to read about reading. Send help.",
    "A penguin, a scarf, a novel. Peak winter.",
    "Dog-eared pages are just bookmarks with confidence.",
    "Reading in bed: the original doomscroll.",
    "The owl has read it. The owl has opinions.",
    "Plot twist: I bought three more books today.",
    "My bookshelf is a trophy case for good intentions.",
    "Sleep is a bookmark for the whole day.",
    "The frog has a library card and zero regrets.",
    "Chapter one again? Bold of this book to be good.",
    "Tea, blanket, chapter twelve. Do not disturb.",
    "I read past my bedtime. The book started it.",
    "An unread book is just a friend you have not met.",
    "The cat judges my reading speed. Fair.",
    "Spoiler alert: the butler was the narrator all along.",
    "Reading glasses on. Main character mode: engaged.",
    "One does not simply finish a series in one night. One does.",
    "The turtle reads slowly and remembers everything.",
    "Bookmarks are tiny flags planted on Mount Later.",
    "It is raining. The book and I have plans.",
    "Hoot if you love a good plot twist.",
};
static const size_t pocket_quote_count = sizeof(pocket_quotes) / sizeof(pocket_quotes[0]);

// Pick the next quote index from a caller-supplied random value, never
// repeating the current one. current < 0 means nothing shown yet.
static inline int pocket_quote_next(int current, uint32_t random_value) {
    int count = (int)pocket_quote_count;
    if (count <= 1) {
        return 0;
    }
    int next = (int)(random_value % (uint32_t)count);
    if (next == current) {
        next = (next + 1) % count;
    }
    return next;
}
