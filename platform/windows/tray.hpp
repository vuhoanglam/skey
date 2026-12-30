#pragma once
#include "resources.h"
#include "hook.hpp"
#include <shellapi.h>
#include <cwchar>

namespace sk_win {
inline std::wstring executable() {
    std::wstring path(32768,L'\0');
    const DWORD count=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if (!count || count>=path.size()) return {};
    path.resize(count);
    return path;
}

struct Startup {
    static constexpr wchar_t key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static std::wstring command() {
        const auto path=executable();
        return path.empty()?std::wstring{}:L"\""+path+L"\" --tray";
    }
    bool enabled() const {
        wchar_t value[261]{};
        DWORD size=sizeof(value);
        return RegGetValueW(HKEY_CURRENT_USER,key,L"SKey",RRF_RT_REG_SZ,nullptr,value,&size)==ERROR_SUCCESS &&
               *value && !lstrcmpiW(value,command().c_str());
    }
    bool set(bool enable) const {
        if (!enable) {
            const auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,key,L"SKey");
            return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND;
        }
        const auto value=command();
        // Run command lines are limited to 260 characters.
        return !value.empty() && value.size()<=260 &&
            RegSetKeyValueW(HKEY_CURRENT_USER,key,L"SKey",REG_SZ,value.c_str(),
                            static_cast<DWORD>((value.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
    }
};

inline bool elevated() {
    HANDLE token=nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size=0;
    const BOOL ok=GetTokenInformation(token,TokenElevation,&elevation,sizeof(elevation),&size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}

struct Tray {
    static constexpr UINT message=WM_APP+7;
    UINT restartMessage=0;
    bool installed=false, shownEnabled=false, shownExcluded=false;
    std::wstring exe,path;
    Preferences effective;
    void rememberForeground(const ForegroundApp &target) {
        HWND foreground=target.window;
        DWORD pid=0;
        if (!GetWindowThreadProcessId(foreground,&pid) || pid==GetCurrentProcessId()) return;
        wchar_t cls[100]{};
        GetClassNameW(foreground,cls,100);
        if (!lstrcmpW(cls,L"Shell_TrayWnd") || !lstrcmpW(cls,L"Shell_SecondaryTrayWnd") ||
            !lstrcmpW(cls,L"NotifyIconOverflowWindow") || !lstrcmpW(cls,L"TopLevelWindowForOverflowXamlIsland") ||
            !lstrcmpW(cls,L"#32768")) return;
        if (target.path.empty()) return;
        path=target.path;
        exe=target.exe;
    }
    static HICON icon(const Preferences &prefs) {
        const int id=prefs.excluded?IDI_TRAY_OFF:prefs.enabled?IDI_TRAY_V:IDI_TRAY_E;
        return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),
            IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR));
    }
    bool refreshState() {
        // A tray command can mutate effective before the shell sees it.
        effective=Preferences::readForApp(exe,path,false);
        return !installed || effective.enabled!=shownEnabled || effective.excluded!=shownExcluded;
    }
    void refresh(HWND w,const ForegroundApp &target={}) {
        rememberForeground(target);
        refreshIcon(w);
    }
    void refreshIcon(HWND w) {
        if (!refreshState()) return;
        NOTIFYICONDATAW data{};
        data.cbSize=sizeof(data);
        data.hWnd=w;
        data.uID=1;
        data.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
        data.uCallbackMessage=message;
        data.hIcon=icon(effective);
        lstrcpynW(data.szTip,effective.excluded?L"SKey · Đang loại trừ":
                  effective.enabled?L"SKey · Tiếng Việt":L"SKey · Tiếng Anh",128);
        installed=Shell_NotifyIconW(installed?NIM_MODIFY:NIM_ADD,&data)!=FALSE;
        if (installed) {
            shownEnabled=effective.enabled;
            shownExcluded=effective.excluded;
        }
        if (data.hIcon) DestroyIcon(data.hIcon);
    }
    bool balloon(HWND w,const std::wstring &title,const wchar_t *text) const {
        NOTIFYICONDATAW data{};
        data.cbSize=sizeof(data);
        data.hWnd=w;
        data.uID=1;
        data.uFlags=NIF_INFO;
        data.dwInfoFlags=NIIF_INFO|NIIF_RESPECT_QUIET_TIME;
        lstrcpynW(data.szInfoTitle,title.c_str(),64);
        lstrcpynW(data.szInfo,text,256);
        return installed && Shell_NotifyIconW(NIM_MODIFY,&data);
    }
    void notifyUpdate(HWND w,const ReleaseInfo &release) const {
        auto label=release.label();
        wchar_t last[64]{};
        DWORD size=sizeof(last);
        if (RegGetValueW(HKEY_CURRENT_USER,settings_key,L"LastUpdateNotice",RRF_RT_REG_SZ,
                         nullptr,last,&size)==ERROR_SUCCESS && label==last) return;
        if (balloon(w,label,L"Đã có phiên bản mới. Nhấn để cập nhật."))
            RegSetKeyValueW(HKEY_CURRENT_USER,settings_key,L"LastUpdateNotice",REG_SZ,
                            label.c_str(),static_cast<DWORD>((label.size()+1)*sizeof(wchar_t)));
    }
    void remove(HWND w) {
        NOTIFYICONDATAW data{};
        data.cbSize=sizeof(data);
        data.hWnd=w;
        data.uID=1;
        if (installed) Shell_NotifyIconW(NIM_DELETE,&data);
        installed=false;
    }
};
}
