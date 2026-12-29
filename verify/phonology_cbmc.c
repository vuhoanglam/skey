/* Check the production machines on all arrays of arbitrary 32-bit symbols.
 * Empty prefix is live, no empty word is terminal. Every accepted word is
 * a live prefix. Check stop finals against all single-vowel tone options. */
#include "phonology.h"
#include <assert.h>
#include "../src/phonology.c"
extern uint32_t nondet_u32(void);
extern uint8_t nondet_u8(void);

int main(void)
{
    uint8_t n = nondet_u8();
    uint32_t text[SK_CAPACITY];
    __CPROVER_assume(n <= SK_CAPACITY);
    for (unsigned i = 0; i < SK_CAPACITY; ++i)
        text[i] = nondet_u32();
    int possible = sk_prefix_possible(text, n);
    int allowed = sk_final_allowed(text, n);
    assert(!allowed || possible);
    if (!n) assert(possible && !allowed);
    if (n > SK_LONGEST) assert(!possible && !allowed);
    uint8_t q = nondet_u8(), col = nondet_u8();
    __CPROVER_assume(col < SK_COLUMNS);
    if (q < SK_PREFIX_STATES) assert(prefix_edges[q][col] < SK_PREFIX_STATES);
    if (q < SK_FINAL_STATES) assert(final_edges[q][col] < SK_FINAL_STATES);
    assert(!prefix_edges[0][col] && !final_edges[0][col]);
    uint8_t tone = nondet_u8();
    __CPROVER_assume(tone < 6);
    uint32_t stopped[4] = {'b', forms[tone], 'c', 'h'};
    assert(sk_final_allowed(stopped, 3) == (tone == 1 || tone == 5));
    assert(sk_final_allowed(stopped, 4) == (tone == 1 || tone == 5));
    /* Shorthand: đ and consonants only. Its vowel sends it back to the DFA. */
    uint32_t c = nondet_u32();
    uint32_t note[2] = {nondet_u8() & 1 ? 0x111 : 0x110, c};
    uint32_t low = c | 32u;
    int consonant = low >= 'a' && low <= 'z' && low != 'a' && low != 'e' &&
                    low != 'i' && low != 'o' && low != 'u' && low != 'y';
    if (consonant) assert(sk_final_allowed(note, 2) && sk_prefix_possible(note, 2));
    note[0] = 'd';
    if (consonant) assert(!sk_final_allowed(note, 2));
    /* The exact spelling agrees with the boundary check on every word. */
    sk_spelling exact = sk_spell(text, n);
    if (exact == SK_SYLLABLE) assert(sk_final_allowed(text, n));
    if (exact != SK_IMPOSSIBLE) assert(sk_prefix_possible(text, n));
    return 0;
}
