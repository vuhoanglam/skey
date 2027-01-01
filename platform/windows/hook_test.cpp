// Check the exact Windows INPUT stream without installing hooks or injecting.
#include "hook.hpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

using namespace sk_win;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#expr); std::abort(); } } while (0)

// A layout with an AltGr layer; no user keyboard layout installation required.
static int WINAPI layout(UINT vk,UINT,const BYTE *keys,LPWSTR text,int n,UINT flags,HKL) {
    CHECK(n>=2 && flags==4);
    if ((keys[VK_CONTROL]&keys[VK_RMENU]&0x80)!=0) {
        if (vk=='Q') { text[0]='a'; return 1; }
        if (vk=='E') { text[0]='@'; return 1; }
        if (vk=='P') { text[0]=0xd83d; text[1]=0xde00; return 2; }
        text[0]=1;
        return 1;
    }
    text[0]=static_cast<WCHAR>(vk>='A' && vk<='Z'?vk+32:vk);
    return 1;
}

struct Keyboard {
    HookEngine engine;
    HWND ime=nullptr;
    BYTE keys[256]{};
    DWORD injected=0;
    std::wstring text;
    std::wstring selection; // Simulates an active inline suggestion selected after `text`.
    Keyboard() {
        Preferences p;
        p.backend=InputBackend::Hook;
        p.spelling=true; // off for a new account
        p.autocomplete=false;
        p.macros=true;
        p.entries=std::make_shared<Macros>(Macros{{L"xy",L"đ\U0001f600"},{L"tieengs1ba",L"ok"}});
        engine.focus(p,L"editor.exe");
    }
    bool send(UINT vk,DWORD flags=0,ULONG_PTR extra=0) {
        KBDLLHOOKSTRUCT event{vk,0,flags|injected,0,extra};
        return engine.dispatch(event,keys,nullptr,ime,layout);
    }
    void applyBatch(UINT vk=0, wchar_t fallback=0, bool releasing=false) {
        const auto &batch=engine.batch;
        BYTE sim[256];
        for (int i=0;i<256;++i) sim[i]=keys[i];
        auto ctrlDown=[&]() { return (sim[VK_CONTROL]|sim[VK_LCONTROL]|sim[VK_RCONTROL])&0x80; };
        auto altDown=[&]() { return (sim[VK_MENU]|sim[VK_LMENU]|sim[VK_RMENU])&0x80; };
        auto syncAgg=[&]() {
            if (sim[VK_LCONTROL]|sim[VK_RCONTROL]) sim[VK_CONTROL]=0x80;
            else if (!(keys[VK_CONTROL]&0x80) || (keys[VK_LCONTROL]|keys[VK_RCONTROL])) sim[VK_CONTROL]=0;
            if (sim[VK_LMENU]|sim[VK_RMENU]) sim[VK_MENU]=0x80;
            else if (!(keys[VK_MENU]&0x80) || (keys[VK_LMENU]|keys[VK_RMENU])) sim[VK_MENU]=0;
        };
        for (UINT i=0;i<batch.count;++i) {
            const INPUT &ev=batch.events[i];
            CHECK(ev.type==INPUT_KEYBOARD && ev.ki.dwExtraInfo==hookTag);
            const bool up=(ev.ki.dwFlags&KEYEVENTF_KEYUP)!=0;
            const WORD kvk=ev.ki.wVk;
            if (kvk==VK_RCONTROL || kvk==VK_RMENU) {
                // Right Ctrl and AltGr MUST carry KEYEVENTF_EXTENDEDKEY.
                CHECK((ev.ki.dwFlags&KEYEVENTF_EXTENDEDKEY)!=0);
                sim[kvk]=up ? 0 : 0x80;
                syncAgg();
                continue;
            }
            if (kvk==VK_LCONTROL || kvk==VK_CONTROL || kvk==VK_LMENU || kvk==VK_MENU) {
                CHECK((ev.ki.dwFlags&KEYEVENTF_EXTENDEDKEY)==0);
                sim[kvk]=up ? 0 : 0x80;
                syncAgg();
                continue;
            }
            if (kvk==0xE8) continue; // Alt menu-bar mask
            if (up) continue;
            if (kvk==VK_BACK) {
                // Backspace must NEVER be injected while Ctrl or Alt is held!
                CHECK(!ctrlDown() && !altDown());
                if (!selection.empty()) selection.clear();
                else {
                    CHECK(!text.empty());
                    text.pop_back();
                }
            } else if (kvk) {
                CHECK(!ev.ki.dwFlags && (!vk || kvk==vk));
                selection.clear();
                if (fallback) {
                    text+=fallback;
                } else {
                    WCHAR out[4]{};
                    int n=layout(kvk,0,sim,out,4,4,nullptr);
                    CHECK(n>0);
                    text.append(out,out+n);
                }
            } else {
                // With Alt down this becomes a menu key, with Ctrl a shortcut.
                CHECK(ev.ki.dwFlags==KEYEVENTF_UNICODE && !ctrlDown() && !altDown());
                selection.clear();
                text+=ev.ki.wScan;
            }
        }
        // Final modifier state must match physical keys held (or all released when `releasing`).
        for (int mk:{VK_LCONTROL,VK_RCONTROL,VK_LMENU,VK_RMENU}) {
            if (releasing) CHECK(sim[mk]==0);
            else CHECK(sim[mk]==keys[mk]);
        }
    }
    void type(const char *s) {
        for (;*s;++s) {
            UINT vk=*s>='a' && *s<='z'?*s-32:*s;
            if (!send(vk)) {
                if (vk>=32) { selection.clear(); text+=*s; }
                else if (vk==VK_BACK) {
                    if (!selection.empty()) selection.clear();
                    else if (!text.empty()) text.pop_back();
                }
            } else {
                applyBatch(vk,static_cast<wchar_t>(*s));
            }
            send(vk,LLKHF_UP);
        }
    }
};

static LRESULT CALLBACK imeProc(HWND wnd,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_IME_CONTROL) {
        CHECK(w==0x0005 && l==0);
        return GetWindowLongPtrW(wnd,GWLP_USERDATA);
    }
    return DefWindowProcW(wnd,msg,w,l);
}

// The windows Chrome 159 names in focus events, and what the hook does about them.
struct Browser {
    Keyboard &k;
    HWND page, bar; // the address bar, the find bar and a new tab are reported from `bar`
    explicit Browser(Keyboard &keyboard) : k(keyboard), page(open(L"Chrome_RenderWidgetHostHWND")),
                                           bar(open(L"Chrome_WidgetWin_1")) {
        k.engine.prefs.macros=false;
    }
    static HWND open(const wchar_t *kind) {
        WNDCLASSW wc{};
        wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=kind;
        CHECK(RegisterClassW(&wc));
        const HWND wnd=CreateWindowW(kind,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,nullptr);
        CHECK(wnd);
        return wnd;
    }
    void report(HWND wnd) {
        if (k.engine.focused(wnd)) k.engine.focus(k.engine.prefs,L"chrome.exe");
    }
    void fresh(uint8_t method,HWND wnd) {
        k.engine.prefs.method=method;
        report(nullptr);
        report(bar);
        report(wnd);
        k.text.clear();
    }
    void gives(const wchar_t *shown) {
        if (k.text!=shown) std::fprintf(stderr,"%ls, not %ls\n",k.text.c_str(),shown);
        CHECK(k.text==shown);
    }
};

int main(int argc,char **argv) {
    CHECK(argc==2);
    std::string test=argv[1];
    Keyboard k;
    auto &e=k.engine;
    if (test=="injected") {
        // SKey's own tagged injected events must not reset the active word.
        k.type("a");
        CHECK(!k.send('S',LLKHF_INJECTED,hookTag) && !e.batch.count);
        k.type("s");
        CHECK(k.text==L"á");
        // Foreign injected key-down (e.g. PowerToys/AHK Backspace) must reset so the buffer
        // does not go stale and erase preceding text on the next key.
        e.reset();
        k.text=L"x ";
        k.type("as");
        CHECK(k.text==L"x á");
        CHECK(!k.send(VK_BACK,LLKHF_INJECTED,1) && !e.batch.count);
        k.text.pop_back(); // simulate the foreign injected backspace
        k.type("f");
        CHECK(k.text==L"x f");
        // UltraViewer, RDP and the on-screen keyboard inject untagged keys.
        k.injected=LLKHF_INJECTED;
        k.text.clear();
        e.reset();
        k.type("tieengs vieetj");
        CHECK(k.text==L"tiếng việt");
        CHECK(!k.send(VK_BACK) && !e.batch.count);
        k.text.pop_back();
        k.type("n");
        CHECK(k.text==L"tiếng việ" L"n");
        // Text packets are finished text, not keys.
        k.type(" a");
        CHECK(!k.send(VK_PACKET) && !e.hasPending());
        k.injected=0;
    } else if (test=="unicode") {
        CHECK(!k.send('A') && !e.batch.count);
        CHECK(k.send('S') && e.batch.count==4);
        CHECK(e.batch.events[0].ki.wVk==VK_BACK && e.batch.events[2].ki.wScan==L'á');
        e.reset();
        k.type("xy ");
        CHECK(k.text==L"đ\U0001f600 ");
    } else if (test=="altgr") {
        k.keys[VK_MENU]=k.keys[VK_CONTROL]=k.keys[VK_RMENU]=0x80;
        e.prefs.toggleKey=MAKEWORD('Q',HOTKEYF_CONTROL|HOTKEYF_ALT);
        CHECK(!k.send('Q') && !e.toggled);
        CHECK(decode('P',0,k.keys,nullptr,layout)==0x1f600);
        CHECK(!decode('X',0,k.keys,nullptr,layout));
        k.keys[VK_RMENU]=0;
        CHECK(!decode('Q',0,k.keys,nullptr,layout));
        k.keys[VK_CONTROL]=k.keys[VK_MENU]=0;
        CHECK(k.send('S') && e.batch.count==4 && e.batch.events[2].ki.wScan==L'á');
    } else if (test=="isolation") {
        k.type("tieengs1ba\x1b tieengs1ba ");
        CHECK(k.text==L"tiếng1ba ok ");
    } else if (test=="focus") {
        k.type("a");
        e.focus(e.prefs,L"editor.exe");
        k.type("s");
        CHECK(k.text==L"as");
    } else if (test=="click") {
        k.type("a");
        e.mouse(WM_LBUTTONDOWN);
        k.type("s");
        CHECK(k.text==L"as");
    } else if (test=="pending") {
        CHECK(!e.hasPending());
        for (auto button:{WM_LBUTTONDOWN,WM_RBUTTONDOWN,WM_MBUTTONDOWN,WM_XBUTTONDOWN}) {
            k.type("as");
            e.mouse(WM_MOUSEMOVE);
            CHECK(e.hasPending());
            e.mouse(button);
            CHECK(!e.hasPending());
        }
        k.type("xy ");
        CHECK(!e.hasPending());
        e.prefs.macros=false;
        k.type("as");
        CHECK(e.hasPending());
        k.type(" ");
        CHECK(e.hasPending()); // a click still has to be seen before a Backspace
        k.type(" ");
        CHECK(e.hasPending());
        k.type("1");
        CHECK(!e.hasPending());
        e.prefs.macros=true;
        k.type("a");
        CHECK(e.hasPending());
        k.send(VK_BACK);
        CHECK(!e.hasPending());
        k.type("a");
        k.send(VK_LEFT);
        CHECK(!e.hasPending());
        k.type("a");
        k.send('A',LLKHF_INJECTED,1);
        CHECK(!e.hasPending());
        k.type("a");
        e.focus(e.prefs,L"editor.exe");
        CHECK(!e.hasPending());
        k.type("vao  a");
        k.keys[VK_CONTROL]=k.keys[VK_SHIFT]=0x80;
        CHECK(k.send(VK_SPACE) && !e.prefs.enabled && !e.hasPending());
        k.send(VK_SPACE,LLKHF_UP);
        k.keys[VK_CONTROL]=k.keys[VK_SHIFT]=0;
        k.type("x");
        CHECK(!e.hasPending());
        e.prefs.macrosOff=true;
        k.type("x"); // English macro prefix alone still owns the caret.
        CHECK(e.hasPending());
        e.mouse(WM_XBUTTONDOWN);
        CHECK(!e.hasPending());
        k.type("y ");
        CHECK(k.text.substr(k.text.size()-3)==L"xy " && !e.hasPending());
        k.type("x");
        auto game=e.prefs;
        game.apply(Automatic,true);
        e.focus(game,L"game.exe");
        k.type("x");
        CHECK(e.prefs.excluded && !e.hasPending());
    } else if (test=="navigation") {
        k.type("a");
        CHECK(!k.send(VK_LEFT));
        k.type("s");
        CHECK(k.text==L"as");
    } else if (test=="chords") {
        k.type("a");
        k.keys[VK_CONTROL]=0x80;
        CHECK(!k.send('C'));
        k.keys[VK_CONTROL]=0;
        k.type("s");
        CHECK(k.text==L"as");
    } else if (test=="toggle") {
        k.keys[VK_CONTROL]=k.keys[VK_SHIFT]=0x80;
        CHECK(k.send(VK_SPACE) && e.toggled && !e.prefs.enabled);
        e.focus(e.prefs,L"editor.exe",false); // persistence notification while the chord is held
        CHECK(k.send(VK_SPACE) && !e.toggled && !e.prefs.enabled);
        CHECK(k.send(VK_SPACE,LLKHF_UP));
        e.prefs.toggleKey=MAKEWORD(0,HOTKEYF_CONTROL|HOTKEYF_SHIFT);
        // Ctrl stays down. Every tap of Shift toggles once, on its release.
        for (bool enabled:{true,false,true}) {
            k.keys[VK_SHIFT]=0;
            CHECK(!k.send(VK_SHIFT) && !e.toggled);
            k.keys[VK_SHIFT]=0x80;
            e.focus(e.prefs,L"editor.exe",false); // the previous tap has just been saved
            CHECK(!k.send(VK_SHIFT,LLKHF_UP) && e.toggled && e.prefs.enabled==enabled);
        }
        k.keys[VK_SHIFT]=0;
        CHECK(!k.send(VK_CONTROL,LLKHF_UP) && !e.toggled && e.prefs.enabled);
        k.keys[VK_CONTROL]=0;
        // Another key in between means some other shortcut.
        k.keys[VK_CONTROL]=0x80;
        CHECK(!k.send(VK_SHIFT));
        k.keys[VK_SHIFT]=0x80;
        CHECK(!k.send(VK_LEFT) && !k.send(VK_SHIFT,LLKHF_UP) && !e.toggled && e.prefs.enabled);
        k.keys[VK_SHIFT]=k.keys[VK_CONTROL]=0;

        e.prefs.toggleKey=MAKEWORD(0,HOTKEYF_CONTROL|HOTKEYF_ALT);
        CHECK(validChord(e.prefs.toggleKey));
        auto chord=[&](int alt,bool cancel) {
            CHECK(!k.send(VK_LCONTROL));
            k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=0x80;
            CHECK(!k.send(alt) && !e.toggled);
            k.keys[VK_MENU]=k.keys[alt]=0x80;
            if (cancel) CHECK(!k.send('Q') && !e.toggled);
            CHECK(!k.send(alt,LLKHF_UP));
            k.keys[VK_MENU]=k.keys[alt]=0;
            CHECK(!k.send(VK_LCONTROL,LLKHF_UP) && !e.toggled);
            k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=0;
        };
        chord(VK_RMENU,false);
        CHECK(e.prefs.enabled);
        chord(VK_LMENU,true);
        CHECK(e.prefs.enabled);
        chord(VK_LMENU,false);
        CHECK(!e.prefs.enabled);
    } else if (test=="profiles") {
        e.prefs.remember=e.prefs.macrosOff=true;
        e.prefs.apply(RememberE,false);
        k.type("as xy ");
        CHECK(k.text==L"as đ\U0001f600 ");
        e.prefs.apply(Exclude,false);
        k.type("xy ");
        CHECK(k.text==L"as đ\U0001f600 xy ");
        e.prefs.apply(ForceV,false);
        e.prefs.backend=InputBackend::TSF;
        k.type("as");
        CHECK(k.text==L"as đ\U0001f600 xy as");
    } else if (test=="rules") {
        e.prefs.method=SK_VNI;
        e.reset();
        k.type("tie61ng ");
        CHECK(k.text==L"tiếng ");
        e.prefs.method=2;
        e.reset();
        k.type("w ");
        CHECK(k.text==L"tiếng w ");
    } else if (test=="restore") {
        k.type("as\x1b");
        CHECK(k.text==L"as" && !k.send(VK_ESCAPE));
        k.type(" bafc ");
        CHECK(k.text==L"as bafc ");
    } else if (test=="third_o") {
        // The o that takes the hat back is no letter, in any way out of the word.
        k.type("tooo toool rooof, dooors mooon xooongs cooosc morozov ");
        CHECK(k.text==L"too tool roof, doors moon xoóng coóc morozov ");
        k.text.clear();
        k.type("toool\bl toool\x1b");
        CHECK(k.text==L"tool toool");
        // What precedes a macro is measured on the screen: roof1, not rooof1.
        k.text.clear();
        e.reset();
        e.prefs.entries=std::make_shared<Macros>(Macros{{L"rooof1ba",L"ok"},{L"tooo1ba",L"ok"}});
        k.type("x rooof1ba tooo1ba ");
        CHECK(k.text==L"x ok ok ");
        k.text.clear();
        e.prefs.spelling=false;
        k.type("tooo rooof looool ");
        CHECK(k.text==L"too roof loôl ");
        k.text.clear();
        k.type("roooff mooons, dooorstep xooongs rooof\bcs rooof\x1b ");
        CHECK(k.text==L"roof moons, doorstep xoóng roóc rooof ");
        k.text.clear();
        k.type("x rooof1ba ");
        CHECK(k.text==L"x ok ");
    } else if (test=="restore_chord") {
        // Right Ctrl+Shift+Z restore must release VK_RCONTROL with KEYEVENTF_EXTENDEDKEY
        // before injecting VK_BACK and restore VK_RCONTROL (not left Ctrl) after.
        e.prefs.restoreKey=MAKEWORD('Z',HOTKEYF_CONTROL|HOTKEYF_SHIFT);
        k.type("tieengs");
        CHECK(k.text==L"tiếng");
        k.keys[VK_CONTROL]=k.keys[VK_RCONTROL]=k.keys[VK_SHIFT]=0x80;
        CHECK(k.send('Z'));
        k.applyBatch();
        CHECK(k.text==L"tieengs");
        CHECK(k.send('Z',LLKHF_UP));
        k.keys[VK_CONTROL]=k.keys[VK_RCONTROL]=k.keys[VK_SHIFT]=0;
        // Modifier-only Ctrl+Shift restore, applied while both keys still read as down
        // (WH_KEYBOARD_LL timing). Shift first: Ctrl is still held and must be pressed
        // again. Ctrl first: it must stay released.
        e.prefs.restoreKey=MAKEWORD(0,HOTKEYF_CONTROL|HOTKEYF_SHIFT);
        for (int first:{VK_SHIFT,VK_LCONTROL}) {
            k.text.clear();
            e.reset();
            k.type("as");
            CHECK(k.text==L"á");
            k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=k.keys[VK_SHIFT]=0x80;
            CHECK(!k.send(VK_SHIFT) && !e.batch.count);
            CHECK(!k.send(first,LLKHF_UP) && e.batch.count>0);
            k.applyBatch(0,0,/*releasing=*/first==VK_LCONTROL);
            CHECK(k.text==L"as");
            CHECK(!k.send(first==VK_SHIFT?VK_LCONTROL:VK_SHIFT,LLKHF_UP) && !e.batch.count);
            k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=k.keys[VK_SHIFT]=0;
        }
        // Nothing to delete, only a letter to add back. It must not arrive with Alt down.
        e.prefs.restoreKey=MAKEWORD(0,HOTKEYF_ALT|HOTKEYF_SHIFT);
        k.text.clear();
        e.reset();
        k.type("ass");
        CHECK(k.text==L"as");
        k.keys[VK_MENU]=k.keys[VK_LMENU]=k.keys[VK_SHIFT]=0x80;
        CHECK(!k.send(VK_SHIFT) && !k.send(VK_SHIFT,LLKHF_UP) && e.batch.count>0);
        k.applyBatch();
        CHECK(k.text==L"ass");
        k.keys[VK_MENU]=k.keys[VK_LMENU]=k.keys[VK_SHIFT]=0;
        e.reset();
        // Repaired word ended by an AltGr character (`bafc` + AltGr+E -> `@`):
        // AltGr must be released for VK_BACK, then restored BEFORE re-sending `E` so `@` survives.
        k.text.clear();
        e.reset();
        k.type("bafc");
        CHECK(k.text==L"bàc");
        k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=k.keys[VK_MENU]=k.keys[VK_RMENU]=0x80;
        CHECK(k.send('E') && e.batch.count>0);
        k.applyBatch('E',0,/*releasing=*/false);
        k.keys[VK_CONTROL]=k.keys[VK_LCONTROL]=k.keys[VK_MENU]=k.keys[VK_RMENU]=0;
        CHECK(k.text==L"bafc@");
    } else if (test=="ime") {
        WNDCLASSW wc{};
        wc.lpfnWndProc=imeProc;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=L"SKey.TestIME";
        CHECK(RegisterClassW(&wc));
        k.ime=CreateWindowW(wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,wc.hInstance,nullptr);
        CHECK(k.ime);
        k.type("a");
        CHECK(e.hasPending());
        SetWindowLongPtrW(k.ime,GWLP_USERDATA,1);
        CHECK(!k.send('S') && !e.batch.count && !e.hasPending());
        k.keys[VK_CONTROL]=k.keys[VK_SHIFT]=0x80;
        CHECK(!k.send(VK_SPACE) && !e.toggled && e.prefs.enabled);
        k.keys[VK_CONTROL]=k.keys[VK_SHIFT]=0;
        SetWindowLongPtrW(k.ime,GWLP_USERDATA,0);
        k.type("sas");
        CHECK(k.text==L"asá");
        CHECK(DestroyWindow(k.ime));
    } else if (test=="autocomplete") {
        auto edit=[&](const wchar_t *exe,bool enabled,bool suggestion) {
            e.prefs.autocomplete=enabled;
            e.focus(e.prefs,exe);
            k.text.clear();
            k.type("a");
            if (suggestion) k.selection=L"mazon.com";
            CHECK(k.send('S'));
            const auto &batch=e.batch;
            CHECK(batch.count==(suggestion?8u:4u));
            for (UINT i=0;i<batch.count;++i) {
                const auto &key=batch.events[i].ki;
                CHECK((key.wScan==0x202F)==(suggestion && i<2));
                CHECK((key.wVk==VK_BACK)==(i>=(suggestion?2u:0u) && i<batch.count-2));
            }
            k.applyBatch();
            CHECK(k.text==L"á" && k.selection.empty());
        };
        for (auto exe:{L"discord.exe",L"code.exe",L"windowsterminal.exe",L"notepad.exe"})
            edit(exe,true,false);
        edit(L"chrome.exe",false,false);
        edit(L"chrome.exe",true,true);
        edit(L"excel.exe",true,true);
        // Also works identically when no suggestion is selected.
        k.text.clear();
        e.reset();
        k.type("tieengs");
        CHECK(k.text==L"tiếng");
    } else if (test=="reopen") {
        // What the same keys give after a space that Backspace took away.
        auto gives=[&](const char *typed,const wchar_t *shown) {
            e.reset();
            k.text.clear();
            k.type(typed);
            if (k.text!=shown) std::fprintf(stderr,"%s: %ls\n",typed,k.text.c_str());
            CHECK(k.text==shown);
        };
        for (bool spelling:{true,false}) {
            e.prefs.spelling=spelling;
            e.prefs.entries=std::make_shared<Macros>();
            gives("vao \bf",L"vào");
            gives("tie \bengs cuar",L"tiếng của");
            gives("vao \b\bof",L"vào");
            gives("vaof \b\b\b\b\bx",L"x");
            gives("vao \b \bf",L"vào");
            // A key that cannot go on with the word starts the next one.
            gives("vao \bcuar",L"vaocủa");
            gives("hello \bs file \bs",L"hellos files");
            gives("vao f vao, \bf",L"vao f vao,f");
            gives("vao  \b\bf",L"vào");
            gives("vao  \bf",L"vao f");
            gives("xin chao\b\b\b\b\bf",L"xìn");
            gives("xin chao   \b\b\b\b\b\b\b\bf",L"xìn");
            gives("xin chao\b\b\b\bbanj \b\b\b\b\bf",L"xìn");
            gives("xin chao \b\b\b\b\b\b\b\bin \bf",L"xìn");
            gives("xin, chao\b\b\b\b\b\bf",L"xinf");
            gives("vao, \b\bf",L"vaof");
            // Eight closed words plus the active word. Closing the ninth evicts a.
            const auto eight="a b c d e g h i k"+std::string(16,'\b')+"s";
            const auto nine="a b c d e g h i k "+std::string(17,'\b')+"s";
            gives(eight.c_str(),L"á");
            gives(nine.c_str(),L"as");
            // The macro is vas, not the s typed after the space.
            e.prefs.entries=std::make_shared<Macros>(Macros{{L"vas",L"ok"},{L"s",L"no"}});
            gives("va \bs s ",L"ok no ");
            gives("va chao\b\b\b\b\bs ",L"ok ");
            gives("xin vas \b\b\b\bf",L"xinf");
            // Backspace blocked the current trigger. It did not erase the earlier word.
            gives("xin chao\b\b\b\b \b\bf",L"xìn");
        }
        e.prefs.spelling=true;
        // A committed English word deletes as displayed, even if a prefix composes.
        gives("xin task \b\b",L"xin tas");
        gives("xin task \b\b\b\b\b\bf",L"xìn");
        gives("xin bafc \b\b\b\b\b\bf",L"xìn");
        gives("bafc \bf",L"bafcf");
        gives("toool \bf",L"toolf");
        const auto overflow="xin "+std::string(33,'b')+" "+std::string(35,'\b')+"f";
        gives(overflow.c_str(),L"xinf");
        e.prefs.method=SK_VNI;
        gives("vao \b2 tie \b6ng1",L"vào tiếng");
        gives("xin chao\b\b\b\b\b2",L"xìn");
        e.prefs.method=SK_TELEX;
        const std::function<void()> moves[]={[&]{ e.mouse(WM_LBUTTONDOWN); },[&]{ k.send(VK_LEFT); },
            [&]{ e.focus(e.prefs,L"editor.exe"); },[&]{ k.send('A',LLKHF_INJECTED,1); }};
        for (const auto &move:moves) for (bool late:{true,false}) {
            e.reset();
            k.text.clear();
            k.type(late?"vao \b":"vao ");
            CHECK(e.hasPending());
            move();
            CHECK(!e.hasPending());
            k.type(late?"f":"\bf");
            CHECK(k.text==L"vaof");
        }
        // Backspace took the offered name here. The space is still in the cell.
        for (auto exe:{L"excel.exe",L"explorer.exe",L"searchhost.exe"}) {
            e.focus(e.prefs,exe);
            gives("vao  \b\bf xin chao\b\b\b\b\bf",L"vaof xinf");
            gives("nguyeenx ",L"nguyễn ");
            CHECK(!k.send(VK_BACK) && !k.send(VK_BACK,LLKHF_UP));
            k.type("sown");
            CHECK(k.text==L"nguyễn sơn");
        }
        e.focus(e.prefs,L"chrome.exe");
        e.prefs.autocomplete=true;
        gives("vao \bf",L"vào");
        // Where the caret is not known to be in a page, a whole word ends the way back.
        for (auto exe:{L"chrome.exe",L"msedge.exe",L"winword.exe"}) {
            e.focus(e.prefs,exe);
            gives("xin chao\b\b\b\b\bf",L"xinf");
            gives("xin task \b\b\b\b\b\bf",L"xinf");
            gives("xin chao\b\b\b\banh \bs",L"xin ánh");
        }
        // Firefox offers nothing behind a space.
        e.focus(e.prefs,L"firefox.exe");
        gives("xin chao\b\b\b\b\bf",L"xìn");
        e.focus(e.prefs,L"chrome.exe");
        // The first Backspace took the rest of a search. The caret is behind the space.
        for (bool spelling:{true,false}) {
            e.prefs.spelling=spelling;
            for (auto next:{"hays"," \bhays"}) {
                gives("xin chao",L"xin chao");
                k.selection=L" viet nam";
                k.type("\b\b\b\b\b");
                k.type(next);
                CHECK(k.text==L"xin háy");
            }
            // Adding n would move the tone in hòa. It still begins a new word.
            gives("hoaf chao",L"hòa chao");
            k.selection=L" ban";
            k.type("\b\b\b\b\bnay");
            CHECK(k.text==L"hòa nay");
        }
        e.prefs.resume=false;
        e.focus(e.prefs,L"editor.exe");
        gives("vao \bf",L"vaof");
    } else if (test=="suggestions") {
        // While the owner typed, Chrome named ten new entries of a list and the field
        // again after each, all in the window of the page. Chrome had just come to the front.
        Browser b(k);
        const std::string word="quye62n";
        for (size_t away=0;away<=word.size();++away) for (size_t back=away+1;back<=word.size()+1;++back) {
            b.fresh(SK_VNI,b.page);
            for (size_t i=0;i<=word.size();++i) {
                if (i==away) b.report(b.page);
                if (i==back) b.report(b.page);
                if (i<word.size()) k.type(std::string(1,word[i]).c_str());
            }
            b.gives(L"quyền");
            k.type(" vie65t");
            b.gives(L"quyền việt");
        }
        const std::string line="quye62n quye62n quye62n quye62n ";
        for (size_t first=0;first<8;++first) {
            b.fresh(SK_VNI,b.page);
            for (size_t i=0;i<line.size();++i) {
                if (i>=first && i<first+20) b.report(b.page);
                k.type(std::string(1,line[i]).c_str());
            }
            b.gives(L"quyền quyền quyền quyền ");
        }
    } else if (test=="address_bar") {
        Browser b(k);
        e.prefs.autocomplete=true;
        // Erases quyen and, unless a suggestion took the first Backspace, the space.
        const auto back=[&](uint8_t method,HWND wnd,const wchar_t *suggestion,const char *next,const wchar_t *shown) {
            b.fresh(method,wnd);
            k.type("ngo quyen");
            k.selection=suggestion;
            k.type("\b\b\b\b\b\b");
            k.type(next);
            b.gives(shown);
        };
        for (HWND wnd:{b.bar,HWND{}}) { // or not reported at all
            back(SK_TELEX,wnd,L" pho","si",L"ngo si");
            back(SK_TELEX,wnd,L" pho","s",L"ngo s");
            back(SK_TELEX,wnd,L" pho","ro",L"ngo ro");
            back(SK_TELEX,wnd,L" pho","xa",L"ngo xa");
            back(SK_TELEX,wnd,L" pho","nay",L"ngo nay");
            back(SK_VNI,wnd,L" pho","1",L"ngo 1");
        }
        back(SK_TELEX,b.page,L"","s",L"ngó");
        back(SK_TELEX,b.page,L"","n",L"ngon");
        back(SK_VNI,b.page,L"","1",L"ngó");
        for (HWND wnd:{b.bar,b.page}) {
            b.fresh(SK_TELEX,wnd);
            k.type("vao \bf"); // one deleted space gives the word back everywhere
            b.gives(L"vào");
        }
        // From the page to the address bar and back, as with Ctrl+L and a click.
        b.fresh(SK_TELEX,b.page);
        k.type("a");
        b.report(b.bar);
        k.type("s");
        b.gives(L"as");
        b.report(b.page);
        k.type("f");
        b.gives(L"asf");
    } else if (test=="barriers") {
        // Nothing else ends a word when focus moves inside one window.
        Browser b(k);
        const auto press=[&](std::initializer_list<int> held,UINT vk) {
            for (int mod:held) {
                k.keys[mod]=0x80;
                if (mod==VK_LCONTROL || mod==VK_RCONTROL) k.keys[VK_CONTROL]=0x80;
                if (mod==VK_LMENU) k.keys[VK_MENU]=0x80;
                if (mod==VK_LSHIFT) k.keys[VK_SHIFT]=0x80;
            }
            for (DWORD flags:{0u,static_cast<unsigned>(LLKHF_UP)}) {
                const KBDLLHOOKSTRUCT event{vk,MapVirtualKeyW(vk,MAPVK_VK_TO_VSC),flags,0,0};
                CHECK(!e.dispatch(event,k.keys,GetKeyboardLayout(0),nullptr) && !e.batch.count);
            }
            for (auto &state:k.keys) state=0;
        };
        std::vector<std::function<void()>> ends;
        for (auto button:{WM_LBUTTONDOWN,WM_RBUTTONDOWN,WM_MBUTTONDOWN,WM_XBUTTONDOWN})
            ends.push_back([&,button]{ e.mouse(button); });
        for (UINT vk:{VK_TAB,VK_RETURN,VK_LEFT,VK_RIGHT,VK_UP,VK_DOWN,VK_HOME,VK_END,VK_PRIOR,VK_NEXT,
                      VK_DELETE,VK_INSERT,VK_F3,VK_F6,VK_APPS,VK_BROWSER_BACK})
            ends.push_back([&,vk]{ press({},vk); });
        ends.push_back([&]{ press({VK_LSHIFT},VK_TAB); });
        for (UINT vk:std::initializer_list<UINT>{'L','A','V','Z','F','T','K',VK_TAB,VK_RETURN,VK_BACK,VK_END})
            for (int ctrl:{VK_LCONTROL,VK_RCONTROL}) ends.push_back([&,vk,ctrl]{ press({ctrl},vk); });
        for (UINT vk:std::initializer_list<UINT>{'D','F',VK_LEFT,VK_RETURN}) ends.push_back([&,vk]{ press({VK_LMENU},vk); });
        ends.push_back([&]{ press({VK_LWIN},'V'); });
        ends.push_back([&]{ k.send('A',LLKHF_INJECTED,1); });
        ends.push_back([&]{ b.report(b.bar); });
        ends.push_back([&]{ b.report(nullptr); });
        for (bool escape:{false,true}) for (const char *before:{"vao","vao ","vao \b","xin vao\b\b\b"})
            for (size_t i=0;i<ends.size();++i) {
                e.prefs.escape=escape;
                b.fresh(SK_TELEX,b.page);
                k.type(before);
                CHECK(e.hasPending());
                ends[i]();
                b.report(b.page);
                k.text=L"X"; // the next field
                k.type("f");
                if (k.text!=L"Xf") std::fprintf(stderr,"barrier %zu after '%s'\n",i,before);
                b.gives(L"Xf");
            }
        // Escape without a word to restore, or with that turned off.
        e.prefs.escape=false;
        b.fresh(SK_TELEX,b.page);
        k.type("vao");
        press({},VK_ESCAPE);
        k.text=L"X";
        k.type("f");
        b.gives(L"Xf");
    } else CHECK(false);
}
