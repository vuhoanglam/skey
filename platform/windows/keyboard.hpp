#pragma once
#include "settings.hpp"
#include "resources.h"

namespace sk_win {
inline bool navigation(WPARAM vk) { return vk>=VK_PRIOR && vk<=VK_DOWN; }

inline bool altGr(const BYTE *keys) {
    return (keys[VK_CONTROL]&keys[VK_RMENU]&0x80)!=0;
}

// SKey's own window takes plain keys: Gõ thử composes by itself, and names of
// macros and apps are ASCII. Only the text of a macro is typed in Vietnamese,
// without expanding macros. The window handles the shortcuts.
inline void composeInside(Preferences &prefs, HWND focus) {
    if (GetDlgCtrlID(focus)==I_VALUE) {
        prefs.toggleKey=0;
        prefs.macros=prefs.macrosOff=false;
    } else prefs.excluded=true;
}

// ToUnicodeEx flag 4 leaves the layout's dead-key state untouched.
inline uint32_t decode(UINT vk, UINT scan, const BYTE *keys, HKL layout,
                       decltype(&ToUnicodeEx) translate=ToUnicodeEx) {
    if (vk>255 || ((keys[VK_LWIN]|keys[VK_RWIN])&0x80)) return 0;
    if ((keys[VK_CONTROL]|keys[VK_MENU])&0x80) {
        if (!altGr(keys)) return 0;
    } else {
        if (navigation(vk)) return ' ';
        switch (vk) {
        case VK_BACK: case VK_ESCAPE: case VK_TAB: case VK_RETURN: case VK_SPACE: return vk;
        }
    }
    WCHAR text[8]{};
    int n=translate(vk,scan,keys,text,8,4,layout);
    if (n==2 && IS_HIGH_SURROGATE(text[0]) && IS_LOW_SURROGATE(text[1]))
        return 0x10000u+((text[0]-0xd800u)<<10)+(text[1]-0xdc00u);
    return n==1 && text[0]>=32 && !IS_LOW_SURROGATE(text[0]) && !IS_HIGH_SURROGATE(text[0]) &&
           (text[0]<127 || text[0]>=160) ? text[0] : 0;
}

inline WORD keyChord(UINT vk, const BYTE *keys) {
    if ((keys[VK_LWIN]|keys[VK_RWIN])&0x80) return 0;
    const BYTE mods=static_cast<BYTE>((keys[VK_CONTROL]&0x80?HOTKEYF_CONTROL:0) |
        (keys[VK_SHIFT]&0x80?HOTKEYF_SHIFT:0) | (keys[VK_MENU]&0x80?HOTKEYF_ALT:0));
    return makeChord(vk,mods,(keys[VK_RMENU]&0x80)!=0);
}
}
