#include "skey.h"
#include "compose.h"
#include "key.h"

const char *sk_macro_keys(const sk_macro *macro)
{
    return macro ? macro->keys : 0;
}

const uint32_t *sk_macro_prefix(const sk_macro *macro)
{
    return macro ? macro->prefix : 0;
}

static void track(const sk_state *state, const sk_macro *before, uint32_t key,
                  sk_host_plan *out)
{
    sk_macro *next = &out->macro;
    if (key == SK_ESCAPE || key == SK_BACKSPACE) {
        /* Cancel a live trigger, without poisoning the next token when
         * Escape finishes or the command passes through an empty session. */
        if (out->word.next.length || (key == SK_BACKSPACE &&
            (before->blocked || before->prefix_length))) next->blocked = 1;
        return;
    }
    if (!ascii_letter(key) && !ascii_digit(key)) {
        if (!before->blocked && before->key_length &&
            (key == '\t' || key == '\n' || key == '\r' || (key >= ' ' && key <= '~')))
            out->lookup = 1;
        return;
    }
    if (before->blocked || before->key_length == SK_CAPACITY) {
        next->blocked = 1;
        return;
    }
    *next = *before;
    next->keys[next->key_length++] = (char)key;
    next->keys[next->key_length] = 0;
    if (out->word.action == SK_EDIT) return;

    /* A passed alphanumeric commits the active word (possibly repaired),
     * then the client inserts the key. Neither belongs to the next word. */
    if (out->word.action != SK_PASS) {
        const int repaired = out->word.action == SK_EDIT_COMMIT;
        uint32_t spelt[SK_CAPACITY];
        const uint8_t n = repaired ? sk_spelt(state, state->raw_length, spelt) : state->length;
        const uint32_t *text = repaired ? spelt : state->text;
        if (next->prefix_length + n >= SK_CAPACITY) {
            next->blocked = 1;
            return;
        }
        for (unsigned i = 0; i < n; ++i)
            next->prefix[next->prefix_length++] = text[i];
    }
    next->prefix[next->prefix_length++] = key;
}

int sk_host_step(const sk_state *state, const sk_macro *macro, uint32_t key,
                 uint8_t rules, int matches, sk_host_plan *out)
{
    if (!out) return 0;
    sk_state empty;
    if (!matches && state) {
        if (!sk_init_options(&empty, state->method, state->modern)) return 0;
        state = &empty;
    }
    if (macro && matches && (macro->key_length > SK_CAPACITY ||
        macro->prefix_length > macro->key_length || macro->keys[macro->key_length])) return 0;

    if (!state) {
        if (rules || !scalar(key)) return 0;
        out->word = (sk_transition){0}; /* English: SK_PASS */
    } else if (!(rules ? sk_step_rules(state, key, rules, &out->word)
                       : sk_step(state, key, &out->word))) return 0;

    out->lookup = 0;
    out->macro = (sk_macro){0};
    if (macro) track(state, matches ? macro : &(sk_macro){0}, key, out);
    return 1;
}
