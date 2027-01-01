#include "compose.h"
#include "phonology.h"

static inline int extended_initial(const sk_state *s, uint8_t rules)
{
    return (rules & SK_FJWZ) && s->length && sk_borrowed(s->text[0]);
}

/* A borrowed initial consumes exactly one position. Check the vowel and
 * final against the existing DFA, never permit a second onset after it. */
static inline int possible(const sk_state *s, uint8_t rules)
{
    if (extended_initial(s, rules))
        return s->length == 1 || (sk_vowel(s->text[1]) &&
               sk_prefix_possible(s->text + 1, (uint8_t)(s->length - 1)));
    return sk_prefix_possible(s->text, s->length);
}

static inline int allowed(const sk_state *s, uint8_t rules)
{
    if (extended_initial(s, rules))
        return s->length > 1 && sk_vowel(s->text[1]) &&
               sk_final_allowed(s->text + 1, (uint8_t)(s->length - 1));
    return sk_final_allowed(s->text, s->length);
}

/* The word stays as composed, so nothing would repair a wrong tone: rooof has
 * to be roof by itself. With restoration on, the tone is taken back instead. */
static inline int keeps_marks(uint8_t rules)
{
    const uint8_t both = SK_NO_SPELL | SK_NO_RESTORE;
    return (rules & both) == both;
}

/* roooff is roof as well, for those used to pressing the tone again to undo it.
 * Any other cancelled word that ends in a tone key has it twice. z never undid
 * itself. */
static inline int takes_back(const sk_state *s, uint32_t key, uint8_t rules)
{
    const uint32_t k = key | 32u;
    const unsigned n = s->raw_length;
    return keeps_marks(rules) && s->literal == SK_CANCELLED && s->method == SK_TELEX &&
           (k == 's' || k == 'f' || k == 'r' || k == 'x' || k == 'j') &&
           n > 1 && (s->raw[n-1] | 32u) == k && (s->raw[n-2] | 32u) != k;
}

static inline void compose_key(sk_state *next, uint32_t key, uint8_t rules)
{
    const unsigned n = next->length;
    const uint32_t k = key | 32u;
    if ((rules & (SK_SIMPLE1 | SK_SIMPLE2 | SK_FJWZ)) && !n && k == 'w') {
        next->text[next->length++] = key;
        return;
    }
    /* A coda ends in c, m, n, p, t, ch, ng or nh. After it strict
     * placement accepts only literal letters, not a retroactive mark.
     * An onset (e.g. th before w) must still be able to take a vowel. */
    if ((rules & SK_STRICT) && n && !sk_vowel(next->text[n - 1])) {
        unsigned i = 0;
        while (i + 1 < n && !sk_vowel(next->text[i])) ++i;
        if (i + 1 < n) {
            next->text[next->length++] = key;
            return;
        }
    }
    if (keeps_marks(rules) && sk_tone_is_letter(next, key)) {
        next->text[next->length++] = key;
        next->literal = SK_CANCELLED;
        return;
    }
    sk_compose(next, key);
    /* Only undo the appended shortcut. A real vowel modifier changes
     * an existing character and must still work, including uppercase. */
    if ((rules & SK_SIMPLE1) && k == 'w' && next->length == n + 1 &&
        (next->text[n] == 0x1b0 || next->text[n] == 0x1af))
        next->text[n] = key;
}

#define SKEY_CUSTOM_RULES
#include "transition.h"

int sk_continues(const sk_state *word, uint32_t key, uint8_t rules)
{
    const uint8_t spelt = (uint8_t)(rules & ~(SK_NO_SPELL | SK_NO_RESTORE));
    sk_transition t;
    return key > ' ' && word && word->length && !word->literal &&
           sk_step_rules(word, key, spelt, &t) && t.action == SK_EDIT && !t.next.literal;
}
