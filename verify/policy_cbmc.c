/* Link src/policy.c. Abstract a successful word transition, checking its
 * inputs and call count. The session and rules proofs cover word internals. */
#include "skey.h"
#include <assert.h>

extern _Bool nondet_bool(void);
extern uint8_t nondet_u8(void);
extern uint32_t nondet_u32(void);
extern sk_state nondet_state(void);
extern sk_macro nondet_macro(void);
extern sk_transition nondet_transition(void);

static sk_state initial;
static sk_transition word;
static uint32_t key;
static uint8_t flags;
static _Bool matches, called, asked;
static uint32_t spelt[SK_CAPACITY];
static uint8_t spelt_length;

int sk_init_options(sk_state *s, uint8_t method, uint8_t modern)
{
    *s = (sk_state){.method = method, .modern = modern};
    return 1;
}

int sk_step_rules(const sk_state *s, uint32_t k, uint8_t rules, sk_transition *out)
{
    assert(!called && key == k && flags == rules);
    called = 1;
    assert(s->method == initial.method && s->modern == initial.modern);
    if (matches) assert(s == &initial);
    else assert(!s->length && !s->raw_length && s->literal == SK_COMPOSING);

    word = nondet_transition();
    __CPROVER_assume(word.action <= SK_EDIT_COMMIT);
    if (word.action != SK_EDIT) {
        __CPROVER_assume((word.action == SK_PASS) == !s->length);
        __CPROVER_assume(!word.next.length);
    }
    *out = word;
    return 1;
}

/* An arbitrary word no longer than the keys, asked about the whole input. */
uint8_t sk_spelt(const sk_state *s, uint8_t n, uint32_t *text)
{
    assert(!asked && s == &initial && n == initial.raw_length);
    assert(word.action == SK_EDIT_COMMIT);
    asked = 1;
    spelt_length = nondet_u8();
    __CPROVER_assume(spelt_length <= n);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        spelt[i] = nondet_u32();
        if (i < spelt_length) text[i] = spelt[i];
    }
    return spelt_length;
}

int sk_step(const sk_state *s, uint32_t k, sk_transition *out)
{
    return sk_step_rules(s, k, 0, out);
}

int main(void)
{
    initial = nondet_state();
    __CPROVER_assume(initial.method <= SK_VNI && initial.modern <= 1);
    __CPROVER_assume(initial.length <= initial.raw_length && initial.raw_length <= SK_CAPACITY);
    _Bool english = nondet_bool(), tracking = nondet_bool();
    matches = nondet_bool();
    flags = english ? 0 : nondet_u8();
    key = nondet_u32();
    __CPROVER_assume(key <= 0x10ffff && (key < 0xd800 || key > 0xdfff));
    sk_macro m = nondet_macro();
    if (tracking && matches) {
        __CPROVER_assume(m.key_length <= SK_CAPACITY && m.prefix_length <= m.key_length);
        __CPROVER_assume(!m.keys[m.key_length]);
    }
    sk_host_plan out;
    int ok = sk_host_step(english ? 0 : &initial, tracking ? &m : 0, key, flags, matches, &out);
    assert(ok && called == !english);
    assert(out.word.action == (english ? SK_PASS : word.action));
    /* Macro tracking must preserve the word plan, even when a cancelled
     * modifier makes the display shorter than the physical trigger. */
    unsigned i = nondet_u8();
    if (!english) {
        assert(out.word.next.literal == word.next.literal);
        assert(out.word.next.length == word.next.length);
        assert(out.word.next.raw_length == word.next.raw_length);
        assert(out.word.edit.erase_count == word.edit.erase_count);
        assert(out.word.edit.insert_count == word.edit.insert_count);
        if (i < SK_CAPACITY) {
            assert(out.word.next.text[i] == word.next.text[i]);
            assert(out.word.next.raw[i] == word.next.raw[i]);
            assert(out.word.edit.insert[i] == word.edit.insert[i]);
        }
    }
    const sk_macro *p = &out.macro;
    assert(p->key_length <= SK_CAPACITY && !p->keys[p->key_length]);
    assert(p->prefix_length <= SK_CAPACITY);
    if (!tracking) {
        assert(!out.lookup && !p->key_length && !p->prefix_length && !p->blocked);
        return 0;
    }
    if (!matches) m = (sk_macro){0}; /* stale keys must have no influence */
    int alnum = ('A' <= key && key <= 'Z') || ('a' <= key && key <= 'z') ||
                ('0' <= key && key <= '9');
    if (!alnum) {
        int delimiter = key == '\r' || key == '\n' || key == '\t' || (key >= ' ' && key <= '~');
        assert(out.lookup == (delimiter && !m.blocked && m.key_length));
        assert(!p->key_length && !p->prefix_length);
        if (key == SK_ESCAPE) assert(p->blocked == (out.word.next.length != 0));
        return 0;
    }
    assert(!out.lookup);
    if (m.blocked || m.key_length == SK_CAPACITY) {
        assert(p->blocked);
        return 0;
    }
    assert(p->key_length == m.key_length + 1 && p->keys[m.key_length] == (char)key);
    if (i < m.key_length) assert(p->keys[i] == m.keys[i]);
    if (i < m.prefix_length) assert(p->prefix[i] == m.prefix[i]);
    /* Correlated histories also preserve the input length invariant. */
    if (!matches || english || m.prefix_length + initial.raw_length <= m.key_length)
        assert(p->prefix_length <= p->key_length);
    if (out.word.action == SK_EDIT) {
        assert(!p->blocked && p->prefix_length == m.prefix_length);
    } else {
        /* Only committed text belongs to the prefix. A boundary repair commits
         * the spelling instead of the display, as session_cbmc shows for the
         * same question. The passed key follows both. */
        int repaired = out.word.action == SK_EDIT_COMMIT;
        assert(asked == repaired);
        unsigned n = out.word.action == SK_PASS ? 0 : repaired ? spelt_length : initial.length;
        unsigned last = m.prefix_length + n;
        assert(p->blocked == (last >= SK_CAPACITY));
        if (!p->blocked) {
            assert(p->prefix_length == last + 1 && p->prefix[last] == key);
            if (i < n)
                assert(p->prefix[m.prefix_length + i] == (repaired ? spelt[i] : initial.text[i]));
        }
    }
    return 0;
}
