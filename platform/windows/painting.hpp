#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwrite_1.h>
#include <algorithm>
#include <iterator>
#include <string>

namespace ui {
using namespace Gdiplus;
inline bool ensureGdiPlus() {
    struct Session {
        ULONG_PTR token=0;
        Session() {
            GdiplusStartupInput input;
            if (GdiplusStartup(&token,&input,nullptr)!=Ok) token=0;
        }
        ~Session() { if (token) GdiplusShutdown(token); }
    };
    static Session session;
    return session.token!=0;
}

// Straight-alpha 0xAARRGGBB. Every layer blends with the material below it.
using Ink = ARGB;

struct Palette {
    Ink panel,frame;           // canvas and the clearer glass of the sidebar
    Ink solidPanel,solidFrame; // the same two without a system material
    Ink rim;                   // hairline around a window
    Ink ink,muted,line;
    Ink card,hover,well;       // resting group, lit row, recessed track
    Ink raised,lit,shade;      // control above a group, its outline and its shadow
    Ink solid,onSolid;         // strongest element and what sits on it
    Ink idle,knob;             // a switch that is off
    Ink amber,danger;
    Ink field;                 // opaque, because native edits cannot blend
    REAL corner=0;             // radius DWM cuts from the window
};
constexpr Palette night{0x700b0d11,0x4a0b0d11,0xff202124,0xff2d2f33,0x1effffff,0xf5ffffff,0x9effffff,0x17ffffff,
                        0x12ffffff,0x1affffff,0x4d000000,
                        0x2effffff,0x14ffffff,0x40000000,
                        0xfff4f4f5,0xff17181b,0x33ffffff,0xe0ffffff,
                        0xffffb545,0xffff8a7d,0xff141518};
constexpr Palette day{0x78f6f7f9,0x42f6f7f9,0xfff0f1f4,0xffe3e5ea,0x1e000000,0xf0141518,0xa8141518,0x16000000,
                      0x8cffffff,0x0f000000,0x14000000,
                      0xf5ffffff,0x14000000,0x1a000000,
                      0xff1d1e22,0xffffffff,0x2b000000,0xffffffff,
                      0xffa85400,0xffb42318,0xffe7e9ee};

constexpr Ink faint(Ink ink,unsigned alpha) { return (ink&0xffffff)|alpha<<24; }

// GDI has no alpha: resolve an ink against the opaque colour below it.
inline COLORREF flat(Ink ink,Ink below) {
    const unsigned a=ink>>24;
    auto mix=[&](int shift) {
        return (((ink>>shift)&255)*a+((below>>shift)&255)*(255-a)+127)/255;
    };
    return RGB(mix(16),mix(8),mix(0));
}

inline bool personalized(const wchar_t *name) {
    DWORD value=1,size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        name,RRF_RT_REG_DWORD,nullptr,&value,&size)!=ERROR_SUCCESS || value;
}
inline bool systemDark() { return !personalized(L"AppsUseLightTheme"); }

inline bool translucent() {
    HIGHCONTRASTW contrast{};
    contrast.cbSize=sizeof(contrast);
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0);
    return personalized(L"EnableTransparency") && !(contrast.dwFlags&HCF_HIGHCONTRASTON);
}

// File pickers and the title bar's system menu are drawn by Windows, which
// keeps them light for a process that has not opted in. The opt-in exists
// since Windows 10 1903 and is only exported by ordinal.
inline void systemTheme(bool dark) {
    OSVERSIONINFOEXW version{};
    version.dwOSVersionInfoSize=sizeof(version);
    version.dwBuildNumber=18362;
    if (!VerifyVersionInfoW(&version,VER_BUILDNUMBER,VerSetConditionMask(0,VER_BUILDNUMBER,VER_GREATER_EQUAL)))
        return;
    const HMODULE module=GetModuleHandleW(L"uxtheme.dll");
    if (!module) return;
    using SetPreferredAppMode=int (WINAPI *)(int);
    using FlushMenuThemes=void (WINAPI *)();
    const auto prefer=reinterpret_cast<SetPreferredAppMode>(reinterpret_cast<void *>(
        GetProcAddress(module,MAKEINTRESOURCEA(135))));
    const auto flush=reinterpret_cast<FlushMenuThemes>(reinterpret_cast<void *>(
        GetProcAddress(module,MAKEINTRESOURCEA(136))));
    if (prefer) prefer(dark?2:3); // ForceDark, ForceLight
    if (flush) flush();
}

// Give a window the live acrylic of Windows 11 22H2, or an opaque canvas
// where the system has none. DWM only blurs behind windows with WS_CAPTION.
inline Palette dress(HWND window,bool dark,bool glass=translucent()) {
    const BOOL darkBar=dark;
    const DWORD roundedCorners=2,backdrop=glass?3:1; // DWMSBT_TRANSIENTWINDOW
    DwmSetWindowAttribute(window,20,&darkBar,sizeof(darkBar));
    const bool rounds=SUCCEEDED(DwmSetWindowAttribute(window,33,&roundedCorners,sizeof(roundedCorners)));
    if (rounds) { // paint the rim instead of the flat system border
        const COLORREF none=0xfffffffe;
        DwmSetWindowAttribute(window,34,&none,sizeof(none));
    }
    glass=SUCCEEDED(DwmSetWindowAttribute(window,38,&backdrop,sizeof(backdrop))) && glass;
    // An empty blur region makes DWM honour client alpha. Extending the frame
    // would do so too, but brings back the system caption buttons.
    DWM_BLURBEHIND alpha{DWM_BB_ENABLE|DWM_BB_BLURREGION,glass,CreateRectRgn(0,0,-1,-1),FALSE};
    DwmEnableBlurBehindWindow(window,&alpha);
    DeleteObject(alpha.hRgnBlur);
    Palette p=dark?night:day;
    if (!glass) {
        p.panel=p.solidPanel;
        p.frame=p.solidFrame;
    }
    if (rounds) p.corner=8;
    return p;
}

// The scale at which a design still fits the area, at most dpi.
inline UINT fitted(UINT dpi,const RECT &area,int w,int h) {
    while (dpi>48 && (MulDiv(w,static_cast<int>(dpi),96)>area.right-area.left ||
                      MulDiv(h,static_cast<int>(dpi),96)>area.bottom-area.top)) --dpi;
    return dpi;
}

inline void rounded(GraphicsPath &path,REAL x,REAL y,REAL w,REAL h,REAL r) {
    const REAL d=2*r;
    if (r<=0) {
        path.AddRectangle(RectF(x,y,w,h));
        return;
    }
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x+w-d, y, d, d, 270, 90);
    path.AddArc(x+w-d, y+h-d, d, d, 0, 90);
    path.AddArc(x, y+h-d, d, d, 90, 90);
    path.CloseFigure();
}

// Code points shared by Segoe Fluent Icons and Segoe MDL2 Assets.
enum Glyph : wchar_t {
    Keys=0xe765, Flash=0xe945, Apps=0xe8a9, Write=0xe70f, Chord=0xeda7, Info=0xe946, Close=0xe8bb,
    Minus=0xe921, Next=0xe76c,
    Screen=0xe7f4, Sun=0xe706, Moon=0xe708, Gear=0xe713, Shield=0xea18, Power=0xe7e8, Play=0xe768, Sync=0xe72c, Alert=0xe7ba
};
constexpr DWORD slideDuration=140;

// GDI+ rounds each stem to whole pixels, which makes a capital twice as heavy
// as the letters after it. DirectWrite shades stems evenly, as the shell does.
// It has no notion of a translucent target, so it only supplies the coverage.
class Writer final : IDWriteTextRenderer {
    IDWriteFactory *factory=nullptr;
    IDWriteBitmapRenderTarget *sheet=nullptr;
    IDWriteRenderingParams *smooth=nullptr;
    bool modern=false,fluent=false;
    COLORREF ink=0;

    Writer() {
        const HMODULE module=LoadLibraryExW(L"dwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto create=module?reinterpret_cast<decltype(&DWriteCreateFactory)>(reinterpret_cast<void *>(
            GetProcAddress(module,"DWriteCreateFactory"))):nullptr;
        if (!create || FAILED(create(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown **>(&factory)))) return;
        IDWriteFontCollection *fonts=nullptr;
        if (SUCCEEDED(factory->GetSystemFontCollection(&fonts))) {
            auto has=[&](const wchar_t *family) {
                UINT32 index=0;
                BOOL found=FALSE;
                return SUCCEEDED(fonts->FindFamilyName(family,&index,&found)) && found;
            };
            modern=has(L"Segoe UI Variable Text");
            fluent=has(L"Segoe Fluent Icons");
            fonts->Release();
        }
        IDWriteRenderingParams *system=nullptr;
        if (SUCCEEDED(factory->CreateRenderingParams(&system))) {
            factory->CreateCustomRenderingParams(system->GetGamma(),system->GetEnhancedContrast(),0,
                DWRITE_PIXEL_GEOMETRY_FLAT,DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL_SYMMETRIC,&smooth);
            system->Release();
        }
        IDWriteGdiInterop *interop=nullptr;
        if (FAILED(factory->GetGdiInterop(&interop))) return;
        IDWriteBitmapRenderTarget1 *grey=nullptr;
        if (SUCCEEDED(interop->CreateBitmapRenderTarget(nullptr,1,1,&sheet)) &&
            SUCCEEDED(sheet->QueryInterface(__uuidof(IDWriteBitmapRenderTarget1),reinterpret_cast<void **>(&grey)))) {
            sheet->SetPixelsPerDip(1);
            grey->SetTextAntialiasMode(DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            grey->Release();
        }
        interop->Release();
    }

    // The renderer lives as long as the process.
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void **out) override {
        const bool known=id==__uuidof(IUnknown) || id==__uuidof(IDWritePixelSnapping) ||
                         id==__uuidof(IDWriteTextRenderer);
        *out=known?static_cast<IDWriteTextRenderer *>(this):nullptr;
        return known?S_OK:E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void *,BOOL *off) override { *off=FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void *,DWRITE_MATRIX *m) override { *m={1,0,0,1,0,0}; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void *,FLOAT *ratio) override { *ratio=1; return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void *,FLOAT x,FLOAT y,DWRITE_MEASURING_MODE mode,const DWRITE_GLYPH_RUN *run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION *,IUnknown *) override {
        return sheet->DrawGlyphRun(x,y,mode,run,smooth,ink,nullptr);
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void *,FLOAT,FLOAT,const DWRITE_UNDERLINE *,IUnknown *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void *,FLOAT,FLOAT,const DWRITE_STRIKETHROUGH *,IUnknown *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void *context,FLOAT x,FLOAT y,IDWriteInlineObject *sign,BOOL sideways,
                                               BOOL rtl,IUnknown *effect) override {
        trimmed=true;
        return sign->Draw(context,this,x,y,sideways,rtl,effect); // the ellipsis
    }

public:
    bool trimmed=false; // set when DirectWrite substitutes an ellipsis during painting
    enum Face { Regular, Strong, Icon };
    static Writer &get() { static Writer writer; return writer; }
    bool ready() const { return sheet && smooth; }

    // Null on failure, released by the caller.
    IDWriteTextLayout *layout(const wchar_t *s,Face face,int size,float zoom,float w,float h,
                              DWRITE_TEXT_ALIGNMENT align,bool wrap) const {
        const wchar_t *family=face==Icon?(fluent?L"Segoe Fluent Icons":L"Segoe MDL2 Assets"):
                              !modern?L"Segoe UI":size<17?L"Segoe UI Variable Text":L"Segoe UI Variable Display";
        IDWriteTextFormat *format=nullptr;
        IDWriteTextLayout *text=nullptr;
        if (FAILED(factory->CreateTextFormat(family,nullptr,face==Strong?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,static_cast<float>(size)*zoom,L"vi-VN",&format))) return nullptr;
        format->SetTextAlignment(align);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format->SetWordWrapping(wrap?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
        IDWriteInlineObject *sign=nullptr;
        if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(format,&sign))) {
            const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
            format->SetTrimming(&trimming,sign);
            sign->Release();
        }
        factory->CreateTextLayout(s,static_cast<UINT32>(lstrlenW(s)),format,w,h,&text);
        format->Release();
        return text;
    }
    // Blend into the premultiplied target. area is the part worth painting.
    void draw(Bitmap &target,IDWriteTextLayout *text,float x,float y,const Rect &area,Ink colour) {
        const SIZE need{area.Width,area.Height};
        SIZE have{};
        sheet->GetSize(&have);
        if ((have.cx<need.cx || have.cy<need.cy) &&
            FAILED(sheet->Resize(static_cast<UINT32>(std::max(have.cx,need.cx)),static_cast<UINT32>(std::max(have.cy,need.cy))))) return;
        // The gamma of text depends on its colour, so keep dark ink dark.
        const bool dark=((colour>>16)&255)+((colour>>8)&255)+(colour&255)<384;
        ink=dark?RGB(0,0,0):RGB(255,255,255);
        const HDC dc=sheet->GetMemoryDC();
        PatBlt(dc,0,0,need.cx,need.cy,dark?WHITENESS:BLACKNESS);
        text->Draw(nullptr,this,x-static_cast<float>(area.X),y-static_cast<float>(area.Y));
        GdiFlush();
        DIBSECTION dib{};
        if (!GetObjectW(GetCurrentObject(dc,OBJ_BITMAP),sizeof(dib),&dib)) return;
        BitmapData onto;
        if (target.LockBits(&area,ImageLockModeRead|ImageLockModeWrite,PixelFormat32bppPARGB,&onto)!=Ok) return;
        for (int row=0;row<need.cy;++row) {
            const auto *cover=reinterpret_cast<const DWORD *>(static_cast<BYTE *>(dib.dsBm.bmBits)+row*dib.dsBm.bmWidthBytes);
            auto *pixel=reinterpret_cast<DWORD *>(static_cast<BYTE *>(onto.Scan0)+row*onto.Stride);
            for (int col=0;col<need.cx;++col) {
                const DWORD shade=dark?255-(cover[col]&255):cover[col]&255;
                if (!shade) continue;
                const DWORD alpha=(shade*(colour>>24)+127)/255;
                auto mix=[&](int shift,DWORD source) {
                    return (source*alpha+((pixel[col]>>shift)&255)*(255-alpha)+127)/255<<shift;
                };
                pixel[col]=mix(24,255)|mix(16,(colour>>16)&255)|mix(8,(colour>>8)&255)|mix(0,colour&255);
            }
        }
        target.UnlockBits(&onto);
    }
};

struct Paint {
    Graphics g;
    Bitmap &target;
    const REAL zoom,pixel;
    explicit Paint(Bitmap &image,float scale) : g(&image), target(image), zoom(scale), pixel(1.f/scale) {
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPageUnit(UnitPixel);
        origin(0,0);
    }
    // Place the design grid at a device pixel, so a child can paint the
    // exact pixels its parent has underneath.
    void origin(int x,int y) {
        g.ResetTransform();
        g.TranslateTransform(REAL(x),REAL(y));
        g.ScaleTransform(zoom,zoom);
    }
    // One flat pane inside an even hairline, clearer under a sidebar.
    void canvas(int w,int h,const Palette &p,int side=0) {
        SolidBrush panel{Color(p.panel)},glass{Color(p.frame)};
        g.FillRectangle(&panel,side-!side,-1,w+2-side,h+2);
        if (side) g.FillRectangle(&glass,-1,-1,side+1,h+2);
        outline(0,0,w,h,p.corner,p.rim);
    }
    void divider(int x,int y,int w,Ink ink) {
        SolidBrush b{Color(ink)};
        g.FillRectangle(&b,REAL(x),REAL(y),REAL(w),pixel);
    }
    void box(int x,int y,int w,int h,int r,Ink ink) {
        GraphicsPath path;
        rounded(path,REAL(x),REAL(y),REAL(w),REAL(h),REAL(r));
        SolidBrush b{Color(ink)};
        g.FillPath(&b,&path);
    }
    // A flat control with an outline and a hard, short shadow.
    void raised(int x,int y,int w,int h,int r,const Palette &p,Ink fill) {
        GraphicsPath path,cast;
        rounded(path,REAL(x),REAL(y),REAL(w),REAL(h),REAL(r));
        rounded(cast,REAL(x),REAL(y+1),REAL(w),REAL(h),REAL(r));
        // Keep the shadow outside: a translucent face would show it through.
        const auto saved=g.Save();
        g.SetClip(&path,CombineModeExclude);
        SolidBrush shade{Color(p.shade)},face{Color(fill)};
        g.FillPath(&shade,&cast);
        g.Restore(saved);
        g.FillPath(&face,&path);
        outline(x,y,w,h,REAL(r),fill==p.solid?0x14ffffff:p.lit);
    }
    void push(int w,int h,const wchar_t *label,const Palette &p,bool hot,bool enabled=true,
              bool primary=false,bool danger=false) {
        if (!enabled) box(0,1,w,h-3,8,p.card);
        else raised(1,1,w-2,h-4,8,p,primary?p.solid:p.raised);
        if (hot && enabled) box(1,1,w-2,h-4,8,primary?0x1e808080:p.hover);
        text(label,0,0,w,h-2,14,!enabled?p.muted:primary?p.onSolid:danger && hot?p.danger:p.ink,
             primary && enabled,StringAlignmentCenter);
    }
    // One choice of a shared track. Each draws the whole track around itself:
    // it starts left of the choice and is as wide as all of them.
    void segment(int left,int track,int w,int h,const wchar_t *label,const Palette &p,bool on,bool hot,bool strong=false) {
        box(-left,0,track,h,8,p.well);
        if (on) box(2,2,w-4,h-4,6,strong?p.solid:p.raised);
        else if (hot) box(2,2,w-4,h-4,6,p.hover);
        text(label,0,0,w,h-1,14,on && strong?p.onSolid:on || hot?p.ink:p.muted,on,StringAlignmentCenter);
    }
    void focus(int x,int y,int w,int h,int r,Ink ink) {
        GraphicsPath path;
        rounded(path,REAL(x+1),REAL(y+1),REAL(w-2),REAL(h-2),REAL(std::max(0,r-1)));
        Pen pen(Color(ink),2);
        g.DrawPath(&pen,&path);
    }
    void dot(REAL x,REAL y,REAL r,Ink ink) {
        SolidBrush b{Color(ink)};
        g.FillEllipse(&b,x-r,y-r,2*r,2*r);
    }
    void symbol(Glyph glyph,int cx,int cy,int size,Ink ink) {
        const wchar_t code[]={glyph,0};
        write(code,Writer::Icon,cx-size,cy-size,2*size,2*size,size,ink,StringAlignmentCenter,false);
    }
    void text(const wchar_t *s,int x,int y,int w,int h,int size,Ink ink,bool heavy=false,
              StringAlignment align=StringAlignmentNear,bool wrap=false) {
        write(s,heavy?Writer::Strong:Writer::Regular,x,y,w,h,size,ink,align,wrap);
    }
    // Size in design units, rounded up. A zero width measures a single line.
    SIZE measure(const wchar_t *s,int size,bool heavy=false,int wrap=0) {
        auto &writer=Writer::get();
        auto *layout=writer.ready()?writer.layout(s,heavy?Writer::Strong:Writer::Regular,size,1,wrap?REAL(wrap):4096.f,4096.f,
                                                  DWRITE_TEXT_ALIGNMENT_LEADING,wrap!=0):nullptr;
        if (!layout) return {};
        DWRITE_TEXT_METRICS box{};
        layout->GetMetrics(&box);
        layout->Release();
        return {static_cast<LONG>(box.widthIncludingTrailingWhitespace+1),static_cast<LONG>(box.height+1)};
    }
    void toggle(int x,int y,const Palette &p,bool on,bool hot,DWORD elapsed=slideDuration) {
        box(x,y,40,22,11,on?p.solid:p.idle);
        if (hot && !on) box(x,y,40,22,11,p.hover);
        const float t=elapsed>=slideDuration?0.f:1.f-float(elapsed)/float(slideDuration);
        const float remaining=18*t*t*(3-2*t);
        dot(on?x+29-remaining:x+11+remaining,REAL(y+11),hot?8.5f:8.f,on?p.onSolid:p.knob);
    }
    // The mark of tools/render_icons.py, drawn at device resolution. A bitmap
    // stretched to a fractional scale breaks its hairline rim into steps.
    void logo(int x,int y,int size) {
        constexpr REAL grid=16;
        const PointF mark[]={{10.85f,4.96f},{10.27f,4.12f},{9.22f,3.72f},{8,3.72f},
            {6.18f,3.72f},{5.02f,4.58f},{5.02f,5.82f},{5.02f,8.82f},{11.18f,7.03f},{11.18f,10.14f},
            {11.18f,11.44f},{9.87f,12.28f},{8,12.28f},{6.55f,12.28f},{5.35f,11.74f},{4.8f,10.74f}};
        // Base stops and lights as in tools/render_icons.py.
        constexpr struct { REAL x,y,r; Ink ink; } lights[]={{1.5f,0,10,0xff27c8ff},{15,1,8,0xd97c5cff},
            {1,15.5f,8.5f,0xd95236ee},{15.2f,15.6f,10.5f,0xffff5a46},{9.5f,9,5,0x66d94dff}};
        const Color base[]={Color(0xff1f7bff),Color(0xff6a4df5),Color(0xfff0407a)};
        REAL stops[]={0,.5f,1};
        const auto saved=g.Save();
        g.TranslateTransform(REAL(x),REAL(y));
        g.ScaleTransform(size/grid,size/grid);
        GraphicsPath tile;
        rounded(tile,0,0,grid,grid,3.62f);
        LinearGradientBrush face(PointF(-.1f,-.1f),PointF(grid+.1f,grid+.1f),base[0],base[2]);
        face.SetInterpolationColors(base,stops,3);
        g.FillPath(&face,&tile);
        for (const auto &light:lights) {
            GraphicsPath reach;
            reach.AddEllipse(light.x-light.r,light.y-light.r,2*light.r,2*light.r);
            PathGradientBrush glow(&reach);
            const Color fade[]={Color(faint(light.ink,0)),Color(faint(light.ink,(light.ink>>24)*42/100)),Color(light.ink)};
            glow.SetInterpolationColors(fade,stops,3);
            g.FillPath(&glow,&tile);
        }
        Pen pen(Color(0x422b0f86),2.42f);
        pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        g.TranslateTransform(0,.5f);
        g.DrawBeziers(&pen,mark,static_cast<INT>(std::size(mark)));
        g.TranslateTransform(0,-.5f);
        pen.SetColor(Color(0xffffffff));
        g.DrawBeziers(&pen,mark,static_cast<INT>(std::size(mark)));
        g.Restore(saved);
        outline(x,y,size,size,size*3.62f/grid,0x26ffffff);
    }
private:
    void write(const wchar_t *s,Writer::Face face,int x,int y,int w,int h,int size,Ink ink,StringAlignment align,bool wrap) {
        Matrix place;
        REAL m[6]{};
        g.GetTransform(&place);
        place.GetElements(m);
        const REAL left=m[4]+REAL(x)*zoom,top=m[5]+REAL(y)*zoom;
        // Marks and overhangs may leave the box a little.
        const int slack=static_cast<int>(REAL(size)*zoom/2)+1;
        Rect area(static_cast<INT>(left)-slack,static_cast<INT>(top)-slack,static_cast<INT>(REAL(w)*zoom)+2*slack,
                  static_cast<INT>(REAL(h)*zoom)+2*slack);
        auto &writer=Writer::get();
        const Rect whole(0,0,static_cast<INT>(target.GetWidth()),static_cast<INT>(target.GetHeight()));
        if (!area.Intersect(whole) || !writer.ready()) return;
        auto *layout=writer.layout(s,face,size,zoom,REAL(w)*zoom,REAL(h)*zoom,
            align==StringAlignmentNear?DWRITE_TEXT_ALIGNMENT_LEADING:
            align==StringAlignmentFar?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_CENTER,wrap);
        if (!layout) return;
        g.Flush(FlushIntentionSync);
        writer.draw(target,layout,left,top,area,ink);
        layout->Release();
    }
    // One device pixel, the same all the way round.
    void outline(int x,int y,int w,int h,REAL r,Ink ink) {
        GraphicsPath path;
        rounded(path,x+pixel/2,y+pixel/2,w-pixel,h-pixel,std::max(0.f,r-pixel/2));
        Pen pen(Color(ink),pixel);
        g.DrawPath(&pen,&path);
    }
};

// Compose into a premultiplied bitmap, then replace the destination pixels
// including alpha. DWM shows the window material wherever alpha stays low.
template<class Draw>
void buffered(HDC dc,const RECT &area,float zoom,Draw draw) {
    const int w=area.right-area.left,h=area.bottom-area.top;
    if (w<=0 || h<=0 || !ensureGdiPlus()) return;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(info.bmiHeader),w,-h,1,32,BI_RGB,0,0,0,0,0};
    void *bits=nullptr;
    HDC buffer=CreateCompatibleDC(dc);
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (bitmap) {
        HGDIOBJ old=SelectObject(buffer,bitmap);
        {
            Bitmap target(w,h,4*w,PixelFormat32bppPARGB,static_cast<BYTE *>(bits));
            Paint c(target,zoom);
            draw(c);
        }
        BitBlt(dc,area.left,area.top,w,h,buffer,0,0,SRCCOPY);
        SelectObject(buffer,old);
        DeleteObject(bitmap);
    }
    DeleteDC(buffer);
}

// RDW_ALLCHILDREN skips layered children, whose surface starts out white.
// Invalidate them one by one and paint before DWM can present that white.
inline void repaint(HWND window) {
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    if (!IsWindowVisible(window)) return;
    EnumChildWindows(window,[](HWND child,LPARAM) -> BOOL {
        if (GetWindowLongW(child,GWL_EXSTYLE)&WS_EX_LAYERED)
            RedrawWindow(child,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
        return TRUE;
    },0);
}

// For WM_WINDOWPOSCHANGED. Showing a window doesn't paint those children, and
// DWM keeps the acrylic solid until the frame has been active once.
inline void revealed(HWND window,LPARAM change) {
    if (!(reinterpret_cast<const WINDOWPOS *>(change)->flags&SWP_SHOWWINDOW)) return;
    SendMessageW(window,WM_NCACTIVATE,TRUE,0);
    repaint(window);
}

// Paint a child as its parent's pixels plus its own face.
template<class Scene,class Face>
void overlaid(HWND child,HDC dc,const RECT &area,float zoom,Scene scene,Face face) {
    POINT at{area.left,area.top};
    MapWindowPoints(child,GetParent(child),&at,1);
    buffered(dc,area,zoom,[&](Paint &c) {
        c.origin(-at.x,-at.y);
        scene(c);
        c.origin(0,0);
        face(c);
    });
}
}
