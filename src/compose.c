#include "compose.h"
#include "phonology.h"
#include "forms.inc"

/* Each row holds 6 lowercase and 6 uppercase NFC scalars. */
enum { A, BREVE, A_HAT, E, E_HAT, I, O, O_HAT, O_HORN, U, U_HORN, Y };
enum { NONE = 255, KEEP = 0, CHANGED = 1, ESCAPED = 2 };

typedef struct { unsigned start, end; } nucleus;

static unsigned form(uint32_t c)
{
    if (c < 512) return low_forms[c];
    if (c >= 0x1ea0 && c <= 0x1ef9) return high_forms[c - 0x1ea0];
    return NONE;
}

static unsigned row(uint32_t c)
{
    return form(c) / 12;
}

static void shape(uint32_t *c, unsigned target)
{
    *c = forms[target * 12 + form(*c) % 12];
}

static int final_ok(const uint32_t *p, unsigned count)
{
    if (!count) return 1;
    const uint32_t c = p[0] | 32u;
    if (count == 1)
        return c == 'c' || c == 'm' || c == 'n' || c == 'p' || c == 't';
    if (count == 2) {
        const uint32_t d = p[1] | 32u;
        return (c == 'c' && d == 'h') ||
               (c == 'n' && (d == 'h' || d == 'g'));
    }
    return 0;
}

static nucleus find_nucleus(const uint32_t *p, unsigned n)
{
    nucleus v = {0, 0};
    unsigned end = n;
    while (end && form(p[end - 1]) == NONE) --end;
    if (!end || !final_ok(p + end, n - end)) return v;
    unsigned start = end - 1;
    while (start && form(p[start - 1]) != NONE) --start;
    if (end - start >= 2 && start) {
        const uint32_t onset = p[start - 1] | 32u;
        if ((onset == 'q' && row(p[start]) == U) ||
            (onset == 'g' && row(p[start]) == I)) ++start;
    }
    if (end - start > 3) return v;
    v.start = start;
    v.end = end;
    return v;
}

static unsigned tone_position(const uint32_t *p, nucleus v, unsigned n, unsigned modern)
{
    /* Prefer the shaped nucleus, e.g. iê, uô, ươ. Open pairs use the
     * first vowel (hóa), closed pairs the second (hoàn). */
    for (unsigned i = v.end; i > v.start; --i) {
        const unsigned r = row(p[i-1]);
        if (r == E_HAT || r == O_HORN || r == A_HAT ||
            r == O_HAT || r == BREVE) return i-1;
    }
    if (v.end - v.start == 3) return v.start+1;
    if (v.end - v.start == 2) {
        if (v.end < n) return v.start+1;
        if (modern) {
            /* find_nucleus has already excluded the u in qu. */
            const unsigned a = row(p[v.start]), b = row(p[v.start+1]);
            if ((a == O && (b == A || b == E)) || (a == U && b == Y))
                return v.start+1;
        }
    }
    return v.start;
}

static unsigned current_tone(const uint32_t *p, nucleus v)
{
    for (unsigned i = v.start; i < v.end; ++i) {
        const unsigned t = form(p[i]) % 6;
        if (t) return t;
    }
    return 0;
}

static void place_tone(uint32_t *p, nucleus v, unsigned n, unsigned tone, unsigned modern)
{
    const unsigned target = tone_position(p, v, n, modern);
    for (unsigned i = v.start; i < v.end; ++i) {
        const unsigned index = form(p[i]);
        p[i] = forms[index - index % 6 + (i == target ? tone : 0)];
    }
}

static unsigned tone_key(unsigned method, uint32_t c)
{
    if (method == SK_VNI) return c >= '0' && c <= '5' ? c - '0' : NONE;
    switch (c) {
    case 's': return 1;
    case 'f': return 2;
    case 'r': return 3;
    case 'x': return 4;
    case 'j': return 5;
    case 'z': return 0;
    default: return NONE;
    }
}

static int toggle(uint32_t *c, unsigned plain, unsigned decorated)
{
    if (row(*c) == decorated) {
        shape(c, plain);
        return ESCAPED;
    }
    shape(c, decorated);
    return CHANGED;
}

static int is_u(unsigned r) { return r == U || r == U_HORN; }
static int is_o(unsigned r) { return r == O || r == O_HORN || r == O_HAT; }

/* Open huơ, khuơ, thuở use a single horn. On extending the syllable, restore
 * both horns in e.g. hương, thương. Keep this independent of tone/case. */
static int single_horn(const uint32_t *p, nucleus v, unsigned n)
{
    return v.end == n && v.end - v.start == 2 &&
           ((v.start == 1 && (p[0] | 32u) == 'h') ||
            (v.start == 2 && ((p[0] | 32u) == 't' || (p[0] | 32u) == 'k') &&
             (p[1] | 32u) == 'h'));
}

static int modify_shape(uint32_t *p, nucleus v, unsigned n, int telex, uint32_t k)
{
    const unsigned count = v.end - v.start;
    const unsigned first = row(p[v.start]);
    if ((telex && k == 'w') || (!telex && k == '7')) {
        /* Reject an unsupported pair as a unit. In particular, the w in
         * iaw must remain visible in BOTH the buffer and the host. */
        if (count >= 2 && is_u(first) && is_o(row(p[v.start+1]))) {
            const int single = single_horn(p, v, n);
            const int cancel = (first == U_HORN || single) && row(p[v.start+1]) == O_HORN;
            shape(&p[v.start], cancel || single ? U : U_HORN);
            shape(&p[v.start+1], cancel ? O : O_HORN);
            return cancel ? ESCAPED : CHANGED;
        }
        if (is_u(first) && (count == 1 || row(p[v.start+1]) == A ||
                             row(p[v.start+1]) == I || row(p[v.start+1]) == U))
            return toggle(&p[v.start], U, U_HORN);
        if (is_o(first) && (count == 1 || row(p[v.start+1]) == I))
            return toggle(&p[v.start], O, O_HORN);
    }
    if ((telex && k == 'w') || (!telex && k == '8')) {
        const unsigned last = row(p[v.end-1]);
        if ((last == A || last == BREVE || last == A_HAT) &&
            (count == 1 || (count == 2 && first == O)))
            return toggle(&p[v.end-1], A, BREVE);
    }
    if (!telex && k != '6') return KEEP;
    /* late_hat has already seen a letter after a closed single vowel. In oao
     * and oeo the last o is an offglide, not a circumflex on the first o. */
    if (telex && v.end < n && count == 1) return KEEP;
    if (telex && k == 'o' && count == 2 && first == O &&
        (row(p[v.start+1]) == A || row(p[v.start+1]) == E)) return KEEP;
    for (unsigned i = v.end; i > v.start; --i) {
        uint32_t *c = p + i-1;
        const unsigned r = row(*c);
        if ((!telex || k == 'a') && (r == A || r == A_HAT || r == BREVE))
            return toggle(c, A, A_HAT);
        if ((!telex || k == 'e') && (r == E || r == E_HAT))
            return toggle(c, E, E_HAT);
        if ((!telex || k == 'o') && is_o(r))
            return toggle(c, O, O_HAT);
    }
    return KEEP;
}

/* Telex khongo, mata: the hat of a closed single vowel typed last. The letter
 * may also continue another word (element, expression), so the result has to
 * be a Vietnamese syllable. Only the same key pressed again takes it back. */
static int late_hat(sk_state *s, nucleus v, uint32_t k)
{
    uint32_t *c = s->text + v.start;
    const unsigned plain = k == 'a' ? A : k == 'e' ? E : O;
    const unsigned hat = k == 'a' ? A_HAT : k == 'e' ? E_HAT : O_HAT;
    if (row(*c) == hat && (s->raw[s->raw_length - 2] | 32u) == k)
        return toggle(c, plain, hat);
    if (row(*c) != plain) return KEEP;
    shape(c, hat);
    if (form(*c) % 6 ? sk_final_allowed(s->text, s->length)
                     : sk_prefix_possible(s->text, s->length)) return CHANGED;
    shape(c, plain);
    return KEEP;
}

/* The letter after a late hat can show that it was no hat: rec, rece, recen.
 * With one key more than letters and no doubled vowel, that hat is the only
 * edit in the word, so the raw keys are what to show. */
static int drop_late_hat(sk_state *s, nucleus v, unsigned n)
{
    const unsigned i = v.start;
    const unsigned r = row(s->text[i]);
    if (v.end == n || v.end - i != 1 || s->raw_length != n + 2 ||
        (r != A_HAT && r != E_HAT && r != O_HAT) ||
        (s->raw[i] | 32u) == (s->raw[i+1] | 32u) ||
        sk_prefix_possible(s->text, s->length)) return 0;
    for (unsigned j = 0; j < s->raw_length; ++j) s->text[j] = s->raw[j];
    s->length = s->raw_length;
    return 1;
}

/* Both Telex d and VNI 9 modify only the initial, even after a coda. */
static int stroke(uint32_t *c)
{
    if (*c == 'd' || *c == 'D') {
        *c = *c == 'd' ? 0x111u : 0x110u;
        return CHANGED;
    }
    if (*c == 0x111u || *c == 0x110u) {
        *c = *c == 0x111u ? 'd' : 'D';
        return ESCAPED;
    }
    return KEEP;
}

void sk_compose(sk_state *s, uint32_t key)
{
    uint32_t *p = s->text;
    const unsigned n = s->length;
    const int telex = s->method == SK_TELEX;
    const uint32_t k = key | 32u;
    /* w as a shortcut for ư has its own escape, distinct from uw+w.
     * The two-key shortcut never consumes a letter of the onset. */
    if (telex && k == 'w' && n && (p[n-1] == 0x1b0 || p[n-1] == 0x1af)
        && s->raw_length >= 2 && (s->raw[s->raw_length-2] | 32u) == 'w'
        && (s->raw_length == 2 || (s->raw[s->raw_length-3] | 32u) != 'u')) {
        p[n-1] = s->raw[s->raw_length-2];
        s->literal = SK_CANCELLED;
        return;
    }
    if (!n) {
        p[s->length++] = telex && k == 'w' ? (key == 'W' ? 0x1afu : 0x1b0u) : key;
        return;
    }
    int result = KEEP;
    if (k == (uint32_t)(telex ? 'd' : '9')) result = stroke(p);
    const nucleus v = find_nucleus(p, n);
    if (result == KEEP && v.end) {
        const unsigned tone = tone_key(s->method, k);
        if (tone != NONE) {
            const unsigned old = current_tone(p, v);
            /* Only consecutive equal tone keys request cancellation.
             * A repeated English suffix instead goes through the DFA. */
            const int repeat = s->raw_length >= 2 &&
                               (s->raw[s->raw_length-2] | 32u) == k;
            if ((tone || old) && (tone != old || repeat)) {
                place_tone(p, v, n, tone == old ? 0 : tone, s->modern);
                result = tone == old ? ESCAPED : CHANGED;
            }
        } else if (telex && v.end < n && v.end - v.start == 1 &&
                   (k == 'a' || k == 'e' || k == 'o')) {
            result = late_hat(s, v, k);
        } else {
            result = modify_shape(p, v, n, telex, k);
            if (result == CHANGED) {
                const unsigned old = current_tone(p, v);
                if (old) place_tone(p, v, n, old, s->modern);
            }
        }
    }
    if (result == CHANGED) return;
    if (telex && k == 'w' && !v.end && form(p[n-1]) == NONE) {
        p[s->length++] = key == 'W' ? 0x1afu : 0x1b0u;
        return;
    }
    p[s->length++] = key;
    if (result == ESCAPED) {
        /* A third o can also begin the long vowel in xoong, coóc.
         * A following c/ng and tone must still be composable. */
        if (telex && k == 'o' && (p[n-1] | 32u) == 'o') return;
        /* After a late hat a doubled tone belongs to a word like necessary.
         * Leave it to the spelling check, which returns the literal keys. */
        if (telex && v.end < n && s->raw_length > 3 && (k == 's' || k == 'f' ||
            k == 'r' || k == 'x' || k == 'j')) {
            const uint32_t before = s->raw[s->raw_length-3] | 32u;
            if (before == 'a' || before == 'e' || before == 'o') return;
        }
        s->literal = SK_CANCELLED;
        return;
    }
    if (telex && v.end && drop_late_hat(s, v, n)) return;
    const nucleus extended = find_nucleus(p, n+1);
    if (extended.end) {
        const unsigned i = extended.start;
        if (extended.end-i >= 2 && (extended.end < n+1 ||
            (extended.end == i+3 && (row(p[i+2]) == I || row(p[i+2]) == U)))) {
            if (row(p[i]) == U_HORN && row(p[i+1]) == O)
                shape(&p[i+1], O_HORN);
            else if (row(p[i]) == U && row(p[i+1]) == O_HORN)
                shape(&p[i], U_HORN);
        }
        unsigned old = current_tone(p, extended);
        /* A vowel after qú or gí turns u/i into part of the onset.
         * Transfer any early tone before the next modifier can replace it. */
        if (i == n && v.end == n && v.start+1 == n) {
            old = current_tone(p, v);
            if (old) place_tone(p, v, n, 0, s->modern);
        }
        if (old) place_tone(p, extended, n+1, old, s->modern);
    }
}
