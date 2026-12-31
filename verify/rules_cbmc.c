/* Custom policies from any valid state, not just short typing traces.
 * The concrete rules wrapper runs on both sides of an abstract composer.
 * As in session_cbmc, model the edit separately from character selection. */
#include "compose.h"
#include "edit.h"
#include "phonology.h"
#include <assert.h>
#include <stddef.h>

extern uint8_t nondet_u8(void);
extern uint32_t nondet_u32(void);
extern sk_state nondet_state(void);
extern _Bool nondet_bool(void);
extern sk_transition nondet_transition(void);
/* CBMC built-ins, declared for the GCC syntax check. */
extern size_t __CPROVER_POINTER_OFFSET(const void *);
extern _Bool __CPROVER_same_object(const void *, const void *);
static sk_state initial, candidate;
static _Bool composed, checked_prefix, replayed;
static _Bool asked, refused; /* is the typed key a letter, and the answer */
static sk_transition result;
static uint8_t flags;
static uint32_t pressed;
/* The one spelling asked for. session_cbmc checks when and on what. */
static struct {
    const uint32_t *at;
    uint32_t text[SK_CAPACITY];
    uint8_t length, keys;
} spelt;

/* Constant per entry point, so that symbolic execution separates the paths. */
enum { COMPOSING_WORD, LITERAL_WORD, RESTORED_BACKSPACE };
static unsigned path;

static int unicode(uint32_t x)
{
    return x < 0xd800u || (x >= 0xe000u && x < 0x110000u);
}

void sk_compose(sk_state *s, uint32_t key)
{
    assert(path != LITERAL_WORD);
    __CPROVER_assume(path != LITERAL_WORD);
    const int typed = path == COMPOSING_WORD && s == &result.next;
    assert(!typed || !composed);
    assert(s->length < s->raw_length && s->raw_length <= SK_CAPACITY);
    assert(s->raw[s->raw_length - 1] == key);
    assert(key == (typed ? pressed : initial.raw[s->raw_length - 1]));
    uint8_t n = nondet_u8();
    __CPROVER_assume(n && n >= s->length && n <= s->raw_length);
    s->length = n;
    s->literal = nondet_bool() ? SK_COMPOSING : SK_CANCELLED;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(s->text[i]));
    }
    if (!typed) { /* session_cbmc covers what a rebuild shows */
        replayed = 1;
        return;
    }
    composed = 1;
    candidate = *s;
}

/* Any answer for a tone key, asked before composing and only when no word is
 * ever repaired. compose_cbmc checks the answer, which is no for other keys. */
int sk_tone_is_letter(const sk_state *s, uint32_t key)
{
    assert((flags & SK_NO_SPELL) && (flags & SK_NO_RESTORE));
    assert(!composed && !refused && path != LITERAL_WORD);
    assert(s->raw_length && s->raw[s->raw_length - 1] == key);
    const uint32_t low = key | 32u;
    const int answer = nondet_bool() && (low == 's' || low == 'f' || low == 'r' ||
                                         low == 'x' || low == 'j' || low == 'z');
    if (path == COMPOSING_WORD) {
        assert(s == &result.next && key == pressed && s->length == initial.length);
        asked = 1;
        refused = answer;
    }
    return answer;
}

/* session_cbmc checks when and on what this is called. */
void sk_retone(sk_state *s)
{
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= s->length || unicode(s->text[i]));
    }
}

uint8_t sk_spelt(const sk_state *s, uint8_t count, uint32_t *text)
{
    assert(!spelt.keys && path != LITERAL_WORD);
    __CPROVER_assume(path != LITERAL_WORD);
    if (s == &initial) assert(!s->literal);
    else assert(s == &result.next && text == result.next.text);
    assert(path == RESTORED_BACKSPACE || !(flags & (SK_NO_SPELL | SK_NO_RESTORE)));
    assert(s->raw_length && s->raw_length <= count);
    assert(count == (path == RESTORED_BACKSPACE ? initial.raw_length - 1 :
                     initial.raw_length + (s != &initial)));
    uint8_t n = nondet_u8();
    __CPROVER_assume(n && n <= count);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        spelt.text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(spelt.text[i]));
        if (i < n) text[i] = spelt.text[i];
    }
    spelt.at = text;
    spelt.length = n;
    spelt.keys = s->raw_length;
    return n;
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

/* The wrapper answers a borrowed initial without a vowel by itself. */
static int needs_dfa(const sk_state *s)
{
    const uint32_t c = s->text[0] | 32u;
    const int borrowed = (flags & SK_FJWZ) &&
                         (c == 'f' || c == 'j' || c == 'w' || c == 'z');
    return !s->literal && (!borrowed || (s->length > 1 && vowel(s->text[1])));
}

/* The expected state follows from the phase, never from p: a wrong pointer
 * must fail. Typing asks about next first, then rebuilds() about its copy. */
int sk_prefix_possible(const uint32_t *p, uint8_t n)
{
    assert(path != LITERAL_WORD);
    __CPROVER_assume(path != LITERAL_WORD);
    if (path == COMPOSING_WORD && (checked_prefix || !needs_dfa(&result.next))) {
        replayed = 1;
        assert(!__CPROVER_same_object(p, &result) && !__CPROVER_same_object(p, &initial));
        const sk_state *copy = (const sk_state *)(const void *)
            ((const char *)p - __CPROVER_POINTER_OFFSET(p));
        assert(copy->literal == SK_COMPOSING);
        assert(copy->raw_length && copy->raw_length <= initial.raw_length);
        assert(copy->raw[copy->raw_length - 1] == initial.raw[copy->raw_length - 1]);
        check_slice(copy, p, n);
    } else {
        checked_prefix = 1;
        check_slice(&result.next, p, n);
    }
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
    if (q != result.next.text) {
        assert(!(flags & (SK_NO_SPELL | SK_NO_RESTORE)));
        assert(spelt.keys == initial.raw_length && q == spelt.at && m == spelt.length);
    } else assert(m == result.next.length);
    edit->erase_count = n;
    edit->insert_count = m; /* conservative full replacement for bounds */
}

static void check(void)
{
    initial = nondet_state();
    pressed = nondet_u32();
    if (path == COMPOSING_WORD) initial.literal = SK_COMPOSING;
    if (path == RESTORED_BACKSPACE) {
        initial.literal = SK_RESTORED;
        pressed = SK_BACKSPACE;
    }
    const uint32_t k = pressed;
    sk_state s = initial;
    __CPROVER_assume(path != LITERAL_WORD || (s.literal &&
                     !(s.literal == SK_RESTORED && k == SK_BACKSPACE)));
    __CPROVER_assume(s.length <= s.raw_length && s.raw_length <= SK_CAPACITY);
    __CPROVER_assume(s.length || !s.raw_length);
    __CPROVER_assume(s.literal <= SK_RESTORED && s.method <= SK_VNI && s.modern <= 1);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        __CPROVER_assume(i >= s.length || unicode(s.text[i]));
        __CPROVER_assume(i >= s.raw_length || unicode(s.raw[i]));
    }
    flags = nondet_u8();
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
        assert(!composed && !replayed && !spelt.keys);
        assert(((unsigned char *)&result)[byte] == prior);
        return;
    }
    sk_state t = result.next;
    assert(t.raw_length <= SK_CAPACITY && t.length <= t.raw_length);
    assert(t.length || !t.raw_length);
    assert(t.literal <= SK_RESTORED && t.method == s.method && t.modern == s.modern);
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    if (i < t.length) assert(unicode(t.text[i]));
    if (i < t.raw_length) assert(unicode(t.raw[i]));
    assert(result.action <= SK_EDIT_COMMIT);
    /* Only Backspace after a restoration, or a restoration itself, replays. */
    if (replayed && path != RESTORED_BACKSPACE) {
        assert(!(flags & (SK_NO_SPELL | SK_NO_RESTORE)) && result.action == SK_EDIT);
        assert(t.literal == SK_RESTORED || t.literal == SK_PLAIN);
    }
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
    /* A tone key once refused as a tone is one letter however it is repeated,
     * and only without restoration: roooff. Pressed twice before, it is not. */
    const uint32_t low = k | 32u;
    const int again = (flags & SK_NO_SPELL) && (flags & SK_NO_RESTORE) && s.method == SK_TELEX &&
        s.literal == SK_CANCELLED && s.raw_length > 1 &&
        (low == 's' || low == 'f' || low == 'r' || low == 'x' || low == 'j') &&
        (s.raw[s.raw_length - 1] | 32u) == low && (s.raw[s.raw_length - 2] | 32u) != low;
    if (again && n && s.raw_length < SK_CAPACITY) {
        assert(!composed && !refused && t.length == n && t.text[n - 1] == k);
        assert(t.literal == SK_CANCELLED);
        if (i + 1 < n) assert(t.text[i] == s.text[i]);
    } else if (s.literal && n && s.raw_length < SK_CAPACITY && typing) {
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
        assert(asked == (!bypass && (flags & SK_NO_SPELL) && (flags & SK_NO_RESTORE)));
        assert(composed == !(bypass || refused));
        /* The DFA can subsequently replace the candidate with its spelling. */
        if (t.literal == SK_RESTORED ||
            (t.literal == SK_PLAIN && !(flags & SK_NO_RESTORE))) {
            assert(!(flags & (SK_NO_SPELL | SK_NO_RESTORE)));
            assert(spelt.keys == t.raw_length && t.length == spelt.length);
            if (i < t.length) assert(t.text[i] == spelt.text[i]);
        } else {
            assert(!spelt.keys);
            if (refused) assert(t.literal == SK_CANCELLED);
            if (bypass || refused) {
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
        assert(!spelt.keys);
        int unchanged = s.length == s.raw_length;
        for (unsigned j = 0; j < s.length; ++j)
            if (s.text[j] != s.raw[j]) unchanged = 0;
        if (s.literal == SK_EXPLICIT ||
            ((s.literal == SK_PLAIN || s.literal == SK_RESTORED) && unchanged)) {
            assert(result.action == SK_COMMIT && !t.literal);
            assert(!result.edit.erase_count && !result.edit.insert_count);
        } else {
            assert(result.action == SK_EDIT && t.literal == SK_EXPLICIT);
            assert(t.length == s.raw_length && t.raw_length == s.raw_length);
            if (i < t.length) assert(t.text[i] == s.raw[i]);
        }
    }
    if (s.length && path == RESTORED_BACKSPACE) {
        assert(t.raw_length + 1 == s.raw_length);
        if (i < t.raw_length) assert(t.raw[i] == s.raw[i]);
        assert(t.literal == SK_COMPOSING || t.literal == SK_RESTORED);
        if (t.literal == SK_RESTORED) {
            assert(spelt.keys && t.length == spelt.length);
            if (i < t.length) assert(t.text[i] == spelt.text[i]);
        } else assert(!spelt.keys);
    } else if (s.length && k == SK_BACKSPACE) {
        assert(t.length + 1 == s.length);
        if (i < t.length) assert(t.raw[i] == t.text[i]);
    }
}

void composing(void) { path = COMPOSING_WORD; check(); }
void literal(void) { path = LITERAL_WORD; check(); }
void backspace(void) { path = RESTORED_BACKSPACE; check(); }
