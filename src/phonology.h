#ifndef SKEY_PHONOLOGY_H
#define SKEY_PHONOLOGY_H
#include "skey.h"

/* Nonzero iff the displayed spelling can be extended after folding the
 * mutable marks, or is acceptable as-is at a word boundary, respectively. */
int sk_prefix_possible(const uint32_t *text, uint8_t n);
int sk_final_allowed(const uint32_t *text, uint8_t n);

/* The same syllables with their marks taken exactly as shown, for a word that
 * is still being typed. A toneless one ends in a stop and waits for its tone. */
typedef enum { SK_IMPOSSIBLE, SK_PARTIAL, SK_TONELESS, SK_SYLLABLE } sk_spelling;
sk_spelling sk_spell(const uint32_t *text, uint8_t n);

/* On the NFC output alphabet every non-ASCII letter except đ is a vowel. */
static inline int sk_vowel(uint32_t c)
{
    if (c >= 128) return c != 0x110 && c != 0x111;
    c |= 32u;
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y';
}

/* f, j, w and z are borrowed initials: jông, zậy. The rest is spelt as usual. */
static inline int sk_borrowed(uint32_t c)
{
    c |= 32u;
    return c == 'f' || c == 'j' || c == 'w' || c == 'z';
}
#endif
