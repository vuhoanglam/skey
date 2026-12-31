// Real service, registration-free COM host. Dynamic ranges track replacement
// and caret gravity independently of SKey's state and edit plans.
#include "host.hpp"
#include "resources.h"
#include "settings.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
using namespace sk_win;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"%d: %s\n",__LINE__,#expr); std::abort(); } } while (0)
#define UNUSED_METHOD(fn,...) STDMETHODIMP fn(__VA_ARGS__) override { return E_NOTIMPL; }

template<class First, class... More>
struct Object : First, More... {
    ULONG refs=1;
    virtual ~Object()=default;
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        auto n=--refs;
        if (!n) delete this;
        return n;
    }
    STDMETHODIMP QueryInterface(REFIID id,void **out) override {
        *out=nullptr;
        if (id==IID_IUnknown || id==__uuidof(First)) *out=static_cast<First *>(this);
        ((id==__uuidof(More) ? *out=static_cast<More *>(this) : nullptr),...);
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
};

struct Range;
struct Store {
    std::wstring text;
    LONG start=0,end=0;
    std::set<Range *> ranges;
    unsigned reads=0,writes=0;
    LONG lastStart=0,lastEnd=0;
    void replace(LONG a,LONG b,const std::wstring &insert);
    void select(LONG a,LONG b) { start=a; end=b; }
};
struct Range final : Object<ITfRange> {
    Store &doc;
    LONG a,b;
    TfGravity left=TF_GRAVITY_BACKWARD,right=TF_GRAVITY_FORWARD;
    Range(Store &s,LONG x,LONG y):doc(s),a(x),b(y) { doc.ranges.insert(this); }
    ~Range() override { doc.ranges.erase(this); }
    static LONG point(ITfRange *other,TfAnchor side) {
        auto p=static_cast<Range *>(other);
        return side==TF_ANCHOR_START?p->a:p->b;
    }
    STDMETHODIMP Clone(ITfRange **out) override {
        auto r=new Range(doc,a,b);
        r->left=left;
        r->right=right;
        *out=r;
        return S_OK;
    }
    STDMETHODIMP SetGravity(TfEditCookie,TfGravity x,TfGravity y) override {
        left=x; right=y; return S_OK;
    }
    STDMETHODIMP IsEmpty(TfEditCookie,BOOL *out) override { *out=a==b; return S_OK; }
    STDMETHODIMP Collapse(TfEditCookie,TfAnchor side) override {
        a=b=point(this,side);
        return S_OK;
    }
    STDMETHODIMP IsEqualStart(TfEditCookie,ITfRange *r,TfAnchor side,BOOL *out) override {
        *out=a==point(r,side); return S_OK;
    }
    STDMETHODIMP IsEqualEnd(TfEditCookie,ITfRange *r,TfAnchor side,BOOL *out) override {
        *out=b==point(r,side); return S_OK;
    }
    STDMETHODIMP GetText(TfEditCookie,DWORD,WCHAR *out,ULONG size,ULONG *count) override {
        ++doc.reads;
        *count=static_cast<ULONG>(doc.text.copy(out,std::min<ULONG>(b-a,size),a));
        return S_OK;
    }
    STDMETHODIMP SetText(TfEditCookie,DWORD,const WCHAR *s,LONG n) override {
        ++doc.writes;
        doc.lastStart=a;
        doc.lastEnd=b;
        doc.replace(a,b,{s,static_cast<size_t>(n)});
        return S_OK;
    }
    STDMETHODIMP ShiftStart(TfEditCookie,LONG n,LONG *moved,const TF_HALTCOND *) override {
        *moved=std::clamp(a+n,0L,b)-a; a+=*moved; return S_OK;
    }
    STDMETHODIMP ShiftStartToRange(TfEditCookie,ITfRange *r,TfAnchor side) override {
        a=point(r,side); return S_OK;
    }
    STDMETHODIMP ShiftEndToRange(TfEditCookie,ITfRange *r,TfAnchor side) override {
        b=point(r,side); return S_OK;
    }
    UNUSED_METHOD(GetFormattedText,TfEditCookie,IDataObject **)
    UNUSED_METHOD(GetEmbedded,TfEditCookie,REFGUID,REFIID,IUnknown **)
    UNUSED_METHOD(InsertEmbedded,TfEditCookie,DWORD,IDataObject *)
    UNUSED_METHOD(ShiftEnd,TfEditCookie,LONG,LONG *,const TF_HALTCOND *)
    UNUSED_METHOD(ShiftStartRegion,TfEditCookie,TfShiftDir,BOOL *)
    UNUSED_METHOD(ShiftEndRegion,TfEditCookie,TfShiftDir,BOOL *)
    UNUSED_METHOD(CompareStart,TfEditCookie,ITfRange *,TfAnchor,LONG *)
    UNUSED_METHOD(CompareEnd,TfEditCookie,ITfRange *,TfAnchor,LONG *)
    UNUSED_METHOD(AdjustForInsert,TfEditCookie,ULONG,BOOL *)
    UNUSED_METHOD(GetGravity,TfGravity *,TfGravity *)
    UNUSED_METHOD(GetContext,ITfContext **)
};
void Store::replace(LONG a,LONG b,const std::wstring &s) {
    const LONG n=static_cast<LONG>(s.size());
    text.replace(a,b-a,s);
    auto move=[&](LONG &x,TfGravity g) {
        if (x>b) x+=n-(b-a);
        else if (x>=a) x=a+(g==TF_GRAVITY_FORWARD?n:0);
    };
    for (auto r:ranges) { move(r->a,r->left); move(r->b,r->right); }
    start=end=a+n;
}

struct Composition final : Object<ITfComposition> {
    Ref<ITfCompositionSink> sink;
    Ref<ITfRange> range;
    bool active=true;
    Composition(ITfCompositionSink *s,ITfRange *r):sink(s) {
        s->AddRef();
        CHECK(r->Clone(&range.p)==S_OK);
    }
    void terminate() {
        CHECK(active);
        CHECK(sink->OnCompositionTerminated(1,this)==S_OK);
        active=false;
        sink.reset();
    }
    STDMETHODIMP GetRange(ITfRange **out) override {
        CHECK(active);
        return range->Clone(out);
    }
    STDMETHODIMP EndComposition(TfEditCookie) override {
        CHECK(active);
        active=false;
        sink.reset();
        return S_OK;
    }
    UNUSED_METHOD(ShiftStart,TfEditCookie,ITfRange *)
    UNUSED_METHOD(ShiftEnd,TfEditCookie,ITfRange *)
};

struct Host final : Object<ITfContext,ITfContextComposition,ITfCompartmentMgr,ITfCompartment,
                           ITfThreadMgr,ITfSource,ITfKeystrokeMgr>, Store {
    Ref<ITfTextInputProcessorEx> tip;
    Ref<ITfKeyEventSink> keys;
    Ref<Composition> composition;
    DWORD flags=0;
    bool deny=false,reenter=false;
    unsigned starts=0,probes=0;
    Host() {
        Ref<IClassFactory> factory;
        CHECK(DllGetClassObject(service_id,IID_PPV_ARGS(&factory.p))==S_OK);
        CHECK(factory->CreateInstance(nullptr,IID_PPV_ARGS(&tip.p))==S_OK);
        CHECK(tip->ActivateEx(this,42,0)==S_OK);
    }
    ~Host() override {
        if (tip.p) CHECK(tip->Deactivate()==S_OK);
        tip.reset();
        CHECK(!live());
        composition.reset();
        CHECK(refs==1 && ranges.empty() && DllCanUnloadNow()==S_OK);
    }
    bool live() const { return composition.p && composition.p->active; }
    bool press(char c) {
        WPARAM vk=c>='a' && c<='z'?c-32:c;
        BOOL route=FALSE,eat=FALSE;
        CHECK(keys->OnTestKeyDown(this,vk,0,&route)==S_OK);
        if (route) CHECK(keys->OnKeyDown(this,vk,0,&eat)==S_OK);
        if (!eat && c>=32) replace(start,end,std::wstring(1,c));
        if (!eat && c==VK_BACK && start) replace(start-1,end,L"");
        return eat;
    }
    void type(const char *s) { while (*s) press(*s++); }
    STDMETHODIMP RequestEditSession(TfClientId client,ITfEditSession *edit,DWORD mode,HRESULT *result) override {
        CHECK(client==42 && (mode&TF_ES_READWRITE)==TF_ES_READWRITE);
        if (deny && (mode&TF_ES_SYNC)) { *result=TF_E_SYNCHRONOUS; return S_OK; }
        if (reenter) {
            reenter=false;
            CHECK(tip->Deactivate()==S_OK);
            tip.reset();
            CHECK(DllCanUnloadNow()==S_FALSE);
        }
        *result=edit->DoEditSession(1);
        return S_OK;
    }
    STDMETHODIMP GetSelection(TfEditCookie,ULONG,ULONG,TF_SELECTION *out,ULONG *count) override {
        *out={new Range(*this,start,end),{TF_AE_END,FALSE}};
        *count=1; return S_OK;
    }
    STDMETHODIMP SetSelection(TfEditCookie,ULONG,const TF_SELECTION *in) override {
        auto r=static_cast<Range *>(in->range);
        select(r->a,r->b);
        return S_OK;
    }
    STDMETHODIMP StartComposition(TfEditCookie,ITfRange *r,ITfCompositionSink *sink,ITfComposition **out) override {
        CHECK(!live());
        ++starts;
        composition.reset(new Composition(sink,r));
        *out=composition.p;
        composition->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetStatus(TF_STATUS *out) override {
        ++probes;
        out->dwDynamicFlags=0; out->dwStaticFlags=flags; return S_OK;
    }
    STDMETHODIMP GetCompartment(REFGUID,ITfCompartment **out) override {
        *out=this; AddRef(); return S_OK;
    }
    STDMETHODIMP GetValue(VARIANT *out) override { VariantInit(out); return S_OK; }
    STDMETHODIMP AdviseSink(REFIID,IUnknown *,DWORD *cookie) override { *cookie=1; return S_OK; }
    STDMETHODIMP UnadviseSink(DWORD) override { return S_OK; }
    STDMETHODIMP AdviseKeyEventSink(TfClientId,ITfKeyEventSink *k,BOOL) override {
        k->AddRef(); keys.reset(k); return S_OK;
    }
    STDMETHODIMP UnadviseKeyEventSink(TfClientId) override { keys.reset(); return S_OK; }
    UNUSED_METHOD(GetAppProperty,REFGUID,ITfReadOnlyProperty **)
    UNUSED_METHOD(InWriteSession,TfClientId,BOOL *)
    UNUSED_METHOD(GetStart,TfEditCookie,ITfRange **)
    UNUSED_METHOD(GetEnd,TfEditCookie,ITfRange **)
    UNUSED_METHOD(GetActiveView,ITfContextView **)
    UNUSED_METHOD(EnumViews,IEnumTfContextViews **)
    UNUSED_METHOD(GetProperty,REFGUID,ITfProperty **)
    UNUSED_METHOD(TrackProperties,const GUID **,ULONG,const GUID **,ULONG,ITfReadOnlyProperty **)
    UNUSED_METHOD(EnumProperties,IEnumTfProperties **)
    UNUSED_METHOD(GetDocumentMgr,ITfDocumentMgr **)
    UNUSED_METHOD(CreateRangeBackup,TfEditCookie,ITfRange *,ITfRangeBackup **)
    UNUSED_METHOD(EnumCompositions,IEnumITfCompositionView **)
    UNUSED_METHOD(FindComposition,TfEditCookie,ITfRange *,IEnumITfCompositionView **)
    UNUSED_METHOD(TakeOwnership,TfEditCookie,ITfCompositionView *,ITfCompositionSink *,ITfComposition **)
    UNUSED_METHOD(ClearCompartment,TfClientId,REFGUID)
    UNUSED_METHOD(EnumCompartments,IEnumGUID **)
    UNUSED_METHOD(SetValue,TfClientId,const VARIANT *)
    UNUSED_METHOD(Activate,TfClientId *)
    STDMETHODIMP Deactivate() override { return E_NOTIMPL; }
    UNUSED_METHOD(CreateDocumentMgr,ITfDocumentMgr **)
    UNUSED_METHOD(EnumDocumentMgrs,IEnumTfDocumentMgrs **)
    UNUSED_METHOD(GetFocus,ITfDocumentMgr **)
    UNUSED_METHOD(SetFocus,ITfDocumentMgr *)
    UNUSED_METHOD(AssociateFocus,HWND,ITfDocumentMgr *,ITfDocumentMgr **)
    UNUSED_METHOD(IsThreadFocus,BOOL *)
    UNUSED_METHOD(GetFunctionProvider,REFCLSID,ITfFunctionProvider **)
    UNUSED_METHOD(EnumFunctionProviders,IEnumTfFunctionProviders **)
    UNUSED_METHOD(GetGlobalCompartment,ITfCompartmentMgr **)
    UNUSED_METHOD(GetForeground,CLSID *)
    UNUSED_METHOD(TestKeyDown,WPARAM,LPARAM,BOOL *)
    UNUSED_METHOD(TestKeyUp,WPARAM,LPARAM,BOOL *)
    UNUSED_METHOD(KeyDown,WPARAM,LPARAM,BOOL *)
    UNUSED_METHOD(KeyUp,WPARAM,LPARAM,BOOL *)
    UNUSED_METHOD(GetPreservedKey,ITfContext *,const TF_PRESERVEDKEY *,GUID *)
    UNUSED_METHOD(IsPreservedKey,REFGUID,const TF_PRESERVEDKEY *,BOOL *)
    UNUSED_METHOD(PreserveKey,TfClientId,REFGUID,const TF_PRESERVEDKEY *,const WCHAR *,ULONG)
    UNUSED_METHOD(UnpreserveKey,REFGUID,const TF_PRESERVEDKEY *)
    UNUSED_METHOD(SetPreservedKeyDescription,REFGUID,const WCHAR *,ULONG)
    UNUSED_METHOD(GetPreservedKeyDescription,REFGUID,BSTR *)
    UNUSED_METHOD(SimulatePreservedKey,ITfContext *,REFGUID,BOOL *)
};

static void run(const std::string &test) {
    Host h;
    if (test=="composition") {
        h.type("tieengs");
        CHECK(h.text==L"tiếng" && h.live() && h.starts==1 && h.reads==0);
        CHECK(h.probes==7 && h.writes==7 && h.lastStart==0 && h.lastEnd==5);
        CHECK(!h.press(' ') && !h.live() && h.text==L"tiếng ");
    } else if (test=="terminated") {
        h.type("d");
        h.composition->terminate();
        h.type("ddi");
        CHECK(h.text==L"dđi" && h.starts==2);
    } else if (test=="transitory") {
        h.flags=TF_SS_TRANSITORY;
        h.type("as ");
        CHECK(h.text==L"á " && !h.live() && !h.reads);
    } else if (test=="selection") {
        h.text=L"old text!";
        h.select(0,3);
        h.type("ddi");
        CHECK(h.text==L"đi text!");
        h.select(3,7);
        h.type("as");
        CHECK(h.text==L"đi á!" && h.starts==2);
    } else if (test=="caret") {
        h.text=L".";
        h.type("a");
        h.select(2,2);
        h.type("as");
        CHECK(h.text==L"a.á" && h.starts==2);
    } else if (test=="suggestion") {
        h.type("ban");
        h.replace(3,3,L"ana");
        h.select(3,6);
        h.type("s");
        CHECK(h.text==L"bán" && h.starts==1 && h.reads==2);
    } else if (test=="sandbox") {
        // After activation the service loses access to its settings. A
        // volatile root rejects creation of the normal non-volatile subkey.
        HKEY sandbox=nullptr;
        CHECK(RegCreateKeyExW(HKEY_CURRENT_USER,L"Sandbox",0,nullptr,REG_OPTION_VOLATILE,
                              KEY_ALL_ACCESS,nullptr,&sandbox,nullptr)==ERROR_SUCCESS);
        CHECK(RegOverridePredefKey(HKEY_CURRENT_USER,sandbox)==ERROR_SUCCESS);
        RegCloseKey(sandbox);
        BYTE keys[256]{};
        keys[VK_CONTROL]=keys[VK_SHIFT]=0x80;
        CHECK(SetKeyboardState(keys));
        CHECK(h.press(VK_SPACE));
        CHECK(!revision());
        keys[VK_CONTROL]=keys[VK_SHIFT]=0;
        CHECK(SetKeyboardState(keys));
        CHECK(h.keys->OnSetFocus(TRUE)==S_OK);
        h.type("as");
        CHECK(h.text==L"as" && !h.writes);
    } else if (test=="denied") {
        h.type("d");
        h.deny=true;
        CHECK(!h.press('d') && h.text==L"dd" && !h.live());
        h.deny=false;
        h.type("ddi");
        CHECK(h.text==L"ddđi");
    } else if (test=="reentrant") {
        h.reenter=true;
        CHECK(!h.press('a') && !h.keys.p && !h.writes && h.text==L"a");
    } else if (test=="escape") {
        h.type("as");
        CHECK(h.press(27) && h.text==L"as");
        CHECK(!h.press(27) && !h.live() && !h.press(27));
    } else if (test=="fields") {
        // SKey's own page: only the text of a macro takes Vietnamese. Its fields
        // share one context, so nothing announces the move from one to another.
        WNDCLASSW wc{};
        wc.lpfnWndProc=DefWindowProcW;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpszClassName=companion_class;
        CHECK(RegisterClassW(&wc));
        HWND top=CreateWindowW(companion_class,L"",WS_POPUP|WS_VISIBLE,0,0,99,99,nullptr,nullptr,wc.hInstance,nullptr);
        auto field=[&](int id) {
            return CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE,0,0,9,9,top,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),wc.hInstance,nullptr);
        };
        HWND name=field(I_NAME),body=field(I_VALUE);
        SetFocus(name);
        CHECK(body && GetFocus()==name && h.keys->OnSetFocus(TRUE)==S_OK);
        h.type("as ");
        SetFocus(body);
        h.type("as ");
        SetFocus(name);
        h.type("dd");
        CHECK(h.text==L"as á dd");
        DestroyWindow(top);
    } else if (test=="backend") {
        h.type("a");
        CHECK(Preferences::read().saveBackend(InputBackend::Hook));
        CHECK(!h.press('s') && !h.live() && h.text==L"as");
        CHECK(Preferences::read().saveBackend(InputBackend::TSF));
        h.type("as");
        CHECK(h.text==L"asá");
    } else if (test=="resume") {
        h.type("ban \bs");
        CHECK(h.text==L"bán" && h.starts==2 && h.reads==1);
    } else if (test=="macros") {
        auto p=Preferences::read(true);
        p.macros=true;
        CHECK(p.save() && p.replaceMacros({{L"tieengs1ba",L"ok"}}));
        h.type("tieengs1ba");
        CHECK(h.press(27) && h.text==L"tiếng1ba");
        h.type(" tieengs1ba ");
        CHECK(h.text==L"tiếng1ba ok ");
    } else if (test=="third_o") {
        // The o that takes the hat back is no letter, in any way out of the word.
        auto p=Preferences::read(true);
        h.type("tooo rooof roooff cooocs ");
        CHECK(h.text==L"too roof roof coóc ");
        h.select(0,static_cast<LONG>(h.text.size()));
        // Taking the space back: rooc gets its tone, roo only one more letter.
        h.type("roooc \bs rooo \bs rooof \bs ");
        CHECK(h.text==L"roóc roos roofs ");
        h.select(0,static_cast<LONG>(h.text.size()));
        p.spelling=p.macros=true;
        CHECK(p.save() && p.replaceMacros({{L"rooof1ba",L"ok"}}));
        h.type("tooo toool rooof dooors mooon xooongs cooosc morozov ");
        CHECK(h.text==L"too tool roof doors moon xoóng coóc morozov ");
        h.select(0,static_cast<LONG>(h.text.size()));
        h.type("toool\bl");
        CHECK(h.text==L"tool" && h.press(27) && h.text==L"toool" && !h.press(' '));
        h.type("rooof1ba ");
        CHECK(h.text==L"toool ok ");
        // Taking the space back reopens the word with all its keys.
        h.type("mooo \bs");
        CHECK(h.text==L"toool ok móo");
        h.type(" bafc ");
        CHECK(h.text==L"toool ok moos bafc ");
    } else if (test=="settings") {
        auto p=Preferences::read(true);
        p.macros=true;
        CHECK(p.save() && p.replaceMacros({{L"tm",L"test"}}));
        p.toggleKey=MAKEWORD(0,HOTKEYF_CONTROL|HOTKEYF_ALT);
        CHECK(p.saveShortcuts());
        // Ctrl stays down. Every tap of Alt fires once, on its release.
        auto chord=[&](bool right,bool cancel,int taps=1) {
            BYTE keys[256]{};
            auto release=[&](int vk) {
                BOOL route=FALSE,eat=FALSE;
                CHECK(SetKeyboardState(keys) && h.keys->OnTestKeyUp(&h,vk,0,&route)==S_OK);
                if (route) CHECK(h.keys->OnKeyUp(&h,vk,0,&eat)==S_OK && !eat);
            };
            keys[VK_CONTROL]=0x80;
            CHECK(SetKeyboardState(keys) && !h.press(VK_CONTROL));
            for (bool enabled=Preferences::read().enabled;taps;--taps) {
                keys[VK_MENU]=keys[right?VK_RMENU:VK_LMENU]=0x80;
                CHECK(SetKeyboardState(keys) && !h.press(VK_MENU));
                CHECK(Preferences::read().enabled==enabled);
                if (cancel) CHECK(!h.press('q'));
                keys[VK_MENU]=keys[VK_RMENU]=keys[VK_LMENU]=0;
                release(VK_MENU);
                enabled=Preferences::read().enabled;
            }
            const bool enabled=Preferences::read().enabled;
            keys[VK_CONTROL]=0;
            release(VK_CONTROL);
            CHECK(Preferences::read().enabled==enabled);
        };
        chord(true,false);
        CHECK(Preferences::read().enabled);
        chord(false,true);
        CHECK(Preferences::read().enabled);
        chord(false,false,3);
        CHECK(!Preferences::read().enabled);
        p.restoreKey=p.toggleKey;
        p.toggleKey=Preferences::defaultToggle;
        CHECK(p.saveShortcuts() && p.save());
        h.type("as");
        CHECK(h.text==L"qá");
        chord(false,false);
        CHECK(h.text==L"qas" && Preferences::read().enabled);
        auto a=Preferences::readForApp(L"a.exe");
        auto b=Preferences::readForApp(L"b.exe");
        CHECK(a.entries==b.entries && a.macro(L"tm"));
        CHECK(saveDword(L"Preferences",p.encode()|24));
        auto bad=Preferences::read();
        CHECK(bad.macros && !bad.theme && !bad.save());
        CHECK(saveDword(L"Macros",0) && saveDword(L"Preferences",0xdeadbeef));
        auto broken=Preferences::read(true);
        CHECK(!broken.save() && !broken.replaceMacros({}));
        CHECK(broken.enabled && broken.toggle(L"a.exe") && !broken.enabled);
        DWORD value=1;
        CHECK(readDword(L"Macros",value)==ERROR_SUCCESS && value==0);
        CHECK(readDword(L"Preferences",value)==ERROR_SUCCESS && value==0xdeadbeef);
        // One start reports a finished update, and only the one after it.
        CHECK(takeExpectedUpdate().empty());
        CHECK(expectUpdate(L"SKey v1.2.3") && takeExpectedUpdate()==L"SKey v1.2.3");
        CHECK(takeExpectedUpdate().empty());
        CHECK(saveDword(pending_update,1) && takeExpectedUpdate().empty());
        CHECK(readDword(pending_update,value)==ERROR_FILE_NOT_FOUND);
    } else CHECK(false);
}

int main(int argc,char **argv) {
    CHECK(argc==2);
    // A live Hook companion on the user's desktop would suppress TSF
    // in a client with no settings revision and receive test notifications.
    auto desktopName=L"SKeyTest-"+std::to_wstring(GetCurrentProcessId());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop=CreateDesktopW(desktopName.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    CHECK(desktop && SetThreadDesktop(desktop));
    // Give this process a private HKCU without touching the user's settings.
    std::wstring path=L"Software\\"+desktopName;
    HKEY root=nullptr;
    DWORD created=0;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_ALL_ACCESS,
                          nullptr,&root,&created)==ERROR_SUCCESS && created==REG_CREATED_NEW_KEY);
    CHECK(RegOverridePredefKey(HKEY_CURRENT_USER,root)==ERROR_SUCCESS);
    CHECK(Preferences::load().backend==InputBackend::Hook);
    const auto backend=InputBackend::TSF;
    CHECK(RegSetKeyValueW(root,settings_key,L"InputBackend",REG_DWORD,&backend,sizeof(backend))==ERROR_SUCCESS);
    BYTE keys[256]{};
    CHECK(SetKeyboardState(keys));
    run(argv[1]);
    CHECK(RegOverridePredefKey(HKEY_CURRENT_USER,nullptr)==ERROR_SUCCESS);
    RegCloseKey(root);
    CHECK(RegDeleteTreeW(HKEY_CURRENT_USER,path.c_str())==ERROR_SUCCESS);
    CHECK(SetThreadDesktop(original) && CloseDesktop(desktop));
}
