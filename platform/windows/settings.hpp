#pragma once
#include <windows.h>
#include <commctrl.h>
#include "formats.hpp"
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include "skey.h"

namespace sk_win {
inline constexpr wchar_t companion_class[] = L"SKey.Settings";
inline constexpr wchar_t settings_key[] = L"Software\\SKey";

// The installer replaces the running SKey and starts the new one without
// arguments. This tells that instance it came from an update.
inline constexpr wchar_t pending_update[] = L"PendingUpdate";
inline bool expectUpdate(const std::wstring &label) {
    return RegSetKeyValueW(HKEY_CURRENT_USER,settings_key,pending_update,REG_SZ,label.c_str(),
                           static_cast<DWORD>((label.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
inline std::wstring takeExpectedUpdate() {
    wchar_t label[64]{};
    DWORD size=sizeof(label);
    const auto read=RegGetValueW(HKEY_CURRENT_USER,settings_key,pending_update,RRF_RT_REG_SZ,nullptr,label,&size);
    if (read!=ERROR_FILE_NOT_FOUND) RegDeleteKeyValueW(HKEY_CURRENT_USER,settings_key,pending_update);
    return read==ERROR_SUCCESS?label:L"";
}
inline constexpr wchar_t profiles_key[] = L"Software\\SKey\\Apps";
enum class InputBackend : DWORD { TSF, Hook };
// A sandbox may see a private (empty) HKCU view. The companion also
// advertises an installed hook on its window for those TSF clients.
inline constexpr wchar_t hookProperty[]=L"SKey.HookActive";
inline constexpr ULONG_PTR hookTag=0x534b4559;
inline constexpr UINT tray_changed = WM_APP + 8;
#ifdef SKEY_TSF_VNI
inline constexpr auto default_method = SK_VNI;
#else
inline constexpr auto default_method = SK_TELEX;
#endif

inline void notifyTray() {
    if (HWND tray=FindWindowW(companion_class,nullptr)) PostMessageW(tray,tray_changed,0,0);
}

inline std::wstring processPath(HWND window) {
    DWORD pid=0;
    if (!window || !GetWindowThreadProcessId(window,&pid) || !pid) return {};
    if (pid==GetCurrentProcessId()) {
        wchar_t name[1024]{};
        DWORD n=GetModuleFileNameW(nullptr,name,1024);
        return n && n<1024 ? lowercase(name) : std::wstring{};
    }
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return {};
    wchar_t name[1024]{};
    DWORD n=1024;
    BOOL ok=QueryFullProcessImageNameW(process,0,name,&n);
    CloseHandle(process);
    return ok ? lowercase(std::wstring(name,n)) : std::wstring{};
}

inline std::wstring appName(HWND window) { return baseName(processPath(window)); }
inline std::wstring foregroundApp() { return appName(GetForegroundWindow()); }

inline bool pressed(int vk) { return (GetKeyState(vk)&0x8000)!=0; }
inline BYTE modifier(WPARAM vk) {
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return HOTKEYF_SHIFT;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return HOTKEYF_CONTROL;
    case VK_MENU: case VK_LMENU: case VK_RMENU: return HOTKEYF_ALT;
    default: return 0;
    }
}
inline BYTE pressedModifiers() {
    return static_cast<BYTE>((pressed(VK_CONTROL)?HOTKEYF_CONTROL:0) |
        (pressed(VK_SHIFT)?HOTKEYF_SHIFT:0) | (pressed(VK_MENU)?HOTKEYF_ALT:0));
}
inline WORD makeChord(WPARAM vk,BYTE held,bool rightAlt) {
    // The hook samples before key-down; TSF and the dialog sample after it.
    // Never arm a modifier-only shortcut from AltGr's synthetic Ctrl + right Alt.
    const BYTE mod=modifier(vk);
    const BYTE mods=static_cast<BYTE>(held|mod);
    if (mod && (mods&HOTKEYF_CONTROL) && (vk==VK_RMENU || rightAlt)) return 0;
    return MAKEWORD(mod?0:vk,mods);
}
inline WORD chordFor(WPARAM vk) {
    if (pressed(VK_LWIN) || pressed(VK_RWIN) || vk>255) return 0;
    return makeChord(vk,pressedModifiers(),pressed(VK_RMENU));
}
inline bool shortcut(WORD chord,WPARAM vk) { return chord && chord==chordFor(vk); }
inline bool validChord(WORD chord) {
    BYTE vk=LOBYTE(chord),mods=HIBYTE(chord);
    if (!chord) return true;
    if (!vk) return mods==(HOTKEYF_CONTROL|HOTKEYF_SHIFT) ||
                    mods==(HOTKEYF_ALT|HOTKEYF_SHIFT) || mods==(HOTKEYF_CONTROL|HOTKEYF_ALT);
    if (mods & ~(HOTKEYF_CONTROL|HOTKEYF_ALT|HOTKEYF_SHIFT)) return false;
    if (vk==VK_ESCAPE || (vk>=VK_F1 && vk<=VK_F12)) return true;
    return (mods & (HOTKEYF_CONTROL|HOTKEYF_ALT)) &&
        (vk==VK_SPACE || (vk>='A' && vk<='Z') || (vk>='0' && vk<='9'));
}

inline constexpr DWORD macro_limit=1024*1024; // packed registry data, UTF-16 bytes
inline LSTATUS readDword(const wchar_t *name,DWORD &v) {
    DWORD bytes=sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER,settings_key,name,RRF_RT_REG_DWORD,
                        nullptr,&v,&bytes);
}
inline DWORD revision() {
    DWORD value=0;
    return readDword(L"Revision",value)==ERROR_SUCCESS ? value : 0;
}
inline bool changed() {
    DWORD next=revision()+1;
    if (RegSetKeyValueW(HKEY_CURRENT_USER,settings_key,L"Revision",REG_DWORD,
                       &next,sizeof(next))!=ERROR_SUCCESS) return false;
    notifyTray();
    return true;
}
inline bool saveDword(const wchar_t *name,DWORD value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER,settings_key,name,REG_DWORD,
                           &value,sizeof(value))==ERROR_SUCCESS && changed();
}

// Missing means first run. A malformed or inaccessible value is never
// treated as an empty editable table. Check the on-disk terminators too.
inline bool readMacros(Macros &entries) {
    DWORD bytes=0,type=0;
    HKEY key=nullptr;
    auto hr=RegOpenKeyExW(HKEY_CURRENT_USER,settings_key,0,KEY_QUERY_VALUE,&key);
    if (hr!=ERROR_SUCCESS) return hr==ERROR_FILE_NOT_FOUND;
    struct Close { HKEY k; ~Close() { RegCloseKey(k); } } close{key};
    hr=RegQueryValueExW(key,L"Macros",nullptr,&type,nullptr,&bytes);
    if (hr==ERROR_FILE_NOT_FOUND) return true;
    if (hr!=ERROR_SUCCESS || type!=REG_MULTI_SZ || bytes>macro_limit ||
        bytes<2*sizeof(wchar_t) || bytes%sizeof(wchar_t)) return false;
    std::vector<wchar_t> data(bytes/sizeof(wchar_t));
    if (RegQueryValueExW(key,L"Macros",nullptr,&type,reinterpret_cast<BYTE *>(data.data()),
        &bytes)!=ERROR_SUCCESS || type!=REG_MULTI_SZ || bytes!=data.size()*sizeof(wchar_t) ||
        data.back() || data[data.size()-2]) return false;
    if (data.size()==2) return true;
    const wchar_t *p=data.data();
    while (*p) {
        std::wstring trigger(p);
        p+=trigger.size()+1;
        if (!*p) return false;
        std::wstring body(p);
        p+=body.size()+1;
        if (!validMacro(trigger,body) ||
            !entries.emplace(lowercase(trigger),std::move(body)).second ||
            entries.size()>max_macros) return false;
    }
    return p==&data.back();
}

enum Rule : DWORD { Automatic, ForceV, ForceE, Exclude, RememberV, RememberE };
inline Rule ruleFor(const std::wstring &exe) {
    DWORD n=0,bytes=sizeof(n);
    if (!exe.empty() && RegGetValueW(HKEY_CURRENT_USER,profiles_key,exe.c_str(),RRF_RT_REG_DWORD,
                                       nullptr,&n,&bytes)==ERROR_SUCCESS && n<=RememberE)
        return static_cast<Rule>(n);
    return Automatic;
}

inline bool saveRule(const std::wstring &exe,Rule rule) {
    if (exe.empty() || exe.size()>255) return false;
    if (rule==Automatic) {
        auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,profiles_key,exe.c_str());
        return (result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND) && changed();
    }
    return RegSetKeyValueW(HKEY_CURRENT_USER,profiles_key,exe.c_str(),REG_DWORD,
                           &rule,sizeof(rule))==ERROR_SUCCESS && changed();
}

struct Preferences {
    bool enabled=true, escape=true, modern=false;
    uint8_t method=default_method;
    unsigned theme=0;
    bool spelling=false, freeTone=true, fjwz=false;
    static constexpr DWORD spellingOff=128|256; // Formerly independent opt-outs.
    bool macros=false, macrosOff=false, autocomplete=true, resume=true;
    bool remember=false, games=true, autoUpdate=true;
    static constexpr WORD defaultToggle=MAKEWORD(VK_SPACE,HOTKEYF_CONTROL|HOTKEYF_SHIFT);
    WORD toggleKey=defaultToggle, restoreKey=VK_ESCAPE;
    // Context-specific fields below are excluded from global settings.
    bool forced=false, excluded=false;
    std::shared_ptr<const Macros> entries;
    InputBackend backend=InputBackend::Hook;
    DWORD version=0;
    bool writable=true, shortcutsOK=true, backendOK=true, macrosOK=true;

    bool tracksMacros() const {
        return !excluded && macros && (enabled || macrosOff) && entries && !entries->empty();
    }

    uint8_t coreMethod() const { return static_cast<uint8_t>(method==SK_VNI?SK_VNI:SK_TELEX); }
    uint8_t flags() const {
        return static_cast<uint8_t>((method==2?SK_SIMPLE1:method==3?SK_SIMPLE2:0) |
          (spelling?0:SK_NO_SPELL|SK_NO_RESTORE) |
          (!freeTone?SK_STRICT:0) | (fjwz?SK_FJWZ:0));
    }
    const std::wstring *macro(const std::wstring &trigger) const {
        if (!tracksMacros()) return nullptr;
        auto i=entries->find(lowercase(trigger));
        return i==entries->end()?nullptr:&i->second;
    }
    static Preferences read(bool includeDisabledMacros=false);
    static Preferences load() {
        DWORD v=0;
        Preferences p;
        auto hr=readDword(L"Preferences",v);
        if (hr==ERROR_SUCCESS) p=decode(v);
        else p.writable=hr==ERROR_FILE_NOT_FOUND;
        hr=readDword(L"Shortcuts",v);
        if (hr==ERROR_SUCCESS) {
            if (validChord(LOWORD(v))) p.toggleKey=LOWORD(v);
            else p.shortcutsOK=false;
            if (validChord(HIWORD(v)) && (!HIWORD(v) || HIWORD(v)!=p.toggleKey))
                p.restoreKey=HIWORD(v);
            else p.shortcutsOK=false;
            if (p.restoreKey==p.toggleKey) p.restoreKey=0;
        } else p.shortcutsOK=hr==ERROR_FILE_NOT_FOUND;
        hr=readDword(L"InputBackend",v);
        if (hr==ERROR_SUCCESS && v<=static_cast<DWORD>(InputBackend::Hook))
            p.backend=static_cast<InputBackend>(v);
        else p.backendOK=hr==ERROR_FILE_NOT_FOUND;
        return p;
    }
    void apply(Rule rule,bool isGame) {
        excluded=rule==Exclude || (games && isGame && rule!=ForceV && rule!=ForceE);
        forced=excluded || rule==ForceV || rule==ForceE;
        if (forced) enabled=!excluded && rule==ForceV;
        else if (remember && (rule==RememberV || rule==RememberE)) enabled=rule==RememberV;
    }
    static Preferences readForApp(const std::wstring &exe,const std::wstring &path={},bool loadMacros=true) {
        auto p=read();
        p.apply(ruleFor(exe),p.games && game(exe,path.empty()?processPath(GetFocus()):path));
        if (!loadMacros || p.excluded) p.entries.reset();
        return p;
    }
    bool persistMode(const std::wstring &exe) const {
        if (remember && !exe.empty()) return saveRule(exe,enabled?RememberV:RememberE);
        auto global=read();
        global.enabled=enabled;
        return global.save();
    }
    bool toggle(const std::wstring &exe) {
        if (forced) return false;
        enabled=!enabled;
        // AppContainers may deny HKCU writes. The shortcut still belongs
        // to this service and the local mode remains in effect.
        persistMode(exe);
        return true;
    }

    static Preferences decode(DWORD v) {
        const bool legacy=(v&~63ul)==0x56530100ul;
        Preferences p;
        if (!legacy && (v&~0x3fffful)!=0x56540000ul) {
            p.writable=false;
            return p;
        }
        if (legacy) v &= 63ul;
        p.enabled=!(v&1);
        p.escape=!(v&2);
        p.method=static_cast<uint8_t>(((v>>2)&1) | ((v>>5)&2));
        if ((v&24)!=24) p.theme=(v>>3)&3;
        else p.writable=false;
        p.modern=(v&32)!=0;
        p.spelling=!(v&spellingOff);
        p.freeTone=!(v&512); p.fjwz=(v&1024)!=0;
        p.macros=(v&2048)!=0; p.macrosOff=(v&4096)!=0;
        p.autocomplete=!(v&8192); p.resume=!(v&16384);
        p.remember=(v&32768)!=0; p.games=!(v&65536);
        p.autoUpdate=!(v&131072);
        return p;
    }
    DWORD encode() const {
        return 0x56540000ul | (!enabled?1:0) | (!escape?2:0) | ((method&1)<<2) |
            (theme<<3) | (modern?32:0) | ((method&2)<<5) |
            (spelling?0:spellingOff) | (!freeTone?512:0) | (fjwz?1024:0) |
            (macros?2048:0) | (macrosOff?4096:0) | (!autocomplete?8192:0) |
            (!resume?16384:0) | (remember?32768:0) | (!games?65536:0) | (!autoUpdate?131072:0);
    }
    bool replaceMacros(Macros table) {
        if (!macrosOK || !entries) return false;
        if (table.size()>max_macros) return false;
        std::vector<wchar_t> data;
        for (const auto &pair:table) {
            if (!validMacro(pair.first,pair.second)) return false;
            for (const auto *s : {&pair.first,&pair.second}) {
                data.insert(data.end(),s->begin(),s->end());
                data.push_back(0);
            }
            if (data.size()>=macro_limit/sizeof(wchar_t)) return false;
        }
        if (data.empty()) data.push_back(0);
        data.push_back(0);
        if (RegSetKeyValueW(HKEY_CURRENT_USER,settings_key,L"Macros",REG_MULTI_SZ,
            data.data(),static_cast<DWORD>(data.size()*sizeof(wchar_t)))!=ERROR_SUCCESS || !changed())
            return false;
        entries=std::make_shared<Macros>(std::move(table));
        return true;
    }
    bool save() const {
        return writable && saveDword(L"Preferences",encode());
    }
    bool saveShortcuts() const {
        return writable && shortcutsOK && saveDword(L"Shortcuts",MAKELONG(toggleKey,restoreKey));
    }
    bool saveBackend(InputBackend value) const {
        return backendOK && saveDword(L"InputBackend",static_cast<DWORD>(value));
    }
};

// Immutable shared macro snapshots keep focus changes constant-cost even
// across multiple TSF apartments in a single process.
inline Preferences Preferences::read(bool includeDisabledMacros) {
    static std::mutex lock;
    static Preferences cached;
    static bool loaded=false;
    std::lock_guard<std::mutex> guard(lock);
    const DWORD current=revision();
    if (!loaded || current!=cached.version) {
        cached=load();
        cached.version=current;
        loaded=true;
    }
    if ((cached.macros || includeDisabledMacros) && !cached.entries) {
        auto table=std::make_shared<Macros>();
        cached.macrosOK=readMacros(*table);
        if (!cached.macrosOK) table->clear();
        cached.entries=std::move(table);
    }
    return cached;
}
}
