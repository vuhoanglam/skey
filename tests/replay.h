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
} editor;

static int equal_state(const sk_state *a, const sk_state *b)
{
    return a->length == b->length && a->raw_length == b->raw_length &&
           a->method == b->method && a->modern == b->modern && a->literal == b->literal &&
           !memcmp(a->text, b->text, sizeof a->text) &&
           !memcmp(a->raw, b->raw, sizeof a->raw);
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
            CHECK(e->used == before.raw_length && !t.next.length);
            CHECK(!memcmp(e->screen, before.raw, e->used * sizeof(uint32_t)));
            e->used = 0;
        }
        if (key == SK_BACKSPACE && before.literal == SK_RESTORED) {
            /* Undo the restoring key exactly, but not before reaching it. */
            CHECK(t.next.raw_length + 1 == before.raw_length);
            CHECK(!memcmp(t.next.raw, before.raw, t.next.raw_length * sizeof(uint32_t)));
            if (t.next.raw_length == e->restorable.raw_length) {
                CHECK(equal_state(&t.next, &e->restorable));
            } else {
                CHECK(t.next.literal == SK_RESTORED && e->used == t.next.raw_length);
                CHECK(!memcmp(e->screen, before.raw, e->used * sizeof(uint32_t)));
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
        } else if (key != SK_ESCAPE && t.action == SK_EDIT && !before.literal) {
            if (!before.length) e->rebased = 0;
            if (t.next.literal == SK_RESTORED) e->restorable = before;
            /* Only rebased history may be unable to take the key back. */
            else if (t.next.literal == SK_PLAIN && !(rules & SK_NO_RESTORE)) CHECK(e->rebased);
        }
    } else {
        CHECK(t.action == (before.length ? SK_COMMIT : SK_PASS));
        CHECK(!t.edit.erase_count && !t.edit.insert_count);
        e->used = 0;
    }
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
