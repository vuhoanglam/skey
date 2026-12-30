#pragma once
#include "dialogs.hpp"
#include "updates.hpp"

namespace sk_win {
// The download and the extracted installer use the same modal dialog. Its
// message loop keeps dispatching the keyboard hook while the worker waits.
struct Splash : Dialog {
    static constexpr wchar_t handoff[]=L"SKey.Update";
    static constexpr wchar_t stage[]=L"SKey.Stage";
    static constexpr UINT presented=WM_APP+13;
    static constexpr wchar_t permission[]=L"Chờ bạn đồng ý cấp quyền…";
    static constexpr wchar_t installing[]=L"Đang cài đặt…";
    static constexpr wchar_t downloadError[]=L"Không tải được bộ cài hoặc mã SHA-256 không khớp.";
    HWND host; // private, hidden status window owned by windows.nsi
    HWND previous=nullptr;
    const ReleaseInfo *release;
    std::shared_ptr<UpdateJob> job;
    std::wstring label,status;
    unsigned progress=0;
    bool error=false,waiting=false,painted=false;
    DWORD since=0;

    Splash(bool night,HWND installer,const wchar_t *version,const ReleaseInfo *update=nullptr)
        : Dialog(night),host(installer),release(update),label(update?update->label():L"SKey v"+std::wstring(version)) {}
    int span() const override { return 300; }
    int height() const override { return 300; }
    bool caption(int,int y) const override { return !error || y<226; }
    void layout() override {
        if (release) fields.push_back({IDOK,156,226,112,36,L"Thử lại"});
        fields.push_back({IDCANCEL,release?32:94,226,112,36,L"Đóng"});
    }
    void position(HWND w,const RECT *suggested) override {
        if (!suggested && host) {
            HWND app=FindWindowW(companion_class,nullptr);
            if (app) previous=static_cast<HWND>(GetPropW(app,handoff));
            if (previous) dark=GetPropW(previous,handoff)!=nullptr;
        }
        place(w,suggested,previous);
    }
    void paint(HWND,ui::Paint &c) const override {
        c.canvas(span(),height(),p);
        c.logo(114,error?32:58,72);
        c.text(status.c_str(),22,error?108:144,256,error?108:38,15,error?p.danger:p.ink,
               false,ui::StringAlignmentCenter,error);
        if (error) return;
        c.box(42,196,216,4,2,p.well);
        if (progress) c.box(42,196,std::max(4,MulDiv(216,progress,100)),4,2,p.solid);
        c.text(label.c_str(),22,228,256,28,12,p.muted,false,ui::StringAlignmentCenter);
    }
    void show(const std::wstring &text,unsigned percent) {
        status=text;
        progress=percent;
        SetWindowTextW(wnd,(L"SKey · "+status).c_str());
        NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,wnd,OBJID_WINDOW,CHILDID_SELF);
        InvalidateRect(wnd,nullptr,FALSE);
    }
    void downloading(unsigned percent) {
        std::wstring text=L"Đang tải";
        // The footer always has room for the full release tag.
        if (label.size()<=16) {
            text+=L" bản ";
            text+=label.c_str()+6;
        }
        text+=L"…";
        if (percent) text+=L" "+std::to_wstring(percent)+L"%";
        show(text,percent);
    }
    void fail(const wchar_t *why) {
        error=true;
        show(why,0);
        for (auto &f:fields) ShowWindow(GetDlgItem(wnd,f.id),SW_SHOWNA);
        SetFocus(GetDlgItem(wnd,release?IDOK:IDCANCEL));
    }
    void start() {
        for (auto &f:fields) ShowWindow(GetDlgItem(wnd,f.id),SW_HIDE);
        error=waiting=painted=false;
        if (host) {
            show(installing,20);
            return;
        }
        downloading(0);
        try {
            job=UpdateJob::start(wnd,UpdateAction::Install,{},release);
        } catch (...) {
            fail(L"Không thể bắt đầu cập nhật.");
        }
    }
    bool init(HWND w) override {
        const BOOL still=TRUE;
        DwmSetWindowAttribute(w,3,&still,sizeof(still));
        start();
        ShowWindow(w,SW_SHOW);
        UpdateWindow(w);
        if (host) {
            DwmFlush();
            if (previous) PostMessageW(previous,presented,0,0);
            since=GetTickCount();
            if (!SetTimer(w,1,32,nullptr)) EndDialog(w,-1);
        }
        return false;
    }
    bool handle(HWND w,int id,int) override {
        if (error && id==IDCANCEL) EndDialog(w,IDCANCEL);
        if (error && id==IDOK && release) start();
        return true;
    }
    void tick() {
        auto step=reinterpret_cast<UINT_PTR>(GetPropW(host,stage));
        if (!step) { EndDialog(wnd,-1); return; } // installer disappeared
        if (!painted) {
            // Give the old instance a chance to unhook before taskkill.
            if (previous && IsWindow(previous) && GetTickCount()-since<500) return;
            painted=true;
            SetPropW(host,L"SKey.Ready",ULongToHandle(GetCurrentProcessId()));
        }
        if (step==2 && progress<70) show(installing,70);
        if (step!=3) return;
        KillTimer(wnd,1);
        wchar_t reason[512]{};
        if (GetWindowTextW(host,reason,512)) fail(reason);
        else {
            show(L"Xong",100);
            if (!SetTimer(wnd,2,700,nullptr)) EndDialog(wnd,IDOK);
        }
    }
    bool message(HWND w,UINT msg,WPARAM wp) override {
        if (msg==WM_TIMER && host) {
            if (wp==2) EndDialog(w,IDOK);
            else if (wp==1) tick();
        } else if (msg==update_progress && job && !waiting && wp<=100) {
            downloading(static_cast<unsigned>(wp));
        } else if (msg==update_permission && job) {
            waiting=true;
            SetPropW(GetWindow(w,GW_OWNER),handoff,w);
            if (dark) SetPropW(w,handoff,w);
            show(permission,100);
            UpdateWindow(w);
        } else if (job && (msg==update_result || msg==presented || (msg==WM_TIMER && wp==1))) {
            // The new window can be visible before ShellExecuteEx returns.
            // Only the worker can authorize quitting, never a window message.
            if (waiting && msg==presented) painted=true;
            if (!job->done) return true;
            if (job->launched==ERROR_SUCCESS) {
                if (painted || msg==WM_TIMER || !SetTimer(w,1,5000,nullptr)) EndDialog(w,IDOK);
            } else if (job->launched==ERROR_CANCELLED) EndDialog(w,IDCANCEL);
            else {
                RemovePropW(GetWindow(w,GW_OWNER),handoff);
                fail(job->installer.ready()?L"Không mở được bộ cài.":downloadError);
                job.reset();
            }
        } else return false;
        return true;
    }
};
}
