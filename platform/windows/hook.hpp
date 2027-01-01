#pragma once
#include "keyboard.hpp"
#include "key.hpp"

namespace sk_win {
// Reused storage: one bounded SendInput batch, including a delimiter if
// a repair/expansion has to precede it in the system input queue.
struct HookBatch {
    // Extra headroom for modifier release/restore, Alt menu-mask, and autocomplete throwaway.
    INPUT events[2*(SK_CAPACITY+1024+1)+20]{};
    UINT count=0;
    void key(WORD vk, bool up, WORD unit=0);
    void pair(WORD vk, WORD unit=0);
};

struct HookEngine {
    Preferences prefs;
    HookBatch batch;
    bool toggled=false;
    HookEngine() { trigger.reserve(SK_CAPACITY); }
    bool hasPending() const { return word.length || macro.prefix_length || closed.any(); }
    void reset();
    void focus(Preferences next, const std::wstring &exe, bool changedFocus=true);
    // The window a focus event named, or null when another one came to the front.
    // True if that is a different one from the last. Items inside one window do not
    // count: a browser also names the entries of a list while the keys stay put.
    bool focused(HWND reported);
    void mouse(WPARAM message);
    bool dispatch(const KBDLLHOOKSTRUCT &event, const BYTE *keys, HKL layout, HWND ime,
                  decltype(&ToUnicodeEx) translate=ToUnicodeEx);
private:
    sk_state word{};
    sk_macro macro{};
    ClosedWords closed;
    std::wstring trigger;
    WORD armed=0;
    DWORD held=0;
    bool inlineSuggestions=false;
    bool resumes=false;
    bool deletes=false; // Backspace always deletes once the text has a space
    bool page=false; // the field is in the page of a Chromium browser
    HWND reportedIn=nullptr;
    bool plan(UINT vk, uint32_t scalar, const BYTE *keys, bool releasing=false);
};

struct ForegroundApp {
    HWND window=GetForegroundWindow();
    std::wstring path=processPath(window);
    std::wstring exe=baseName(path);
};

// Remote control and the on-screen keyboard inject plain keys, which are typing.
// Text packets and events tagged by their sender are the output of other tools.
inline bool foreignInput(const KBDLLHOOKSTRUCT &event) {
    return (event.flags&LLKHF_INJECTED) && (event.dwExtraInfo || event.vkCode==VK_PACKET);
}

// Called only by the companion's message thread.
namespace hook {
inline constexpr UINT refreshMessage=WM_APP+16;
inline constexpr UINT toggleMessage=WM_APP+17;
bool start(HWND owner);
bool reinstall(HWND owner);
void stop();
void refresh(const ForegroundApp &target={});
void saveToggle();
}
}
