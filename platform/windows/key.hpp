#pragma once
#include "skey.h"
#include <string>
#include <algorithm>

namespace sk_win {
// TSF preview, the companion and the low-level hook share one policy.
// Word ownership and the (possibly longer) ASCII trigger are independent.
inline bool previewInput(const sk_state &state, const sk_macro &macro, uint32_t key,
                         sk_host_plan &plan, uint8_t rules, bool vietnamese,
                         bool macros, bool matches=true) {
    if (!key || !sk_host_step(vietnamese ? &state : nullptr, macros ? &macro : nullptr,
                              key, vietnamese ? rules : 0, matches, &plan)) {
        plan = {};
        sk_init_options(&plan.word.next, state.method, state.modern);
    }
    return plan.word.action != SK_PASS || state.length ||
           state.literal != plan.word.next.literal || macro.key_length ||
           macro.blocked || plan.macro.key_length;
}

inline bool preview(const sk_state &state, uint32_t key, sk_transition &plan,
                    uint8_t rules = 0) {
    sk_host_plan host{};
    bool route=previewInput(state,{},key,host,rules,true,false);
    plan=host.word;
    return route;
}

inline bool macroKey(uint32_t c) {
    return ((c | 32u) >= 'a' && (c | 32u) <= 'z') || (c >= '0' && c <= '9');
}

inline std::wstring macroTrigger(const sk_macro &macro) {
    return {macro.keys,macro.keys+macro.key_length};
}

inline bool needs_write(const sk_transition &plan) {
    return plan.action == SK_EDIT || plan.action == SK_EDIT_COMMIT;
}

inline bool consumes_key(const sk_transition &plan, bool written) {
    return written && plan.action == SK_EDIT;
}

// Do not mistake large blocks, multiline selections or embedded objects for
// an inline completion. The TSF host checks the pinned start independently.
inline bool inlineSuggestion(const wchar_t *s, unsigned long units) {
    if (!units || units > 512) return false;
    for (unsigned long i = 0; i < units; ++i)
        if (s[i] < L' ' || s[i] == 0x2028 || s[i] == 0x2029 || s[i] == 0xfffc)
            return false;
    return true;
}

// Keep the write decision portable. TSF supplies a range reader in production,
// and the tests supply a character store with movable start and end anchors.
template<class Reader>
bool verifiedTarget(const Reader &reader, const sk_state &old, uint32_t key,
                    const sk_transition &plan, bool autocomplete) {
    if (!old.length) return true;
    if (!reader.empty && (!autocomplete ||
        !macroKey(key) || plan.action != SK_EDIT)) return false;
    if (!reader.atStart() || (!reader.empty && !reader.atEnd())) return false;
    wchar_t prefix[SK_CAPACITY + 1];
    if (!reader.readPrefix(prefix, old.length)) return false;
    for (unsigned i = 0; i < old.length; ++i)
        if (static_cast<uint32_t>(prefix[i]) != old.text[i]) return false;
    return reader.empty || reader.suggestion();
}

// The word a space ended. Deleting that space gives it back, without reading
// the field: the hook cannot, and the preview compares the text by itself.
struct ClosedWord {
    sk_state word{};
    sk_macro macro{};
    bool spaceDeleted=false;
    void close(uint32_t key, const sk_state &state, const sk_macro &history, const sk_transition &plan) {
        if (key==' ' && plan.action==SK_COMMIT && state.length && !state.literal)
            *this={state,history,false};
    }
    // Before each key. Adopts the word when the key goes on with it.
    void reopen(uint32_t key, uint8_t rules, sk_state &state, sk_macro &history) {
        if (!word.length) return;
        if (key==SK_BACKSPACE && !spaceDeleted) { spaceDeleted=true; return; }
        if (spaceDeleted && (key==SK_BACKSPACE || key==' ' || sk_continues(&word,key,rules))) {
            state=word;
            history=macro;
        }
        *this={};
    }
};

// Only reopen when the new key actually edits the previous text. Mere
// appends, repeated-key cancellation and invalid syllables stay untouched.
// The TSF adapter independently checks both the anchored caret and text.
inline bool revisesWord(const sk_state &word, uint32_t key, uint8_t rules,
                        sk_transition &out) {
    return word.length && !word.literal && macroKey(key) &&
           preview(word, key, out, rules) && out.action == SK_EDIT &&
           !out.next.literal && out.edit.erase_count != 0;
}
}
