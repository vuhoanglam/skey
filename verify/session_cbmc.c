/* One transition from any valid state. Link session.c only. */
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
static _Bool composed, checked_prefix, checked_final, edited, targeted_raw;

static int unicode(uint32_t x)
{
    return x < 0xd800u || (x >= 0xe000u && x < 0x110000u);
}

/* Abstract a successful composition. Preserve the method and raw history.
 * A dropped late hat shows its key too, never more than the history holds. */
void sk_compose(sk_state *s, uint32_t key)
{
    assert(!composed && s->literal == SK_COMPOSING);
    composed = 1;
    assert(s->length < s->raw_length && s->raw_length <= SK_CAPACITY);
    assert(s->raw[s->raw_length - 1] == key);
    uint8_t n = nondet_u8();
    __CPROVER_assume(n != 0 && s->length <= n && n <= s->length + 2 && n <= s->raw_length);
    s->length = n;
    s->literal = nondet_bool() ? SK_CANCELLED : SK_COMPOSING;
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        s->text[i] = nondet_u32();
        __CPROVER_assume(i >= n || unicode(s->text[i]));
    }
    candidate = *s;
}

/* Independent answers, including combinations a real lexicon could rule out. */
int sk_prefix_possible(const uint32_t *text, uint8_t n)
{
    assert(!checked_prefix && composed && !candidate.literal);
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
    targeted_raw = after == initial.raw;
    if (targeted_raw) assert(m == initial.raw_length);
    else assert(after == result.next.text && m == result.next.length);

    *edit = nondet_edit();
    __CPROVER_assume(edit->erase_count <= n && edit->insert_count <= m);
    __CPROVER_assume(n - edit->erase_count == m - edit->insert_count);
    int equal = n == m;
    for (unsigned j = 0; j < n; ++j)
        if (before[j] != after[j]) equal = 0;
    __CPROVER_assume((!edit->erase_count && !edit->insert_count) == equal);
}

int main(void)
{
    initial = nondet_state();
    sk_state s = initial;
    __CPROVER_assume(s.method <= SK_VNI && s.modern <= 1 && s.literal <= SK_PLAIN);
    __CPROVER_assume(s.length <= s.raw_length && s.raw_length <= SK_CAPACITY);
    __CPROVER_assume(s.length || !s.raw_length);
    for (unsigned i = 0; i < SK_CAPACITY; ++i) {
        __CPROVER_assume(i >= s.length || unicode(s.text[i]));
        __CPROVER_assume(i >= s.raw_length || unicode(s.raw[i]));
    }
    uint32_t k = nondet_u32();
    unsigned i = nondet_u8();
    __CPROVER_assume(i < SK_CAPACITY);
    prefix_ok = nondet_bool();
    final_ok = nondet_bool();
    result = nondet_transition();
    sk_transition prior = result;
    int ok = sk_step(&initial, k, &result);
    sk_transition t = result;
    assert(ok == unicode(k));
    const sk_state *p = &t.next;
    if (!ok) {
        assert(!edited && !composed && !checked_final && !checked_prefix);
        assert(p->modern == prior.next.modern);
        assert(t.action == prior.action && p->method == prior.next.method);
        assert(p->length == prior.next.length && p->raw_length == prior.next.raw_length);
        assert(p->literal == prior.next.literal && p->text[i] == prior.next.text[i]);
        assert(p->raw[i] == prior.next.raw[i] && t.edit.insert[i] == prior.edit.insert[i]);
        assert(t.edit.erase_count == prior.edit.erase_count);
        assert(t.edit.insert_count == prior.edit.insert_count);
        return 0;
    }
    assert(p->modern == s.modern);
    assert(p->method == s.method && p->literal <= SK_PLAIN);
    assert(p->length <= p->raw_length && p->raw_length <= SK_CAPACITY);
    assert(p->length || !p->raw_length);
    if (i < p->length) assert(unicode(p->text[i]));
    if (i < p->raw_length) assert(unicode(p->raw[i]));

    int letter = ('A' <= k && k <= 'Z') || ('a' <= k && k <= 'z');
    int digit = '0' <= k && k <= '9';
    int unchanged = s.length == s.raw_length;
    for (unsigned j = 0; j < s.length; ++j)
        if (s.text[j] != s.raw[j]) unchanged = 0;
    int finish = s.literal == SK_EXPLICIT || (s.literal == SK_PLAIN && unchanged);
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
    assert(checked_prefix == (composed && !candidate.literal));
    if (!command && !typing) {
        assert(checked_final == (s.length && !s.literal));
        assert(edited == (checked_final && !final_ok));
        assert(targeted_raw == edited);
        int repaired = edited && (t.edit.erase_count || t.edit.insert_count);
        assert(t.action == (repaired ? SK_EDIT_COMMIT : s.length ? SK_COMMIT : SK_PASS));
        if (!repaired) assert(!t.edit.erase_count && !t.edit.insert_count);
        if (edited) {
            assert(t.edit.erase_count <= s.length && t.edit.insert_count <= s.raw_length);
            assert(s.length - t.edit.erase_count == s.raw_length - t.edit.insert_count);
            if (!repaired && i < s.length) assert(s.text[i] == s.raw[i]);
        }
        assert(!p->length && !p->raw_length);
        int suppress = (s.raw_length == SK_CAPACITY || (!s.length && s.literal))
                       && (letter || digit);
        assert(p->literal == (suppress ? SK_PLAIN : SK_COMPOSING));
        return 0;
    }
    assert(!checked_final && edited && !targeted_raw);
    assert(t.action == SK_EDIT);
    assert(t.edit.erase_count <= s.length && t.edit.insert_count <= p->length);
    assert(s.length - t.edit.erase_count == p->length - t.edit.insert_count);
    if (k == SK_BACKSPACE) {
        assert(p->length + 1 == s.length && p->raw_length == p->length);
        if (i < p->length) assert(p->text[i] == s.text[i] && p->raw[i] == s.text[i]);
        assert(p->literal == (p->length && s.literal == SK_EXPLICIT ?
                              SK_EXPLICIT : SK_COMPOSING));
    } else if (k == SK_ESCAPE) {
        assert(p->length == s.raw_length && p->raw_length == s.raw_length);
        assert(p->literal == SK_EXPLICIT);
        if (i < p->length) assert(p->text[i] == s.raw[i] && p->raw[i] == s.raw[i]);
    } else {
        assert(p->raw_length == s.raw_length + 1 && p->raw[s.raw_length] == k);
        if (i < s.raw_length) assert(p->raw[i] == s.raw[i]);
        if (checked_prefix && !prefix_ok) {
            assert(p->literal == SK_PLAIN && p->length == p->raw_length);
            if (i < p->length) assert(p->text[i] == p->raw[i]);
        } else if (s.literal) {
            assert(p->literal == (s.literal == SK_CANCELLED ? SK_PLAIN : s.literal));
            assert(p->length == s.length + 1);
            assert(p->text[s.length] == k);
            if (i < s.length) assert(p->text[i] == s.text[i]);
        } else {
            int stroke = candidate.literal == SK_CANCELLED && s.method == SK_TELEX &&
                         s.length == 1 && (k == 'd' || k == 'D');
            assert(p->literal == candidate.literal);
            assert(p->length == (stroke ? 1 : candidate.length));
            if (i < p->length) assert(p->text[i] == candidate.text[i]);
        }
    }
    return 0;
}
