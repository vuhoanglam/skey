#ifndef SKEY_TRANSITION_H
#define SKEY_TRANSITION_H
/* Separate translation units specialize the default policy to constant zero.
 * No function pointer, rules field, lookup or extra validation on sk_step. */
#include "skey.h"
#include "compose.h"
#include "edit.h"
#include "phonology.h"
#include "key.h"

static int valid(const sk_state *s)
{
    if (!s || s->method > SK_VNI || s->modern > 1 || s->literal > SK_RESTORED ||
        s->length > s->raw_length || s->raw_length > SK_CAPACITY ||
        (!s->length && s->raw_length)) return 0;
    for (unsigned i = 0; i < s->length; ++i)
        if (!scalar(s->text[i])) return 0;
    for (unsigned i = 0; i < s->raw_length; ++i)
        if (!scalar(s->raw[i])) return 0;
    return 1;
}

static void trim(sk_state *s)
{
    /* Delete what the user sees. Rebase raw history on the surviving
     * text so a subsequent Escape cannot resurrect a deleted modifier. */
    --s->length;
    s->text[s->length] = 0;
    if (!s->length || s->literal != SK_EXPLICIT) s->literal = SK_COMPOSING;
    /* baóc without its coda is báo again. */
    if (!s->literal) sk_retone(s);
    for (unsigned i = 0; i < s->length; ++i) s->raw[i] = s->text[i];
    for (unsigned i = s->length; i < s->raw_length; ++i) s->raw[i] = 0;
    s->raw_length = s->length;
}

static void restore(sk_state *s)
{
    for (unsigned i = 0; i < s->raw_length; ++i) s->text[i] = s->raw[i];
    s->length = s->raw_length;
    s->literal = SK_EXPLICIT;
}

/* The key at raw_length ruled out every syllable. The others up to n are
 * letters. Only Escape shows all the keys. */
static void give_up(sk_state *s, uint8_t n, uint8_t reason)
{
    s->length = sk_spelt(s, n, s->text);
    s->raw_length = n;
    s->literal = reason;
}

/* Plain text can differ from raw after cancellation or under NO_RESTORE.
 * Composing words get one explicit literal lock even if the text matches. */
static int escape_restores(const sk_state *s)
{
    if (s->literal == SK_EXPLICIT) return 0;
    if ((s->literal != SK_PLAIN && s->literal != SK_RESTORED) ||
        s->length != s->raw_length) return 1;
    for (unsigned i = 0; i < s->length; ++i)
        if (s->text[i] != s->raw[i]) return 1;
    return 0;
}

/* Shared by typing and rebuild, which must agree on every key.
 * Returns zero when the word can no longer become a syllable. */
static inline int extend(sk_state *s, uint32_t key, uint8_t rules)
{
    const unsigned n = s->length;
    compose_key(s, key, rules);
    /* Cancelling a lone Telex đ already leaves the requested d.
     * A delayed stroke cancellation (dodd) still needs its final d. */
    if (s->literal == SK_CANCELLED && s->method == SK_TELEX &&
        n == 1 && (key | 32u) == 'd')
        s->length = 1;
    return (rules & SK_NO_SPELL) || s->literal || possible(s, rules);
}

/* Retype the first n raw keys. Zero if they stop composing on the way, with
 * raw_length at the key that did it. */
static int rebuild(sk_state *s, const sk_state *from, uint8_t n, uint8_t rules)
{
    *s = (sk_state){0};
    s->method = from->method;
    s->modern = from->modern;
    for (unsigned i = 0; i < n; ++i) s->raw[i] = from->raw[i];
    for (unsigned i = 0; i < n; ++i) {
        s->raw_length = (uint8_t)(i + 1);
        if (!extend(s, s->raw[i], rules) || s->literal) return 0;
    }
    return 1;
}

/* Raw rebased by trim is display text and may compose differently:
 * xooong, Backspace, g shows xoong, but those letters retype as xông. */
static int rebuilds(const sk_state *s, uint8_t rules)
{
    sk_state copy;
    if (!rebuild(&copy, s, s->raw_length, rules) || copy.length != s->length) return 0;
    for (unsigned i = 0; i < s->length; ++i)
        if (copy.text[i] != s->text[i]) return 0;
    return 1;
}

#ifdef SKEY_CUSTOM_RULES
int sk_step_rules(const sk_state *s, uint32_t key, uint8_t rules, sk_transition *out)
{
    const unsigned simple = rules & (SK_SIMPLE1 | SK_SIMPLE2);
    if ((rules & ~63u) || simple == (SK_SIMPLE1 | SK_SIMPLE2) ||
        (simple && s && s->method != SK_TELEX)) return 0;
#else
int sk_step(const sk_state *s, uint32_t key, sk_transition *out)
{
    const uint8_t rules = 0;
#endif
    if (!out || !scalar(key) || !valid(s)) return 0;
    const int letter = ascii_letter(key);
    const int digit = ascii_digit(key);
    const int typing = letter || (s->method == SK_VNI && digit && s->length);
    const int overflow = s->raw_length == SK_CAPACITY;
    /* All failure checks precede the first write. Input and output must
     * be disjoint. Initialize only the parts not overwritten by adoption. */
    if (s->length && (key == SK_BACKSPACE || (key == SK_ESCAPE && escape_restores(s)))) {
        if (key == SK_BACKSPACE && s->literal == SK_RESTORED) {
            const uint8_t n = (uint8_t)(s->raw_length - 1);
            if (!rebuild(&out->next, s, n, rules)) give_up(&out->next, n, SK_RESTORED);
        } else {
            out->next = *s;
            if (key == SK_BACKSPACE) trim(&out->next);
            else restore(&out->next);
        }
    } else if (typing && !overflow && (s->length || !s->literal)) {
        sk_state *next = &out->next;
        *next = *s;
        next->raw[next->raw_length++] = key;
        if (s->literal) {
            /* Keep the user's cancellation on screen. Only Escape replays raw. */
            if (takes_back(s, key, rules)) next->text[next->length - 1] = key;
            else {
                next->text[next->length++] = key;
                if (s->literal == SK_CANCELLED) next->literal = SK_PLAIN;
            }
        } else if (!extend(next, key, rules)) {
            if (rules & SK_NO_RESTORE) next->literal = SK_PLAIN;
            else give_up(next, next->raw_length, rebuilds(s, rules) ? SK_RESTORED : SK_PLAIN);
        }
    } else {
        *out = (sk_transition){0};
        out->next.method = s->method;
        out->next.modern = s->modern;
        out->action = (uint8_t)(s->length ? SK_COMMIT : SK_PASS);
        /* Late marks can still repair an incomplete syllable until here.
         * Repair and boundary pass-through are one event at the host. */
        if (!(rules & (SK_NO_SPELL | SK_NO_RESTORE)) && s->length &&
            !s->literal && !allowed(s, rules)) {
            uint32_t spelt[SK_CAPACITY];
            const uint8_t n = sk_spelt(s, s->raw_length, spelt);
            sk_make_edit(s->text, s->length, spelt, n, &out->edit);
            if (out->edit.erase_count || out->edit.insert_count)
                out->action = SK_EDIT_COMMIT;
        }
        if ((overflow || (s->literal && !s->length)) && (letter || digit))
            out->next.literal = SK_PLAIN;
        return 1;
    }
    out->action = SK_EDIT;
    out->edit = (sk_edit){0};
    sk_make_edit(s->text, s->length, out->next.text, out->next.length, &out->edit);
    return 1;
}
#endif
