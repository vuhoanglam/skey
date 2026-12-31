// Only a synchronous TSF write lock may modify the active composition.
#include "keyboard.hpp"
#include "host.hpp"
#include "key.hpp"
#include "settings.hpp"
#include <initguid.h>
#include <inputscope.h>
#include <new>
#include <utility>

namespace {
using namespace sk_win;
LONG live_objects;
LONG server_locks;

struct Counted {
    LONG refs = 1;
    Counted() { InterlockedIncrement(&live_objects); }
    ~Counted() { InterlockedDecrement(&live_objects); }
};

bool disabled(ITfCompartmentMgr *mgr, REFGUID key) {
    Ref<ITfCompartment> cell;
    if (FAILED(mgr->GetCompartment(key, &cell.p)) || !cell.p) return true;
    VARIANT value{};
    HRESULT hr = cell->GetValue(&value);
    bool block = FAILED(hr) || (value.vt == VT_I4 && value.lVal != 0);
    VariantClear(&value);
    return block;
}

bool accepts_input(ITfContext *ctx, bool &transitory) {
    TF_STATUS status{};
    Ref<ITfCompartmentMgr> mgr;
    if (!ctx || FAILED(ctx->GetStatus(&status))) return false;
    transitory=(status.dwStaticFlags & TF_SS_TRANSITORY)!=0;
    return !(status.dwDynamicFlags & TF_SD_READONLY) &&
           SUCCEEDED(mgr.query(ctx)) &&
           !disabled(mgr.p, GUID_COMPARTMENT_KEYBOARD_DISABLED) &&
           !disabled(mgr.p, GUID_COMPARTMENT_EMPTYCONTEXT);
}

bool sensitive(ITfContext *ctx, ITfRange *caret, TfEditCookie cookie) {
    Ref<ITfReadOnlyProperty> prop;
    HRESULT hr = ctx->GetAppProperty(GUID_PROP_INPUTSCOPE, &prop.p);
    if (hr == S_FALSE || hr == E_NOTIMPL) return false; // No scope supplied.
    if (FAILED(hr) || !prop.p) return true;
    VARIANT value{};
    hr = prop->GetValue(cookie, caret, &value);
    bool block = FAILED(hr);
    if (value.vt == VT_UNKNOWN && value.punkVal) {
        Ref<ITfInputScope> scope;
        InputScope *items = nullptr;
        UINT count = 0;
        block = FAILED(scope.query(value.punkVal)) ||
                FAILED(scope->GetInputScopes(&items, &count));
        for (UINT i = 0; !block && i < count; ++i) {
            switch (items[i]) {
            case IS_EMAIL_USERNAME: case IS_EMAIL_SMTPEMAILADDRESS: case IS_EMAILNAME_OR_ADDRESS:
            case IS_LOGINNAME: case IS_FILE_FULLFILEPATH: case IS_FILE_FILENAME:
            case IS_PASSWORD: case IS_PRIVATE: case IS_NUMERIC_PASSWORD:
            case IS_NUMERIC_PIN: case IS_ALPHANUMERIC_PIN: case IS_ALPHANUMERIC_PIN_SET:
                block = true;
                break;
            default: break;
            }
        }
        CoTaskMemFree(items);
    }
    VariantClear(&value);
    return block;
}

// The current selection is borrowed for the duration of this synchronous
// edit session. The request owns the pinned range even across reentrant calls.
struct SelectionReader {
    TfEditCookie cookie;
    ITfRange *range;
    ITfRange *anchor;
    BOOL empty;

    bool atStart() const {
        BOOL same = FALSE;
        return anchor && range->IsEqualStart(cookie, anchor, TF_ANCHOR_START, &same) == S_OK && same;
    }

    bool atEnd() const {
        BOOL same = FALSE;
        return anchor && range->IsEqualEnd(cookie, anchor, TF_ANCHOR_END, &same) == S_OK && same;
    }

    // Core output fits in one UTF-16 unit per scalar. A macro expansion
    // can include supplementary characters, but never becomes a live word.
    bool readPrefix(WCHAR *prefix, uint8_t length) const {
        Ref<ITfRange> check;
        LONG shifted = 0;
        LONG distance = -static_cast<LONG>(length);
        if (range->Clone(&check.p) != S_OK || !check.p ||
            (!empty && check->Collapse(cookie, TF_ANCHOR_START) != S_OK) ||
            check->ShiftStart(cookie, distance, &shifted, nullptr) != S_OK ||
            shifted != distance) return false;
        ULONG count = 0;
        return check->GetText(cookie, 0, prefix, SK_CAPACITY + 1, &count) == S_OK &&
               count == length;
    }

    bool suggestion() const {
        WCHAR tail[513];
        ULONG units = 0;
        return range->GetText(cookie, 0, tail, 513, &units) == S_OK &&
               inlineSuggestion(tail, units);
    }
};

// Ending an abandoned composition needs a write cookie too. Only cleanup
// may run later; a refused keystroke can never schedule text insertion.
class Finish final : public ITfEditSession, private Counted {
    Ref<ITfComposition> composition_;
public:
    explicit Finish(ITfComposition *c) : composition_(c) {}
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid!=IID_IUnknown && iid!=__uuidof(ITfEditSession)) return E_NOINTERFACE;
        *out=static_cast<ITfEditSession *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left=InterlockedDecrement(&refs);
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
        return composition_->EndComposition(cookie);
    }
};

class Service final : public ITfTextInputProcessorEx, public ITfCompositionSink,
                      public ITfKeyEventSink, public ITfEditSession,
                      public ITfThreadMgrEventSink, private Counted {
    TfClientId id_ = 0;
    Ref<ITfSource> source_;
    DWORD sink_cookie_ = 0;
    Ref<ITfKeystrokeMgr> keys_;
    Ref<ITfContext> context_;
    Ref<ITfComposition> composition_;
    Ref<ITfRange> anchor_;
    Preferences settings_;
    std::wstring app_;
    HWND companion_=nullptr, focus_=nullptr;
    bool inside_ = false; // on the thread of SKey's own window
    bool initialized_ = false;
    sk_state state_{};
    sk_macro macro_{};
    Ref<ITfRange> committed_;
    sk_state previous_{};
    bool returning_ = false;
    enum class Command { None, Toggle, Restore };
    Command armed_ = Command::None;
    BYTE armedMods_ = 0;
    uint64_t generation_ = 0;

    struct Key {
        sk_host_plan plan{};
        uint32_t scalar = 0;
        Command command = Command::None;
        bool returning = false, transitory = false;
    };
    struct Preview {
        ITfContext *ctx = nullptr;
        WPARAM vk = 0;
        LPARAM flags = 0;
        Key key{};
        bool route = false;
    } cached_;

    struct Request {
        ITfContext *ctx;
        uint64_t generation;
        Key key;
        sk_state before;
        Ref<ITfComposition> composition;
        Ref<ITfRange> anchor;
        std::wstring expansion;
        bool revisit = false, invoked = false, written = false;
        HRESULT end(TfEditCookie cookie) {
            Ref<ITfComposition> current(std::exchange(composition.p,nullptr));
            return current.p ? current->EndComposition(cookie) : S_OK;
        }
    };
    Request *pending_ = nullptr;

    void finish(ITfContext *ctx, Ref<ITfComposition> &composition) {
        if (!composition.p) return;
        Ref<Finish> session(new (std::nothrow) Finish(composition.p));
        if (!session.p) { composition.reset(); return; }
        composition.p=nullptr;
        HRESULT result=E_FAIL;
        AddRef();
        ctx->RequestEditSession(id_,session.p,TF_ES_READWRITE|TF_ES_ASYNCDONTCARE,&result);
        Release();
    }
    void reset() {
        ++generation_;
        cached_.ctx=nullptr;
        armed_=Command::None;
        sk_init_options(&state_,settings_.coreMethod(),settings_.modern);
        macro_={};
        returning_=false;
        committed_.reset();
        anchor_.reset();
        Ref<ITfContext> ctx(std::exchange(context_.p,nullptr));
        finish(ctx.p,composition_);
    }
    void refresh() {
        reset();
        try {
            const auto focus=GetFocus();
            wchar_t cls[64]{};
            const bool companion=GetClassNameW(GetAncestor(focus,GA_ROOTOWNER),cls,64) &&
                         !lstrcmpW(cls,companion_class);
            std::wstring path=processPath(focus);
            if (path.empty()) {
                WCHAR exe[1024];
                DWORD n=GetModuleFileNameW(nullptr,exe,1024);
                if (n && n<1024) path=lowercase(std::wstring(exe,n));
            }
            auto app=baseName(path);
            // Preserve a local toggle when this sandbox cannot write HKCU.
            if (app!=app_ || !initialized_ || companion || settings_.version!=revision()) {
                settings_=Preferences::readForApp(app,path);
                app_=std::move(app);
                initialized_=true;
            }
            if (companion) composeInside(settings_,focus);
            sk_init_options(&state_,settings_.coreMethod(),settings_.modern);
            companion_=FindWindowW(companion_class,nullptr);
            focus_=focus;
            inside_=GetWindowThreadProcessId(companion_,nullptr)==GetCurrentThreadId();
            if (companion_) PostMessageW(companion_,tray_changed,0,0);
        } catch (const std::bad_alloc &) {
            initialized_=false;
            settings_.excluded=true;
        }
    }
    bool active(ITfContext *ctx) {
        if (!ctx || pending_ || !keys_.p) return false;
        // Edit controls of one thread share a context: no focus callback between them.
        if (settings_.version!=revision() || (inside_ && GetFocus()!=focus_)) refresh();
        if (context_.p && context_.p!=ctx) reset();
        if (!settings_.version && companion_ && GetPropW(companion_,hookProperty)) {
            if (context_.p || armed_!=Command::None) reset();
            return false;
        }
        return !settings_.excluded &&
               settings_.backend==InputBackend::TSF &&
               static_cast<ULONG_PTR>(GetMessageExtraInfo())!=hookTag;
    }

    bool test(ITfContext *ctx, WPARAM vk, LPARAM flags, Key &k) const {
        BYTE keys[256];
        if (vk>255 || !GetKeyboardState(keys)) return false;
        const UINT code=static_cast<UINT>(vk);
        const auto scalar=decode(code,(flags>>16)&255,keys,GetKeyboardLayout(0));
        const WORD chord=altGr(keys) && scalar ? 0 : keyChord(code,keys);
        if (chord && chord==settings_.toggleKey && !settings_.forced) {
            k.command=Command::Toggle;
            return true;
        }
        if (!settings_.enabled && !settings_.tracksMacros()) return false;
        if (chord && settings_.enabled && settings_.escape && state_.length &&
            chord==settings_.restoreKey) {
            k.command=Command::Restore;
            return true;
        }
        if (modifier(vk) || vk==VK_CAPITAL) return false;
        k.scalar=scalar==SK_ESCAPE ? 0 : scalar;
        if (k.scalar && !accepts_input(ctx,k.transitory)) k.scalar=0;
        const bool route=previewInput(state_,macro_,k.scalar,k.plan,settings_.flags(),
                                      settings_.enabled,settings_.tracksMacros());
        k.returning=committed_.p && !returning_ &&
            ((vk==VK_LEFT && k.scalar==' ') || (vk==VK_BACK && k.scalar==SK_BACKSPACE));
        return route || committed_.p;
    }

    HRESULT edit(ITfContext *ctx, Key &k, bool boundary, BOOL *eat) {
        if (!k.scalar) { reset(); return S_OK; }
        if (k.returning) {
            returning_=true;
            return S_OK;
        }
        std::wstring expansion;
        if (boundary && k.plan.lookup) {
            if (auto body=settings_.macro(macroTrigger(macro_))) expansion=*body;
        }
        const bool revisit=returning_ && committed_.p && macroKey(k.scalar);
        Request r{ctx,generation_,k,revisit ? previous_ : state_,
                  Ref<ITfComposition>(std::exchange(composition_.p,nullptr)),
                  Ref<ITfRange>(std::exchange(revisit ? committed_.p : anchor_.p,nullptr)),
                  std::move(expansion),revisit};
        returning_=false;
        committed_.reset();
        pending_=&r;
        HRESULT result=E_FAIL;
        AddRef();
        const HRESULT hr=ctx->RequestEditSession(id_,this,TF_ES_SYNC|TF_ES_READWRITE,&result);
        pending_=nullptr;
        *eat=consumes_key(r.key.plan.word,r.written);
        if (hr!=S_OK || result!=S_OK || r.generation!=generation_) {
            reset();
            finish(ctx,r.composition);
        } else {
            state_=r.key.plan.word.next;
            macro_=r.key.plan.macro;
            composition_.reset(std::exchange(r.composition.p,nullptr));
            if (!context_.p) { ctx->AddRef(); context_.reset(ctx); }
            if (!k.transitory && boundary && settings_.resume && k.scalar==' ' &&
                r.key.plan.word.action==SK_COMMIT && r.before.length && !r.before.literal &&
                r.expansion.empty() && r.anchor.p) {
                previous_=r.before;
                committed_.reset(std::exchange(r.anchor.p,nullptr));
            }
        }
        Release();
        return S_OK;
    }

    HRESULT command(ITfContext *ctx, Command action, BOOL *eat) {
        if (action==Command::Toggle) {
            reset();
            *eat=settings_.toggle(app_);
            return S_OK;
        }
        Key k;
        if (action!=Command::Restore || !state_.length || !accepts_input(ctx,k.transitory))
            return S_OK;
        k.scalar=SK_ESCAPE;
        previewInput(state_,macro_,k.scalar,k.plan,settings_.flags(),true,settings_.tracksMacros());
        return edit(ctx,k,false,eat);
    }

public:
    Service() { sk_init_options(&state_, settings_.coreMethod(), settings_.modern); }

    STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == __uuidof(ITfTextInputProcessor))
            *out = static_cast<ITfTextInputProcessor *>(this);
        else if (iid == __uuidof(ITfTextInputProcessorEx))
            *out = static_cast<ITfTextInputProcessorEx *>(this);
        else if (iid == __uuidof(ITfCompositionSink))
            *out = static_cast<ITfCompositionSink *>(this);
        else if (iid == __uuidof(ITfKeyEventSink))
            *out = static_cast<ITfKeyEventSink *>(this);
        else if (iid == __uuidof(ITfEditSession))
            *out = static_cast<ITfEditSession *>(this);
        else if (iid == __uuidof(ITfThreadMgrEventSink))
            *out = static_cast<ITfThreadMgrEventSink *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left = InterlockedDecrement(&refs);
        if (!left) delete this;
        return left;
    }

    STDMETHODIMP Activate(ITfThreadMgr *mgr, TfClientId id) override {
        return ActivateEx(mgr,id,0);
    }
    STDMETHODIMP ActivateEx(ITfThreadMgr *mgr, TfClientId id, DWORD) override {
        if (!mgr || keys_.p) return E_INVALIDARG;
        refresh();
        HRESULT hr = keys_.query(mgr);
        if (FAILED(hr)) return hr;
        id_ = id;
        hr = source_.query(mgr);
        if (SUCCEEDED(hr)) {
            hr = source_->AdviseSink(__uuidof(ITfThreadMgrEventSink),
                    static_cast<ITfThreadMgrEventSink *>(this), &sink_cookie_);
            if (SUCCEEDED(hr)) {
                hr = keys_->AdviseKeyEventSink(id_, this, TRUE);
                if (SUCCEEDED(hr)) return hr;
                source_->UnadviseSink(sink_cookie_);
            }
        }
        source_.reset();
        keys_.reset();
        return hr;
    }

    STDMETHODIMP Deactivate() override {
        reset();
        Ref<ITfKeystrokeMgr> keys(std::exchange(keys_.p, nullptr));
        Ref<ITfSource> source(std::exchange(source_.p, nullptr));
        HRESULT hr = keys.p ? keys->UnadviseKeyEventSink(id_) : S_OK;
        const HRESULT sink = source.p ? source->UnadviseSink(sink_cookie_) : S_OK;
        return FAILED(hr) ? hr : sink;
    }

    STDMETHODIMP OnSetFocus(BOOL foreground) override {
        if (foreground) refresh();
        else reset();
        return S_OK;
    }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *, ITfDocumentMgr *) override {
        refresh();
        return S_OK;
    }
    STDMETHODIMP OnPushContext(ITfContext *) override { reset(); return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext *) override { reset(); return S_OK; }
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *) override { reset(); return S_OK; }

    STDMETHODIMP OnTestKeyDown(ITfContext *ctx, WPARAM vk, LPARAM flags, BOOL *eat) override {
        if (!eat) return E_POINTER;
        *eat=FALSE;
        cached_.ctx=nullptr;
        if (!active(ctx)) return S_OK;
        Key k;
        const bool route=test(ctx,vk,flags,k);
        *eat=route || armed_!=Command::None;
        if (*eat) cached_={ctx,vk,flags,k,route};
        return S_OK;
    }

    STDMETHODIMP OnKeyDown(ITfContext *ctx, WPARAM vk, LPARAM flags, BOOL *eat) override {
        if (!eat) return E_POINTER;
        *eat = FALSE;
        if (!active(ctx)) return S_OK;
        Key k;
        const bool hit=cached_.ctx==ctx && cached_.vk==vk && cached_.flags==flags;
        cached_.ctx=nullptr;
        if (hit) k=cached_.key;
        const bool route=hit ? cached_.route : test(ctx,vk,flags,k);
        armed_ = Command::None;
        if (!route) return S_OK;
        try {
            if (k.command != Command::None) {
                // A modifier-only shortcut fires on release. An additional key
                // (e.g. Ctrl+Shift+P) cancels the pending command.
                if (modifier(vk)) {
                    armed_ = k.command;
                    armedMods_ = HIBYTE(chordFor(vk));
                    return S_OK;
                }
                if (flags & (1L << 30)) { *eat = TRUE; return S_OK; }
                return command(ctx, k.command, eat);
            }
            return edit(ctx, k, !navigation(vk), eat);
        } catch (const std::bad_alloc &) {
            reset();
            return E_OUTOFMEMORY;
        }
    }

    STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
        if (!pending_ || pending_->invoked) return E_UNEXPECTED;
        Request &r=*pending_;
        r.invoked=true;
        auto valid=[&] { return generation_==r.generation; };
        if (!valid()) return S_FALSE;
        TF_SELECTION selection{};
        ULONG count=0;
        HRESULT hr=r.ctx->GetSelection(cookie,TF_DEFAULT_SELECTION,1,&selection,&count);
        Ref<ITfRange> caret(selection.range);
        BOOL empty=FALSE;
        if (hr!=S_OK || count!=1 || !caret.p || selection.style.fInterimChar ||
            caret->IsEmpty(cookie,&empty)!=S_OK || sensitive(r.ctx,caret.p,cookie) ||
            !valid()) return S_FALSE;

        const SelectionReader target{cookie,caret.p,r.anchor.p,empty};
        auto &plan=r.key.plan;
        Ref<ITfRange> range;
        bool matches=true;
        if (r.revisit) {
            sk_transition revised{};
            if (empty && revisesWord(r.before,r.key.scalar,settings_.flags(),revised) &&
                verifiedTarget(target,r.before,r.key.scalar,revised,false)) {
                LONG moved=0;
                LONG delta=-static_cast<LONG>(r.before.length);
                if (caret->ShiftStart(cookie,delta,&moved,nullptr)!=S_OK || moved!=delta)
                    return S_FALSE;
                plan.word=revised;
                plan.macro={};
                plan.macro.blocked=1;
            } else r.before={};
        } else if (r.composition.p) {
            // The composition, not a suffix inferred from document text,
            // owns the active word. Read only a candidate inline suggestion.
            BOOL atEnd=FALSE;
            matches=r.composition->GetRange(&range.p)==S_OK && range.p &&
                caret->IsEqualStart(cookie,range.p,TF_ANCHOR_END,&atEnd)==S_OK && atEnd;
            if (!empty && range.p && settings_.autocomplete && !r.key.transitory &&
                verifiedTarget(target,r.before,r.key.scalar,plan.word,true)) {
                // Depending on the store's gravity the composition may
                // already include the inserted inline completion.
                BOOL included=FALSE;
                if (caret->IsEqualEnd(cookie,range.p,TF_ANCHOR_END,&included)!=S_OK)
                    return S_FALSE;
                if (matches && !included &&
                    range->ShiftEndToRange(cookie,caret.p,TF_ANCHOR_END)!=S_OK) return S_FALSE;
                matches=matches || included;
            } else if (!empty) matches=false;
        } else if (macro_.prefix_length) {
            // A passed ASCII key advances the forward end of the pin.
            matches=empty && target.atEnd();
        } else if (!empty) matches=false;

        if (!valid()) return S_FALSE;
        if (!matches) {
            if (r.end(cookie)!=S_OK || !valid()) return S_FALSE;
            range.reset();
            r.expansion.clear();
            r.before={};
            r.anchor.reset();
            previewInput(state_,macro_,r.key.scalar,plan,settings_.flags(),
                         settings_.enabled,settings_.tracksMacros(),false);
        }
        if (!range.p) range.reset(std::exchange(caret.p,nullptr));

        // Reopening an already committed macro prefix requires checking
        // that text independently. Never read the live composition here.
        if (!r.expansion.empty() && macro_.prefix_length) {
            const LONG n=macro_.prefix_length;
            Ref<ITfRange> prefix;
            WCHAR text[SK_CAPACITY+1];
            LONG moved=0;
            ULONG units=0;
            if (range->Clone(&prefix.p)!=S_OK || !prefix.p ||
                prefix->Collapse(cookie,TF_ANCHOR_START)!=S_OK ||
                prefix->ShiftStart(cookie,-n,&moved,nullptr)!=S_OK || moved!=-n ||
                prefix->GetText(cookie,0,text,SK_CAPACITY+1,&units)!=S_OK ||
                units!=static_cast<ULONG>(n) || !std::equal(text,text+n,macro_.prefix))
                r.expansion.clear();
            else if (range->ShiftStartToRange(cookie,prefix.p,TF_ANCHOR_START)!=S_OK)
                return S_FALSE;
        }
        if (!valid()) return S_FALSE;
        const auto &word=plan.word;
        if (word.next.length && !r.composition.p) {
            Ref<ITfContextComposition> mgr;
            if (FAILED(mgr.query(r.ctx)) || !valid() ||
                mgr->StartComposition(cookie,range.p,this,&r.composition.p)!=S_OK ||
                !r.composition.p) return S_FALSE;
            range.reset();
            if (!valid() || r.composition->GetRange(&range.p)!=S_OK || !range.p)
                return S_FALSE;
        }
        if (!valid()) return S_FALSE;
        const bool write=needs_write(word) || !r.expansion.empty();
        if (write) {
            WCHAR buffer[SK_CAPACITY]{};
            const WCHAR *data=r.expansion.data();
            LONG length=static_cast<LONG>(r.expansion.size());
            if (!length) {
                const auto &edit=word.edit;
                const LONG kept=r.before.length-edit.erase_count;
                length=kept+edit.insert_count;
                for (LONG i=0;i<length;++i)
                    buffer[i]=static_cast<WCHAR>(i<kept ? r.before.text[i] : edit.insert[i-kept]);
                data=buffer;
            }
            hr=range->SetText(cookie,0,data,length);
            if (hr!=S_OK) return hr;
            r.written=true;
            if (!valid() || range->Collapse(cookie,TF_ANCHOR_END)!=S_OK) return S_FALSE;
            selection.range=range.p;
            selection.style={TF_AE_END,FALSE};
            if (r.ctx->SetSelection(cookie,1,&selection)!=S_OK || !valid()) return S_FALSE;
        }
        if (!word.next.length && r.end(cookie)!=S_OK) return S_FALSE;
        if (!valid()) return S_FALSE;
        if ((word.next.length && !r.key.transitory &&
             (settings_.autocomplete || settings_.resume)) ||
            (!word.next.length && plan.macro.prefix_length)) {
            if (!write && range->Collapse(cookie,TF_ANCHOR_END)!=S_OK) return S_FALSE;
            if (range->SetGravity(cookie,TF_GRAVITY_BACKWARD,TF_GRAVITY_FORWARD)==S_OK &&
                valid()) anchor_.reset(std::exchange(range.p,nullptr));
        }
        return S_OK;
    }

    STDMETHODIMP OnCompositionTerminated(TfEditCookie, ITfComposition *ended) override {
        if (ended && (composition_.p==ended || (pending_ && pending_->composition.p==ended))) {
            composition_.reset();
            if (pending_) pending_->composition.reset();
            reset();
        }
        return S_OK;
    }

    STDMETHODIMP OnTestKeyUp(ITfContext *, WPARAM vk, LPARAM, BOOL *eat) override {
        if (!eat) return E_POINTER;
        cached_.ctx=nullptr;
        *eat = armed_ != Command::None && (modifier(vk) & armedMods_) != 0;
        return S_OK;
    }
    STDMETHODIMP OnKeyUp(ITfContext *ctx, WPARAM vk, LPARAM, BOOL *eat) override {
        if (!eat) return E_POINTER;
        *eat = FALSE;
        if (!(modifier(vk) & armedMods_) || !active(ctx) || armed_==Command::None) return S_OK;
        // The first release fires. Holding Ctrl and tapping Shift toggles every time.
        const Command action = std::exchange(armed_, Command::None);
        try {
            BOOL handled = FALSE;
            // Preserve the matching key-up for the host's key-down.
            return command(ctx, action, &handled);
        } catch (const std::bad_alloc &) {
            reset();
            return E_OUTOFMEMORY;
        }
    }
    STDMETHODIMP OnPreservedKey(ITfContext *, REFGUID, BOOL *eat) override {
        if (!eat) return E_POINTER;
        reset();
        *eat = FALSE;
        return S_OK;
    }
};

class Factory final : public IClassFactory, private Counted {
public:
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs); }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left = InterlockedDecrement(&refs);
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto *service = new (std::nothrow) Service;
        if (!service) return E_OUTOFMEMORY;
        HRESULT hr = service->QueryInterface(iid, out);
        service->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        InterlockedExchangeAdd(&server_locks, lock ? 1 : -1);
        return S_OK;
    }
};
}

STDAPI DllCanUnloadNow() {
    return InterlockedCompareExchange(&live_objects, 0, 0) == 0 &&
           InterlockedCompareExchange(&server_locks, 0, 0) == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != service_id) return CLASS_E_CLASSNOTAVAILABLE;
    auto *factory = new (std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}
