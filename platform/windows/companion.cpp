// SKey desktop companion.
#include "hook.hpp"
#include "dialogs.hpp"
#include "tray.hpp"
#include "splash.hpp"
#include "key.hpp"
#include <commctrl.h>
#include <windowsx.h>
#include <shellapi.h>
#include <wtsapi32.h>
#include <algorithm>
#include <string>

namespace {
using namespace ui;
using namespace sk_win;
constexpr wchar_t version[]=L"0.6.3";
// The sidebar ends at side, pages start below strip and cards at inset.
constexpr int width=794,height=560,side=216,strip=60;
constexpr int inset=side+20,cardWidth=width-20-inset;
// Shortcuts and tone marks, then the switches in two columns.
constexpr int rowsTop=172,rowHeight=44,switchTop=rowsTop+3*rowHeight+12,column=cardWidth/2;
// Everyday settings share the first page. Only what needs a table or room to
// type has a page of its own.
enum Page { MainPage, MacrosPage, AppsPage, PreviewPage, AboutPage, AnyPage };
constexpr struct { const wchar_t *name; Glyph icon; } pages[]={
    {L"Bảng điều khiển",Glyph::Keys}, {L"Gõ tắt",Glyph::Flash}, {L"Ứng dụng",Glyph::Apps},
    {L"Gõ thử",Glyph::Write}, {L"Giới thiệu",Glyph::Info}
};
constexpr DWORD windowStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                              WS_MINIMIZEBOX | WS_CLIPCHILDREN;
// The sidebar takes the first controls, one per page. The rest follow the eye,
// which is also their tab order.
enum Control {
    SystemTheme=AnyPage, LightTheme, DarkTheme,
    TypeVietnamese, TypeEnglish, HookMode, TsfMode,
    TelexMethod, VniMethod, SimpleOneMethod, SimpleTwoMethod,
    ChordButton, RestoreButton, Traditional, Modern,
    SpellingSwitch, InitialsSwitch, FreeSwitch, MacroSwitch, SuggestSwitch, ResumeSwitch,
    RememberSwitch, GamesSwitch, StartupSwitch, AdminSwitch,
    Sample, Clear, AuthorButton, UpdateSwitch, CheckButton, ReleaseButton,
    UpdateButton, Minimize, ClosePanel, Count
};
enum Command {
    OpenPage=100, System=OpenPage+AnyPage, Light, Dark,
    SetTelex, SetVni, SimpleOne, SimpleTwo, Spelling,
    FreeTone, FJWZ, Suggest, Resume, CheckUpdate, OpenReleases, OpenAuthor,
    ToggleHere, Quit, UseTSF, UseHook, AutoUpdate, InstallUpdate, StartWindows, RunAdmin,
    ToggleMacros, ToggleRemember, ToggleGames, ToggleTheme, Vietnamese, English, AppRule
};
constexpr const wchar_t *appModes[]={L"Theo mặc định",L"Luôn Việt",L"Luôn Anh",L"Loại trừ"};
struct Placement {
    int x,y,w,h;
    const wchar_t *name;
    int command=0;
    Page page=AnyPage;
};
constexpr Placement layout[Count] = {
    {10,72,196,36,pages[0].name}, {10,112,196,36,pages[1].name}, {10,152,196,36,pages[2].name},
    {10,192,196,36,pages[3].name}, {10,232,196,36,pages[4].name},
    {14,508,44,34,L"Theo hệ thống",System}, {58,508,44,34,L"Sáng",Light}, {102,508,44,34,L"Tối",Dark},
    {236,64,131,38,L"Tiếng Việt",0,MainPage}, {367,64,131,38,L"Tiếng Anh",0,MainPage},
    {512,64,131,38,L"Hook",UseHook,MainPage}, {643,64,131,38,L"IME",UseTSF,MainPage},
    {236,114,134,38,L"Telex",SetTelex,MainPage}, {370,114,135,38,L"VNI",SetVni,MainPage},
    {505,114,134,38,L"Simple Telex 1",SimpleOne,MainPage}, {639,114,135,38,L"Simple Telex 2",SimpleTwo,MainPage},
    {470,rowsTop+2,288,40,L"Phím chuyển Việt / Anh",0,MainPage},
    {470,rowsTop+rowHeight+2,288,40,L"Khôi phục từ đang gõ",0,MainPage},
    {566,rowsTop+2*rowHeight+4,96,36,L"Hòa",0,MainPage}, {662,rowsTop+2*rowHeight+4,96,36,L"Hoà",0,MainPage},
    // The switches flow down two columns, see App::at.
    {0,0,0,0,L"Tự khôi phục từ tiếng Anh",Spelling,MainPage},
    {0,0,0,0,L"Cho phép F, J, W, Z",FJWZ,MainPage},
    {0,0,0,0,L"Đặt dấu tự do",FreeTone,MainPage},
    {0,0,0,0,L"Gõ tắt",ToggleMacros,MainPage},
    {0,0,0,0,L"Hỗ trợ ô có gợi ý",Suggest,MainPage},
    {0,0,0,0,L"Sửa dấu từ vừa chốt",Resume,MainPage},
    {0,0,0,0,L"Nhớ V/E theo ứng dụng",ToggleRemember,MainPage},
    {0,0,0,0,L"Tắt trong game",ToggleGames,MainPage},
    {0,0,0,0,L"Khởi động cùng Windows",StartWindows,MainPage},
    {0,0,0,0,L"Chạy với quyền Admin",RunAdmin,MainPage},
    {254,78,452,34,L"Gõ thử",0,PreviewPage},
    {722,74,40,40,L"Xóa nội dung gõ thử",0,PreviewPage},
    {638,158,120,36,L"vhlam.com",OpenAuthor,AboutPage},
    {244,252,522,44,L"Tự động kiểm tra cập nhật",AutoUpdate,AboutPage},
    {638,304,120,36,L"Kiểm tra…",CheckUpdate,AboutPage},
    {638,352,120,36,L"Mở GitHub",OpenReleases,AboutPage},
    {588,10,104,40,L"Cập nhật",InstallUpdate},
    {700,10,40,40,L"Thu nhỏ"}, {744,10,40,40,L"Đóng"}
};
constexpr bool switches(int id) {
    return id==UpdateSwitch || (id>=SpellingSwitch && id<=AdminSwitch);
}
constexpr bool pushes(int id) {
    return id==AuthorButton || id==CheckButton || id==ReleaseButton;
}
// The first control of a shared track and the number of its segments.
struct Track { int first,count; };
constexpr Track track(int id) {
    for (const Track t:{Track{TypeVietnamese,2},Track{HookMode,2},Track{TelexMethod,4},
                        Track{Traditional,2},Track{SystemTheme,3}})
        if (id>=t.first && id<t.first+t.count) return t;
    return {id,0};
}
constexpr int base = 1000;

void trimMemory() {
    SetProcessWorkingSetSize(GetCurrentProcess(),static_cast<SIZE_T>(-1),static_cast<SIZE_T>(-1));
}

std::wstring value(HWND edit) {
    std::wstring text(GetWindowTextLengthW(edit)+1,L'\0');
    text.resize(GetWindowTextW(edit,text.data(),static_cast<int>(text.size())));
    return text;
}

std::wstring adminArgs(DWORD pid,bool visible,bool minimized) {
    return (visible && !minimized?L"--handoff=":L"--tray --handoff=")+std::to_wstring(pid);
}

bool handoffFrom(const std::wstring &command,DWORD pid) {
    const auto token=L"--handoff="+std::to_wstring(pid);
    return command==token || command==L"--tray "+token;
}

// One layout drives painting, hit testing and keyboard navigation.
struct Flyout {
    static constexpr wchar_t className[]=L"SKey.Flyout";
    static constexpr int span=312, contextHeight=32;
    static constexpr Placement items[]={
        {264,10,34,34,L"",ToggleTheme},
        {14,54,69,38,L"V",Vietnamese}, {83,54,69,38,L"E",English},
        {160,54,69,38,L"Hook",UseHook}, {229,54,69,38,L"IME",UseTSF},
        {14,122,71,38,L"Telex",SetTelex}, {85,122,71,38,L"VNI",SetVni},
        {156,122,71,38,L"ST1",SimpleOne}, {227,122,71,38,L"ST2",SimpleTwo},
        {14,168,86,64,L"Chính tả",Spelling}, {106,168,78,64,L"Gõ tắt",ToggleMacros},
        {190,168,108,64,L"Theo ứng dụng",ToggleRemember},
        {14,236,284,32,L"",AppRule},
        {14,244,284,38,L"Bảng gõ tắt…",OpenPage+MacrosPage}, {14,282,284,38,L"Ứng dụng…",OpenPage+AppsPage},
        {14,320,284,38,L"Khởi động cùng Windows",StartWindows},
        {14,358,284,38,L"Kiểm tra cập nhật…",CheckUpdate},
        {6,410,100,56,L"Cài đặt",OpenPage+MainPage}, {106,410,100,56,L"Chạy Admin",RunAdmin},
        {206,410,100,56,L"Thoát",Quit}
    };
    static constexpr int count=static_cast<int>(std::size(items));
    HWND wnd=nullptr;
    POINT anchor{};
    UINT dpi=96;
    int hot=-1, pressedItem=-1, focus=-1;
    std::wstring context;
    int offset() const { return context.empty()?0:contextHeight; }
    int height() const { return 472+offset(); }
    int px(int n) const { return MulDiv(n,static_cast<int>(dpi),96); }
    Placement item(int i,bool admin) const {
        auto r=items[i];
        if (r.y>=244) r.y+=offset();
        if (r.command==RunAdmin && admin) r.name=L"Đã bật Admin";
        return r;
    }
    void position(UINT scale);
};

struct App {
    HINSTANCE instance = nullptr;
    HWND win = nullptr;
    HWND child[Count]{};
    Page page = MainPage;
    std::unique_ptr<SettingsPanel> panel;
    int hover = -1;
    UINT dpi = 96;
    HFONT sampleFont = nullptr;
    HWND tip=nullptr;
    const wchar_t *tipText=L"";
    Preferences prefs;
    Palette p = day;
    bool dark = false, testing = false;
    bool admin = false, startup = false;
    Tray tray;
    Flyout fly;
    void dismissFlyout() {
        if (!fly.wnd || !IsWindowVisible(fly.wnd)) return;
        if (GetCapture()==fly.wnd) ReleaseCapture();
        if (ShowWindow(fly.wnd,SW_HIDE) && !IsWindowVisible(win)) trimMemory();
    }
    HWND refreshForeground() {
        const ForegroundApp target;
        hook::refresh(target);
        tray.refresh(win,target);
        return target.window;
    }
    static constexpr UINT_PTR updateTimer=1,slideTimer=2;
    // After SKey starts or the PC wakes, after GitHub answered, and after it did not.
    static constexpr UINT checkSoon=15*1000,checkAgain=3*60*60*1000,checkRetry=15*60*1000;
    enum class TrayClick { Idle, Toggled, Double };
    TrayClick trayClick=TrayClick::Idle;
    DWORD trayToggleTime=0;
    int sliding=-1;
    DWORD slideStart=0;
    void animateSwitch(int id) {
        BOOL motion=FALSE;
        if (!IsWindowVisible(win) || !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0) ||
            !motion || !SetTimer(win,slideTimer,15,nullptr)) return;
        sliding=id;
        slideStart=GetTickCount();
    }
    bool scheduled=false;
    ReleaseInfo available;
    std::shared_ptr<UpdateJob> checking;

    static constexpr wchar_t checkingText[]=L"Đang kiểm tra…";
    void updateIndicators() {
        ShowWindow(child[UpdateButton],available.version.empty()?SW_HIDE:SW_SHOWNA);
        for (int id:{UpdateButton,CheckButton}) EnableWindow(child[id],!checking);
        invalidate();
        if (fly.wnd) InvalidateRect(fly.wnd,nullptr,FALSE);
    }
    void syncUpdates() {
        const bool enabled=Preferences::read().autoUpdate;
        if (enabled==scheduled) return;
        if (enabled) scheduled=SetTimer(win,updateTimer,checkSoon,nullptr)!=0;
        else {
            KillTimer(win,updateTimer);
            scheduled=false;
            available={};
            updateIndicators();
        }
    }
    void checkIn(UINT delay) {
        if (scheduled) SetTimer(win,updateTimer,delay,nullptr);
    }
    void startUpdate(UpdateAction action) {
        if (testing || checking || !IsWindowEnabled(win)) return;
        if (action==UpdateAction::Install) {
            if (!available.installable()) {
                ShellExecuteW(win,L"open",releases_url,nullptr,nullptr,SW_SHOWNORMAL);
                return;
            }
            const auto release=available;
            const bool visible=ShowWindow(win,SW_HIDE)!=FALSE;
            const auto result=Splash(dark,nullptr,version,&release).run(win);
            RemovePropW(win,Splash::handoff);
            if (result==IDOK) DestroyWindow(win);
            else {
                if (visible) ShowWindow(win,SW_SHOW);
                if (result==-1) warn(win,L"Không thể bắt đầu cập nhật.");
                if (!visible) trimMemory();
            }
            return;
        }
        try {
            checking=UpdateJob::start(win,action,executable());
            updateIndicators();
        } catch (...) {
            checking.reset();
            if (action!=UpdateAction::Background)
                warn(win,L"Không thể bắt đầu cập nhật.");
        }
    }
    void finishUpdate() {
        // No pointers, paths or status are accepted from a window message.
        if (!checking || !checking->done) return;
        auto job=std::move(checking);
        const auto &release=job->release;
        if (release.status!=UpdateStatus::Unavailable) checkIn(checkAgain);
        if (job->action!=UpdateAction::Background) dismissFlyout();
        const bool background=job->action==UpdateAction::Background;
        if (background && !Preferences::read().autoUpdate) {
            updateIndicators();
            return;
        }
        if (release.status==UpdateStatus::Current) available={};
        if (!release.version.empty()) available=release;
        updateIndicators();
        if (background) {
            if (!release.version.empty()) tray.notifyUpdate(win,release);
            return;
        }
        if (release.status==UpdateStatus::Current) {
            inform(win,L"Bạn đang dùng bản mới nhất.");
            return;
        }
        std::wstring prompt=release.installable() ? L"Đã có "+release.label()+L". Cập nhật ngay?" :
            release.status==UpdateStatus::NewVersion ? L"Đã có bản mới. Mở GitHub để tải bản cập nhật?" :
            L"Chưa kiểm tra được phiên bản. Mở trang phát hành trên GitHub?";
        if (ask(win,prompt,release.installable()?L"Cập nhật":L"Mở GitHub")) {
            if (release.installable()) startUpdate(UpdateAction::Install);
            else ShellExecuteW(win,L"open",releases_url,nullptr,nullptr,SW_SHOWNORMAL);
        }
    }
    void reload() {
        if (!testing) {
            prefs=Preferences::read();
            startup=Startup{}.enabled();
            admin=elevated();
        }
        reset();
        settle();
        labels();
        theme();
    }
    sk_state state{};
    sk_macro macro{};
    ClosedWords closed;
    HWND active = nullptr;
    DWORD anchor = 0;
    std::wstring hint;
    ~App() {
        DeleteObject(sampleFont);
    }
    int px(int x) const { return MulDiv(x,static_cast<int>(dpi),96); }
    float zoom() const { return static_cast<float>(dpi)/96.f; }
    HWND first() const {
        constexpr int control[]={TypeVietnamese,0,0,Sample,UpdateSwitch};
        return panel?GetNextDlgTabItem(panel->wnd,nullptr,FALSE):child[control[page]];
    }
    RECT frame() const {
        // WM_NCCALCSIZE makes the whole window our client area.
        return {0,0,px(width),px(height)};
    }
    void invalidate() { repaint(win); }
    void reset() {
        sk_init_options(&state,prefs.coreMethod(),prefs.modern);
        active = nullptr;
        macro = {};
        closed.clear();
        anchor = 0;
    }
    void theme() {
        dark=prefs.theme==2 || (!testing && darkTheme(prefs.theme));
        p=dress(win,dark);
        systemTheme(dark);
        if (tip) dress(tip,dark,false);
        if (fly.wnd) {
            dress(fly.wnd,dark);
            InvalidateRect(fly.wnd,nullptr,FALSE);
        }
        if (panel) panel->sync(p,dark);
        invalidate();
    }
    void position() {
        HFONT oldSample = sampleFont;
        sampleFont = CreateFontW(-px(22),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                     OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        settle();
        SendMessageW(child[Sample],WM_SETFONT,reinterpret_cast<WPARAM>(sampleFont),TRUE);
        SendMessageW(child[Sample],EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        DeleteObject(oldSample);
        if (panel) place();
        invalidate();
    }
    void place() {
        SetWindowPos(panel->wnd,child[DarkTheme],px(side),px(strip),px(side+SettingsPanel::width)-px(side),
                     px(strip+SettingsPanel::tall)-px(strip),SWP_NOACTIVATE);
        panel->dpi=dpi;
        panel->arrange(panel->wnd);
    }
    // Two pages are dialogs of their own, painted over the same scene.
    void embed() {
        if (panel) DestroyWindow(panel->wnd);
        panel.reset();
        if (page!=AppsPage && page!=MacrosPage) return;
        panel=std::make_unique<SettingsPanel>(page==AppsPage?Panel::Apps:Panel::Macros,tray.exe,dark,[this](Paint &c) {
            c.g.TranslateTransform(REAL(-px(side)),REAL(-px(strip)),MatrixOrderAppend);
            scene(c);
            c.g.TranslateTransform(REAL(px(side)),REAL(px(strip)),MatrixOrderAppend);
        });
        panel->p=p;
        if (!CreateDialogParamW(instance,MAKEINTRESOURCEW(D_PAGE),win,Dialog::proc,
                                reinterpret_cast<LPARAM>(static_cast<Dialog *>(panel.get())))) {
            panel.reset();
            return;
        }
        SetWindowTextW(panel->wnd,pages[page].name);
        place();
        ShowWindow(panel->wnd,SW_SHOWNA);
    }
    void show(Page next) {
        if (active) type(active,' ',false);
        page=next;
        hover=-1;
        reset();
        embed();
        settle();
        labels();
        invalidate();
    }
    bool selected(int id) const {
        return id==page || id==(prefs.enabled?TypeVietnamese:TypeEnglish) ||
               id==TelexMethod+prefs.method || id==(prefs.modern?Modern:Traditional) ||
               id==(prefs.backend==InputBackend::Hook?HookMode:TsfMode) ||
               id==SystemTheme+static_cast<int>(prefs.theme);
    }
    bool on(int id) const {
        switch (id) {
        case StartupSwitch: return startup;
        case AdminSwitch: return admin;
        case MacroSwitch: return prefs.macros;
        case RememberSwitch: return prefs.remember;
        case GamesSwitch: return prefs.games;
        case SpellingSwitch: return prefs.spelling;
        case FreeSwitch: return prefs.freeTone;
        case InitialsSwitch: return prefs.fjwz;
        case SuggestSwitch: return prefs.autocomplete;
        case ResumeSwitch: return prefs.resume;
        default: return prefs.autoUpdate;
        }
    }
    // A switch that would change nothing is left out: without spelling checks
    // F, J, W and Z only matter to a leading w in full Telex.
    bool offered(int id) const {
        return id!=InitialsSwitch || prefs.spelling || prefs.method==0;
    }
    bool shown(int id) const {
        return id==UpdateButton?!available.version.empty():
               (layout[id].page==AnyPage || layout[id].page==page) && offered(id);
    }
    Placement at(int id) const {
        auto r=layout[id];
        if (id<SpellingSwitch || id>AdminSwitch) return r;
        int index=0;
        for (int i=SpellingSwitch;i<id;++i) index+=offered(i);
        const int rows=switchRows();
        r.x=inset+8+index/rows*column;
        r.y=switchTop+index%rows*rowHeight;
        r.w=column-16;
        r.h=rowHeight;
        return r;
    }
    int switchCount() const { return AdminSwitch-SpellingSwitch+offered(InitialsSwitch); }
    int switchRows() const { return (switchCount()+1)/2; }
    void settle() {
        for (int i=0;i<Count;++i) {
            const auto r=at(i);
            MoveWindow(child[i],px(r.x),px(r.y),px(r.x+r.w)-px(r.x),px(r.y+r.h)-px(r.y),FALSE);
            ShowWindow(child[i],shown(i)?SW_SHOWNA:SW_HIDE);
        }
        // The focused control may be gone.
        if (GetActiveWindow()==win && !IsWindowVisible(GetFocus())) SetFocus(child[page]);
    }
    // Shown when the pointer rests on a control, in the keys of the active
    // method. The self-test types these examples.
    const wchar_t *about(int id) const {
        const bool vni=prefs.coreMethod()==SK_VNI;
        switch (id) {
        case HookMode: return L"Gõ được ngay, không cần thêm bàn phím";
        case TsfMode: return L"Bàn phím của Windows, chọn SKey bằng Win + Space";
        case TelexMethod: return L"Gõ dấu bằng chữ: as → á, dd → đ, w → ư";
        case VniMethod: return L"Gõ dấu bằng số: a1 → á, d9 → đ";
        case SimpleOneMethod: return L"Như Telex, nhưng w và tw giữ nguyên";
        case SimpleTwoMethod: return L"Như Telex, nhưng w giữ nguyên, tw → tư";
        case ChordButton: return L"Bấm rồi nhấn phím mới, Backspace để bỏ";
        case RestoreButton: return vni?L"Đang gõ tiếng, nhấn phím này ra tie61ng":L"Đang gõ tiếng, nhấn phím này ra tieengs";
        case MacroSwitch: return L"Gõ chữ viết tắt rồi nhấn cách, sửa bảng ở trang Gõ tắt";
        case RememberSwitch: return L"Mỗi ứng dụng tự nhớ đang gõ tiếng Việt hay tiếng Anh";
        case GamesSwitch: return L"Vào game thì tự ngừng gõ dấu và gõ tắt";
        case AdminSwitch: return admin?L"Thoát SKey rồi mở lại để tắt":L"Để gõ được trong ứng dụng chạy quyền Admin";
        case SystemTheme: return L"Sáng tối theo Windows";
        case LightTheme: return L"Giao diện sáng";
        case DarkTheme: return L"Giao diện tối";
        case Traditional: return L"hòa, hòe, thủy";
        case Modern: return L"hoà, hoè, thuỷ";
        case SpellingSwitch: return vni?L"Gõ win11 ra win11, không thành win1":L"Gõ text ra text, không thành tẽt";
        case InitialsSwitch: return prefs.spelling?L"Vẫn gõ được zô, fá, wá":L"w đầu từ giữ nguyên: wa không thành ưa";
        case FreeSwitch: return vni?L"Gõ dấu ở cuối từ cũng được: tie6ng1 → tiếng":L"Gõ dấu ở cuối từ cũng được: khongo → không";
        case SuggestSwitch: return L"Không sai chữ khi thanh địa chỉ tự điền sẵn";
        case UpdateSwitch: return L"Xem trang phát hành trên GitHub khi mở máy và mỗi 3 giờ";
        case ResumeSwitch: return L"Xóa dấu cách rồi gõ tiếp để sửa dấu từ trước";
        default: return nullptr;
        }
    }
    // Windows decides when and where a tooltip appears, SKey how it looks.
    void explain(const wchar_t *words) {
        if (!ensureGdiPlus()) return;
        Bitmap scratch(1,1,PixelFormat32bppPARGB);
        const SIZE text=Paint(scratch,1).measure(tipText=words,13);
        const int w=px(text.cx+24),h=px(text.cy+14);
        RECT r{};
        GetWindowRect(tip,&r);
        MONITORINFO monitor{};
        monitor.cbSize=sizeof(monitor);
        GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&monitor);
        const RECT &work=monitor.rcWork;
        SetWindowPos(tip,HWND_TOPMOST,std::max<int>(work.left,std::min<int>(r.left,work.right-w)),
                     std::min<int>(r.top,work.bottom-h),w,h,SWP_NOACTIVATE);
    }
    static LRESULT CALLBACK tipProc(HWND wnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
        const auto &a=*reinterpret_cast<App *>(data);
        if (msg==WM_NCDESTROY) RemoveWindowSubclass(wnd,tipProc,id);
        if (msg==WM_ERASEBKGND) return TRUE;
        if (msg!=WM_PAINT && msg!=WM_PRINTCLIENT) return DefSubclassProc(wnd,msg,w,l);
        PAINTSTRUCT paint{};
        HDC dc=msg==WM_PAINT?BeginPaint(wnd,&paint):reinterpret_cast<HDC>(w);
        RECT area{};
        GetClientRect(wnd,&area);
        buffered(dc,area,a.zoom(),[&](Paint &c) {
            Palette p=a.p;
            p.panel=p.solidFrame;
            const int wide=MulDiv(area.right,96,static_cast<int>(a.dpi)),tall=MulDiv(area.bottom,96,static_cast<int>(a.dpi));
            c.canvas(wide,tall,p);
            c.text(a.tipText,12,0,wide-12,tall-1,13,p.ink);
        });
        if (msg==WM_PAINT) EndPaint(wnd,&paint);
        return 0;
    }
    void labels() const {
        for (int id=0;id<Count;++id) {
            std::wstring name=layout[id].name;
            if (id==Sample) continue;
            if (switches(id)) name+=on(id)?L" đang bật":L" đang tắt";
            else if (id==ChordButton || id==RestoreButton) name+=L" · "+chordName(chord(id));
            else if ((id<AnyPage || track(id).count) && selected(id)) name+=L", đã chọn";
            SetWindowTextW(child[id],name.c_str());
        }
    }
    // A click on a shortcut waits for its replacement. Letting go of the keys
    // stores it, so Ctrl + Shift can still grow into Ctrl + Shift + Space.
    int recording=-1;
    WORD recorded=0;
    bool held=false,clash=false;
    WORD chord(int id) const { return id==ChordButton?prefs.toggleKey:prefs.escape?prefs.restoreKey:WORD(0); }
    void record(int id) {
        recording=id;
        recorded=0;
        held=clash=false;
        labels();
        invalidate();
    }
    void capture(WPARAM vk) {
        const bool clear=vk==VK_BACK || vk==VK_DELETE;
        if (vk==VK_ESCAPE && recording==ChordButton) { record(-1); return; }
        const WORD next=clear?WORD(0):chordFor(vk);
        if (validChord(next) && (next || clear)) {
            recorded=next;
            held=true;
            clash=next && next==chord(recording==ChordButton?RestoreButton:ChordButton);
            InvalidateRect(child[recording],nullptr,FALSE);
        } else {
            held=clash=false;
            InvalidateRect(child[recording],nullptr,FALSE);
            if (!modifier(vk)) MessageBeep(MB_ICONWARNING);
        }
    }
    void commit() {
        if (!held) return;
        held=false;
        if (clash) return; // keep waiting for another key
        auto next=Preferences::read();
        (recording==ChordButton?next.toggleKey:next.restoreKey)=recorded;
        if (recording==RestoreButton) next.escape=recorded!=0;
        if (next.saveShortcuts() && next.save()) {
            prefs.toggleKey=next.toggleKey;
            prefs.restoreKey=next.restoreKey;
            prefs.escape=next.escape;
        } else warn(win,L"Không lưu được phím tắt.");
        record(-1);
    }
    void openPanel(Page target) {
        dismissFlyout();
        show(target);
        if (!testing) {
            ShowWindow(win,SW_RESTORE);
            SetForegroundWindow(win);
            SetFocus(first());
        }
    }
    void click(int id) {
        if (id==Minimize) { ShowWindow(win,SW_MINIMIZE); return; }
        if (id==ClosePanel) { PostMessageW(win,WM_CLOSE,0,0); return; }
        if (id<AnyPage) { show(static_cast<Page>(id)); return; }
        if (id==ChordButton || id==RestoreButton) { record(id); return; }
        if (id>=OpenPage && id<OpenPage+AnyPage) { openPanel(static_cast<Page>(id-OpenPage)); return; }
        if (id==StartWindows) {
            if (testing) return;
            Startup entry;
            if (!entry.set(!entry.enabled())) {
                dismissFlyout();
                warn(win,L"Không thể thay đổi khởi động cùng Windows.");
            }
            if (startup!=entry.enabled()) animateSwitch(StartupSwitch);
            startup=entry.enabled();
            labels();
            invalidate();
            return;
        }
        if (id==RunAdmin) {
            if (testing) return;
            if (admin) {
                inform(win,L"SKey đang chạy với quyền Admin. Thoát SKey rồi mở lại để tắt.");
                return;
            }
            const auto path=executable();
            const auto args=adminArgs(GetCurrentProcessId(),IsWindowVisible(win)!=FALSE,IsIconic(win)!=FALSE);
            SHELLEXECUTEINFOW request{};
            request.cbSize=sizeof(request);
            request.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
            request.hwnd=win;
            request.lpVerb=L"runas";
            request.lpFile=path.c_str();
            request.lpParameters=args.c_str();
            request.nShow=SW_SHOWNORMAL;
            if (!path.empty() && ShellExecuteExW(&request)) DestroyWindow(win);
            else if (path.empty() || GetLastError()!=ERROR_CANCELLED)
                warn(win,L"Không thể chạy SKey với quyền Admin.");
            return;
        }
        if (id==Quit) { if (!testing) DestroyWindow(win); return; }
        if (id==CheckUpdate || id==InstallUpdate) {
            startUpdate(id==CheckUpdate && available.version.empty()?UpdateAction::Manual:UpdateAction::Install);
            return;
        }
        if (id==OpenReleases || id==OpenAuthor) {
            if (!testing) ShellExecuteW(win,L"open",id==OpenAuthor?L"https://vhlam.com":releases_url,nullptr,nullptr,SW_SHOWNORMAL);
            return;
        }
        if (id==ToggleHere) {
            if (testing || tray.effective.forced) return;
            tray.effective.enabled=!tray.effective.enabled;
            if (!tray.effective.persistMode(tray.exe))
                warn(win,L"Không lưu được quy tắc.");
            hook::refresh();
            reload();
            tray.refreshIcon(win);
            return;
        }
        if (id==Clear) {
            reset();
            SetWindowTextW(child[Sample],L"");
            SetFocus(child[Sample]);
            hint.clear();
        } else {
            if (!testing) prefs=Preferences::read();
            const auto previous=prefs;
            switch(id) {
            case UseTSF: case UseHook:
                prefs.backend=id==UseHook?InputBackend::Hook:InputBackend::TSF;
                if (!testing) {
                    // Stop before publishing TSF. Publish Hook before installing it.
                    if (prefs.backend==InputBackend::TSF) hook::stop();
                    if (!prefs.saveBackend(prefs.backend)) {
                        prefs=previous;
                        warn(win,L"Không lưu được chế độ nhập.");
                    }
                    syncBackend();
                }
                reload();
                return;
            case TypeVietnamese: case TypeEnglish: prefs.enabled=id==TypeVietnamese; break;
            case ToggleRemember: prefs.remember=!prefs.remember; break;
            case Spelling: prefs.spelling=!prefs.spelling; break;
            case ToggleMacros: prefs.macros=!prefs.macros; break;
            case ToggleGames: prefs.games=!prefs.games; break;
            case FreeTone: prefs.freeTone=!prefs.freeTone; break;
            case FJWZ: prefs.fjwz=!prefs.fjwz; break;
            case Suggest: prefs.autocomplete=!prefs.autocomplete; break;
            case Resume: prefs.resume=!prefs.resume; break;
            case AutoUpdate: prefs.autoUpdate=!prefs.autoUpdate; break;
            case SetTelex: case SetVni: case SimpleOne: case SimpleTwo:
                prefs.method=static_cast<uint8_t>(id-SetTelex); break;
            case Traditional: case Modern: prefs.modern=id==Modern; break;
            case System: case Light: case Dark: prefs.theme=static_cast<unsigned>(id-System); break;
            default: return;
            }
            if (!testing && !prefs.save()) {
                prefs=previous;
                warn(win,L"Không lưu được cài đặt cho tài khoản này.");
            }
            for (int i=0;i<Count;++i)
                if (switches(i) && (i==id || layout[i].command==id)) animateSwitch(i);
            if (!testing && prefs.autoUpdate!=previous.autoUpdate) syncUpdates();
            if (prefs.theme!=previous.theme) theme();
            if (!testing) tray.refreshIcon(win);
            reset();
            hint.clear();
            settle();
        }
        labels();
        invalidate();
    }

    // Validate selection, caret and previous suffix in the preview edit.
    bool type(HWND edit, uint32_t key, bool expand=true) {
        if ((!prefs.enabled && !prefs.tracksMacros()) || (key==SK_ESCAPE && !prefs.escape)) {
            reset();
            return false;
        }
        DWORD start=0,end=0;
        SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&start),reinterpret_cast<LPARAM>(&end));
        const auto text=value(edit);
        const auto fresh=!state.length;
        closed.reopen(key,prefs.flags(),true,state,macro);
        if (fresh && state.length) { active=edit; anchor=start; }
        const unsigned owned=state.length+macro.prefix_length;
        bool match=active==edit && start==end && start==anchor && start>=owned && start<=text.size();
        if (match) {
            match=std::equal(macro.prefix,macro.prefix+macro.prefix_length,text.begin()+start-owned) &&
                  std::equal(state.text,state.text+state.length,text.begin()+start-state.length);
        }
        sk_host_plan out{};
        previewInput(state,macro,key,out,prefs.flags(),prefs.enabled,prefs.tracksMacros(),match);
        auto &plan=out.word;
        if (expand && out.lookup) {
            if (const auto *body=prefs.macro(macroTrigger(macro))) {
                auto limit=static_cast<size_t>(SendMessageW(edit,EM_GETLIMITTEXT,0,0));
                if (text.size()-owned+body->size()<limit) {
                    SendMessageW(edit,EM_SETSEL,start-owned,start);
                    SendMessageW(edit,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(body->c_str()));
                    reset();
                    hint.clear();
                    invalidate();
                    return false;
                }
            }
        }
        if (plan.action==SK_EDIT || plan.action==SK_EDIT_COMMIT) {
            const auto &change=plan.edit;
            if (start<change.erase_count) { reset(); return false; }
            start -= change.erase_count;
            std::wstring suffix;
            for (unsigned i=0;i<change.insert_count;++i)
                suffix.push_back(static_cast<wchar_t>(change.insert[i]));
            const auto limit = static_cast<size_t>(SendMessageW(edit,EM_GETLIMITTEXT,0,0));
            if (text.size()-(end-start)+suffix.size()>limit) { reset(); return false; }
            SendMessageW(edit,EM_SETSEL,start,end);
            SendMessageW(edit,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(suffix.c_str()));
            anchor = start + static_cast<DWORD>(suffix.size());
        } else anchor=end;
        if (edit==child[Sample]) {
            const auto &raw=plan.action==SK_EDIT?plan.next:state;
            if (raw.raw_length || plan.action==SK_EDIT) {
                hint.clear();
                for (unsigned i=0;i<raw.raw_length;++i) hint.push_back(static_cast<wchar_t>(raw.raw[i]));
            }
            RECT line{px(inset),px(126),px(width-16),px(166)};
            InvalidateRect(win,&line,FALSE);
        }
        if (!prefs.resume || (state.length && !match)) closed.clear();
        else closed.follow(key,true,state,macro,plan);
        macro=out.macro;
        state=plan.next;
        active=edit;
        // A passed-through overflow key advances the native caret. Keep
        // literal mode until the next delimiter even with an empty mark.
        if (plan.action!=SK_EDIT && key>=32 && (state.literal || macro.prefix_length || macro.blocked))
            anchor=(plan.action==SK_EDIT_COMMIT ? anchor : start)+1;
        return plan.action==SK_EDIT;
    }
    void scene(Paint &c) const;
    void button(Paint &c,int id,UINT flags) const;
    void syncBackend() {
        const auto stored=Preferences::read();
        if (stored.backend==InputBackend::TSF) hook::stop();
        else if (!hook::start(win)) {
            stored.saveBackend(InputBackend::TSF);
            warn(win,L"Không bật được Hook.");
        }
    }
    void recoverHook() {
        if (!testing && Preferences::read().backend==InputBackend::Hook)
            hook::reinstall(win);
    }
    bool create();
    bool tooltips();
    bool checkSurfaces();
    bool checkPanels();
    bool checkFlyout();
    bool checkMenu();
    bool checkWindow();
    void openFlyout();
    void toggleTray() {
        tray.refresh(win);
        if (tray.effective.forced) openFlyout();
        else click(ToggleHere);
    }
    void paintFlyout(Paint &c) const;
    bool selectable(int index) const;
    int flyoutHit(LPARAM point) const;
    void activateItem(int index);
    static LRESULT CALLBACK flyoutProc(HWND,UINT,WPARAM,LPARAM);
    bool check();
    static LRESULT CALLBACK subclass(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
};

void Flyout::position(UINT scale) {
    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromPoint(anchor,MONITOR_DEFAULTTONEAREST),&monitor)) return;
    const RECT &work=monitor.rcWork;
    // Fit even on a small display with a high text scale.
    dpi=fitted(scale,work,span+16,height()+16);
    const int margin=px(8),w=px(span),h=px(height());
    const LONG left=std::clamp(anchor.x-w/2,work.left+margin,work.right-margin-w);
    const LONG top=std::clamp(anchor.y-margin-h,work.top+margin,work.bottom-margin-h);
    SetWindowPos(wnd,HWND_TOPMOST,left,top,w,h,SWP_NOACTIVATE);
    InvalidateRect(wnd,nullptr,FALSE);
}

void App::openFlyout() {
    fly.anchor={};
    GetCursorPos(&fly.anchor);
    dismissFlyout();
    if (!testing) {
        tray.refresh(win);
        reload();
    }
    fly.context.clear();
    if (!tray.exe.empty()) {
        const Rule rule=testing?Automatic:ruleFor(tray.exe);
        fly.context=tray.exe+L" · "+appModes[rule<=Exclude?rule:Automatic];
    }
    fly.hot=fly.focus=fly.pressedItem=-1;
    // Move the hidden window onto the target monitor before asking for its DPI.
    if (!fly.wnd) {
        fly.wnd=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,Flyout::className,L"SKey",
            WS_POPUP|WS_CAPTION,fly.anchor.x,fly.anchor.y,1,1,nullptr,nullptr,instance,this);
        if (!fly.wnd) return;
    } else SetWindowPos(fly.wnd,nullptr,fly.anchor.x,fly.anchor.y,1,1,SWP_NOZORDER|SWP_NOACTIVATE);
    fly.position(GetDpiForWindow(fly.wnd));
    dress(fly.wnd,dark);
    if (!testing) {
        ShowWindow(fly.wnd,SW_SHOW);
        SetForegroundWindow(fly.wnd);
        SetFocus(fly.wnd);
    }
}

bool App::selectable(int index) const {
    switch (Flyout::items[index].command) {
    case Vietnamese: case English: return !tray.effective.forced;
    case AppRule: return !fly.context.empty();
    case CheckUpdate: return !checking;
    default: return true;
    }
}

int App::flyoutHit(LPARAM point) const {
    const int x=GET_X_LPARAM(point),y=GET_Y_LPARAM(point);
    for (int i=0;i<Flyout::count;++i) {
        const auto r=fly.item(i,admin);
        if (x>=fly.px(r.x) && x<fly.px(r.x+r.w) && y>=fly.px(r.y) && y<fly.px(r.y+r.h) &&
            selectable(i)) return i;
    }
    return -1;
}

void App::activateItem(int index) {
    if (index<0 || !selectable(index)) return;
    int id=Flyout::items[index].command;
    if (id==Vietnamese || id==English) {
        if ((id==Vietnamese)==tray.effective.enabled) return;
        id=ToggleHere;
    }
    if (id==ToggleTheme) id=dark?Light:Dark;
    if (id==AppRule) id=OpenPage+AppsPage;
    if ((id>=OpenPage && id<OpenPage+AnyPage) || id==RunAdmin || id==Quit || id==CheckUpdate) dismissFlyout();
    click(id);
    if (fly.wnd) InvalidateRect(fly.wnd,nullptr,FALSE);
}

LRESULT CALLBACK App::flyoutProc(HWND wnd,UINT msg,WPARAM w,LPARAM l) {
    auto *a=reinterpret_cast<App *>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if (msg==WM_NCCREATE) {
        a=static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(a));
    }
    if (!a) return DefWindowProcW(wnd,msg,w,l);
    auto &f=a->fly;
    switch (msg) {
    case WM_WINDOWPOSCHANGED: revealed(wnd,l); break;
    case WM_NCCALCSIZE: return 0;
    case WM_NCACTIVATE: return DefWindowProcW(wnd,msg,TRUE,l); // keep the live material
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(wnd,&ps):reinterpret_cast<HDC>(w);
        RECT client{};
        GetClientRect(wnd,&client);
        buffered(dc,client,static_cast<float>(f.dpi)/96.f,[&](Paint &c){ a->paintFlyout(c); });
        if (msg==WM_PAINT) EndPaint(wnd,&ps);
        return 0;
    }
    case WM_DPICHANGED:
        if (IsWindowVisible(wnd)) f.position(HIWORD(w));
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w)==WA_INACTIVE) a->dismissFlyout();
        break;
    case WM_CLOSE: a->dismissFlyout(); return 0;
    case WM_MOUSEMOVE: {
        const int next=a->flyoutHit(l);
        if (next!=f.hot || f.focus>=0) {
            f.focus=-1;
            f.hot=next;
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,wnd,0};
            TrackMouseEvent(&track);
            InvalidateRect(wnd,nullptr,FALSE);
        }
        SetCursor(LoadCursorW(nullptr,next<0?IDC_ARROW:IDC_HAND));
        return 0;
    }
    case WM_MOUSELEAVE:
        f.hot=-1;
        InvalidateRect(wnd,nullptr,FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        f.pressedItem=a->flyoutHit(l);
        if (f.pressedItem>=0) SetCapture(wnd);
        InvalidateRect(wnd,nullptr,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        const int index=f.pressedItem;
        if (GetCapture()==wnd) ReleaseCapture();
        if (index>=0 && index==a->flyoutHit(l)) a->activateItem(index);
        return 0;
    }
    case WM_CAPTURECHANGED:
        f.pressedItem=-1;
        InvalidateRect(wnd,nullptr,FALSE);
        return 0;
    case WM_KEYDOWN:
        if (w==VK_ESCAPE) a->dismissFlyout();
        else if (w==VK_RETURN || w==VK_SPACE) a->activateItem(f.focus);
        else if (w==VK_TAB || w==VK_UP || w==VK_DOWN || w==VK_LEFT || w==VK_RIGHT) {
            const bool prev=w==VK_UP || w==VK_LEFT || (w==VK_TAB && GetKeyState(VK_SHIFT)<0);
            f.hot=-1;
            if (prev && f.focus<0) f.focus=0;
            do { f.focus=(f.focus+Flyout::count+(prev?-1:1))%Flyout::count; }
            while (!a->selectable(f.focus));
            InvalidateRect(wnd,nullptr,FALSE);
        }
        return 0;
    }
    return DefWindowProcW(wnd,msg,w,l);
}

void App::paintFlyout(Paint &c) const {
    c.canvas(Flyout::span,fly.height(),p);
    c.logo(16,15,24);
    c.text(L"SKey",50,0,50,54,16,p.ink,true);
    c.text(version,92,1,80,54,13,p.muted);
    c.box(14,54,138,38,11,p.well);
    c.box(160,54,138,38,11,p.well);
    c.text(L"Kiểu gõ",16,92,190,30,13,p.muted);
    c.box(14,122,284,38,11,p.well);
    c.box(14,244+fly.offset(),284,152,14,p.card);
    for (int i=0;i<Flyout::count;++i) {
        const auto r=fly.item(i,admin);
        const int id=r.command,x=r.x,y=r.y,w=r.w,h=r.h,cx=x+w/2,cy=y+h/2;
        const bool hot=i==fly.hot || i==fly.focus;
        const bool down=hot && i==fly.pressedItem;
        const Ink lift=down?p.card:p.hover;
        int radius=9;
        if (id==ToggleTheme) {
            if (hot) c.box(x,y,w,h,radius,lift);
            c.symbol(dark?Glyph::Sun:Glyph::Moon,cx,cy,16,p.ink);
        } else if (id==Vietnamese || id==English || id==UseTSF || id==UseHook ||
                   (id>=SetTelex && id<=SimpleTwo)) {
            const bool language=id==Vietnamese || id==English;
            const bool on=language ? (id==Vietnamese)==tray.effective.enabled :
                id==UseHook || id==UseTSF ? (id==UseHook)==(prefs.backend==InputBackend::Hook) :
                id==SetTelex+prefs.method;
            const bool strong=on && language && !tray.effective.forced;
            if (on) c.raised(x+3,y+3,w-6,h-6,8,p,strong?p.solid:p.raised);
            c.text(r.name,x,y,w,h,language?15:14,strong?p.onSolid:on || hot?p.ink:p.muted,on,
                   StringAlignmentCenter);
        } else if (id==Spelling || id==ToggleMacros || id==ToggleRemember) {
            const bool on=id==Spelling?prefs.spelling:id==ToggleMacros?prefs.macros:prefs.remember;
            radius=12;
            if (on) c.raised(x,y,w,h-1,radius,p,p.raised);
            else c.box(x,y,w,h,radius,p.card);
            if (hot) c.box(x,y,w,h-(on?1:0),radius,lift);
            c.symbol(id==Spelling?Glyph::Write:id==ToggleMacros?Glyph::Flash:Glyph::Apps,cx,y+22,17,
                     on?p.ink:p.muted);
            c.text(r.name,x,y+34,w,24,13,on?p.ink:p.muted,on,StringAlignmentCenter);
        } else if (id==AppRule) {
            if (fly.context.empty()) continue;
            if (hot) c.box(x,y+2,w,h-4,radius,lift);
            c.text(fly.context.c_str(),x+4,y,w-32,h,13,tray.effective.excluded?p.amber:p.muted);
            c.symbol(Glyph::Next,x+w-18,cy,10,p.muted);
        } else if (id==OpenPage+MainPage || id==RunAdmin || id==Quit) {
            radius=12;
            if (hot) c.box(x+3,y-2,w-6,h,radius,lift);
            c.symbol(id==OpenPage+MainPage?Glyph::Gear:id==RunAdmin?Glyph::Shield:Glyph::Power,cx,y+16,17,p.ink);
            if (id==OpenPage+MainPage && !available.version.empty()) c.dot(REAL(cx+8),REAL(y+9),3.5f,p.amber);
            c.text(r.name,x,y+27,w,24,13,p.ink,false,StringAlignmentCenter);
        } else {
            const bool update=id==CheckUpdate && !available.version.empty();
            if (update) c.box(x+4,y+3,w-8,h-6,radius,faint(p.amber,0x2e));
            if (hot) c.box(x+4,y+3,w-8,h-6,radius,lift);
            const Ink ink=update?p.amber:selectable(i)?p.ink:p.muted;
            c.symbol(id==OpenPage+MacrosPage?Glyph::Flash:id==OpenPage+AppsPage?Glyph::Apps:
                     id==StartWindows?Glyph::Play:Glyph::Sync,x+22,cy,15,update?p.amber:p.muted);
            std::wstring label=r.name;
            if (id==CheckUpdate && checking) label=checkingText;
            else if (update) label=L"Cập nhật v"+std::wstring(available.version.begin(),available.version.end());
            c.text(label.c_str(),x+42,y,w-(id==StartWindows?94:74),h,14,ink,update);
            if (id==StartWindows) c.toggle(x+w-52,cy-11,p,startup,false);
            else c.symbol(Glyph::Next,x+w-18,cy,10,update?p.amber:p.muted);
        }
        if (i==fly.focus) c.focus(x,y,w,h,radius,p.ink);
    }
}

void App::scene(Paint &c) const {
    c.canvas(width,height,p,side);
    c.logo(22,17,26);
    c.text(L"SKey",58,0,140,60,17,p.ink,true);
    c.text(version,106,1,90,60,13,p.muted);
    c.text(pages[page].name,inset,0,340,strip,18,p.ink,true);
    auto group=[&](const wchar_t *title,int y,int rows,int row) {
        c.text(title,inset+4,y-34,cardWidth,34,14,p.muted);
        c.box(inset,y,cardWidth,rows*row,16,p.card);
        for (int i=1;i<rows;++i) c.divider(inset+16,y+i*row,cardWidth-32,p.line);
    };
    auto label=[&](const wchar_t *text,int y,int h=48) { c.text(text,inset+16,y,300,h,14,p.ink); };
    if (page==MainPage) {
        c.box(inset,rowsTop,cardWidth,3*rowHeight,16,p.card);
        c.divider(inset+16,rowsTop+rowHeight,cardWidth-32,p.line);
        c.divider(inset+16,rowsTop+2*rowHeight,cardWidth-32,p.line);
        label(layout[ChordButton].name,rowsTop,rowHeight);
        label(layout[RestoreButton].name,rowsTop+rowHeight,rowHeight);
        label(L"Đặt dấu",rowsTop+2*rowHeight,rowHeight);
        const int rows=switchRows();
        c.box(inset,switchTop,cardWidth,rows*rowHeight,16,p.card);
        for (int i=1;i<rows;++i) for (int col:{0,1}) if (col*rows+i<switchCount())
            c.divider(inset+16+col*column,switchTop+i*rowHeight,column-32,p.line);
    } else if (page==AboutPage) {
        c.box(inset,64,cardWidth,136,16,p.card);
        c.divider(inset+16,152,cardWidth-32,p.line);
        c.logo(inset+16,80,56);
        c.text((std::wstring(L"SKey ")+version).c_str(),inset+90,81,300,30,20,p.ink,true);
        c.text(L"Bộ gõ tiếng Việt cho Windows và macOS · Telex và VNI",inset+91,109,420,24,14,p.muted);
        label(L"Tác giả",152);
        c.text(L"Vu Hoang Lam",inset+91,152,300,48,14,p.ink);
        group(L"Phiên bản",250,3,48);
        label(available.version.empty()?L"Kiểm tra bản mới":
              (L"Đã có "+available.label()).c_str(),298);
        label(L"Trang phát hành",346);
    } else if (page==PreviewPage) {
        c.box(inset,64,cardWidth,60,16,p.field);
        if (GetFocus()==child[Sample]) c.focus(inset,64,cardWidth,60,16,p.muted);
        const std::wstring raw=!prefs.enabled?L"Bộ gõ đang tắt":
            !hint.empty()?L"Phím đã gõ   "+hint:
            prefs.coreMethod()==SK_TELEX?L"Ví dụ   tieengs Vieetj  →  tiếng Việt":
                                   L"Ví dụ   tie61ng Vie65t  →  tiếng Việt";
        c.text(raw.c_str(),inset+18,126,cardWidth-36,40,14,prefs.enabled?p.muted:p.amber);
        struct Row { const wchar_t *output,*telex,*vni; };
        constexpr Row rows[] = {
            {L"á",L"as",L"a1"}, {L"à",L"af",L"a2"}, {L"ả",L"ar",L"a3"},
            {L"ã",L"ax",L"a4"}, {L"ạ",L"aj",L"a5"}, {L"đ",L"dd",L"d9"},
            {L"ă",L"aw",L"a8"}, {L"â",L"aa",L"a6"}, {L"ê",L"ee",L"e6"},
            {L"ô",L"oo",L"o6"}, {L"ơ",L"ow",L"o7"}, {L"ư",L"uw",L"u7"}
        };
        c.box(inset,176,cardWidth,348,16,p.card);
        // The column of the active method reads first.
        const Ink telex=prefs.coreMethod()==SK_TELEX?p.ink:p.muted;
        const Ink vni=prefs.coreMethod()==SK_VNI?p.ink:p.muted;
        for (int col=0;col<2;++col) {
            const int x=inset+8+264*col;
            c.text(L"Chữ",x,182,86,44,14,p.muted,false,StringAlignmentCenter);
            c.text(L"Telex",x+86,182,86,44,14,telex,false,StringAlignmentCenter);
            c.text(L"VNI",x+172,182,86,44,14,vni,false,StringAlignmentCenter);
            c.divider(x+12,226,234,p.line);
            for (int i=0;i<6;++i) {
                const auto &r=rows[col*6+i];
                const int y=230+48*i;
                c.text(r.output,x,y,86,48,18,p.ink,true,StringAlignmentCenter);
                c.text(r.telex,x+86,y,86,48,15,telex,false,StringAlignmentCenter);
                c.text(r.vni,x+172,y,86,48,15,vni,false,StringAlignmentCenter);
            }
        }
    }
}

void App::button(Paint &c,int id,UINT flags) const {
    const auto r=at(id);
    const bool hot=hover==id || (flags&ODS_SELECTED);
    int radius=9;
    if (id<AnyPage) {
        if (id==page) c.raised(1,1,r.w-2,r.h-3,radius,p,p.raised);
        else if (hot) c.box(1,1,r.w-2,r.h-3,radius,p.hover);
        c.symbol(pages[id].icon,20,17,16,id==page || hot?p.ink:p.muted);
        c.text(r.name,40,0,r.w-44,r.h-2,14,p.ink,id==page);
    } else if (switches(id)) {
        c.text(r.name,8,0,r.w-56,r.h,14,p.ink);
        c.toggle(r.w-48,r.h/2-11,p,on(id),hot,id==sliding?GetTickCount()-slideStart:slideDuration);
    } else if (track(id).count) {
        const auto group=track(id);
        const auto &from=layout[group.first],&to=layout[group.first+group.count-1];
        const bool icon=group.first==SystemTheme;
        c.segment(r.x-from.x,to.x+to.w-from.x,r.w,r.h,icon?L"":r.name,p,selected(id),hot,group.first==TypeVietnamese);
        if (icon) c.symbol(id==SystemTheme?Glyph::Screen:id==LightTheme?Glyph::Sun:Glyph::Moon,r.w/2,r.h/2,15,
                           selected(id) || hot?p.ink:p.muted);
    } else if (pushes(id)) {
        const bool offer=id==CheckButton && !available.version.empty();
        c.push(r.w,r.h,id==CheckButton && checking?checkingText:offer?L"Cập nhật":r.name,
               p,hot,!(flags&ODS_DISABLED),offer);
    } else if (id==UpdateButton) {
        c.box(1,5,r.w-2,30,radius,faint(p.amber,0x2e));
        if (hot) c.box(1,5,r.w-2,30,radius,p.hover);
        if (checking) c.text(checkingText,0,0,r.w,r.h,13,p.amber,false,StringAlignmentCenter);
        else {
            c.symbol(Glyph::Sync,18,20,13,p.amber);
            c.text(r.name,31,0,r.w-33,r.h-1,14,p.amber,true);
        }
    } else if (id==ChordButton || id==RestoreButton) {
        const bool waiting=recording==id;
        const WORD keys=waiting && held?recorded:chord(id);
        const auto chord=chordName(keys);
        if (waiting) c.box(0,3,r.w,34,9,p.well);
        if (waiting && (!held || clash)) c.text(clash?L"Trùng phím kia, nhấn phím khác":L"Nhấn phím mới…",
            12,0,r.w-24,r.h,14,clash?p.amber:p.muted);
        else if (!keys) c.text(chord.c_str(),0,0,r.w-(waiting?12:0),r.h,14,hot?p.ink:p.muted,false,StringAlignmentFar);
        // One cap per key, laid out from the right edge.
        else for (size_t end=chord.size(),right=static_cast<size_t>(r.w-(waiting?5:1));;) {
            const auto plus=chord.rfind(L" + ",end-1);
            const auto start=plus==std::wstring::npos?0:plus+3;
            const auto key=chord.substr(start,end-start);
            const int w=std::max<int>(30,c.measure(key.c_str(),13,true).cx+20);
            const int x=static_cast<int>(right)-w;
            c.raised(x,5,w,28,8,p,p.raised);
            if (hot) c.box(x,5,w,28,8,p.hover);
            c.text(key.c_str(),x,5,w,27,13,p.ink,true,StringAlignmentCenter);
            if (!start) break;
            constexpr int gap=22;
            c.text(L"+",x-gap,5,gap,27,13,p.muted,false,StringAlignmentCenter);
            end=plus;
            right=static_cast<size_t>(x-gap);
        }
    } else {
        const bool danger=id==ClosePanel && hot;
        if (hot) c.box(2,2,36,36,radius,danger?0xffc42b1c:p.hover);
        c.symbol(id==Minimize?Glyph::Minus:Glyph::Close,20,20,11,danger?0xffffffff:p.ink);
    }
    if ((flags&ODS_FOCUS) && !(flags&ODS_NOFOCUSRECT)) c.focus(1,1,r.w-2,r.h-2,radius,p.ink);
}

LRESULT CALLBACK App::subclass(HWND wnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
    auto &a=*reinterpret_cast<App *>(data);
    bool edit=id==Sample;
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(wnd,subclass,id);
    if (!edit) {
        if (msg==WM_ERASEBKGND) return TRUE;
        if (msg==WM_MOUSEMOVE && a.hover!=static_cast<int>(id)) {
            a.hover=static_cast<int>(id);
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,wnd,0};
            TrackMouseEvent(&track);
            InvalidateRect(wnd,nullptr,FALSE);
        }
        if (msg==WM_MOUSELEAVE) {
            if (a.hover==static_cast<int>(id)) a.hover=-1;
            InvalidateRect(wnd,nullptr,FALSE);
        }
        if (msg==WM_SETCURSOR) { SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE; }
        if (msg==WM_KILLFOCUS && a.recording==static_cast<int>(id)) a.record(-1);
    } else {
        switch(msg) {
        case WM_PAINT:
            if (!GetWindowTextLengthW(wnd)) {
                const auto ret=DefSubclassProc(wnd,msg,w,l);
                HDC dc=GetDC(wnd);
                const auto old=SelectObject(dc,a.sampleFont);
                SetTextColor(dc,flat(a.p.muted,a.p.field));
                SetBkMode(dc,TRANSPARENT);
                const wchar_t *cue=L"Gõ thử…";
                TextOutW(dc,a.px(4),0,cue,lstrlenW(cue));
                SelectObject(dc,old);
                ReleaseDC(wnd,dc);
                return ret;
            }
            break;
        case WM_CHAR:
            if ((w>=32 && w!=127) || w==SK_BACKSPACE || w==SK_ESCAPE || w==VK_RETURN) {
                if (a.type(wnd,static_cast<uint32_t>(w))) return 0;
            }
            break;
        case WM_KEYDOWN:
            switch(w) {
            case VK_END: case VK_HOME: case VK_LEFT: case VK_RIGHT: case VK_UP:
            case VK_DOWN: case VK_DELETE: case VK_PRIOR: case VK_NEXT:
                if (a.active==wnd) a.type(wnd,' ',false);
                a.reset(); break;

            default: break;
            }
            break;
        case WM_CONTEXTMENU: editMenu(wnd,l,a.dark,a.dpi); return 0;
        case WM_PASTE:
        case WM_CUT: case WM_CLEAR: case WM_UNDO: a.reset(); break;
        case WM_KILLFOCUS: case WM_LBUTTONDOWN:
            if (a.active==wnd) a.type(wnd,' ',false);
            a.reset();
            InvalidateRect(a.win,nullptr,FALSE);
            break;
        case WM_SETFOCUS:
            InvalidateRect(a.win,nullptr,FALSE);
            break;
        default: break;
        }
    }
    return DefSubclassProc(wnd,msg,w,l);
}

// A tray-only instance (including the return from an update) needs no
// tooltip window or per-control mouse subclasses until settings open.
bool App::tooltips() {
    tip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,
                        WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX|TTS_NOANIMATE|TTS_NOFADE,
                        0,0,0,0,win,nullptr,instance,nullptr);
    if (!tip || !SetWindowSubclass(tip,tipProc,0,reinterpret_cast<DWORD_PTR>(this))) return false;
    for (int i=0;i<Count;++i) if (about(i)) {
        TTTOOLINFOW tool{};
        tool.cbSize=sizeof(tool);
        tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
        tool.hwnd=win;
        tool.uId=reinterpret_cast<UINT_PTR>(child[i]);
        tool.lpszText=LPSTR_TEXTCALLBACKW;
        if (!SendMessageW(tip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool))) return false;
    }
    dress(tip,dark,false);
    return true;
}

bool App::create() {
    if (!testing) {
        prefs=Preferences::read();
    }
    for (int i=0;i<Count;++i) {
        const bool edit=i==Sample;
        DWORD flags=WS_TABSTOP|WS_CHILD;
        if (i==Sample) flags|=ES_AUTOHSCROLL;
        else flags|=BS_OWNERDRAW;
        // GDI leaves alpha undefined. A layered child is always opaque.
        child[i]=CreateWindowExW(edit?WS_EX_LAYERED:0,edit?L"EDIT":L"BUTTON",
            edit?L"":layout[i].name,flags,0,0,0,0,
            win,reinterpret_cast<HMENU>(static_cast<INT_PTR>(base+i)),instance,nullptr);
        if (!child[i] || !SetWindowSubclass(child[i],subclass,i,reinterpret_cast<DWORD_PTR>(this)))
            return false;
        if (edit) {
            SetLayeredWindowAttributes(child[i],0,255,LWA_ALPHA);
            SendMessageW(child[i],EM_LIMITTEXT,2048,0);
        }
    }
    labels();
    theme();
    position();
    show(MainPage);
    if (!testing) {
        WTSRegisterSessionNotification(win,NOTIFY_FOR_THIS_SESSION);
        syncBackend();
        syncUpdates();
        tray.restartMessage=RegisterWindowMessageW(L"TaskbarCreated");
        ChangeWindowMessageFilterEx(win,Tray::message,MSGFLT_ALLOW,nullptr);
        if (tray.restartMessage)
            ChangeWindowMessageFilterEx(win,tray.restartMessage,MSGFLT_ALLOW,nullptr);
        tray.refresh(win);
    }
    return true;
}

LRESULT CALLBACK App::proc(HWND wnd,UINT msg,WPARAM w,LPARAM l) {
    auto *a=reinterpret_cast<App *>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if (msg==WM_NCCREATE) {
        a=static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        a->win=wnd;
        SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(a));
    }
    if (!a) return DefWindowProcW(wnd,msg,w,l);
    if (a->tray.restartMessage && msg==a->tray.restartMessage) {
        a->tray.installed=false;
        a->tray.refresh(wnd);
        return 0;
    }
    switch (msg) {
    case WM_GETMINMAXINFO:
        if (!a->testing) return DefWindowProcW(wnd,msg,w,l);
        // The hidden window must fit the 192 DPI test even on a small screen.
        reinterpret_cast<MINMAXINFO *>(l)->ptMaxTrackSize={2*width,2*height};
        return 0;
    case WM_NCCALCSIZE:
        // The initial calculation passes a RECT (w == FALSE), subsequent
        // resizes pass NCCALCSIZE_PARAMS. Both must retain the full bounds.
        return 0;
    case WM_NCACTIVATE: return DefWindowProcW(wnd,msg,TRUE,l); // keep the live material
    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        ScreenToClient(wnd,&pt);
        if (pt.y<a->px(strip) && ChildWindowFromPointEx(wnd,pt,CWP_SKIPINVISIBLE)==wnd)
            return HTCAPTION;
        return HTCLIENT;
    }
    case WM_CREATE: return a->create()?0:-1;
    case WM_WINDOWPOSCHANGED:
        if (reinterpret_cast<WINDOWPOS *>(l)->flags&SWP_SHOWWINDOW && !a->tip) a->tooltips();
        revealed(wnd,l);
        return DefWindowProcW(wnd,msg,w,l);
    case WM_POWERBROADCAST:
        if (w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMESUSPEND) {
            a->recoverHook();
            a->checkIn(App::checkSoon);
        }
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (w==WTS_SESSION_UNLOCK) {
            a->recoverHook();
            a->checkIn(App::checkSoon);
        }
        return 0;
    case Tray::message:
        if (!a->testing && !IsWindowEnabled(wnd)) {
            // The open question may have appeared behind other applications.
            // It has no taskbar button, so any click on the icon brings it back.
            if (l==WM_LBUTTONUP || l==WM_RBUTTONUP || l==WM_CONTEXTMENU || l==NIN_SELECT ||
                l==NIN_KEYSELECT || l==NIN_BALLOONUSERCLICK)
                SetForegroundWindow(GetLastActivePopup(wnd));
        } else if (!a->testing) {
            if (l==NIN_BALLOONUSERCLICK && !a->available.version.empty()) {
                a->dismissFlyout();
                a->click(InstallUpdate);
            }
            if (l==WM_RBUTTONUP || l==WM_CONTEXTMENU) a->openFlyout();
            // Toggle immediately on single click (0 ms delay); if a double-click
            // follows within GetDoubleClickTime(), undo the first click's toggle
            // and open the panel cleanly, ignoring the trailing button-up.
            if (l==WM_LBUTTONDBLCLK) {
                if (a->trayClick==TrayClick::Toggled && !a->tray.effective.forced &&
                    GetTickCount()-a->trayToggleTime<=GetDoubleClickTime())
                    a->click(ToggleHere);
                a->trayClick=TrayClick::Double;
                a->openPanel(MainPage);
            }
            if (l==WM_LBUTTONDOWN && a->trayClick==TrayClick::Double)
                a->trayClick=TrayClick::Idle;
            if (l==WM_LBUTTONUP) {
                if (a->trayClick==TrayClick::Double) a->trayClick=TrayClick::Idle;
                else {
                    a->trayToggleTime=GetTickCount();
                    a->trayClick=TrayClick::Toggled;
                    a->toggleTray();
                }
            }
            if (l==NIN_SELECT || l==NIN_KEYSELECT) a->toggleTray();
        }
        return 0;
    case hook::toggleMessage:
        hook::saveToggle();
        return 0;
    case hook::refreshMessage:
        if (!a->testing) a->refreshForeground();
        return 0;
    case tray_changed:
        if (!a->testing) {
            a->syncBackend();
            a->syncUpdates();
            const HWND foreground=a->refreshForeground();
            // Only the preview would lose its word to a reload.
            if (IsWindowVisible(a->fly.wnd) || (IsWindowVisible(wnd) && IsWindowEnabled(wnd) &&
                                                (foreground!=wnd || a->page!=PreviewPage)))
                a->reload();
        }
        return 0;
    case WM_TIMER:
        if (w==slideTimer && a->sliding>=0) {
            InvalidateRect(a->child[a->sliding],nullptr,FALSE);
            if (GetTickCount()-a->slideStart>=slideDuration) {
                KillTimer(wnd,slideTimer);
                a->sliding=-1;
            }
        }
        if (w==updateTimer && a->scheduled && Preferences::read().autoUpdate) {
            a->checkIn(App::checkRetry);
            a->startUpdate(UpdateAction::Background);
        }
        return 0;
    case update_result:
        a->finishUpdate();
        return 0;
    case WM_CLOSE:
        if (a->tray.installed && !a->testing) {
            ShowWindow(wnd,SW_HIDE);
            // Drop the macro table, unless a message is open on top of its page.
            if (IsWindowEnabled(wnd)) a->show(MainPage);
            if (!IsWindowVisible(a->fly.wnd)) trimMemory();
            return 0;
        }
        return DefWindowProcW(wnd,msg,w,l);
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc=msg==WM_PAINT?BeginPaint(wnd,&paint):reinterpret_cast<HDC>(w);
        RECT rect{};
        GetClientRect(wnd,&rect);
        buffered(dc,rect,a->zoom(),[&](Paint &c) { a->scene(c); });
        if (msg==WM_PAINT) EndPaint(wnd,&paint);
        return 0;
    }
    case WM_DRAWITEM: {
        const auto &item=*reinterpret_cast<DRAWITEMSTRUCT *>(l);
        const int id=static_cast<int>(item.CtlID)-base;
        if (item.CtlType!=ODT_BUTTON || id<0 || id>=Count) return FALSE;
        overlaid(item.hwndItem,item.hDC,item.rcItem,a->zoom(),[&](Paint &c) { a->scene(c); },
                 [&](Paint &c) { a->button(c,id,item.itemState); });
        return TRUE;
    }
    case WM_CTLCOLOREDIT: {
        auto dc=reinterpret_cast<HDC>(w);
        const auto field=flat(a->p.field,a->p.field);
        SetTextColor(dc,flat(a->p.ink,a->p.field));
        SetBkColor(dc,field);
        SetDCBrushColor(dc,field);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_NOTIFY: {
        const auto &note=*reinterpret_cast<const NMHDR *>(l);
        if (note.code!=TTN_GETDISPINFOW && note.code!=TTN_SHOW) return 0;
        const auto *words=a->about(GetDlgCtrlID(reinterpret_cast<HWND>(note.idFrom))-base);
        if (note.code==TTN_GETDISPINFOW)
            reinterpret_cast<NMTTDISPINFOW *>(l)->lpszText=const_cast<wchar_t *>(words);
        else if (words) {
            a->explain(words);
            return TRUE;
        }
        return 0;
    }
    case WM_COMMAND: {
        const int id=LOWORD(w)-base;
        if (id>=0 && id<Count && HIWORD(w)==BN_CLICKED)
            a->click(layout[id].command?layout[id].command:id);
        if (HIWORD(w)==EN_CHANGE && id==Sample) {
            if (!GetWindowTextLengthW(a->child[id])) {
                a->hint.clear();
                InvalidateRect(wnd,nullptr,FALSE);
            }
            InvalidateRect(a->child[id],nullptr,TRUE);
        }
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(w)!=WA_INACTIVE && a->child[ClosePanel] && !a->testing) {
            a->reload();
        }
        return DefWindowProcW(wnd,msg,w,l);
    case WM_SETTINGCHANGE:
        if (a->child[ClosePanel]) a->theme(); // light, dark or transparency
        return 0;
    case WM_DPICHANGED: {
        auto rect=reinterpret_cast<RECT *>(l);
        MONITORINFO monitor{};
        monitor.cbSize=sizeof(monitor);
        GetMonitorInfoW(MonitorFromRect(rect,MONITOR_DEFAULTTONEAREST),&monitor);
        a->dpi=fitted(HIWORD(w),monitor.rcWork,width,height);
        const auto bounds=a->frame();
        SetWindowPos(wnd,nullptr,rect->left,rect->top,bounds.right-bounds.left,
                     bounds.bottom-bounds.top,SWP_NOZORDER|SWP_NOACTIVATE);
        a->position();
        return 0;
    }
    case WM_SETFOCUS:
        if (a->child[Clear]) SetFocus(a->first());
        return 0;
    case WM_DESTROY:
        if (a->fly.wnd) {
            DestroyWindow(a->fly.wnd);
            a->fly.wnd=nullptr;
        }
        if (!a->testing) {
            WTSUnRegisterSessionNotification(wnd);
            hook::stop();
        }
        a->tray.remove(wnd);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(wnd,msg,w,l);
    }
}

// Client pixels as DWM receives them: premultiplied, alpha included.
struct Shot {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ old=nullptr;
    DWORD *bits=nullptr;
    int w=0,h=0;
    explicit Shot(HWND window,bool children=false) {
        RECT r{};
        GetClientRect(window,&r);
        w=r.right;
        h=r.bottom;
        BITMAPINFO info{};
        info.bmiHeader={sizeof(info.bmiHeader),w,-h,1,32,BI_RGB,0,0,0,0,0};
        void *data=nullptr;
        dc=CreateCompatibleDC(nullptr);
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        bits=static_cast<DWORD *>(data);
        old=SelectObject(dc,bitmap);
        const int saved=SaveDC(dc);
        SendMessageW(window,children?WM_PRINT:WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),
                     children?PRF_CLIENT|PRF_CHILDREN:PRF_CLIENT);
        RestoreDC(dc,saved);
        GdiFlush();
    }
    Shot(const Shot &)=delete;
    Shot &operator=(const Shot &)=delete;
    ~Shot() {
        SelectObject(dc,old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    DWORD at(int x,int y) const { return x>=0 && y>=0 && x<w && y<h?bits[y*w+x]:0; }
    bool opaque() const { return std::all_of(bits,bits+w*h,[](DWORD v) { return v>>24==255; }); }
};

// Paint the real dialog offscreen, with no network job or installer.
bool checkSplash(UINT dpi,bool dark,const ReleaseInfo &release) {
    struct SampleSplash final : Splash {
        using Splash::Splash;
        bool init(HWND) override { return false; }
    } d(dark,nullptr,version,&release);
    HWND w=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(D_PANEL),nullptr,
                               Dialog::proc,reinterpret_cast<LPARAM>(&d));
    if (!w) return false;
    d.dpi=dpi;
    SetWindowPos(w,nullptr,0,0,d.px(300),d.px(300),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    d.arrange(w);
    Writer::get().trimmed=false;
    d.downloading(64);
    const Shot bar(w);
    bool ok=bar.bits && bar.at(d.px(178),d.px(198))==d.p.solid &&
            bar.at(d.px(182),d.px(198))!=d.p.solid;
    for (auto text:{Splash::permission,Splash::installing,L"Xong"}) {
        d.show(text,100);
        Shot frame(w);
        ok=ok && frame.bits && frame.at(d.px(220),d.px(198))==d.p.solid;
    }
    d.fail(Splash::downloadError);
    Shot failure(w,true);
    DestroyWindow(w);
    return ok && !Writer::get().trimmed;
}

// A child replaces its parent's pixels, so its corners must repeat what the
// parent paints there. Without a system material nothing may stay translucent.
bool App::checkSurfaces() {
    // Where each visible child lies, inside its window and apart from the others.
    std::vector<RECT> placed;
    auto within=[&](HWND window,HWND parent,RECT &r) {
        RECT area{},overlap{};
        GetClientRect(parent,&area);
        GetWindowRect(window,&r);
        MapWindowPoints(nullptr,parent,reinterpret_cast<POINT *>(&r),2);
        if (r.left<0 || r.top<0 || r.right>area.right || r.bottom>area.bottom) return false;
        for (const RECT &other:placed) if (IntersectRect(&overlap,&r,&other)) return false;
        placed.push_back(r);
        return true;
    };
    for (bool glass:{true,false}) {
        p=dress(win,dark,glass);
        const Shot below(win);
        if (!below.bits || (!glass && !below.opaque()) ||
            below.at(px(100),px(450))==below.at(px(side+8),px(450))) return false;
        placed.clear();
        for (int i=0;i<Count;++i) {
            const bool visible=(GetWindowLongW(child[i],GWL_STYLE)&WS_VISIBLE)!=0;
            if (visible!=shown(i)) return false;
            if (!visible) continue;
            RECT r{};
            if (!within(child[i],win,r)) return false;
            if (i==Sample) continue;
            const Shot face(child[i]);
            if (!glass && !face.opaque()) return false;
            auto same=[&](int x,int y) { return face.at(x,y)==below.at(r.left+x,r.top+y); };
            // The shared track only leaves the outer corners free.
            const auto group=track(i);
            if (i==group.first && (!same(0,0) || !same(0,face.h-1))) return false;
            if (i==group.first+group.count-1 && (!same(face.w-1,0) || !same(face.w-1,face.h-1))) return false;
            if (i==UpdateButton && same(px(9),px(20))) return false;
            if (switches(i)) {
                for (int col=0;col<face.w;++col) if (!same(col,0)) return false;
                for (int row=0;row<face.h;++row) if (!same(0,row)) return false;
            }
        }
        if (!panel) continue;
        RECT area{};
        if (!within(panel->wnd,win,area)) return false;
        panel->p=p;
        const Shot sheet(panel->wnd);
        if (!glass && !sheet.opaque()) return false;
        // The page continues the window without a seam.
        for (int col=0;col<sheet.w;++col) if (sheet.at(col,0)!=below.at(area.left+col,area.top)) return false;
        for (int row=0;row<sheet.h;++row) if (sheet.at(0,row)!=below.at(area.left,area.top+row)) return false;
        placed.clear();
        for (const auto &f:panel->fields) {
            RECT r{};
            const HWND control=GetDlgItem(panel->wnd,f.id);
            if (!within(control,panel->wnd,r)) return false;
            if (f.native() || (f.id>=I_RULE && f.id<I_RULE+4)) continue;
            const Shot face(control);
            if ((!glass && !face.opaque()) || face.at(0,0)!=sheet.at(r.left,r.top) ||
                face.at(face.w-1,face.h-1)!=sheet.at(r.right-1,r.bottom-1)) return false;
        }
    }
    return true;
}

// The pages with tables and shortcuts, on real settings in the private hive.
bool App::checkPanels() {
    tray.exe=L"editor.exe";
    for (bool late:{false,true}) for (Page next:{AppsPage,MacrosPage}) {
        click(late?Dark:Light);
        show(next);
        if (!panel || panel->dark!=late) return false;
        auto &d=*panel;
        HWND w=d.wnd;
        RECT area{},bounds{};
        GetClientRect(w,&area);
        GetWindowRect(w,&bounds);
        bool ok=area.right==bounds.right-bounds.left && area.bottom==bounds.bottom-bounds.top &&
                SendMessageW(w,WM_NCHITTEST,0,MAKELPARAM(bounds.left+50,bounds.top+20))==HTCLIENT;
        {
            const Shot shot(w,true);
            auto pixel=[&](int x,int y) { return shot.at(d.px(x),d.px(y)); };
            if (pixel(4,40)==pixel(30,40)) ok=false;
            if ((pixel(482,384)!=d.p.solid || pixel(23,300)!=d.p.field)) ok=false;
            // Light starts empty and shows the hint.
            if (!late) {
                bool cue=false;
                for (int x=60;x<240;++x) if (pixel(x,267)!=d.p.field) cue=true;
                if (!cue) ok=false;
            }
        }
        for (HWND control=GetWindow(w,GW_CHILD);control;control=GetWindow(control,GW_HWNDNEXT))
            if ((GetWindowLongW(control,GWL_STYLE)&(WS_BORDER|WS_VSCROLL|WS_HSCROLL)) ||
                (GetWindowLongW(control,GWL_EXSTYLE)&WS_EX_CLIENTEDGE)) ok=false;
        // Dark reopens the row that light saved in the private hive.
        if (SendDlgItemMessageW(w,I_LIST,LB_GETCOUNT,0,0)!=(late?1:0)) ok=false;
        if (late) {
            SendDlgItemMessageW(w,I_LIST,LB_SETCURSEL,0,0);
            SendMessageW(w,WM_COMMAND,MAKEWPARAM(I_LIST,LBN_SELCHANGE),
                         reinterpret_cast<LPARAM>(GetDlgItem(w,I_LIST)));
            if (!IsWindowEnabled(GetDlgItem(w,I_DELETE))) ok=false;
        }
        if (d.macroPage()) {
            if (!(GetWindowLongW(GetDlgItem(w,I_VALUE),GWL_STYLE)&ES_MULTILINE)) ok=false;
            // Vietnamese goes into the text of a macro, never into its name.
            Preferences body=prefs,name=prefs;
            composeInside(body,GetDlgItem(w,I_VALUE));
            composeInside(name,GetDlgItem(w,I_NAME));
            if (body.excluded || body.toggleKey || body.tracksMacros() || !name.excluded) ok=false;
        } else {
            if (!late) SendDlgItemMessageW(w,I_RULE+ForceE,BM_CLICK,0,0);
            if (d.choice!=ForceE) ok=false;
        }
        const auto name=d.macroPage()?L"vn":L"code.exe";
        if (!late && ok) {
            SetDlgItemTextW(w,I_NAME,name);
            if (d.macroPage()) SetDlgItemTextW(w,I_VALUE,L"Việt\r\nNam");
            SendDlgItemMessageW(w,I_SAVE,BM_CLICK,0,0);
        } else if (value(GetDlgItem(w,I_NAME))!=name ||
                   (d.macroPage() && value(GetDlgItem(w,I_VALUE))!=L"Việt\r\nNam")) ok=false;
        const auto before=Preferences::read();
        SendDlgItemMessageW(w,I_ENABLE,BM_CLICK,0,0);
        const auto after=Preferences::read();
        if (d.macroPage()?after.macros==before.macros:after.remember==before.remember) ok=false;
        show(MainPage);
        if (IsWindow(w) || panel || !ok) return false;
    }
    tray.exe.clear();
    click(Light);
    return true;
}

// The themed menu keeps the keyboard contract of the native one.
bool App::checkMenu() {
    const RECT place{100,100,300,140};
    HMENU popup=CreatePopupMenu();
    bool ok=popup!=nullptr;
    if (popup) {
        AppendMenuW(popup,MF_STRING,Light,L"Sáng");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,Dark,L"Tối");
        AppendMenuW(popup,MF_STRING|MF_GRAYED,System,L"Hệ thống");
    }
    if (ok) {
        Menu menu(win,dark,dpi,false);
        ok=menu.open(popup,place) && menu.key(VK_DOWN) && !menu.key(VK_ESCAPE) && !menu.result();
    }
    if (ok) {
        Menu menu(win,dark,dpi,false);
        // Down steps over the line, up wraps past the disabled last row.
        ok=menu.open(popup,place) && menu.key(VK_HOME);
        const Shot rest(menu.window());
        ok=ok && menu.key(VK_DOWN);
        const Shot moved(menu.window());
        ok=ok && !std::equal(rest.bits,rest.bits+rest.w*rest.h,moved.bits) &&
           menu.key(VK_DOWN) && menu.key(VK_UP) && !menu.key(VK_RETURN) && menu.result()==Dark;
    }
    if (ok) {
        // Closing from outside must not swallow what was already queued: the
        // hook types nothing until its refresh message has arrived.
        auto pump=[] {
            for (MSG msg{};PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);) DispatchMessageW(&msg);
        };
        show(PreviewPage);
        pump();
        std::thread([this] {
            PostMessageW(win,WM_COMMAND,MAKEWPARAM(base+MainPage,BN_CLICKED),0);
            SendNotifyMessageW(win,WM_CANCELMODE,0,0);
        }).join();
        ok=!Menu(win,dark,dpi,false).track(popup,place);
        pump();
        ok=ok && page==MainPage;
    }
    if (popup) DestroyMenu(popup);
    return ok;
}

bool checkTraySettings() {
    Startup startup;
    HKEY root=HKEY_CURRENT_USER;
    wchar_t value[261]{},module[MAX_PATH]{};
    DWORD bytes=sizeof(value);
    const auto runKey=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if (startup.enabled() || !startup.set(true) || !startup.enabled() ||
        RegGetValueW(root,runKey,L"SKey",RRF_RT_REG_SZ,nullptr,value,&bytes)!=ERROR_SUCCESS ||
        !GetModuleFileNameW(nullptr,module,MAX_PATH) || value!=L"\""+std::wstring(module)+L"\" --tray" ||
        !startup.set(false) || startup.enabled() ||
        RegGetValueW(root,runKey,L"SKey",RRF_RT_REG_SZ,nullptr,value,&bytes)!=ERROR_FILE_NOT_FOUND) return false;

    Tray published;
    published.exe=L"editor.exe";
    published.installed=published.shownEnabled=true;
    if (published.refreshState() || !published.effective.toggle(published.exe) ||
        published.effective.enabled || !published.refreshState() || published.effective.enabled) return false;
    published.shownEnabled=false;
    return !published.refreshState() && saveRule(published.exe,Exclude) &&
           published.refreshState() && published.effective.excluded;
}

bool App::checkFlyout() {
    openFlyout();
    if (!fly.wnd || IsWindowVisible(fly.wnd) || fly.height()!=472 ||
        !selected(HookMode) || prefs.backend!=InputBackend::Hook) return false;
    tray.exe=L"editor.exe";
    openFlyout();
    if (fly.height()!=504) return false;
    for (UINT scale:{96u,120u,144u}) {
        fly.dpi=scale;
        int w=fly.px(312),h=fly.px(504);
        SetWindowPos(fly.wnd,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        auto hit=[&](int x,int y) { return flyoutHit(MAKELPARAM(fly.px(x),fly.px(y))); };
        const int hook=hit(190,72),ime=hit(260,72);
        if (hook<0 || ime<0) return false;
        activateItem(ime);
        if (prefs.backend!=InputBackend::TSF) return false;
        activateItem(hook);
        if (prefs.backend!=InputBackend::Hook) return false;
        activateItem(hit(56,190));
        if (prefs.flags()!=(SK_NO_SPELL|SK_NO_RESTORE) || prefs.macros || prefs.remember) return false;
        activateItem(hit(145,190));
        if (!prefs.macros || prefs.remember) return false;
        activateItem(hit(244,190));
        if (!prefs.remember || !prefs.macros || prefs.spelling) return false;
        click(Spelling);
        click(ToggleMacros);
        click(ToggleRemember);
        if (prefs.flags()!=0 || prefs.macros || prefs.remember) return false;
        admin=true;
        tray.effective.forced=true;
        const int shield=hit(150,466);
        if (shield<0 || fly.item(shield,admin).command!=RunAdmin ||
            lstrcmpW(fly.item(shield,admin).name,L"Đã bật Admin") || hit(118,72)!=-1) return false;
        fly.focus=hit(56,466);
        SendMessageW(fly.wnd,WM_KEYDOWN,VK_RIGHT,0);
        if (fly.focus!=shield || !IsWindowEnabled(child[AdminSwitch]) || !on(AdminSwitch)) return false;
        fly.focus=-1;
        admin=false;
        tray.effective.forced=false;
        if (hit(150,466)!=shield || lstrcmpW(fly.item(shield,admin).name,L"Chạy Admin") ||
            hit(118,72)<0) return false;
        for (int mode:{Light,Dark}) {
            click(mode);
            auto pixel=[&](const Shot &shot,int x,int y) { return shot.at(fly.px(x),fly.px(y)); };
            const Shot shot(fly.wnd);
            // Active language, selected and idle input mode, lit option, list.
            if (shot.w!=w || shot.h!=h || pixel(shot,28,72)!=p.solid ||
                pixel(shot,171,72)==pixel(shot,240,72) || shot.at(2,2)==pixel(shot,28,302) ||
                shot.at(w-1,h-1)!=shot.at(0,0)) return false;
            click(Spelling);
            activateItem(ime);
            const Shot next(fly.wnd);
            if (pixel(next,28,190)==pixel(shot,28,190) || pixel(next,171,72)!=pixel(shot,240,72)) return false;
            click(Spelling);
            activateItem(hook);
            // An update lights its row and marks the settings button.
            if (pixel(shot,64,451)==p.amber) return false;
            available.version="0.7.0";
            const Shot offer(fly.wnd);
            available={};
            if (pixel(offer,246,409)==pixel(shot,246,409) || pixel(offer,64,451)!=p.amber) return false;
        }
    }
    tray.exe.clear();
    click(Light);
    return true;
}

// Hidden-window CI path. It uses standard Windows controls and never
// touches saved preferences, starts an external process or registers TSF.
// Real registry operations run under a private HKCU instead of the user's
// Run key and input preferences.
bool App::check() {
    const auto path=L"Software\\SKeyTrayTest-"+std::to_wstring(GetCurrentProcessId());
    HKEY root=nullptr;
    DWORD created=0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_ALL_ACCESS,
                        nullptr,&root,&created)!=ERROR_SUCCESS) return false;
    if (created!=REG_CREATED_NEW_KEY) { RegCloseKey(root); return false; }
    bool ok=RegOverridePredefKey(HKEY_CURRENT_USER,root)==ERROR_SUCCESS;
    // A new account starts without spelling checks. The checks below need them.
    ok=ok && prefs.flags()==(SK_NO_SPELL|SK_NO_RESTORE);
    click(Spelling);
    ok=ok && checkPanels() && checkTraySettings() && checkFlyout() && checkMenu() && checkWindow();
    if (RegOverridePredefKey(HKEY_CURRENT_USER,nullptr)!=ERROR_SUCCESS) ok=false;
    RegCloseKey(root);
    return RegDeleteTreeW(HKEY_CURRENT_USER,path.c_str())==ERROR_SUCCESS && ok;
}

bool App::checkWindow() {
    auto sendKeys=[&](Control edit,const wchar_t *keys) {
        for (;*keys;++keys) SendMessageW(child[edit],WM_CHAR,*keys,1);
    };
    auto press=[&](int id) {
        SendMessageW(win,WM_COMMAND,MAKEWPARAM(base+id,BN_CLICKED),reinterpret_cast<LPARAM>(child[id]));
    };
    if (!testing || page!=MainPage || !value(child[Sample]).empty() || (!tip && !tooltips())) return false;
    if (adminArgs(12,true,false)!=L"--handoff=12" || adminArgs(12,true,true)!=L"--tray --handoff=12" ||
        adminArgs(12,false,false)!=L"--tray --handoff=12") return false;
    for (const std::wstring prefix:{L"--handoff=",L"--tray --handoff="}) {
        if (!handoffFrom(prefix+L"12",12) || handoffFrom(prefix+L"123",12) ||
            handoffFrom(prefix+L"12",123) || handoffFrom(prefix+L"12 --show",12)) return false;
    }
    RECT client{};
    GetClientRect(win,&client);
    if (client.right!=px(width) || client.bottom!=px(height)) return false;
    auto hit=[&](int x,int y) {
        POINT pt{px(x),px(y)};
        ClientToScreen(win,&pt);
        return SendMessageW(win,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
    };
    if (hit(100,30)!=HTCAPTION || hit(400,30)!=HTCAPTION || hit(100,90)!=HTCLIENT || hit(400,100)!=HTCLIENT)
        return false;
    for (int id:{Minimize,ClosePanel})
        if (hit(layout[id].x+20,30)!=HTCLIENT) return false;
    if (Preferences::decode(0x56530104ul).modern ||
        Preferences::decode(0x56530104ul).method!=SK_VNI) return false;
    // Whatever the tray panel sets, the window sets too: with a control or on
    // the pages checked above.
    for (const auto &item:Flyout::items) {
        const int command=item.command==ToggleTheme?Dark:item.command;
        const bool paged=command==AppRule || (command>=OpenPage && command<OpenPage+AnyPage);
        const bool spoken=command==Vietnamese || command==English || command==Quit;
        if (!paged && !spoken &&
            std::none_of(std::begin(layout),std::end(layout),
                         [&](const Placement &r) { return r.command==command; })) return false;
    }
    // The examples in the tooltips are what the engine does.
    auto typed=[&](int method,std::initializer_list<int> toggles,const wchar_t *keys) {
        const auto before=prefs;
        press(method);
        for (int id:toggles) press(id);
        press(PreviewPage);
        press(Clear);
        sendKeys(Sample,keys);
        const auto result=value(child[Sample]);
        press(Clear);
        prefs=before;
        press(MainPage);
        return result;
    };
    if (typed(TelexMethod,{},L"as dd w ")!=L"á đ ư " || typed(VniMethod,{},L"a1 d9 ")!=L"á đ " ||
        typed(SimpleOneMethod,{},L"w tw ")!=L"w tw " || typed(SimpleTwoMethod,{},L"w tw ")!=L"w tư " ||
        typed(TelexMethod,{Traditional},L"hoaf hoef thuyr ")!=L"hòa hòe thủy " ||
        typed(TelexMethod,{Modern},L"hoaf hoef thuyr ")!=L"hoà hoè thuỷ " ||
        typed(TelexMethod,{},L"text ")!=L"text " || typed(TelexMethod,{SpellingSwitch},L"text ")!=L"tẽt " ||
        typed(VniMethod,{},L"win11 ")!=L"win11 " || typed(VniMethod,{SpellingSwitch},L"win11 ")!=L"win1 " ||
        typed(TelexMethod,{},L"tieengs ")!=L"tiếng " || typed(TelexMethod,{FreeSwitch},L"tieengs ")!=L"tieengs " ||
        typed(VniMethod,{},L"tie6ng1 ")!=L"tiếng " || typed(VniMethod,{FreeSwitch},L"tie6ng1 ")!=L"tie6ng1 " ||
        typed(TelexMethod,{InitialsSwitch},L"zoo fas was ")!=L"zô fá wá " ||
        typed(VniMethod,{InitialsSwitch},L"zo6 fa1 wa1 ")!=L"zô fá wá ") return false;
    // F, J, W and Z are offered exactly where they change what is typed.
    for (int method=TelexMethod;method<=SimpleTwoMethod;++method) for (bool spelling:{true,false}) {
        const auto keys=method==VniMethod?L"wa fa1 ":L"wa fas ";
        const auto before=typed(method,spelling?std::initializer_list<int>{}:std::initializer_list<int>{SpellingSwitch},keys);
        const auto after=typed(method,spelling?std::initializer_list<int>{InitialsSwitch}:
                                      std::initializer_list<int>{SpellingSwitch,InitialsSwitch},keys);
        const auto saved=prefs;
        prefs.method=static_cast<uint8_t>(method-TelexMethod);
        prefs.spelling=spelling;
        const bool useful=offered(InitialsSwitch);
        prefs=saved;
        if (useful!=(before!=after)) return false;
    }
    for (int i=0;i<Count;++i) if (const auto *words=about(i)) {
        wchar_t text[256]{};
        TTTOOLINFOW tool{};
        tool.cbSize=sizeof(tool);
        tool.hwnd=win;
        tool.uId=reinterpret_cast<UINT_PTR>(child[i]);
        tool.lpszText=text;
        SendMessageW(tip,TTM_GETTEXTW,256,reinterpret_cast<LPARAM>(&tool));
        if (std::wstring(text)!=words) return false;
    }
    // A shortcut is stored once its keys are released, and never twice.
    auto keys=[&](int id,std::initializer_list<WPARAM> pressed) {
        press(id);
        for (WPARAM vk:pressed) { capture(vk); commit(); }
        const auto stored=Preferences::read();
        return recording<0 && stored.toggleKey==prefs.toggleKey &&
               stored.restoreKey==prefs.restoreKey && stored.escape==prefs.escape;
    };
    if (!keys(ChordButton,{VK_DELETE}) || prefs.toggleKey || !keys(RestoreButton,{VK_F9}) ||
        prefs.restoreKey!=VK_F9 || keys(ChordButton,{VK_F9}) || !clash || prefs.toggleKey ||
        !keys(ChordButton,{VK_F9,VK_F8}) || prefs.toggleKey!=VK_F8 ||
        !keys(ChordButton,{VK_ESCAPE}) || prefs.toggleKey!=VK_F8 ||
        !keys(RestoreButton,{VK_BACK}) || prefs.escape || !keys(RestoreButton,{VK_ESCAPE}) ||
        !prefs.escape || prefs.restoreKey!=VK_ESCAPE) return false;
    // A key that cannot join the chord takes back what was held before it.
    press(ChordButton);
    capture(VK_F7);
    capture(VK_MENU);
    commit();
    if (recording!=ChordButton || prefs.toggleKey!=VK_F8) return false;
    record(-1);
    prefs.toggleKey=Preferences::defaultToggle;
    if (!prefs.saveShortcuts()) return false;
    press(GamesSwitch);
    if (prefs.games || !Preferences::decode(0x56530104ul).games) return false;
    press(GamesSwitch);
    if (!prefs.autoUpdate) return false;
    click(AutoUpdate);
    if (prefs.autoUpdate) return false;
    available.version="0.7.0";
    updateIndicators();
    if (hit(640,30)!=HTCLIENT || layout[UpdateButton].command!=InstallUpdate) return false;
    available={};
    updateIndicators();
    if (hit(640,30)!=HTCAPTION) return false;
    click(AutoUpdate);
    click(SetTelex);
    press(PreviewPage);
    if (page!=PreviewPage) return false;
    sendKeys(Sample,L"Hoaf ");
    if (value(child[Sample])!=L"Hòa ") return false;
    sendKeys(Sample,L"vao \bf tie  \b\bengs xin chao\b\b\b\b\bf");
    if (value(child[Sample])!=L"Hòa vào tiếng xìn") return false;
    press(Clear);
    press(MainPage);
    press(Modern);
    if (!Preferences::decode(prefs.encode()).modern) return false;
    press(PreviewPage);
    sendKeys(Sample,L"Hoaf ");
    if (value(child[Sample])!=L"Hoà ") return false;
    press(Clear);
    sendKeys(Sample,L"tieengs ");
    if (value(child[Sample])!=L"tiếng ") return false;
    sendKeys(Sample,L"bafc,");
    if (value(child[Sample])!=L"tiếng bafc,") return false;
    press(Clear);
    sendKeys(Sample,L"tooo toool rooof, dooors ");
    if (value(child[Sample])!=L"too tool roof, doors ") return false;
    press(Clear);
    sendKeys(Sample,L"as\x1b");
    if (value(child[Sample])!=L"as") return false;
    press(Clear);
    sendKeys(Sample,L"bafc");
    SendMessageW(child[Sample],EM_SETSEL,0,0);
    sendKeys(Sample,L",");
    if (value(child[Sample])!=L",bàc") return false;
    press(Clear);
    press(MainPage);
    press(VniMethod);
    if (!selected(VniMethod) || selected(TelexMethod)) return false;
    press(PreviewPage);
    sendKeys(Sample,L"tie61ng\b");
    if (value(child[Sample])!=L"tiến") return false;
    press(Clear);
    press(MainPage);
    press(TypeEnglish);
    press(PreviewPage);
    sendKeys(Sample,L"a1");
    if (value(child[Sample])!=L"a1") return false;
    press(MainPage);
    press(TypeVietnamese);
    click(ToggleRemember);
    if (!prefs.remember || !Preferences::decode(prefs.encode()).remember) return false;
    click(SimpleOne);
    if (prefs.flags()!=SK_SIMPLE1 || Preferences::decode(prefs.encode()).method!=2) return false;
    click(SimpleTwo);
    if (prefs.flags()!=SK_SIMPLE2 || Preferences::decode(prefs.encode()).method!=3) return false;
    click(Spelling); click(FreeTone); click(FJWZ);
    if (Preferences::decode(prefs.encode()).flags()!=
        (SK_SIMPLE2|SK_NO_SPELL|SK_NO_RESTORE|SK_STRICT|SK_FJWZ)) return false;
    click(Spelling); click(FreeTone); click(FJWZ);
    press(PreviewPage);
    press(Clear);
    sendKeys(Sample,L"w ");
    if (value(child[Sample])!=L"w ") return false;
    click(SetTelex);
    press(Clear);
    size_t bad=0;
    Macros imported;
    if (!parseMacros(L"\ufeff; EVKey\r\n[test]\r\nDN:Đà Nẵng\nqq=Lưu\\nÝ\nABC\t123",imported,bad) ||
        imported.size()!=3 || imported[L"qq"]!=L"Lưu\nÝ" || imported[L"abc"]!=L"123") return false;
    if (parseMacros(L"good:ok\nbad",imported,bad) || bad!=2 || imported.size()!=3) return false;
    prefs.entries=std::make_shared<Macros>(std::move(imported));
    prefs.macros=true;
    sendKeys(Sample,L"dn ");
    if (value(child[Sample])!=L"Đà Nẵng ") return false;
    prefs.macrosOff=true;
    press(Clear);
    press(TypeEnglish);
    sendKeys(Sample,L"DN ");
    if (value(child[Sample])!=L"Đà Nẵng ") return false;
    press(TypeVietnamese);
    press(MainPage);
    Preferences sample;
    sample.remember=true;
    sample.apply(RememberE,false);
    if (sample.enabled || sample.forced) return false;
    sample.apply(ForceV,true);
    if (!sample.enabled || !sample.forced || sample.excluded) return false;
    sample.apply(Automatic,game(L"cs2.exe",{}));
    if (sample.enabled || !sample.excluded) return false;
    if (!validChord(Preferences::defaultToggle) || validChord('A') ||
        !validChord(MAKEWORD(0,HOTKEYF_CONTROL|HOTKEYF_SHIFT))) return false;
    if (versionStatus("v0.7.0")!=UpdateStatus::NewVersion ||
        versionStatus("v0.6.3")!=UpdateStatus::Current ||
        versionStatus("v0.7.0-rc")!=UpdateStatus::Unavailable) return false;
    auto trayIcon=[&](Rule rule,WORD expected) {
        sample.apply(rule,false);
        HICON icon=Tray::icon(sample);
        if (!icon) return false;
        ICONINFOEXW info{};
        info.cbSize=sizeof(info);
        bool loaded=GetIconInfoExW(icon,&info)!=FALSE;
        DestroyIcon(icon);
        if (!loaded) return false;
        DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        return info.wResID==expected;
    };
    if (!trayIcon(ForceV,IDI_TRAY_V) || !trayIcon(ForceE,IDI_TRAY_E) ||
        !trayIcon(Exclude,IDI_TRAY_OFF)) return false;
    press(HookMode);
    if (prefs.backend!=InputBackend::Hook || !selected(HookMode)) return false;
    press(TsfMode);
    if (prefs.backend!=InputBackend::TSF || !selected(TsfMode)) return false;
    // Windows shows focus cues after keyboard use only. Always draw them here.
    SendMessageW(win,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    SetFocus(child[TypeVietnamese]);
    const UINT original=dpi;
    // Model a small monitor even on a large CI display.
    MINMAXINFO limits{};
    limits.ptMaxTrackSize={1366,768};
    SendMessageW(win,WM_GETMINMAXINFO,0,reinterpret_cast<LPARAM>(&limits));
    if (limits.ptMaxTrackSize.x<2*width || limits.ptMaxTrackSize.y<2*height) return false;
    for (UINT scale:{96u,120u,144u,192u}) {
        dpi=scale;
        position();
        const RECT size=frame();
        if (!SetWindowPos(win,nullptr,0,0,size.right,size.bottom,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE) ||
            !GetClientRect(win,&client) || client.right!=size.right || client.bottom!=size.bottom) return false;
        for (int theme:{Light,Dark}) {
            click(theme);
            if (dark!=(theme==Dark)) return false;
            for (int next=0;next<AnyPage;++next) {
                press(next);
                if (page!=next || !selected(next) || !checkSurfaces()) return false;
            }
            // An update adds a button to every page and an action to the last.
            available.version="0.7.0";
            updateIndicators();
            if (!checkSurfaces() || !checkSplash(dpi,dark,available)) return false;
            available={};
            updateIndicators();
        }
    }
    dpi=original;
    position();
    click(Light);
    if (dark) return false;
    press(MainPage);
    return page==MainPage && !panel;
}

int run(HINSTANCE instance,int display,const std::wstring &command) {
    if (command.rfind(L"--install=",0)==0) {
        DWORD id=0;
        for (size_t i=10;i<command.size();++i) {
            if (command[i]<L'0' || command[i]>L'9') return 1;
            id=id*10+command[i]-L'0';
        }
        HWND host=static_cast<HWND>(ULongToHandle(id));
        if (!GetPropW(host,Splash::stage)) return 1;
        return Splash(systemDark(),host,version).run(nullptr)==-1?1:0;
    }
    const bool testing=command==L"--self-test" || command==L"--test";
    bool trayOnly=command==L"--tray" || command.rfind(L"--tray --handoff=",0)==0;
    if (!testing) {
        HWND opened=FindWindowW(companion_class,nullptr);
        // ShellExecuteEx can start the elevated process before returning to
        // the original message loop. Let that instance remove its hook first.
        DWORD pid=0;
        if (opened && GetWindowThreadProcessId(opened,&pid) &&
            handoffFrom(command,pid) && elevated()) {
            if (HANDLE original=OpenProcess(SYNCHRONIZE,FALSE,pid)) {
                WaitForSingleObject(original,10000);
                CloseHandle(original);
            }
            opened=FindWindowW(companion_class,nullptr);
        }
        if (opened) {
            if (!trayOnly) {
                ShowWindowAsync(opened,SW_RESTORE);
                SetForegroundWindow(opened);
            }
            return 0;
        }
    }
    const auto expected=testing?std::wstring{}:takeExpectedUpdate();
    if (!expected.empty()) trayOnly=true;
    App app;
    app.instance=instance;
    app.testing=testing;
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpszClassName=sk_win::companion_class;
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(ID_APPICON));
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.lpfnWndProc=App::proc;
    if (!wc.hIcon || !RegisterClassW(&wc)) return 2;
    WNDCLASSW popup{};
    popup.hInstance=instance;
    popup.lpszClassName=Flyout::className;
    popup.hCursor=wc.hCursor;
    popup.lpfnWndProc=App::flyoutProc;
    if (!RegisterClassW(&popup)) return 2;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    app.dpi=fitted(GetDpiForSystem(),work,width,height);
    const int w=app.px(width),h=app.px(height);
    HWND wnd=CreateWindowExW(0,wc.lpszClassName,L"SKey",windowStyle,
        (work.right+work.left-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,&app);
    if (!wnd) return 3;
    if (testing) {
        bool passed=app.check();
        DestroyWindow(wnd);
        return passed?0:4;
    }
    if (!trayOnly) {
        ShowWindow(wnd,display);
        UpdateWindow(wnd);
        SendMessageW(wnd,WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        SetFocus(app.first());
    } else trimMemory();
    if (expected==L"SKey v"+std::wstring(version)) app.tray.balloon(wnd,expected,L"Đã cập nhật xong.");
    MSG msg{};
    WORD modifierChord=0;
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        if (msg.hwnd==app.fly.wnd && app.fly.wnd) {
            modifierChord=0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            continue;
        }
        // A shortcut being recorded must not run. Undispatched, Alt + Space
        // doesn't open the system menu either. Alt + F4 still closes.
        if (app.recording>=0 && msg.hwnd==app.child[app.recording] && msg.message>=WM_KEYFIRST &&
            msg.message<=WM_KEYLAST && msg.wParam!=VK_TAB &&
            !(msg.message==WM_SYSKEYDOWN && msg.wParam==VK_F4)) {
            modifierChord=0;
            if (msg.message==WM_KEYUP || msg.message==WM_SYSKEYUP) app.commit();
            else if ((msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) && !(msg.lParam&(1L<<30)))
                app.capture(msg.wParam);
            continue;
        }
        if (msg.message==WM_KEYUP || msg.message==WM_SYSKEYUP) {
            if (modifier(msg.wParam)&HIBYTE(modifierChord)) {
                if (modifierChord==app.prefs.toggleKey) app.click(app.prefs.enabled?TypeEnglish:TypeVietnamese);
                else if (app.page==PreviewPage && app.state.length && app.prefs.escape &&
                         modifierChord==app.prefs.restoreKey)
                    app.type(app.child[Sample],SK_ESCAPE);
                modifierChord=0;
            }
        }
        if (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) {
            modifierChord=0;
            if (modifier(msg.wParam)) {
                auto chord=chordFor(msg.wParam);
                if (chord && (chord==app.prefs.toggleKey || chord==app.prefs.restoreKey)) {
                    modifierChord=chord;
                    continue;
                }
            }
            if (shortcut(app.prefs.toggleKey,msg.wParam)) {
                if (!(msg.lParam&(1L<<30))) app.click(app.prefs.enabled?TypeEnglish:TypeVietnamese);
                continue;
            }
            if (app.page==PreviewPage && app.prefs.escape && app.state.length &&
                app.state.literal!=SK_EXPLICIT && shortcut(app.prefs.restoreKey,msg.wParam)) {
                app.type(app.child[Sample],SK_ESCAPE);
                continue;
            }
            if (!modifier(msg.wParam) && (pressed(VK_CONTROL)||pressed(VK_MENU))) app.reset();
        }
        if (msg.message==WM_KEYDOWN) {
            if (msg.wParam==VK_ESCAPE && app.page!=MainPage &&
                (!app.prefs.escape || app.prefs.restoreKey!=VK_ESCAPE || !app.state.length || app.state.literal==SK_EXPLICIT)) {
                app.show(MainPage);
                continue;
            }
            if (msg.wParam==VK_TAB) {
                SendMessageW(wnd,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
                auto next=GetNextDlgTabItem(wnd,GetFocus(),GetKeyState(VK_SHIFT)<0);
                if (next) SetFocus(next);
                continue;
            }
            if (msg.wParam==VK_RETURN && (SendMessageW(msg.hwnd,WM_GETDLGCODE,0,0)&DLGC_BUTTON)) {
                SendMessageW(msg.hwnd,BM_CLICK,0,0);
                continue;
            }
            if ((msg.wParam==VK_UP || msg.wParam==VK_DOWN) && msg.hwnd==app.child[app.page]) {
                app.show(static_cast<Page>((app.page+(msg.wParam==VK_UP?AnyPage-1:1))%AnyPage));
                SetFocus(app.child[app.page]);
                continue;
            }
            // AltGr types a character in the edits and also reports Ctrl.
            if (GetKeyState(VK_CONTROL)<0 && GetKeyState(VK_MENU)>=0 && msg.wParam>='1' && msg.wParam<'1'+AnyPage) {
                app.show(static_cast<Page>(msg.wParam-'1'));
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int display) {
    if (command && !lstrcmpW(command,L"--check-update")) {
        try { return writeUpdateResult(queryRelease()); }
        catch (...) { return writeUpdateResult({}); }
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    return run(instance,display,command?command:L"");
}
