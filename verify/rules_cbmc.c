/* Custom policies from any valid state, not just short typing traces.
 * The concrete rules wrapper runs on both sides of an abstract composer.
 * As in session_cbmc, model the edit separately from character selection. */
#include "compose.h"
#include "edit.h"
#include "phonology.h"
#include <assert.h>

extern uint8_t nondet_u8(void);
extern uint32_t nondet_u32(void);
extern sk_state nondet_state(void);
extern _Bool nondet_bool(void);
extern sk_transition nondet_transition(void);
static sk_state initial, candidate;
static _Bool composed;
static sk_transition result;
static uint8_t flags;

static int unicode(uint32_t x)
{
    return x < 0xd800u || (x >= 0xe000u && x < 0x110000u);
}

void sk_compose(sk_state *s, uint32_t key)
{
    assert(!composed);
    composed = 1;
    assert(s->length < s->raw_length && s->raw_length <= SK_CAPACITY);
    assert(s->raw[s->raw_length - 1] == key);
    uint8_t n = nondet_u8();
    __CPROVER_assume(n && n >= s->length && n <= s->length + 2 && n <= s->raw_length);
    s->length = n;
    s->literal = nondet_bool() ? SK_COMPOSING : SK_CANCELLED;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(s->text[i]));
    }
    candidate = *s;
}

/* On the NFC output alphabet every non-ASCII letter except đ/Đ is a
 * vowel. A consonant-only onset must not disable shortcut expansion. */
static int vowel(uint32_t c)
{
    if (c >= 128) return c != 0x110 && c != 0x111;
    switch (c | 32u) {
    case 'a': case 'e': case 'i': case 'o': case 'u': case 'y': return 1;
    default: return 0;
    }
}

static void check_slice(const sk_state *s, const uint32_t *p, uint8_t n)
{
    assert(!(flags & SK_NO_SPELL));
    assert(n && n <= SK_CAPACITY);
    if (p == s->text) assert(n == s->length);
    else {
        assert((flags & SK_FJWZ) && p == s->text + 1 && n + 1 == s->length);
        unsigned initial_letter = s->text[0] | 32u;
        assert(initial_letter == 'f' || initial_letter == 'j' ||
               initial_letter == 'w' || initial_letter == 'z');
    }
}

int sk_prefix_possible(const uint32_t *p, uint8_t n)
{
    check_slice(&result.next, p, n);
    return nondet_bool();
}

int sk_final_allowed(const uint32_t *p, uint8_t n)
{
    assert(!(flags & SK_NO_RESTORE));
    check_slice(&initial, p, n);
    return nondet_bool();
}

void sk_make_edit(const uint32_t *p, uint8_t n, const uint32_t *q,
                  uint8_t m, sk_edit *edit)
{
    assert(edit == &result.edit && p == initial.text && n == initial.length);
    assert(n <= SK_CAPACITY && m <= SK_CAPACITY);
    if (q == initial.raw) {
        assert(!(flags & (SK_NO_SPELL | SK_NO_RESTORE)));
        assert(m == initial.raw_length);
    } else assert(q == result.next.text && m == result.next.length);
    edit->erase_count = n;
    edit->insert_count = m; /* conservative full replacement for bounds */
}

int main(void)
{
    initial = nondet_state();
    sk_state s = initial;
    __CPROVER_assume(s.length <= s.raw_length && s.raw_length <= SK_CAPACITY);
    __CPROVER_assume(s.length || !s.raw_length);
    __CPROVER_assume(s.literal <= SK_PLAIN && s.method <= SK_VNI && s.modern <= 1);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        __CPROVER_assume(i >= s.length || unicode(s.text[i]));
        __CPROVER_assume(i >= s.raw_length || unicode(s.raw[i]));
    }
    flags = nondet_u8();
    const uint32_t k = nondet_u32();
    const unsigned simple = flags & (SK_SIMPLE1 | SK_SIMPLE2);
    const int valid = unicode(k) && flags < 64 && simple != 3 &&
                      (!simple || s.method == SK_TELEX);
    result = nondet_transition();
    /* An arbitrary byte covers the complete object, including inactive slots. */
    unsigned byte = nondet_u32();
    __CPROVER_assume(byte < sizeof result);
    unsigned char prior = ((unsigned char *)&result)[byte];
    const int ok = sk_step_rules(&initial, k, flags, &result);
    assert(ok == valid);
    if (!ok) {
        assert(!composed);
        assert(((unsigned char *)&result)[byte] == prior);
        return 0;
    }
    sk_state t = result.next;
    assert(t.raw_length <= SK_CAPACITY && t.length <= t.raw_length);
    assert(t.length || !t.raw_length);
    assert(t.literal <= SK_PLAIN && t.method == s.method && t.modern == s.modern);
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    if (i < t.length) assert(unicode(t.text[i]));
    if (i < t.raw_length) assert(unicode(t.raw[i]));
    assert(result.action <= SK_EDIT_COMMIT);
    if (result.action != SK_EDIT) assert(!t.length);
    if (flags & (SK_NO_RESTORE | SK_NO_SPELL)) assert(result.action != SK_EDIT_COMMIT);
    const unsigned n = s.length;
    const int w = k == 'w' || k == 'W';
    const int typing = ('A' <= k && k <= 'Z') || ('a' <= k && k <= 'z') ||
                       (s.method == SK_VNI && n && '0' <= k && k <= '9');
    if (typing && s.raw_length < SK_CAPACITY && (n || !s.literal)) {
        assert(result.action == SK_EDIT && t.raw_length == s.raw_length + 1);
        assert(t.raw[s.raw_length] == k);
        if (i < s.raw_length) assert(t.raw[i] == s.raw[i]);
    }
    if (s.literal && n && s.raw_length < SK_CAPACITY && typing) {
        assert(!composed && t.length == n + 1 && t.text[n] == k);
        assert(t.literal == (s.literal == SK_CANCELLED ? SK_PLAIN : s.literal));
        if (i < n) assert(t.text[i] == s.text[i]);
    } else if (!s.literal && s.raw_length < SK_CAPACITY && typing) {
        int seen = 0;
        for (unsigned j = 0; j < n; ++j)
            if (vowel(s.text[j])) seen = 1;
        int closed = seen && !vowel(s.text[n - 1]);
        int bypass = (w && !n && (simple || (flags & SK_FJWZ))) ||
                     (closed && (flags & SK_STRICT));
        assert(composed == !bypass);
        /* The DFA can subsequently replace the candidate with raw text. */
        if (t.literal == SK_PLAIN && !(flags & SK_NO_RESTORE)) {
            assert(!(flags & SK_NO_SPELL));
            assert(t.length == t.raw_length);
            if (i < t.length) assert(t.text[i] == t.raw[i]);
        } else {
            if (bypass) {
                assert(t.length == n + 1 && t.text[n] == k);
                if (i < n) assert(t.text[i] == s.text[i]);
            } else {
                int stroke = candidate.literal == SK_CANCELLED && s.method == SK_TELEX &&
                             n == 1 && (k == 'd' || k == 'D');
                assert(t.length == (stroke ? 1 : candidate.length));
                if (candidate.literal == SK_CANCELLED) assert(t.literal == SK_CANCELLED);
                if (i < t.length) {
                    uint32_t c = candidate.text[i];
                    /* Only w itself, appended as one letter, is the shortcut. */
                    int shortcut = w && i == n && candidate.length == n + 1 &&
                                   (c == 0x1b0 || c == 0x1af);
                    assert(t.text[i] == (shortcut && simple == SK_SIMPLE1 ? k : c));
                }
            }
        }
    }
    if (s.length && k == SK_ESCAPE) {
        int unchanged = s.length == s.raw_length;
        for (unsigned j = 0; j < s.length; ++j)
            if (s.text[j] != s.raw[j]) unchanged = 0;
        if (s.literal == SK_EXPLICIT || (s.literal == SK_PLAIN && unchanged)) {
            assert(result.action == SK_COMMIT && !t.literal);
            assert(!result.edit.erase_count && !result.edit.insert_count);
        } else {
            assert(result.action == SK_EDIT && t.literal == SK_EXPLICIT);
            assert(t.length == s.raw_length && t.raw_length == s.raw_length);
            if (i < t.length) assert(t.text[i] == s.raw[i]);
        }
    }
    if (s.length && k == SK_BACKSPACE) assert(t.length + 1 == s.length);
    return 0;
}
