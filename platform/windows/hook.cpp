#include "hook.hpp"
#include <imm.h>

namespace sk_win {
namespace {
// Unassigned VK used to mask a synthetic Alt key-up so it never activates app menu bars.
inline constexpr WORD altMaskVk=0xE8;

// ForegroundApp supplies a lowercase basename. Classify once per focus change.
// Cells, paths and searches are often completed right after a space. Backspace may
// then take only the suggestion, so the word before the space has to stay closed.
// Word: Firefox completes nothing that has a space in it. Words: the address bar of
// Chromium does, and nothing is known about Office.
enum class Completion { None, Word, Words, Phrase };
Completion completion(const std::wstring &exe) {
    for (const auto *name:{L"excel.exe",L"explorer.exe",L"searchhost.exe",L"searchapp.exe",
            L"shellexperiencehost.exe",L"startmenuexperiencehost.exe"})
        if (exe==name) return Completion::Phrase;
    for (const auto *name:{L"firefox.exe",L"zen.exe",L"waterfox.exe",L"floorp.exe"})
        if (exe==name) return Completion::Word;
    for (const auto *name:{L"chrome.exe",L"msedge.exe",L"brave.exe",L"opera.exe",
            L"vivaldi.exe",L"arc.exe",L"coccoc.exe",L"thorium.exe",L"browser.exe",
            L"winword.exe",L"powerpnt.exe",L"outlook.exe"})
        if (exe==name) return Completion::Words;
    return Completion::None;
}

bool imeOpen(HWND ime) {
    constexpr WPARAM getOpenStatus=0x0005; // IMC_GETOPENSTATUS
    DWORD_PTR open=0;
    return ime && SendMessageTimeoutW(ime,WM_IME_CONTROL,getOpenStatus,0,
                                      SMTO_ABORTIFHUNG,5,&open) && open;
}

unsigned heldCtrlAlt(const BYTE *keys, WORD out[4], bool &hasAlt) {
    unsigned n=0;
    hasAlt=false;
    if (!keys) return 0;
    bool ctrl=false;
    if (keys[VK_LCONTROL]&0x80) { out[n++]=VK_LCONTROL; ctrl=true; }
    if (keys[VK_RCONTROL]&0x80) { out[n++]=VK_RCONTROL; ctrl=true; }
    if (!ctrl && (keys[VK_CONTROL]&0x80)) out[n++]=VK_CONTROL;
    bool alt=false;
    if (keys[VK_LMENU]&0x80) { out[n++]=VK_LMENU; alt=true; }
    if (keys[VK_RMENU]&0x80) { out[n++]=VK_RMENU; alt=true; }
    if (!alt && (keys[VK_MENU]&0x80)) { out[n++]=VK_MENU; alt=true; }
    hasAlt=alt;
    return n;
}
}

void HookBatch::key(WORD vk, bool up, WORD unit) {
    INPUT input{};
    input.type=INPUT_KEYBOARD;
    input.ki.wVk=vk;
    input.ki.wScan=unit;
    input.ki.dwFlags=(vk ? 0 : KEYEVENTF_UNICODE) | (up ? KEYEVENTF_KEYUP : 0);
    if (vk==VK_RCONTROL || vk==VK_RMENU) input.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
    input.ki.dwExtraInfo=hookTag;
    events[count++]=input;
}

void HookBatch::pair(WORD vk, WORD unit) {
    key(vk,false,unit);
    key(vk,true,unit);
}

void HookEngine::reset() {
    sk_init_options(&word,prefs.coreMethod(),prefs.modern);
    macro={};
    closed.clear();
    armed=0;
    held=0;
}
void HookEngine::focus(Preferences next, const std::wstring &exe, bool changedFocus) {
    // A settings notification following a shortcut can precede its key-up.
    const DWORD down=held;
    const WORD chord=armed;
    prefs=std::move(next);
    const auto offers=completion(exe);
    inlineSuggestions=offers!=Completion::None;
    resumes=prefs.resume && offers!=Completion::Phrase;
    deletes=offers==Completion::None || offers==Completion::Word;
    reset();
    if (!changedFocus) { held=down; armed=chord; }
}
bool HookEngine::focused(HWND reported) {
    if (reported && reported==reportedIn) return false;
    reportedIn=reported;
    wchar_t kind[32]{};
    page=GetClassNameW(reported,kind,static_cast<int>(std::size(kind))) &&
         !wcscmp(kind,L"Chrome_RenderWidgetHostHWND");
    return true;
}
void HookEngine::mouse(WPARAM message) {
    switch (message) {
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
        reset();
    }
}

bool HookEngine::plan(UINT vk, uint32_t scalar, const BYTE *keys, bool releasing) {
    if (!scalar || navigation(vk)) { reset(); return false; }
    const bool exact=deletes || page;
    closed.reopen(scalar,prefs.flags(),exact,word,macro);
    sk_host_plan out{};
    previewInput(word,macro,scalar,out,prefs.flags(),prefs.enabled,prefs.tracksMacros());
    const auto &edit=out.word.edit;
    const std::wstring *body=nullptr;
    if (out.lookup) {
        trigger.clear();
        for (uint8_t i=0;i<macro.key_length;++i) {
            const char c=macro.keys[i];
            trigger.push_back(c>='A' && c<='Z' ? c+32 : c);
        }
        const auto match=prefs.entries->find(trigger);
        if (match!=prefs.entries->end()) body=&match->second;
    }
    const unsigned erase=body ? macro.prefix_length+word.length : edit.erase_count;
    if (body) closed.clear();
    else if (resumes) closed.follow(scalar,exact,word,macro,out.word);
    word=out.word.next;
    macro=out.macro;
    if (!body && !needs_write(out.word)) return false;
    // Let native appends and ordinary backspace travel unchanged.
    if (!body && out.word.action==SK_EDIT &&
        ((!erase && edit.insert_count==1 && edit.insert[0]==scalar) ||
         (scalar==SK_BACKSPACE && erase==1 && !edit.insert_count))) return false;
    WORD release[4]{};
    bool hasAlt=false;
    const unsigned relCount=erase || edit.insert_count ? heldCtrlAlt(keys,release,hasAlt) : 0;
    if (relCount) {
        if (hasAlt) batch.pair(altMaskVk);
        for (unsigned i=0;i<relCount;++i) batch.key(release[i],true);
    }
    unsigned backspaces=erase;
    if (erase && prefs.autocomplete && inlineSuggestions) {
        // Replace any highlighted inline suggestion with U+202F, then erase it too.
        batch.pair(0,0x202F);
        ++backspaces;
    }
    for (unsigned i=0;i<backspaces;++i) batch.pair(VK_BACK);
    if (body) {
        for (wchar_t unit:*body) batch.pair(0,unit);
    } else {
        // Core edits contain only ASCII and NFC Vietnamese (BMP).
        for (unsigned i=0;i<edit.insert_count;++i)
            batch.pair(0,static_cast<WORD>(edit.insert[i]));
    }
    // Press again what is still held, but not the key whose release brought us here.
    bool altAgain=false;
    for (unsigned i=relCount;i>0;--i) {
        const WORD again=release[i-1];
        if (releasing && modifier(again)==modifier(vk)) continue;
        batch.key(again,false);
        altAgain=altAgain || modifier(again)==HOTKEYF_ALT;
    }
    if (altAgain) batch.pair(altMaskVk);
    if (body || out.word.action==SK_EDIT_COMMIT) batch.pair(static_cast<WORD>(vk));
    return true;
}

bool HookEngine::dispatch(const KBDLLHOOKSTRUCT &event, const BYTE *keys, HKL layout, HWND ime,
                          decltype(&ToUnicodeEx) translate) {
    batch.count=0;
    toggled=false;
    if (foreignInput(event)) {
        if (event.dwExtraInfo!=hookTag && !(event.flags&LLKHF_UP) && !modifier(event.vkCode))
            reset();
        return false;
    }
    if (event.vkCode>255 || prefs.backend!=InputBackend::Hook || prefs.excluded) return false;
    const UINT vk=event.vkCode;
    const bool up=(event.flags&LLKHF_UP)!=0;
    // An IME can open without a focus change. Never edit across its input.
    if ((!up || held==vk || armed) && imeOpen(ime)) {
        reset();
        return false;
    }
    if (held==vk) {
        if (up) held=0;
        return true;
    }
    WORD chord=0;
    uint32_t scalar=0;
    if (up) {
        // The first release fires. Holding Ctrl and tapping Shift toggles every time.
        if (!(modifier(vk)&HIBYTE(armed))) return false;
        chord=armed;
        armed=0;
    } else {
        armed=0;
        scalar=decode(vk,event.scanCode,keys,layout,translate);
        if (!altGr(keys) || !scalar) chord=keyChord(vk,keys);
    }
    const bool toggle=chord && chord==prefs.toggleKey && !prefs.forced;
    const bool restore=chord && chord==prefs.restoreKey && prefs.escape && word.length;
    if (modifier(vk) && !up) {
        if (toggle || restore) armed=chord;
        return false;
    }
    if (toggle) {
        prefs.enabled=!prefs.enabled;
        toggled=true;
        reset();
        if (!up) held=vk;
        return !up;
    }
    if (restore) {
        const bool eat=plan(vk,SK_ESCAPE,keys,up);
        if (eat && !up) held=vk;
        return eat && !up;
    }
    if (up || vk==VK_CAPITAL || (!prefs.enabled && !prefs.tracksMacros())) return false;
    return plan(vk,scalar==SK_ESCAPE ? 0 : scalar,keys);
}

namespace hook {
namespace {
HookEngine engine;
HWND window=nullptr, foreground=nullptr, field=nullptr;
HHOOK keyboardHook=nullptr, mouseHook=nullptr;
HWINEVENTHOOK focusHook=nullptr, foregroundHook=nullptr;
std::wstring app;
bool dirty=false, pending=false;

LRESULT CALLBACK mouse(int code, WPARAM message, LPARAM data);

void syncMouse() {
    if (engine.hasPending()) {
        if (!mouseHook) {
            mouseHook=SetWindowsHookExW(WH_MOUSE_LL,mouse,GetModuleHandleW(nullptr),0);
            // Without click detection we cannot safely edit a previous suffix.
            if (!mouseHook) engine.reset();
        }
    } else if (mouseHook) {
        UnhookWindowsHookEx(mouseHook);
        mouseHook=nullptr;
    }
}

void resetComposition() {
    engine.reset();
    syncMouse();
}

void invalidate() {
    resetComposition();
    if (!pending) pending=PostMessageW(window,refreshMessage,0,0)!=FALSE;
}
void CALLBACK focusEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    if (!window) return;
    if (event==EVENT_SYSTEM_FOREGROUND) {
        engine.focused(nullptr);
        invalidate();
    } else if (hwnd) {
        const HWND front=GetForegroundWindow();
        if (GetAncestor(hwnd,GA_ROOT)==front) {
            if (engine.focused(hwnd)) invalidate();
        } else if (!IsWindowVisible(hwnd) && GetWindowThreadProcessId(hwnd,nullptr)==GetWindowThreadProcessId(front,nullptr)) {
            // Chrome coming to the front names its page before showing it there.
            engine.focused(hwnd);
        }
    }
}
LRESULT CALLBACK mouse(int code, WPARAM message, LPARAM data) {
    if (code==HC_ACTION) {
        engine.mouse(message);
        syncMouse();
    }
    return CallNextHookEx(nullptr,code,message,data);
}

// LL callbacks run before the asynchronous state changes. Sample modifiers
// explicitly; GetKeyboardState alone describes the companion's input queue.
LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM data) {
    if (code!=HC_ACTION) return CallNextHookEx(nullptr,code,message,data);
    const auto &event=*reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
    if (foreignInput(event)) {
        if (event.dwExtraInfo!=hookTag && !(event.flags&LLKHF_UP) && !modifier(event.vkCode))
            resetComposition();
        return CallNextHookEx(nullptr,code,message,data);
    }
    // The fields of SKey's own window differ. Focus events arrive too late.
    if (GetForegroundWindow()!=foreground || (foreground==window && GetFocus()!=field)) invalidate();
    if (!pending && foreground && !engine.prefs.excluded) {
        BYTE keys[256]{};
        for (int vk:{VK_SHIFT,VK_LSHIFT,VK_RSHIFT,VK_MENU,VK_LMENU,VK_RMENU,
                     VK_CONTROL,VK_LCONTROL,VK_RCONTROL,VK_LWIN,VK_RWIN})
            keys[vk]=static_cast<BYTE>((GetAsyncKeyState(vk)&0x8000)>>8);
        keys[VK_CAPITAL]=GetKeyState(VK_CAPITAL)&1;
        HKL layout=GetKeyboardLayout(GetWindowThreadProcessId(foreground,nullptr));
        bool eat=engine.dispatch(event,keys,layout,ImmGetDefaultIMEWnd(foreground));
        syncMouse();
        if (engine.toggled && !dirty)
            dirty=PostMessageW(window,toggleMessage,0,0)!=FALSE;
        auto &batch=engine.batch;
        if (batch.count) {
            const UINT sent=SendInput(batch.count,batch.events,sizeof(INPUT));
            if (sent!=batch.count) {
                resetComposition();
                if (!sent) eat=false;
            }
        }
        if (eat) return 1;
    }
    return CallNextHookEx(nullptr,code,message,data);
}
}

void saveToggle() {
    if (!dirty) return;
    dirty=false;
    engine.prefs.persistMode(app);
}

void refresh(const ForegroundApp &target) {
    if (!window) return;
    saveToggle();
    const bool changedFocus=pending || target.window!=foreground;
    if (!changedFocus && engine.prefs.version==revision()) return;
    foreground=target.window;
    field=GetFocus();
    app=target.exe;
    auto prefs=Preferences::readForApp(app,target.path);
    DWORD pid=0;
    GetWindowThreadProcessId(foreground,&pid);
    if (app.empty()) prefs.excluded=true;
    else if (pid==GetCurrentProcessId()) composeInside(prefs,field);
    engine.focus(std::move(prefs),app,changedFocus);
    syncMouse();
    pending=false;
}

void stop() {
    if (keyboardHook) UnhookWindowsHookEx(keyboardHook);
    resetComposition();
    engine.focused(nullptr);
    if (focusHook) UnhookWinEvent(focusHook);
    if (foregroundHook) UnhookWinEvent(foregroundHook);
    if (window) RemovePropW(window,hookProperty);
    keyboardHook=nullptr;
    focusHook=foregroundHook=nullptr;
    foreground=window=nullptr;
    saveToggle();
    pending=false;
}

bool start(HWND owner) {
    if (window) return true;
    if (!SetPropW(owner,hookProperty,owner)) return false;
    window=owner;
    pending=true;
    refresh();
    auto module=GetModuleHandleW(nullptr);
    focusHook=SetWinEventHook(EVENT_OBJECT_FOCUS,EVENT_OBJECT_FOCUS,nullptr,
                             focusEvent,0,0,WINEVENT_OUTOFCONTEXT);
    foregroundHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,
                                  focusEvent,0,0,WINEVENT_OUTOFCONTEXT);
    keyboardHook=SetWindowsHookExW(WH_KEYBOARD_LL,keyboard,module,0);
    if (keyboardHook && focusHook && foregroundHook) return true;
    stop();
    return false;
}

bool reinstall(HWND owner) {
    stop();
    return start(owner);
}
}
}
