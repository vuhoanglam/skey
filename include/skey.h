#ifndef SKEY_H
#define SKEY_H

#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { SK_CAPACITY = 32, SK_TELEX = 0, SK_VNI = 1 };
enum { SK_PASS = 0, SK_EDIT = 1, SK_COMMIT = 2, SK_EDIT_COMMIT = 3 };
/* A cancelled modifier is held while the user is at the escape key.
 * If another letter follows, resume the literal source (e.g. message). */
enum { SK_COMPOSING = 0, SK_EXPLICIT = 1, SK_CANCELLED = 2, SK_PLAIN = 3,
       SK_RESTORED = 4 /* automatic, Backspace can still rebuild the word */ };
enum { SK_BACKSPACE = 8, SK_ESCAPE = 27 };

typedef struct {
    uint32_t text[SK_CAPACITY]; /* active composition, NFC Vietnamese, UTF-32 */
    uint32_t raw[SK_CAPACITY];  /* the keys, as Escape restores them */
    uint8_t length, raw_length, method, literal;
    uint8_t modern; /* 1 = second vowel in open oa, oe, uy */
} sk_state;

typedef struct {
    uint32_t insert[SK_CAPACITY];
    uint8_t erase_count, insert_count;
} sk_edit;

typedef struct {
    sk_state next;
    sk_edit edit;
    uint8_t action;
} sk_transition;

/* Zero-init is an empty Telex session. Returns 1 for success, 0 for invalid
 * arguments. The state is local to one client and must never be shared. */
int sk_init(sk_state *state, uint8_t method);
/* sk_init selects traditional placement. Choose either style per session.
 * The setting persists across word boundaries. Values other than 0/1 fail. */
int sk_init_options(sk_state *state, uint8_t method, uint8_t modern);

/* Pure preview. Input and output must not overlap. key is one Unicode scalar,
 * SK_BACKSPACE or SK_ESCAPE. Use space as a boundary for external navigation.
 * SK_EDIT: consume the event, replace the active suffix per edit OR replace the
 * entire marked text with next.text[0..next.length). Empty ends composition.
 * SK_COMMIT: end any prior composition unchanged, then pass the original key.
 * SK_EDIT_COMMIT: apply edit to spell the word as typed, end composition, then
 * pass the original key exactly once. next is the new empty session. The edit
 * alone says what to commit: tooo is too, one letter short of state->raw.
 * SK_PASS: pass the key, no composition edit. Adopt next for ALL actions after
 * success. On stale focus or failed delivery, discard the plan and reset.
 * Backspace removes one displayed scalar and puts the tone where the rest of
 * the word carries it, so baóc becomes báo. After an automatic restoration it
 * removes the last raw key instead and recomposes the rest, so the edit can
 * replace several scalars. Escape restores literal keys. In explicit mode,
 * or in plain or restored mode already showing raw, Escape returns
 * SK_COMMIT (no edit, let the host handle Escape).
 * Returns 0 on invalid arguments, leaving output untouched. */
int sk_step(const sk_state *state, uint32_t key, sk_transition *out);

/* Optional word policy. Use one stable mask per word. SK_SIMPLE1 and
 * SK_SIMPLE2 are mutually exclusive Telex variants. Both preserve initial w.
 * Only Simple 2 expands w after an onset. Both allow aw, ow, uw and uow.
 * NO_SPELL bypasses phonotactic filters (including automatic restoration).
 * NO_RESTORE stops composing at the first impossible prefix without undoing
 * previous edits. With both, no word is ever repaired, so a Telex tone key
 * after a plain oo without its c or ng is a letter: rooof is roof, as is roooff,
 * and cooocs is still coóc. STRICT disallows delayed marks after the syllable coda.
 * FJWZ admits these letters as onsets, including a literal initial w.
 * The state layout and the fast sk_step entry point are unchanged. */
enum {
    SK_SIMPLE1 = 1, SK_SIMPLE2 = 2, SK_NO_SPELL = 4, SK_NO_RESTORE = 8,
    SK_STRICT = 16, SK_FJWZ = 32
};
int sk_step_rules(const sk_state *state, uint32_t key, uint8_t rules, sk_transition *out);
/* A space ended word and was deleted. Returns 1 if key goes on with word,
 * which a host may then reopen: it gives vao a tone, or makes tie into tien.
 * Otherwise key starts a word of its own, as n does after vao. Judged with the
 * spelling filters on whatever the rules, so hello still takes a plain s. */
int sk_continues(const sk_state *word, uint32_t key, uint8_t rules);

/* Optional per-client macro history, zero-init at a token boundary.
 * keys includes the active word. prefix is only the text already committed
 * before it (e.g. Telex digits and preceding syllables), in UTF-32. */
typedef struct {
    uint32_t prefix[SK_CAPACITY];
    char keys[SK_CAPACITY + 1]; /* original ASCII, NUL terminated */
    uint8_t prefix_length, key_length, blocked;
} sk_macro;

typedef struct {
    sk_transition word;
    sk_macro macro;
    uint8_t lookup; /* eligible delimiter: look up the INPUT macro's keys */
} sk_host_plan;

/* Pure host preview. Pass NULL for macro to disable tracking, NULL for
 * state with rules=0 for English pass-through. matches is the host's
 * pre-write text/selection/anchor check. On mismatch, discard both
 * histories and process key once at the current selection, retaining
 * method, placement and rules. Never retry after a write.
 * Before expanding, verify prefix + active text against the client.
 * On success adopt word.next and macro, including on pass-through.
 * As for sk_step, out is disjoint and left untouched on failure. */
int sk_host_step(const sk_state *state, const sk_macro *macro, uint32_t key,
                 uint8_t rules, int matches, sk_host_plan *out);

/* Read contiguous buffers without importing C array tuples in Swift. */
const char *sk_macro_keys(const sk_macro *macro);
const uint32_t *sk_macro_prefix(const sk_macro *macro);
const uint32_t *sk_text(const sk_state *state);
const uint32_t *sk_raw(const sk_state *state);

#ifdef __cplusplus
}
#endif
#endif
