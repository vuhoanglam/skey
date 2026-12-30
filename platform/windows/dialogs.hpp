#pragma once
#include "settings.hpp"
#include "resources.h"
#include "menu.hpp"
#include <commdlg.h>
#include <algorithm>
#include <functional>

namespace sk_win {
inline bool darkTheme(unsigned theme) { return theme==2 || (!theme && ui::systemDark()); }

inline std::wstring chordName(WORD chord) {
    if (!chord) return L"Không dùng";
    std::wstring text;
    auto append=[&](const std::wstring &s) {
        if (!text.empty()) text+=L" + ";
        text+=s;
    };
    if (HIBYTE(chord)&HOTKEYF_CONTROL) append(L"Ctrl");
    if (HIBYTE(chord)&HOTKEYF_ALT) append(L"Alt");
    if (HIBYTE(chord)&HOTKEYF_SHIFT) append(L"Shift");
    BYTE key=LOBYTE(chord);
    if (key==VK_SPACE) append(L"Space");
    else if (key==VK_ESCAPE) append(L"Esc");
    else if (key>=VK_F1 && key<=VK_F12) append(L"F"+std::to_wstring(key-VK_F1+1));
    else if (key) append(std::wstring(1,key));
    return text;
}

inline std::wstring openFile(HWND parent,bool app) {
    wchar_t file[2048]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize=sizeof(ofn);
    ofn.hwndOwner=parent;
    ofn.lpstrFilter=app ? L"Ứng dụng (*.exe)\0*.exe\0" :
        L"Văn bản (*.txt, *.tsv)\0*.txt;*.tsv\0Tất cả tệp\0*.*\0";
    ofn.lpstrFile=file;
    ofn.nMaxFile=2048;
    ofn.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_DONTADDTORECENT;
    return GetOpenFileNameW(&ofn) ? file : std::wstring{};
}

inline bool readText(const std::wstring &path,std::wstring &text) {
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok=GetFileType(file)==FILE_TYPE_DISK && GetFileSizeEx(file,&size) &&
            size.QuadPart>0 && size.QuadPart<=2*macro_limit;
    DWORD length=ok?size.LowPart:0, n=0;
    std::vector<unsigned char> bytes(length);
    if (ok) ok=ReadFile(file,bytes.data(),length,&n,nullptr) && n==length;
    CloseHandle(file);
    if (!ok) return false;
    if (n>=2 && ((bytes[0]==255 && bytes[1]==254) || (bytes[0]==254 && bytes[1]==255))) {
        if ((n%2)!=0) return false;
        const DWORD high=bytes[0]==255?1:0;
        text.clear();
        for (DWORD i=2;i<n;i+=2)
            text+=static_cast<wchar_t>((bytes[i+high]<<8)|bytes[i+1-high]);
    } else {
        text.resize(n);
        int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,
            reinterpret_cast<const char *>(bytes.data()),n,text.data(),n);
        if (!count) return false;
        text.resize(count);
    }
    return text.find(L'\0')==std::wstring::npos;
}

// Publish only a complete export. Existing files survive a failed write.
inline bool writeText(const std::wstring &path,const std::wstring &text) {
    const auto count=static_cast<int>(text.size());
    auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),count,nullptr,0,nullptr,nullptr);
    if (!n) return false;
    std::vector<char> data(static_cast<size_t>(n));
    if (WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),count,data.data(),n,
                            nullptr,nullptr)!=n) return false;
    auto pending=path+L".skey.tmp";
    HANDLE file=CreateFileW(pending.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    DWORD length=static_cast<DWORD>(data.size()),written=0;
    bool ok=WriteFile(file,data.data(),length,&written,nullptr) && written==length && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok && MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(pending.c_str());
    return false;
}

// A dialog with owner-drawn controls, either a caption-less window or a page
// of the settings window. Children repaint the pixels of paint() below them,
// so every face can stay translucent.
struct Dialog {
    struct Field {
        int id,x,y,w,h;
        const wchar_t *label;
        DWORD style=BS_OWNERDRAW;
        bool input() const { return id==I_NAME || id==I_VALUE; }
        bool native() const { return input() || id==I_LIST; }
    };
    std::vector<Field> fields{};
    ui::Palette p{};
    HWND wnd=nullptr;
    HFONT font=nullptr;
    UINT dpi=96;
    int hover=0;
    bool dark;
    explicit Dialog(bool darkMode) : dark(darkMode) {}
    Dialog(const Dialog &)=delete;
    Dialog &operator=(const Dialog &)=delete;
    virtual ~Dialog() { if (font) DeleteObject(font); }

    virtual int span() const=0;
    virtual int height() const=0;
    virtual void layout()=0;
    // Return false after choosing the initial focus.
    virtual bool init(HWND) { return true; }
    virtual void paint(HWND w,ui::Paint &c) const=0;
    // Draw a control that is not a plain button.
    virtual bool face(const Field &,const DRAWITEMSTRUCT &,ui::Paint &) const { return false; }
    virtual bool handle(HWND w,int id,int event)=0;
    virtual bool message(HWND,UINT,WPARAM) { return false; }
    virtual bool caption(int x,int y) const { return y<58 && x<span()-56; }
    virtual bool control(HWND,UINT,WPARAM) { return false; }

    int px(int n) const { return MulDiv(n,static_cast<int>(dpi),96); }
    float zoom() const { return float(dpi)/96.f; }
    INT_PTR run(HWND parent) {
        return DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(D_PANEL),GetAncestor(parent,GA_ROOT),proc,
                               reinterpret_cast<LPARAM>(this));
    }
    virtual void theme(HWND w) {
        p=ui::dress(w,dark);
        ui::repaint(w);
    }
    // Centred on the owner, or where a change of monitor suggests.
    virtual void position(HWND w,const RECT *suggested=nullptr) {
        place(w,suggested,GetWindow(w,GW_OWNER));
    }
    void place(HWND w,const RECT *suggested,HWND owner) {
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        POINT cursor{};
        if (!owner) GetCursorPos(&cursor);
        GetMonitorInfoW(suggested?MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST):
                        owner?MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST):
                              MonitorFromPoint(cursor,MONITOR_DEFAULTTONEAREST),&info);
        const RECT work=info.rcWork;
        dpi=ui::fitted(dpi,work,span(),height());
        RECT anchor=work;
        if (owner && IsWindowVisible(owner) && !IsIconic(owner)) GetWindowRect(owner,&anchor);
        int x=suggested?suggested->left:(anchor.left+anchor.right-px(span()))/2;
        int y=suggested?suggested->top:(anchor.top+anchor.bottom-px(height()))/2;
        x=std::max<int>(work.left,std::min<int>(x,work.right-px(span())));
        y=std::max<int>(work.top,std::min<int>(y,work.bottom-px(height())));
        SetWindowPos(w,nullptr,x,y,px(span()),px(height()),SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        arrange(w);
    }
    void arrange(HWND w) {
        HFONT next=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        for (auto &f:fields) {
            HWND child=GetDlgItem(w,f.id);
            const int dx=f.input()?12:0,dy=f.input()?8:0;
            // Round each list row once so fractional DPI never clips the last one.
            const int h=f.id==I_LIST?f.h/34*px(34):px(f.y+f.h-dy)-px(f.y+dy);
            MoveWindow(child,px(f.x+dx),px(f.y+dy),px(f.x+f.w-dx)-px(f.x+dx),h,FALSE);
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(next),FALSE);
            if (f.id==I_LIST) SendMessageW(child,LB_SETITEMHEIGHT,0,px(34));
        }
        if (font) DeleteObject(font);
        font=next;
        theme(w);
    }
    bool create(HWND w) {
        wnd=w;
        SetDialogDpiChangeBehavior(w,DDC_DISABLE_ALL,DDC_DISABLE_ALL);
        dpi=GetDpiForWindow(w);
        layout();
        for (auto &f:fields) {
            auto cls=f.input()?L"Edit":f.id==I_LIST?L"ListBox":L"Button";
            // GDI leaves alpha undefined. A layered child is always opaque.
            HWND child=CreateWindowExW(f.native()?WS_EX_LAYERED:0,cls,f.input()?L"":f.label,
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|f.style,0,0,0,0,w,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(f.id)),GetModuleHandleW(nullptr),nullptr);
            if (!child || !SetWindowSubclass(child,subclass,f.id,reinterpret_cast<DWORD_PTR>(this))) {
                EndDialog(w,-1);
                return true;
            }
            if (f.native()) SetLayeredWindowAttributes(child,0,255,LWA_ALPHA);
        }
        position(w);
        return init(w);
    }
    void draw(HWND w,const DRAWITEMSTRUCT &item) const {
        const int id=static_cast<int>(item.CtlID);
        for (auto &f:fields) if (f.id==id) {
            ui::overlaid(item.hwndItem,item.hDC,item.rcItem,zoom(),[&](ui::Paint &c) { paint(w,c); },
                         [&](ui::Paint &c) {
                const bool down=(item.itemState&ODS_SELECTED)!=0;
                const bool disabled=(item.itemState&ODS_DISABLED)!=0;
                const bool hot=!disabled && (hover==id || down);
                const bool primary=!disabled && id==(GetDlgItem(w,I_SAVE)?I_SAVE:IDOK);
                int radius=9;
                if (id==I_CLOSE) {
                    radius=8;
                    if (hot) c.box(2,2,36,36,radius,0xffc42b1c);
                    c.symbol(ui::Glyph::Close,20,20,11,hot?0xffffffff:p.ink);
                } else if (!face(f,item,c))
                    c.push(f.w,f.h,f.label,p,hot,!disabled,primary,id==I_DELETE);
                if ((item.itemState&(ODS_FOCUS|ODS_NOFOCUSRECT))==ODS_FOCUS && !f.native())
                    c.focus(1,1,f.w-2,f.h-(f.h==36?4:2),radius,primary?p.amber:p.ink);
            });
            return;
        }
    }
    // Opaque wells behind the native controls, lit while they have the focus.
    void wells(HWND w,ui::Paint &c) const {
        for (auto &f:fields) if (f.input()) {
            c.box(f.x,f.y,f.w,f.h,9,p.field);
            if (GetFocus()==GetDlgItem(w,f.id)) c.focus(f.x,f.y,f.w,f.h,9,p.muted);
        }
    }
    static LRESULT CALLBACK subclass(HWND child,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto &d=*reinterpret_cast<Dialog *>(data);
        const bool native=id==I_LIST || id==I_VALUE || id==I_NAME;
        if (msg==WM_NCDESTROY) RemoveWindowSubclass(child,subclass,id);
        if (msg==WM_SETFOCUS || msg==WM_KILLFOCUS) InvalidateRect(GetParent(child),nullptr,FALSE);
        if (d.control(child,msg,wp)) return 0;
        if (native) {
            if (msg==WM_CONTEXTMENU && id!=I_LIST) {
                ui::editMenu(child,lp,d.dark,d.dpi);
                return 0;
            }
        } else {
            if (msg==WM_ERASEBKGND) return TRUE;
            // Owner-drawn buttons don't advertise a default push-button style.
            if (msg==WM_GETDLGCODE && wp==VK_RETURN) return DLGC_WANTMESSAGE;
            if (msg==WM_KEYDOWN && wp==VK_RETURN) {
                SendMessageW(child,BM_CLICK,0,0);
                return 0;
            }
            if (msg==WM_MOUSEMOVE && d.hover!=static_cast<int>(id)) {
                d.hover=static_cast<int>(id);
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,child,0};
                TrackMouseEvent(&track);
                InvalidateRect(child,nullptr,FALSE);
            }
            if (msg==WM_MOUSELEAVE) {
                if (d.hover==static_cast<int>(id)) d.hover=0;
                InvalidateRect(child,nullptr,FALSE);
            }
        }
        return DefSubclassProc(child,msg,wp,lp);
    }
    static INT_PTR CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==WM_INITDIALOG) {
            SetWindowLongPtrW(w,DWLP_USER,lp);
            return reinterpret_cast<Dialog *>(lp)->create(w);
        }
        auto *d=reinterpret_cast<Dialog *>(GetWindowLongPtrW(w,DWLP_USER));
        if (msg==WM_NCCALCSIZE) {
            SetWindowLongPtrW(w,DWLP_MSGRESULT,0);
            return TRUE;
        }
        if (msg==WM_NCACTIVATE) { // keep the live material while a menu or picker is up
            SetWindowLongPtrW(w,DWLP_MSGRESULT,DefWindowProcW(w,msg,TRUE,lp));
            return TRUE;
        }
        if (!d) return FALSE;
        switch (msg) {
        case WM_NCHITTEST: {
            POINT pt{static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};
            ScreenToClient(w,&pt);
            const int x=MulDiv(pt.x,96,static_cast<int>(d->dpi)),y=MulDiv(pt.y,96,static_cast<int>(d->dpi));
            SetWindowLongPtrW(w,DWLP_MSGRESULT,d->caption(x,y)?HTCAPTION:HTCLIENT);
            return TRUE;
        }
        case WM_WINDOWPOSCHANGED: ui::revealed(w,lp); return FALSE;
        case WM_ERASEBKGND: return TRUE;
        case WM_PRINTCLIENT: case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):reinterpret_cast<HDC>(wp);
            RECT area{};
            GetClientRect(w,&area);
            ui::buffered(dc,area,d->zoom(),[&](ui::Paint &c){ d->paint(w,c); });
            if (msg==WM_PAINT) EndPaint(w,&ps);
            return TRUE;
        }
        case WM_DRAWITEM:
            d->draw(w,*reinterpret_cast<DRAWITEMSTRUCT *>(lp));
            return TRUE;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            HDC dc=reinterpret_cast<HDC>(wp);
            const auto background=ui::flat(d->p.field,d->p.field);
            SetTextColor(dc,ui::flat(d->p.ink,d->p.field));
            SetBkColor(dc,background);
            SetDCBrushColor(dc,background);
            return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
        }
        case WM_DPICHANGED:
            d->dpi=HIWORD(wp);
            d->position(w,reinterpret_cast<RECT *>(lp));
            return TRUE;
        case WM_NCDESTROY:
            SetWindowLongPtrW(w,DWLP_USER,0);
            return FALSE;
        case WM_SETTINGCHANGE:
            d->dark=darkTheme(Preferences::read().theme);
            d->theme(w);
            return FALSE;
        case WM_COMMAND: return d->handle(w,LOWORD(wp),HIWORD(wp));
        default: return d->message(w,msg,wp);
        }
    }
};

// The app's MessageBoxW: a plain message, a warning, or a question whose
// button names the action. A careful question starts on the way out.
struct Notice : Dialog {
    enum Tone { Info,Warning,Question,Careful };
    const std::wstring &body;
    Tone tone;
    const wchar_t *action;
    int lines=20;
    Notice(const std::wstring &text,Tone kind,const wchar_t *verb=L"OK")
        : Dialog(darkTheme(Preferences::read().theme)), body(text), tone(kind), action(verb) {}
    int span() const override { return 368; }
    int height() const override { return 54+lines+76; }
    void layout() override {
        int wide=96;
        if (ui::ensureGdiPlus()) {
            ui::Bitmap scratch(1,1,PixelFormat32bppPARGB);
            ui::Paint c(scratch,1);
            lines=std::max<int>(20,c.measure(body.c_str(),14,false,span()-48).cy);
            wide=std::max<int>(wide,c.measure(action,14,true).cx+36);
        }
        const int foot=height()-56;
        if (tone>=Question) fields.push_back({IDCANCEL,span()-24-wide-10-96,foot,96,36,L"Hủy"});
        fields.push_back({IDOK,span()-24-wide,foot,wide,36,action});
        fields.push_back({I_CLOSE,span()-54,10,40,40,L"Đóng"});
    }
    bool init(HWND w) override {
        SetWindowTextW(w,(L"SKey · "+body).c_str()); // announced by screen readers
        if (tone==Warning) MessageBeep(MB_ICONWARNING);
        SetFocus(GetDlgItem(w,tone==Careful?IDCANCEL:IDOK));
        return false;
    }
    void paint(HWND,ui::Paint &c) const override {
        c.canvas(span(),height(),p);
        if (tone==Warning) c.symbol(ui::Glyph::Alert,33,30,18,p.amber);
        else c.logo(24,20,20);
        c.text(L"SKey",54,10,200,40,15,p.ink,true);
        c.text(body.c_str(),24,54,span()-48,lines+4,14,p.ink,false,ui::StringAlignmentNear,true);
    }
    bool handle(HWND w,int id,int) override {
        if (id!=IDOK && id!=IDCANCEL && id!=I_CLOSE) return false;
        EndDialog(w,id==IDOK?IDOK:IDCANCEL);
        return true;
    }
};
inline void inform(HWND parent,const std::wstring &text) { Notice(text,Notice::Info).run(parent); }
inline void warn(HWND parent,const std::wstring &text) { Notice(text,Notice::Warning).run(parent); }
inline bool ask(HWND parent,const std::wstring &text,const wchar_t *action,bool careful=false) {
    return Notice(text,careful?Notice::Careful:Notice::Question,action).run(parent)==IDOK;
}

// A page of the settings window that edits a table.
enum class Panel { Apps, Macros };
struct SettingsPanel : Dialog {
    static constexpr int width=578,tall=494;
    static constexpr int listRows=9;
    Panel panel;
    Preferences prefs; // the app's own copy may lack the macro table
    std::wstring current;
    std::function<void(ui::Paint &)> behind;
    std::wstring selected;
    struct Row { std::wstring name,detail; };
    std::vector<Row> rows;
    int sliding=0,wheel=0;
    DWORD started=0;
    Rule choice=Automatic;
    SettingsPanel(Panel kind,std::wstring app,bool darkMode,std::function<void(ui::Paint &)> scene)
        : Dialog(darkMode), panel(kind), prefs(Preferences::read(kind==Panel::Macros)),
          current(std::move(app)), behind(std::move(scene)) {}
    static bool pill(int id) { return id==I_ENABLE || id==I_OFF; }
    bool macroPage() const { return panel==Panel::Macros; }
    int span() const override { return width; }
    int height() const override { return tall; }
    bool caption(int,int) const override { return false; }
    // The settings window owns the material, the scale and the place.
    void theme(HWND w) override { ui::repaint(w); }
    void position(HWND w,const RECT *) override { arrange(w); }
    void sync(const ui::Palette &colours,bool darkMode) {
        p=colours;
        dark=darkMode;
        prefs=Preferences::read(macroPage());
        ui::repaint(wnd);
    }
    void layout() override {
        fields={
            {I_ENABLE,28,4,522,44,macroPage()?L"Bật gõ tắt":L"Nhớ Việt / Anh theo ứng dụng"},
            {I_OFF,28,48,522,44,macroPage()?L"Cả khi tắt tiếng Việt":L"Tạm ngừng gõ và gõ tắt trong game"},
            {I_LIST,26,114,248,34*listRows,L"",LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT},
            {I_NAME,294,132,264,36,macroPage()?L"Viết tắt":L"Tệp .exe",ES_AUTOHSCROLL|(macroPage()?ES_LOWERCASE:0u)}
        };
        if (macroPage()) {
            fields.push_back({I_VALUE,294,202,264,152,L"Thay bằng",ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN});
            fields.push_back({I_NEW,294,366,80,36,L"Mới"});
        } else
            for (int i=0;i<4;++i) fields.push_back({I_RULE+i,294,202+38*i,264,38,rules[i]});
        fields.push_back({I_DELETE,384,366,80,36,L"Xóa"});
        fields.push_back({I_SAVE,474,366,84,36,L"Lưu"});
        if (macroPage()) {
            fields.push_back({I_IMPORT,20,438,125,36,L"Nhập…"});
            fields.push_back({I_EXPORT,155,438,125,36,L"Xuất…"});
        } else {
            fields.push_back({I_IMPORT,20,438,104,36,L"Chọn tệp…"});
            fields.push_back({I_CURRENT,134,438,146,36,L"Ứng dụng vừa dùng"});
        }
    }
    std::wstring note() const {
        if (macroPage() && !prefs.macrosOK) return L"Không đọc được bảng gõ tắt. Không thể lưu thay đổi.";
        return macroPage()?L"Nhấn phím cách để bung từ viết tắt.":L"Quy tắc ở đây được ưu tiên hơn.";
    }
    void paint(HWND w,ui::Paint &c) const override {
        behind(c);
        const ui::Ink tone=macroPage() && !prefs.macrosOK?p.amber:p.muted;
        c.box(20,4,538,88,14,p.card);
        c.divider(36,48,506,p.line);
        c.box(20,108,260,34*listRows+12,14,p.field);
        if (GetFocus()==GetDlgItem(w,I_LIST)) c.focus(20,108,260,34*listRows+12,14,p.muted);
        for (auto &f:fields) if (f.input()) c.text(f.label,296,f.y-28,240,26,13,p.muted);
        if (!macroPage()) c.text(L"Quy tắc",296,174,240,26,13,p.muted);
        c.text(note().c_str(),296,408,262,40,13,tone,false,ui::StringAlignmentNear,true);
        wells(w,c);
    }
    bool face(const Field &f,const DRAWITEMSTRUCT &item,ui::Paint &c) const override {
        const bool down=(item.itemState&ODS_SELECTED)!=0;
        const bool hot=hover==f.id || down;
        if (f.id==I_LIST) {
            if (item.itemID>=rows.size()) return true;
            const auto &row=rows[item.itemID];
            const int split=macroPage()?84:132;
            if (down) c.box(0,1,248,32,8,p.raised);
            c.text(row.name.c_str(),12,0,split-8,34,14,p.ink,down);
            c.text(row.detail.c_str(),12+split,0,228-split,34,14,p.muted);
            return true;
        }
        if (pill(f.id)) {
            const bool on=f.id==I_ENABLE?(macroPage()?prefs.macros:prefs.remember):
                                         (macroPage()?prefs.macrosOff:prefs.games);
            c.text(f.label,8,0,440,44,14,p.ink);
            c.toggle(474,11,p,on,hot,f.id==sliding?GetTickCount()-started:ui::slideDuration);
            return true;
        }
        if (f.id<I_RULE) return false;
        const int index=f.id-I_RULE;
        const bool on=index==static_cast<int>(choice);
        c.box(0,-38*index,264,152,11,p.well);
        if (on) c.raised(3,3,258,32,8,p,p.raised);
        c.text(f.label,14,0,240,38,14,on || hot?p.ink:p.muted,on);
        return true;
    }
    bool control(HWND child,UINT msg,WPARAM wp) override {
        const int id=GetDlgCtrlID(child);
        if (id==I_NAME && wp==VK_RETURN && (msg==WM_KEYDOWN || msg==WM_CHAR)) {
            if (msg==WM_KEYDOWN) SendMessageW(GetDlgItem(wnd,I_SAVE),BM_CLICK,0,0);
            return true;
        }
        if (id!=I_LIST && id!=I_VALUE) return false;
        if (msg==WM_MOUSEWHEEL) {
            wheel+=GET_WHEEL_DELTA_WPARAM(wp);
            const int lines=-3*(wheel/WHEEL_DELTA);
            wheel%=WHEEL_DELTA;
            if (id==I_VALUE) SendMessageW(child,EM_LINESCROLL,0,lines);
            else {
                int top=static_cast<int>(SendMessageW(child,LB_GETTOPINDEX,0,0));
                top=std::max(0,std::min(top+lines,static_cast<int>(rows.size())-listRows));
                SendMessageW(child,LB_SETTOPINDEX,top,0);
            }
            return true;
        }
        if (id!=I_LIST || !rows.empty() || (msg!=WM_PAINT && msg!=WM_PRINTCLIENT)) return false;
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(child,&ps):reinterpret_cast<HDC>(wp);
        RECT area{};
        GetClientRect(child,&area);
        ui::buffered(dc,area,zoom(),[&](ui::Paint &c) {
            c.g.Clear(ui::Color(p.field));
            c.text(macroPage()?L"Chưa có mục gõ tắt nào":L"Chưa có quy tắc nào",
                   0,0,248,34*listRows,14,p.muted,false,ui::StringAlignmentCenter);
        });
        if (msg==WM_PAINT) EndPaint(child,&ps);
        return true;
    }
    bool message(HWND w,UINT msg,WPARAM wp) override {
        if (msg!=WM_TIMER || wp!=1 || !sliding) return false;
        InvalidateRect(GetDlgItem(w,sliding),nullptr,FALSE);
        if (GetTickCount()-started>=ui::slideDuration) {
            KillTimer(w,1);
            sliding=0;
        }
        return true;
    }
    void choose(HWND w,Rule rule) {
        choice=rule;
        for (int i=0;i<4;++i) InvalidateRect(GetDlgItem(w,I_RULE+i),nullptr,FALSE);
    }
    void load(HWND w) {
        rows.clear();
        SendDlgItemMessageW(w,I_LIST,LB_RESETCONTENT,0,0);
        auto add=[&](const std::wstring &name,const std::wstring &detail) {
            auto caption=name+L"  "+detail;
            if (SendDlgItemMessageW(w,I_LIST,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(caption.c_str()))>=0)
                rows.push_back({name,detail});
        };
        if (macroPage()) {
            for (const auto &m:*prefs.entries) add(m.first,m.second.substr(0,m.second.find_first_of(L"\r\n")));
        } else {
            HKEY key=nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER,profiles_key,0,KEY_QUERY_VALUE,&key)==ERROR_SUCCESS) {
                for (DWORD i=0;;++i) {
                    wchar_t exe[256]{};
                    DWORD n=256,rule=0,bytes=sizeof(rule),type=0;
                    auto result=RegEnumValueW(key,i,exe,&n,nullptr,&type,reinterpret_cast<BYTE *>(&rule),&bytes);
                    if (result==ERROR_MORE_DATA) continue;
                    if (result!=ERROR_SUCCESS) break;
                    if (type==REG_DWORD && rule<=RememberE)
                        add(exe,rule==RememberV?L"Đã nhớ · Việt":rule==RememberE?L"Đã nhớ · Anh":rules[rule]);
                }
                RegCloseKey(key);
            }
        }
        selected.clear();
        InvalidateRect(GetDlgItem(w,I_LIST),nullptr,TRUE);
        InvalidateRect(GetDlgItem(w,I_ENABLE),nullptr,FALSE);
        InvalidateRect(GetDlgItem(w,I_OFF),nullptr,FALSE);
        SetDlgItemTextW(w,I_NAME,L"");
        if (macroPage()) {
            SetDlgItemTextW(w,I_VALUE,L"");
            EnableWindow(GetDlgItem(w,I_EXPORT),!prefs.entries->empty());
        }
        else choose(w,Automatic);
        EnableWindow(GetDlgItem(w,I_DELETE),FALSE);
    }
    static inline constexpr const wchar_t *rules[]={L"Theo mặc định",L"Luôn Việt",L"Luôn Anh",L"Loại trừ"};
    bool init(HWND w) override {
        if (macroPage()) {
            if (!prefs.macrosOK)
                for (int id : {I_IMPORT,I_SAVE,I_DELETE}) EnableWindow(GetDlgItem(w,id),FALSE);
            SendDlgItemMessageW(w,I_VALUE,EM_LIMITTEXT,2048,0);
        } else {
            EnableWindow(GetDlgItem(w,I_CURRENT),!current.empty());
        }
        SendDlgItemMessageW(w,I_NAME,EM_LIMITTEXT,macroPage()?SK_CAPACITY:255,0);
        load(w);
        return false;
    }
    void select(HWND w,const std::wstring &name) {
        selected=name;
        SetDlgItemTextW(w,I_NAME,name.c_str());
        bool found=false;
        if (macroPage()) {
            auto item=prefs.entries->find(name);
            found=item!=prefs.entries->end();
            std::wstring body;
            if (found) for (auto c:item->second) {
                if (c==L'\n' && (body.empty() || body.back()!=L'\r')) body+=L'\r';
                body+=c;
            }
            SetDlgItemTextW(w,I_VALUE,body.c_str());
        } else {
            auto rule=ruleFor(name);
            choose(w,rule<=Exclude?rule:Automatic);
            found=rule!=Automatic;
        }
        EnableWindow(GetDlgItem(w,I_DELETE),found);
    }
    void exportFile(HWND w) const {
        wchar_t path[2048]=L"SKey-macros.txt";
        OPENFILENAMEW ofn{};
        ofn.lStructSize=sizeof(ofn);
        ofn.hwndOwner=w;
        ofn.lpstrFilter=L"Văn bản (*.txt)\0*.txt\0";
        ofn.lpstrDefExt=L"txt";
        ofn.lpstrFile=path;
        ofn.nMaxFile=2048;
        ofn.Flags=OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_DONTADDTORECENT;
        if (GetSaveFileNameW(&ofn) && !writeText(path,exportMacros(*prefs.entries)))
            warn(w,L"Không ghi được tệp. Kiểm tra thư mục hoặc chọn tên khác.");
    }
    void importFile(HWND w) {
        auto path=openFile(w,!macroPage());
        if (path.empty()) return;
        if (!macroPage()) { select(w,baseName(path)); return; }
        Macros staged;
        size_t line=0;
        std::wstring text;
        if (!readText(path,text)) {
            warn(w,L"Chọn tệp UTF-8 hoặc UTF-16 có BOM, tối đa 2 MiB."); return;
        }
        if (!parseMacros(text,staged,line)) {
            warn(w,L"Kiểm tra dòng "+std::to_wstring(line)+L". Ví dụ   vn:Việt Nam"); return;
        }
        auto prompt=L"Nhập "+std::to_wstring(staged.size())+
            L" mục? Các từ viết tắt trùng sẽ được thay thế.";
        if (!ask(w,prompt,L"Nhập",true)) return;
        auto merged=*prefs.entries;
        for (auto &item:staged) merged[item.first]=std::move(item.second);
        if (!prefs.replaceMacros(std::move(merged))) { warn(w,L"Không lưu được bảng gõ tắt. Giới hạn 4.096 mục và 1 MiB."); return; }
        load(w);
    }
    void edit(HWND w,bool erase) {
        wchar_t raw[256]{};
        GetDlgItemTextW(w,I_NAME,raw,256);
        auto name=lowercase(trim(raw));
        if (erase && (selected.empty() || selected!=name)) {
            warn(w,L"Chọn lại mục cần xóa."); return;
        }
        if (erase && !ask(w,L"Xóa “"+name+L"”?",L"Xóa",true)) return;
        if (macroPage()) {
            wchar_t rawValue[2049]{};
            GetDlgItemTextW(w,I_VALUE,rawValue,2049);
            std::wstring value;
            for (const wchar_t *c=rawValue;*c;++c) if (*c!=L'\r') value+=*c;
            if (!erase && !validMacro(name,value)) {
                warn(w,L"Dùng 1–32 chữ cái A–Z hoặc số. Nội dung dài tối đa 1.024 ký tự UTF-16.");
                return;
            }
            auto entries=*prefs.entries;
            if (selected!=name && entries.count(name) &&
                !ask(w,L"Thay thế từ viết tắt đã có?",L"Thay thế",true)) return;
            if (!selected.empty()) entries.erase(selected);
            if (!erase) entries[name]=value;
            if (!prefs.replaceMacros(std::move(entries))) { warn(w,L"Không lưu được bảng gõ tắt. Giới hạn 4.096 mục và 1 MiB."); return; }
        } else {
            if (name.size()<=4 || name.substr(name.size()-4)!=L".exe" ||
                name.find_first_of(L"\\/:?*")!=std::wstring::npos) {
                warn(w,L"Nhập tên ứng dụng, ví dụ Code.exe."); return;
            }
            const auto rule=erase?Automatic:choice;
            if (rule>Exclude || !saveRule(name,rule)) { warn(w,L"Không lưu được quy tắc."); return; }
        }
        load(w);
    }
    bool handle(HWND w,int id,int event) override {
        if (id==I_LIST && event==LBN_SELCHANGE) {
            auto index=static_cast<size_t>(SendDlgItemMessageW(w,I_LIST,LB_GETCURSEL,0,0));
            if (index<rows.size()) select(w,rows[index].name);
            return true;
        }
        if (event!=BN_CLICKED) return false;
        if (id>=I_RULE && id<I_RULE+4) {
            choose(w,static_cast<Rule>(id-I_RULE));
            return true;
        }
        switch (id) {
        case I_ENABLE: case I_OFF: {
            prefs=Preferences::read(macroPage());
            bool &setting=macroPage()?(id==I_ENABLE?prefs.macros:prefs.macrosOff):
                                       (id==I_ENABLE?prefs.remember:prefs.games);
            setting=!setting;
            if (!prefs.save()) {
                setting=!setting;
                warn(w,L"Không lưu được tùy chọn.");
            } else {
                BOOL motion=FALSE;
                if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0) &&
                    motion && SetTimer(w,1,15,nullptr)) {
                    if (sliding) InvalidateRect(GetDlgItem(w,sliding),nullptr,FALSE);
                    sliding=id;
                    started=GetTickCount();
                }
            }
            InvalidateRect(GetDlgItem(w,id),nullptr,FALSE);
            break;
        }
        case I_SAVE: case I_DELETE: edit(w,id==I_DELETE); break;
        case I_CURRENT: select(w,current); break;
        case I_NEW: load(w); SetFocus(GetDlgItem(w,I_NAME)); break;
        case I_IMPORT: importFile(w); break;
        case I_EXPORT: exportFile(w); break;
        default: return false;
        }
        return true;
    }
};
}
