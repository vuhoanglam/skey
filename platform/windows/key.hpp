#pragma once
#include "skey.h"
#include <string>
#include <algorithm>
#include <iterator>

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

// Only reopen when the new key actually edits the previous text. Mere
// appends, repeated-key cancellation and invalid syllables stay untouched.
// The TSF adapter independently checks both the anchored caret and text.
inline bool revisesWord(const sk_state &word, uint32_t key, uint8_t rules,
                        sk_transition &out) {
    return word.length && !word.literal && macroKey(key) &&
           preview(word, key, out, rules) && out.action == SK_EDIT &&
           !out.next.literal && out.edit.erase_count != 0;
}

// The words behind the caret, oldest first, and the spaces after each. Deleting
// back to a word gives it back, without reading the field: the hook cannot, and
// the preview compares the text by itself.
class ClosedWords {
    struct Entry { sk_state word; sk_macro macro; unsigned spaces; };
    Entry entries[8];
    unsigned count=0;
    bool crossed=false; // Backspace has just erased a whole word
public:
    bool any() const { return count!=0; }
    void clear() { count=0; crossed=false; }
    // Before each key. Adopts the last word when the caret is right behind it and
    // the key goes on with it. Where a suggestion can take the first Backspace, the
    // caret may still be one place further on, so only a mark returns to a word
    // behind an erased one. A letter starts the next word there.
    void reopen(uint32_t key, uint8_t rules, bool suggestions, sk_state &state, sk_macro &history) {
        if (!count || state.length || key==' ') return;
        auto &last=entries[count-1];
        if (last.spaces) {
            if (key==SK_BACKSPACE) --last.spaces;
            return;
        }
        // Committed literal text deletes one displayed letter at a time.
        // Replaying its raw keys would, for example, turn task into tá.
        if (key==SK_BACKSPACE && last.word.literal) {
            --last.word.length;
            if (!last.word.length) { --count; crossed=true; }
            return;
        }
        if (key!=SK_BACKSPACE) {
            if (!sk_continues(&last.word,key,rules)) return clear();
            // An appended consonant can also move a tone (hòa + n).
            if (crossed && suggestions) {
                sk_transition mark;
                if (!revisesWord(last.word,key,rules,mark) || mark.next.length!=last.word.length)
                    return clear();
            }
        }
        state=last.word;
        history=last.macro;
        --count;
    }
    // After each key that left the text as plan says, with the word it met.
    void follow(uint32_t key, const sk_state &state, const sk_macro &history, const sk_transition &plan) {
        if (key==SK_BACKSPACE) {
            crossed=crossed || (state.length && !plan.next.length);
            return;
        }
        if (key!=' ') {
            crossed=false;
            if (!plan.next.length) clear();
            return;
        }
        if (!state.length) {
            if (count) ++entries[count-1].spaces;
            return;
        }
        // Only keep a literal word when there is an earlier word to reach.
        if (!count && (state.literal || plan.action==SK_EDIT_COMMIT)) return;
        if (count==std::size(entries)) {
            std::move(entries+1,entries+count,entries);
            --count;
        }
        auto &last=entries[count++];
        last={state,history,1};
        if (plan.action==SK_EDIT_COMMIT) {
            auto &word=last.word;
            word.length-=plan.edit.erase_count;
            std::copy_n(plan.edit.insert,plan.edit.insert_count,word.text+word.length);
            word.length+=plan.edit.insert_count;
            word.literal=SK_PLAIN;
        }
    }
};
}
