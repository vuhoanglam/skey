#include "compose.h"
#include "phonology.h"

int sk_init(sk_state *s, uint8_t method)
{
    return sk_init_options(s, method, 0);
}

int sk_init_options(sk_state *s, uint8_t method, uint8_t modern)
{
    if (!s || method > SK_VNI || modern > 1) return 0;
    sk_state empty = {0};
    empty.method = method;
    empty.modern = modern;
    *s = empty;
    return 1;
}

const uint32_t *sk_text(const sk_state *s)
{
    if (!s) return 0;
    return s->text;
}

const uint32_t *sk_raw(const sk_state *s)
{
    if (!s) return 0;
    return s->raw;
}

static inline void compose_key(sk_state *s, uint32_t k, uint8_t rules)
{
    (void)rules;
    sk_compose(s, k);
}

static inline int possible(const sk_state *s, uint8_t rules)
{
    (void)rules;
    return sk_prefix_possible(s->text, s->length);
}

static inline int allowed(const sk_state *s, uint8_t rules)
{
    (void)rules;
    return sk_final_allowed(s->text, s->length);
}

static inline int takes_back(const sk_state *s, uint32_t k, uint8_t rules)
{
    (void)s, (void)k, (void)rules;
    return 0;
}

#include "transition.h"
