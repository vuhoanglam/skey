#ifndef SKEY_COMPOSE_H
#define SKEY_COMPOSE_H
#include "skey.h"

/* Called with room for one additional raw and one displayed character. */
void sk_compose(sk_state *s, uint32_t key);

/* After a deletion, move the tone to where the remaining letters carry it. */
void sk_retone(sk_state *s);
#endif
