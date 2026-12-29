#include "phonology.h"
#include "automata.inc"
#include "forms.inc"

/* The seven extra columns are ă â ê ô ơ ư đ. The table index encodes
 * vowel shape, then case, then tone (none, acute, grave, hook, tilde, dot). */
static unsigned symbol(uint32_t c, int final, unsigned *tone)
{
    static const uint8_t letters[2][12] = {
        {0,0,0,4,4,8,14,14,14,20,20,24},
        {0,26,27,4,28,8,14,29,30,20,31,24}
    };
    unsigned ascii = c | 32u;
    if (ascii >= 'a' && ascii <= 'z') return ascii-'a';
    if (c == 0x110 || c == 0x111) return final ? 32u : 3u;
    unsigned index = 255;
    if (c < 512) index = low_forms[c];
    else if (c >= 0x1ea0 && c <= 0x1ef9) index = high_forms[c-0x1ea0];
    if (index >= 144) return SK_COLUMNS;
    if (index % 6) *tone = index % 6;
    return letters[final][index/12];
}

/* Shorthand such as đc, đt or đkm. The stroke was typed on purpose, and no
 * vowel follows that could make it a misspelt syllable. */
static int shorthand(const uint32_t *text, uint8_t n)
{
    if (n < 2 || n > SK_LONGEST || (text[0] != 0x110 && text[0] != 0x111)) return 0;
    for (unsigned i = 1; i < n; ++i) {
        const uint32_t c = text[i] | 32u;
        if (c < 'a' || c > 'z' || sk_vowel(c)) return 0;
    }
    return 1;
}

int sk_prefix_possible(const uint32_t *text, uint8_t n)
{
    if (n > SK_LONGEST) return 0;
    if (shorthand(text, n)) return 1;
    unsigned state = 1, tone = 0;
    for (unsigned i = 0; i < n; ++i) {
        unsigned col = symbol(text[i], 0, &tone);
        if (col >= SK_COLUMNS) return 0;
        state = prefix_edges[state][col];
        if (!state) return 0;
    }
    return 1;
}

sk_spelling sk_spell(const uint32_t *text, uint8_t n)
{
    if (n > SK_LONGEST) return SK_IMPOSSIBLE;
    unsigned state = 1, tone = 0;
    for (unsigned i = 0; i < n; ++i) {
        unsigned col = symbol(text[i], 1, &tone);
        if (col >= SK_COLUMNS) return SK_IMPOSSIBLE;
        state = final_edges[state][col];
        if (!state) return SK_IMPOSSIBLE;
    }
    if (!final_accept[state]) return SK_PARTIAL;
    unsigned last = text[n-1] | 32u;
    if (last == 'c' || last == 'p' || last == 't' ||
        (last == 'h' && n >= 2 && (text[n-2] | 32u) == 'c'))
        return tone == 1 || tone == 5 ? SK_SYLLABLE : tone ? SK_IMPOSSIBLE : SK_TONELESS;
    return SK_SYLLABLE;
}

int sk_final_allowed(const uint32_t *text, uint8_t n)
{
    return shorthand(text, n) || sk_spell(text, n) == SK_SYLLABLE;
}
