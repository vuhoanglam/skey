#ifndef SKEY_COMPOSE_H
#define SKEY_COMPOSE_H
#include "skey.h"

/* Called with room for one additional raw and one displayed character. */
void sk_compose(sk_state *s, uint32_t key);

/* Nonzero if a Telex tone key would put the first tone on a word that shows a
 * plain oo without the c or ng such a syllable ends in: roof, moons, choose. */
int sk_tone_is_letter(const sk_state *s, uint32_t key);

/* After a deletion, move the tone to where the remaining letters carry it. */
void sk_retone(sk_state *s);

/* The first n keys as letters, for a word that raw_length keys showed to be no
 * syllable. A third o in Telex only takes the hat back (tooo shows too), so it
 * adds no letter: toool is tool. Writes 1 to n letters and returns how many. */
uint8_t sk_spelt(const sk_state *s, uint8_t n, uint32_t *text);
#endif
