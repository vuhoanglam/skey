#ifndef SKEY_REPLAY_H
#define SKEY_REPLAY_H
#include "skey.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); abort(); \
} } while (0)

typedef struct {
    sk_state state;
    uint32_t screen[SK_CAPACITY];
    unsigned used;
    sk_state restorable; /* the word before its automatic restoration */
    int rebased; /* a deletion replaced the keystrokes with display text */
    /* Raw length once a third o took the hat back, while that still stands. */
    unsigned third, restorable_third;
    unsigned pair; /* where on screen that o stands, right after the first */
    uint32_t refused; /* the tone key just shown as a letter */
    sk_state marked;  /* the same word had that key been a tone */
} editor;

/* Slots past the end of the word may keep old letters (ddd leaves one). */
static int equal_state(const sk_state *a, const sk_state *b)
{
    return a->length == b->length && a->raw_length == b->raw_length &&
           a->method == b->method && a->modern == b->modern && a->literal == b->literal &&
           !memcmp(a->text, b->text, a->length * sizeof *a->text) &&
           !memcmp(a->raw, b->raw, a->raw_length * sizeof *a->raw);
}

static int plain(uint32_t c) { return c == 'o' || c == 'O'; }
static int hat(uint32_t c) { return c == 0xf4 || c == 0xd4; }
static int horn(uint32_t c) { return c == 0x1a0 || c == 0x1a1 || (c >= 0x1eda && c <= 0x1ee3); }

/* Watch the screen, not the core: an o typed on a final ô straight after the o
 * that made it only uncovers a letter. Any later o means something else. */
static unsigned third_o(const editor *e, const sk_state *s, uint32_t key)
{
    const unsigned n = s->raw_length;
    if (s->method != SK_TELEX || s->literal || !plain(key)) return plain(key) ? 0 : e->third;
    if (!s->length || !hat(s->text[s->length-1])) return 0;
    if (s->length > 1 && plain(s->text[s->length-2])) return 0; /* looool */
    if (hat(s->raw[n-1])) return n + 1; /* left there by a deletion */
    if (n < 2 || !plain(s->raw[n-1]) || !plain(s->raw[n-2])) return 0;
    return n > 2 && (plain(s->raw[n-3]) || hat(s->raw[n-3])) ? 0 : n + 1;
}

/* A w or a coda can still turn qưoo into qươo and qươot. Then the letters that
 * o uncovered are gone, and it counts as a key again. A key that restores the
 * word hides this, so look at the screen without restoration. */
static int uncovered(const editor *e, const sk_state *s, uint32_t key, uint8_t rules)
{
    sk_transition t;
    CHECK(sk_step_rules(s, key, (uint8_t)(rules | SK_NO_RESTORE), &t));
    CHECK(e->pair && e->pair < t.next.length);
    return !horn(t.next.text[e->pair-1]) && !horn(t.next.text[e->pair]);
}

/* A failed word shows its keys, except that such an o is not a letter. */
static void check_spelt(const editor *e, const sk_state *s, unsigned third)
{
    const int drop = third && plain(s->raw[third-2]);
    CHECK(e->used + (unsigned)drop == s->raw_length);
    for (unsigned i = 0; i < e->used; ++i) {
        uint32_t key = s->raw[i + (drop && i + 2 >= third)];
        if (third && !drop && i + 2 == third) key = key == 0xf4 ? 'o' : 'O';
        CHECK(e->screen[i] == key);
    }
}

/* The last two o side by side, no mark on either, not followed by the c or ng
 * that would make them the vowel of a syllable. After ng another may begin. */
static int loose_oo(const sk_state *s)
{
    unsigned end = 0;
    for (unsigned i = 1; i < s->length; ++i) {
        unsigned count = 0;
        for (unsigned j = i - 1; j <= i; ++j) {
            const uint32_t c = s->text[j];
            count += plain(c) || (c >= 0x1ecc && c <= 0x1ecf) || c == 0xf2 || c == 0xf3 ||
                     c == 0xf5 || c == 0xd2 || c == 0xd3 || c == 0xd5;
        }
        if (count == 2) end = i + 1;
    }
    if (!end || !plain(s->text[end-1]) || !plain(s->text[end-2])) return 0;
    const uint32_t a = end < s->length ? s->text[end] | 32u : 0;
    const uint32_t b = end + 1 < s->length ? s->text[end+1] | 32u : 0;
    return !((s->length == end + 1 && a == 'c') || (s->length >= end + 2 && a == 'n' && b == 'g'));
}

/* NO_SPELL alone composes the same words and takes every tone key for a tone.
 * With NO_RESTORE as well only two keys may differ: the tone a loose oo turns
 * into a letter, and the same key again, which ends where it always did. */
static void check_tone_letter(editor *e, const sk_state *s, uint32_t key, uint8_t rules,
                              const sk_transition *t)
{
    const uint8_t marks = (uint8_t)(rules & ~SK_NO_RESTORE);
    const uint32_t k = key | 32u, refused = e->refused;
    const int tone = s->method == SK_TELEX &&
        (k == 's' || k == 'f' || k == 'r' || k == 'x' || k == 'j' || k == 'z');
    sk_transition old;
    e->refused = 0;
    if (refused && k == refused && t->action == SK_EDIT) {
        CHECK(sk_step_rules(&e->marked, key, marks, &old));
        CHECK(t->next.length == s->length && equal_state(&t->next, &old.next));
        return;
    }
    CHECK(sk_step_rules(s, key, marks, &old));
    if (tone && s->length && !s->literal && loose_oo(s)) {
        /* A vowel without a tone takes all five. With one, it is only changed. */
        unsigned taken = 0;
        for (const char *p = "sfrxj"; *p; ++p) {
            sk_transition mark;
            CHECK(sk_step_rules(s, (uint8_t)*p, marks, &mark));
            taken += mark.action == SK_EDIT && mark.next.length == s->length;
        }
        if (taken == 5) {
            CHECK(t->action == SK_EDIT && t->next.literal == SK_CANCELLED);
            CHECK(!t->edit.erase_count && t->edit.insert_count == 1 && t->edit.insert[0] == key);
            CHECK(t->next.raw_length == s->raw_length + 1 && t->next.raw[s->raw_length] == key);
            CHECK(!memcmp(t->next.raw, s->raw, s->raw_length * sizeof *s->raw));
            if (k != 'z') e->refused = k;
            e->marked = old.next;
            return;
        }
    }
    CHECK(t->action == old.action && equal_state(&t->next, &old.next));
    CHECK(t->edit.erase_count == old.edit.erase_count);
    CHECK(t->edit.insert_count == old.edit.insert_count);
    CHECK(!memcmp(t->edit.insert, old.edit.insert, sizeof old.edit.insert));
}

/* Model only the owned suffix. A passthrough belongs to the surrounding
 * document. Within the suffix apply the edit without reading next.text. */
static sk_transition replay_rules(editor *e, uint32_t key, uint8_t rules)
{
    sk_transition t, duplicate;
    const sk_state before = e->state;
    CHECK(sk_step_rules(&e->state, key, rules, &t));
    CHECK(equal_state(&before, &e->state));
    if (rules) CHECK(sk_step_rules(&before, key, rules, &duplicate));
    else CHECK(sk_step(&before, key, &duplicate));
    CHECK(equal_state(&t.next, &duplicate.next));
    CHECK(t.action == duplicate.action);
    CHECK(t.edit.erase_count == duplicate.edit.erase_count);
    CHECK(t.edit.insert_count == duplicate.edit.insert_count);
    CHECK(!memcmp(t.edit.insert, duplicate.edit.insert, sizeof t.edit.insert));
    if ((rules & SK_NO_SPELL) && (rules & SK_NO_RESTORE)) check_tone_letter(e, &before, key, rules, &t);
    CHECK(t.next.method == before.method && t.next.modern == before.modern);
    CHECK(t.next.length <= t.next.raw_length && t.next.raw_length <= SK_CAPACITY);
    if (t.action == SK_EDIT || t.action == SK_EDIT_COMMIT) {
        CHECK(t.edit.erase_count <= e->used);
        e->used -= t.edit.erase_count;
        CHECK(e->used + t.edit.insert_count <= SK_CAPACITY);
        if (t.edit.erase_count && t.edit.insert_count)
            CHECK(e->screen[e->used] != t.edit.insert[0]);
        for (unsigned i = 0; i < t.edit.insert_count; ++i)
            e->screen[e->used++] = t.edit.insert[i];
        if (key == SK_ESCAPE) {
            CHECK(e->used == before.raw_length);
            CHECK(!memcmp(e->screen, before.raw, e->used * sizeof(uint32_t)));
        }
        if (t.action == SK_EDIT_COMMIT) {
            CHECK(before.length && !before.literal);
            CHECK(t.edit.erase_count || t.edit.insert_count);
            check_spelt(e, &before, e->third);
            CHECK(!t.next.length);
            e->used = 0;
        }
        if (key == SK_BACKSPACE && before.literal == SK_RESTORED) {
            /* Undo the restoring key exactly, but not before reaching it. */
            CHECK(t.next.raw_length + 1 == before.raw_length);
            CHECK(!memcmp(t.next.raw, before.raw, t.next.raw_length * sizeof(uint32_t)));
            if (t.next.raw_length == e->restorable.raw_length) {
                CHECK(equal_state(&t.next, &e->restorable));
                e->third = e->restorable_third;
            } else {
                CHECK(t.next.literal == SK_RESTORED);
                check_spelt(e, &t.next, e->third);
            }
        } else if (key == SK_BACKSPACE) {
            CHECK(e->used + 1 == before.length);
            /* Only a tone may move: off one vowel and onto another. */
            unsigned moved = 0;
            for (unsigned i = 0; i < e->used; ++i)
                if (e->screen[i] != before.text[i]) {
                    CHECK(e->screen[i] >= 128 || before.text[i] >= 128);
                    ++moved;
                }
            CHECK(!moved || (moved == 2 && before.literal != SK_EXPLICIT));
            e->rebased = e->used != 0;
            e->third = 0;
        } else if (key != SK_ESCAPE && t.action == SK_EDIT && !before.literal) {
            if (!before.length) e->rebased = 0;
            unsigned third = third_o(e, &before, key);
            if (third && plain(key)) e->pair = before.length;
            if (third && !uncovered(e, &before, key, rules)) third = 0;
            const int failed = t.next.literal == SK_RESTORED ||
                               (t.next.literal == SK_PLAIN && !(rules & SK_NO_RESTORE));
            if (failed) check_spelt(e, &t.next, third);
            if (t.next.literal == SK_RESTORED) {
                e->restorable = before;
                e->restorable_third = e->third;
            } else if (failed) CHECK(e->rebased); /* cannot always take the key back */
            e->third = third;
        }
    } else {
        CHECK(t.action == (before.length ? SK_COMMIT : SK_PASS));
        CHECK(!t.edit.erase_count && !t.edit.insert_count);
        e->used = 0;
    }
    if (!t.next.length) e->third = 0;
    CHECK(e->used == t.next.length);
    CHECK(!memcmp(e->screen, t.next.text, e->used * sizeof(uint32_t)));
    e->state = t.next;
    return t;
}

static inline sk_transition replay(editor *e, uint32_t key)
{
    return replay_rules(e, key, 0);
}
#endif
