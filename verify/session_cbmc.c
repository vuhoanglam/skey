/* One transition from any valid state. Link session.c only. */
#ifdef SKEY_CUSTOM_RULES
/* Every optional policy around an arbitrary wrapper, instead of session.c.
 * rules_cbmc checks the real wrapper on one key from any state. */
#include "skey.h"
static void compose_key(sk_state *s, uint32_t key, uint8_t rules);
static int possible(const sk_state *s, uint8_t rules);
static int allowed(const sk_state *s, uint8_t rules);
static int takes_back(const sk_state *s, uint32_t key, uint8_t rules);
#include "transition.h"
#endif
#include "compose.h"
#include "edit.h"
#include "phonology.h"
#include <assert.h>

extern uint8_t nondet_u8(void);
extern uint32_t nondet_u32(void);
extern sk_state nondet_state(void);
extern sk_transition nondet_transition(void);
extern sk_edit nondet_edit(void);
extern _Bool nondet_bool(void);

static sk_state initial, candidate;
static sk_transition result;
static _Bool prefix_ok, final_ok;
static _Bool lone; /* a replayed key met a single letter */
static _Bool taken_back; /* the wrapper let a second tone key add no letter */
static _Bool composed, checked_prefix, checked_final, edited, committed, replayed, retoned;

/* The one spelling asked for: an arbitrary word no longer than the keys. */
static struct {
    const uint32_t *at;
    uint32_t text[SK_CAPACITY];
    uint8_t length, keys; /* keys: how many made the word fail, 0 if not asked */
} spelt;

/* An arbitrary deterministic composer. Row k is the word it makes of the
 * first k raw keys, whether the last one cancelled and what the DFA says. */
typedef struct {
    uint32_t text[(SK_CAPACITY + 1) * SK_CAPACITY]; /* flat, or symex takes minutes */
    uint8_t length[SK_CAPACITY + 1];
    _Bool cancelled[SK_CAPACITY + 1], accepted[SK_CAPACITY + 1];
} history;
extern history nondet_history(void);
static history fold;

/* Constant per entry point, so that symbolic execution separates the paths. */
enum { COMPOSING_WORD, LITERAL_WORD, RESTORED_BACKSPACE };
static unsigned path;
static uint8_t flags; /* 0 for sk_step */
static uint32_t pressed;

static int unicode(uint32_t x)
{
    return x < 0xd800u || (x >= 0xe000u && x < 0x110000u);
}

/* Showing the keys again can lengthen the word up to the whole history. */
static void compose(sk_state *s)
{
    uint8_t n = nondet_u8();
    __CPROVER_assume(n != 0 && s->length <= n && n <= s->raw_length);
    s->length = n;
    s->literal = nondet_bool() ? SK_CANCELLED : SK_COMPOSING;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(s->text[i]));
    }
}

static int usable(unsigned k)
{
    return !fold.cancelled[k] && (fold.accepted[k] || (flags & SK_NO_SPELL));
}

static int equals_fold(const uint32_t *text, uint8_t n, unsigned k)
{
    if (!k) return !n;
    int same = n == fold.length[k];
    for (unsigned i = 0; i < SK_CAPACITY; ++i)
        if (i < n && text[i] != fold.text[k * SK_CAPACITY + i]) same = 0;
    return same;
}

/* Abstract a successful composition. Preserve the method and raw history.
 * Only a composing input types into next. Everything else is a rebuild,
 * which must feed the composer its own previous word and the next raw key. */
void sk_compose(sk_state *s, uint32_t key)
{
    assert(s->literal == SK_COMPOSING);
    assert(s->length < s->raw_length && s->raw_length <= SK_CAPACITY);
    assert(s->raw[s->raw_length - 1] == key);
    assert(path != LITERAL_WORD);
    __CPROVER_assume(path != LITERAL_WORD);
    if (s == &result.next && path == COMPOSING_WORD) {
        assert(!composed);
        composed = 1;
        compose(s);
        candidate = *s;
        return;
    }
    replayed = 1;
    const unsigned k = s->raw_length;
    assert(s->method == initial.method && s->modern == initial.modern);
    assert(key == initial.raw[k - 1]);
    assert(k == 1 || usable(k - 1));
    assert(equals_fold(s->text, s->length, k - 1));
    lone = s->length == 1;
    const uint8_t n = fold.length[k];
    __CPROVER_assume(n != 0 && s->length <= n && n <= s->raw_length);
    s->length = n;
    s->literal = fold.cancelled[k] ? SK_CANCELLED : SK_COMPOSING;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = fold.text[k * SK_CAPACITY + i];
        __CPROVER_assume(i >= n || unicode(s->text[i]));
    }
    if (path == RESTORED_BACKSPACE) candidate = *s;
}

/* Any other word of the same length. compose_cbmc checks the letters. */
void sk_retone(sk_state *s)
{
    assert(!retoned && s == &result.next && s->literal == SK_COMPOSING);
    assert(s->length + 1 == initial.length);
    retoned = 1;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        assert(i >= s->length || s->text[i] == initial.text[i]);
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= s->length || unicode(s->text[i]));
    }
    candidate = *s;
}

/* Asked once, about the word as it failed: next right after the last key, the
 * rebuilt copy at the first key that stops it, or the word at a boundary. */
uint8_t sk_spelt(const sk_state *s, uint8_t count, uint32_t *text)
{
    assert(!spelt.keys && path != LITERAL_WORD);
    __CPROVER_assume(path != LITERAL_WORD);
    const unsigned k = s->raw_length;
    if (s == &initial) {
        assert(checked_final && !final_ok && count == k);
    } else {
        assert(s == &result.next && text == result.next.text);
        if (path == RESTORED_BACKSPACE) {
            /* The row just composed. As when typing, cancelling a lone đ
             * leaves one letter of it. */
            assert(k == candidate.raw_length && k < initial.raw_length && !usable(k));
            assert(count == initial.raw_length - 1);
            const int stroke = candidate.literal == SK_CANCELLED && lone &&
                               initial.method == SK_TELEX &&
                               (initial.raw[k - 1] == 'd' || initial.raw[k - 1] == 'D');
            assert(s->length == (stroke ? 1 : candidate.length));
        } else {
            assert(checked_prefix && !prefix_ok && s->length == candidate.length);
            assert(k == initial.raw_length + 1u && count == k);
        }
    }
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        assert(s == &initial || i >= s->length || s->text[i] == candidate.text[i]);
        assert(i >= count || i >= initial.raw_length || s->raw[i] == initial.raw[i]);
    }
    uint8_t n = nondet_u8();
    __CPROVER_assume(n && n <= count);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        spelt.text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(spelt.text[i]));
        if (i < n) text[i] = spelt.text[i];
    }
    spelt.at = text;
    spelt.length = n;
    spelt.keys = (uint8_t)k;
    return n;
}

/* Independent answers, including combinations a real lexicon could rule out. */
int sk_prefix_possible(const uint32_t *text, uint8_t n)
{
    if (checked_prefix || path == RESTORED_BACKSPACE) {
        replayed = 1;
        assert((text == result.next.text) == (path == RESTORED_BACKSPACE));
        const unsigned k = ((const sk_state *)text)->raw_length;
        assert(!fold.cancelled[k] && equals_fold(text, n, k));
        return fold.accepted[k];
    }
    assert(composed && !candidate.literal);
    assert(text == result.next.text && n == candidate.length);
    checked_prefix = 1;
    return prefix_ok;
}

int sk_final_allowed(const uint32_t *text, uint8_t n)
{
    assert(!checked_final && !initial.literal && n);
    assert(text == initial.text && n == initial.length);
    checked_final = 1;
    return final_ok;
}

/* The edit proof establishes these size constraints and the empty-edit law.
 * Check the exact target buffer and length here, including boundary repair. */
void sk_make_edit(const uint32_t *before, uint8_t n,
                  const uint32_t *after, uint8_t m, sk_edit *edit)
{
    assert(!edited && before == initial.text && n == initial.length);
    assert(edit == &result.edit && n <= SK_CAPACITY && m <= SK_CAPACITY);
    edited = 1;
    committed = after != result.next.text;
    if (committed) {
        assert(spelt.keys && after == spelt.at && m == spelt.length);
        for (unsigned j = 0; j < SK_CAPACITY; ++j) assert(j >= m || after[j] == spelt.text[j]);
    } else assert(m == result.next.length);

    *edit = nondet_edit();
    __CPROVER_assume(edit->erase_count <= n && edit->insert_count <= m);
    __CPROVER_assume(n - edit->erase_count == m - edit->insert_count);
    int equal = n == m;
    for (unsigned j = 0; j < n; ++j)
        if (before[j] != after[j]) equal = 0;
    __CPROVER_assume((!edit->erase_count && !edit->insert_count) == equal);
}

#ifdef SKEY_CUSTOM_RULES
static void compose_key(sk_state *s, uint32_t key, uint8_t rules)
{
    assert(rules == flags);
    sk_compose(s, key);
}

static int possible(const sk_state *s, uint8_t rules)
{
    assert(rules == flags && !(flags & SK_NO_SPELL));
    return sk_prefix_possible(s->text, s->length);
}

static int allowed(const sk_state *s, uint8_t rules)
{
    assert(rules == flags && !(flags & (SK_NO_SPELL | SK_NO_RESTORE)));
    return sk_final_allowed(s->text, s->length);
}

/* Asked at most once, about a literal word as it stood before the key. */
static int takes_back(const sk_state *s, uint32_t key, uint8_t rules)
{
    assert(rules == flags && s == &initial && s->literal && key == pressed && !taken_back);
    taken_back = s->length && s->literal == SK_CANCELLED && nondet_bool();
    return taken_back;
}
#endif

static void check(void)
{
    initial = nondet_state();
    uint32_t k = nondet_u32();
    if (path == COMPOSING_WORD) initial.literal = SK_COMPOSING;
    if (path == RESTORED_BACKSPACE) {
        initial.literal = SK_RESTORED;
        k = SK_BACKSPACE;
    }
    pressed = k;
    sk_state s = initial;
    __CPROVER_assume(path != LITERAL_WORD || (s.literal &&
                     !(s.literal == SK_RESTORED && k == SK_BACKSPACE)));
    __CPROVER_assume(s.method <= SK_VNI && s.modern <= 1 && s.literal <= SK_RESTORED);
    __CPROVER_assume(s.length <= s.raw_length && s.raw_length <= SK_CAPACITY);
    __CPROVER_assume(s.length || !s.raw_length);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        __CPROVER_assume(i >= s.length || unicode(s.text[i]));
        __CPROVER_assume(i >= s.raw_length || unicode(s.raw[i]));
    }
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    fold = nondet_history();
    prefix_ok = nondet_bool();
    final_ok = nondet_bool();
    result = nondet_transition();
    sk_transition prior = result;
#ifdef SKEY_CUSTOM_RULES
    flags = nondet_u8();
    const unsigned simple = flags & (SK_SIMPLE1 | SK_SIMPLE2);
    __CPROVER_assume(flags < 64 && simple != 3 && (!simple || s.method == SK_TELEX));
    int ok = sk_step_rules(&initial, k, flags, &result);
#else
    int ok = sk_step(&initial, k, &result);
#endif
    sk_transition t = result;
    assert(ok == unicode(k));
    const sk_state *p = &t.next;
    if (!ok) {
        assert(!edited && !composed && !checked_final && !checked_prefix && !replayed && !spelt.keys);
        assert(p->modern == prior.next.modern);
        assert(t.action == prior.action && p->method == prior.next.method);
        assert(p->length == prior.next.length && p->raw_length == prior.next.raw_length);
        assert(p->literal == prior.next.literal && p->text[i] == prior.next.text[i]);
        assert(p->raw[i] == prior.next.raw[i] && t.edit.insert[i] == prior.edit.insert[i]);
        assert(t.edit.erase_count == prior.edit.erase_count);
        assert(t.edit.insert_count == prior.edit.insert_count);
        return;
    }
    assert(p->modern == s.modern);
    assert(p->method == s.method && p->literal <= SK_RESTORED);
    assert(p->length <= p->raw_length && p->raw_length <= SK_CAPACITY);
    assert(p->length || !p->raw_length);
    if (i < p->length) assert(unicode(p->text[i]));
    if (i < p->raw_length) assert(unicode(p->raw[i]));

    int letter = ('A' <= k && k <= 'Z') || ('a' <= k && k <= 'z');
    int digit = '0' <= k && k <= '9';
    int unchanged = s.length == s.raw_length;
    for (unsigned j = 0; j < s.length; ++j)
        if (s.text[j] != s.raw[j]) unchanged = 0;
    int finish = s.literal == SK_EXPLICIT ||
                 ((s.literal == SK_PLAIN || s.literal == SK_RESTORED) && unchanged);
    /* Only restoration consumes Escape. Explicit mode is already locked;
     * plain text can retain a cancellation or an earlier composition. */
    if (k == SK_ESCAPE && (!s.length || finish)) {
        assert(t.action == (s.length ? SK_COMMIT : SK_PASS));
        assert(!edited && !checked_final && !checked_prefix && !composed);
        assert(!t.edit.erase_count && !t.edit.insert_count);
        assert(!p->length && !p->raw_length && p->literal == SK_COMPOSING);
    }
    int command = s.length && (k == SK_BACKSPACE || (k == SK_ESCAPE && !finish));
    int typing = (letter || (digit && s.method == SK_VNI && s.length)) &&
                 s.raw_length < SK_CAPACITY && (s.length || !s.literal);
    assert(composed == (typing && !s.literal));
    /* Only Backspace after a restoration, or a restoration itself, replays. */
    assert(!replayed || path == RESTORED_BACKSPACE ||
           (checked_prefix && !prefix_ok && !(flags & SK_NO_RESTORE)));
    assert(checked_prefix == (composed && !candidate.literal && !(flags & SK_NO_SPELL)));
    if (!command && !typing) {
        assert(checked_final == (s.length && !s.literal &&
                                 !(flags & (SK_NO_SPELL | SK_NO_RESTORE))));
        assert(edited == (checked_final && !final_ok));
        assert(committed == edited && !!spelt.keys == edited);
        int repaired = edited && (t.edit.erase_count || t.edit.insert_count);
        assert(t.action == (repaired ? SK_EDIT_COMMIT : s.length ? SK_COMMIT : SK_PASS));
        if (!repaired) assert(!t.edit.erase_count && !t.edit.insert_count);
        if (edited) {
            assert(t.edit.erase_count <= s.length && t.edit.insert_count <= spelt.length);
            assert(s.length - t.edit.erase_count == spelt.length - t.edit.insert_count);
            if (!repaired && i < s.length) assert(s.text[i] == spelt.text[i]);
        }
        assert(!p->length && !p->raw_length);
        int suppress = (s.raw_length == SK_CAPACITY || (!s.length && s.literal))
                       && (letter || digit);
        assert(p->literal == (suppress ? SK_PLAIN : SK_COMPOSING));
        return;
    }
    assert(!checked_final && edited && !committed);
    assert(t.action == SK_EDIT);
    assert(t.edit.erase_count <= s.length && t.edit.insert_count <= p->length);
    assert(s.length - t.edit.erase_count == p->length - t.edit.insert_count);
    if (path == RESTORED_BACKSPACE) {
        /* Exactly the word those keys compose. If the composer cancels or the
         * DFA rejects one, their spelling as of the first such key. */
        const unsigned n = s.raw_length - 1;
        unsigned stop = 0;
        for (unsigned j = SK_CAPACITY; j; --j)
            if (j <= n && !usable(j)) stop = j;
        const int whole = !stop;
        assert(spelt.keys == stop);
        assert(p->raw_length == n && p->literal == (whole ? SK_COMPOSING : SK_RESTORED));
        if (i < n) assert(p->raw[i] == s.raw[i]);
        if (!whole) {
            assert(p->length == spelt.length);
            if (i < p->length) assert(p->text[i] == spelt.text[i]);
        }
        for (unsigned j = 0; j < SK_CAPACITY; ++j)
            assert(!whole || j != n || equals_fold(p->text, p->length, j));
    } else if (k == SK_BACKSPACE) {
        assert(!spelt.keys);
        assert(p->length + 1 == s.length && p->raw_length == p->length);
        assert(retoned == !p->literal);
        if (i < p->length) {
            assert(p->text[i] == (retoned ? candidate.text[i] : s.text[i]));
            assert(p->raw[i] == p->text[i]);
        }
        assert(p->literal == (p->length && s.literal == SK_EXPLICIT ?
                              SK_EXPLICIT : SK_COMPOSING));
    } else if (k == SK_ESCAPE) { /* every key, whatever the spelling drops */
        assert(!spelt.keys);
        assert(p->length == s.raw_length && p->raw_length == s.raw_length);
        assert(p->literal == SK_EXPLICIT);
        if (i < p->length) assert(p->text[i] == s.raw[i] && p->raw[i] == s.raw[i]);
    } else {
        assert(p->raw_length == s.raw_length + 1 && p->raw[s.raw_length] == k);
        if (i < s.raw_length) assert(p->raw[i] == s.raw[i]);
        if (checked_prefix && !prefix_ok && !(flags & SK_NO_RESTORE)) {
            /* Backspace may rebuild only a word that its raw keys reproduce. */
            int same = 0;
            for (unsigned j = 0; j < SK_CAPACITY; ++j)
                if (j == s.raw_length) same = equals_fold(s.text, s.length, j);
            for (unsigned j = 1; j <= SK_CAPACITY; ++j)
                if (j <= s.raw_length && !usable(j)) same = 0;
            assert(p->literal == (same ? SK_RESTORED : SK_PLAIN));
            assert(spelt.keys && p->length == spelt.length);
            if (i < p->length) assert(p->text[i] == spelt.text[i]);
        } else if (taken_back) {
            /* Same length, still cancelled, and the letter as last pressed. */
            assert(!spelt.keys && p->literal == SK_CANCELLED && p->length == s.length);
            assert(p->text[s.length - 1] == k);
            if (i + 1 < s.length) assert(p->text[i] == s.text[i]);
        } else if (s.literal) {
            assert(!spelt.keys);
            assert(p->literal == (s.literal == SK_CANCELLED ? SK_PLAIN : s.literal));
            assert(p->length == s.length + 1);
            assert(p->text[s.length] == k);
            if (i < s.length) assert(p->text[i] == s.text[i]);
        } else {
            assert(!spelt.keys);
            int stroke = candidate.literal == SK_CANCELLED && s.method == SK_TELEX &&
                         s.length == 1 && (k == 'd' || k == 'D');
            assert(p->literal == (checked_prefix && !prefix_ok ? SK_PLAIN : candidate.literal));
            assert(p->length == (stroke ? 1 : candidate.length));
            if (i < p->length) assert(p->text[i] == candidate.text[i]);
        }
    }
}

void composing(void) { path = COMPOSING_WORD; check(); }
void literal(void) { path = LITERAL_WORD; check(); }
void backspace(void) { path = RESTORED_BACKSPACE; check(); }
