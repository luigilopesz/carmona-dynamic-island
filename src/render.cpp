// Composition visuals for everything that moves; Direct2D on a WARP device for what is drawn (never the NVIDIA card).
// Every number comes from the mockup's render(), drawSpark(), its CSS and its icons.
#include "render.h"
#include "shape.h"

#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_3.h>
#include <d2d1effects.h>
#include <d2d1svg.h>
#include <dwrite_3.h>
#include <shlwapi.h>
#include <DispatcherQueue.h>
#include <windows.foundation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <windows.ui.composition.interop.h>
#include <windows.graphics.interop.h>
#include <windows.graphics.effects.interop.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "CoreMessaging.lib")
#pragma comment(lib, "windowsapp.lib")

using winrt::com_ptr;
using winrt::check_hresult;
using namespace winrt::Windows::UI::Composition;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
namespace fx = ABI::Windows::Graphics::Effects;
using D2D1::Matrix3x2F;

namespace {

constexpr float kLW = 408;                    // large width
constexpr float kVis = kLW - 106 - 105.3f;    // title and artist column: it ends before the "+"
constexpr float kRestTop = 11.3f;             // where every slim and large look rests
constexpr float kGrown = 1.1f;                // a button's icon with the mouse on it

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float lerp(float a, float b, float t) { return a + (b - a) * t; }
winrt::Windows::UI::Color rgba(uint32_t c, float a = 1) { return { (uint8_t)std::lround(a * 255), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c }; }

uint32_t stateColour(ClaudeState s) { return s == ClaudeState::Needs ? 0xff9f0a : s == ClaudeState::Done ? 0x30d158 : 0x848484; }
const wchar_t* stateWord(ClaudeState s) { return s == ClaudeState::Needs ? L"Needs you" : s == ClaudeState::Done ? L"Done" : L"Working"; }
const wchar_t* stateLine(ClaudeState s) { return s == ClaudeState::Needs ? L"Claude needs you" : s == ClaudeState::Done ? L"Claude is done" : L"Claude is working"; }

// Line breaks become spaces (as the mockup's HTML does), and no text is endless.
std::wstring oneLine(std::wstring s) {
    if (s.size() > 4000) s.resize(4000);
    for (wchar_t& c : s) if (c < 0x20) c = L' ';
    return s;
}
std::wstring minSec(double t) {
    const int s = std::max(0, (int)t);
    return std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60);
}
// CSS cubic-bezier(.2, .8, .2, 1): a new lyric line rising into place
float easeLine(float x) {
    float lo = 0, hi = 1, t = .5f;
    for (int i = 0; i < 20; i++, t = (lo + hi) / 2) {
        const float u = 1 - t;
        (3 * u * u * t * .2f + 3 * u * t * t * .2f + t * t * t < x ? lo : hi) = t;
    }
    const float u = 1 - t;
    return 3 * u * u * t * .8f + 3 * u * t * t + t * t * t;
}

// ---------- icons: the mockup's own SVG ----------
const char* const kTri = "M0 2.11A2.11 2.11 0 0 1 3.186 .295L15.971 7.88A2.11 2.11 0 0 1 15.971 11.51L3.186 19.095A2.11 2.11 0 0 1 0 17.28Z";
std::string skip() { return std::string("<path d='") + kTri + "'/><path d='" + kTri + "' transform='translate(17 0)'/>"; }
const char* const kPause = "<rect width='9' height='30.4' rx='2.13'/><rect x='13.7' width='9' height='30.4' rx='2.13'/>";
const char* const kPlay = "<path d='M0 3A3 3 0 0 1 4.489 .395L24.489 11.825A3 3 0 0 1 24.489 17.035L4.489 28.465A3 3 0 0 1 0 25.86Z'/>";
// The drawing's line icons (docs/research/final-buttons.txt), in their 24 x 24 box.
const char* const kMic = "<circle cx='17' cy='7' r='5'/><path d='M18 11.9L7.25 20.85A2.9 2.9 0 0 1 3.15 16.75L12.1 6'/>";
const char* const kShuffle = "<path d='M2.5 17.5h2.4c2.4 0 3.8-1.1 5.1-3.1l3.6-5.2c1.4-2 2.9-2.7 5.1-2.7H21M18.2 3.7L21 6.5l-2.8 2.8"
    "M2.5 6.5h2.4c2 0 3.4.8 4.6 2.4M13.9 15.1c1.2 1.6 2.6 2.4 4.8 2.4H21M18.2 14.7l2.8 2.8-2.8 2.8'/>";
const char* const kLoop = "<path d='M9 17.2H7.5A4.5 4.5 0 0 1 3 12.7v-4A4.5 4.5 0 0 1 7.5 4.2h9A4.5 4.5 0 0 1 21 8.7v4a4.5 4.5 0 0 1-4.5 4.5H13"
    "M15.6 14.6L13 17.2l2.6 2.6'/>";
const char* const kOne = "<path d='M10.7 8.8l1.6-1.2v5.4' stroke-width='1.7'/>";
const char* const kPlus = "<circle cx='12' cy='12' r='10'/><path d='M12 7.5v9M7.5 12h9'/>";
const char* const kSaved = "<circle cx='12' cy='12' r='11' fill='#1ed760' stroke='none'/><path d='M7 12.3l3.4 3.4L17.2 9' stroke='#000' stroke-width='2.4'/>";
// One of them in a 24 x 32 box whose middle is the icon's, so that the dot of what is on fits under it. Painted white.
std::string sign(const std::string& shapes, float width = 2, bool dot = false) {
    return "<g transform='translate(0 4)'><g fill='none' stroke='#fff' stroke-width='" + std::to_string(width) +
        "' stroke-linecap='round' stroke-linejoin='round'>" + shapes + "</g>" + (dot ? "<circle cx='12' cy='26' r='2'/>" : "") + "</g>";
}
// Claude's logo: the path of assets/claude-logo.svg as it is there, its 248 box scaled into the 20 units of the places.
const char* burst() {
    return "<path transform='scale(.08064516)' fill='#d97757' d='M52.4285 162.873L98.7844 136.879L99.5485 134.602L98.7844 133.334H96.4921L88.7237 132.862L62.2346 132.153L39.3113 131.207L17.0249 130.026L11.4214 128.844L6.2 121.873L6.7094 118.447L11.4214 115.257L18.171 115.847L33.0711 116.911L55.485 118.447L71.6586 119.392L95.728 121.873H99.5485L100.058 120.337L98.7844 119.392L97.7656 118.447L74.5877 102.732L49.4995 86.1905L36.3823 76.62L29.3779 71.7757L25.8121 67.2858L24.2839 57.3608L30.6515 50.2716L39.3113 50.8623L41.4763 51.4531L50.2636 58.1879L68.9842 72.7209L93.4357 90.6804L97.0015 93.6343L98.4374 92.6652L98.6571 91.9801L97.0015 89.2625L83.757 65.2772L69.621 40.8192L63.2534 30.6579L61.5978 24.632C60.9565 22.1032 60.579 20.0111 60.579 17.4246L67.8381 7.49965L71.9133 6.19995L81.7193 7.49965L85.7946 11.0443L91.9074 24.9865L101.714 46.8451L116.996 76.62L121.453 85.4816L123.873 93.6343L124.764 96.1155H126.292V94.6976L127.566 77.9197L129.858 57.3608L132.15 30.8942L132.915 23.4505L136.608 14.4708L143.994 9.62643L149.725 12.344L154.437 19.0788L153.8 23.4505L150.998 41.6463L145.522 70.1215L141.957 89.2625H143.994L146.414 86.7813L156.093 74.0206L172.266 53.698L179.398 45.6635L187.803 36.802L193.152 32.5484H203.34L210.726 43.6549L207.415 55.1159L196.972 68.3492L188.312 79.5739L175.896 96.2095L168.191 109.585L168.882 110.689L170.738 110.53L198.755 104.504L213.91 101.787L231.994 98.7149L240.144 102.496L241.036 106.395L237.852 114.311L218.495 119.037L195.826 123.645L162.07 131.592L161.696 131.893L162.137 132.547L177.36 133.925L183.855 134.279H199.774L229.447 136.524L237.215 141.605L241.8 147.867L241.036 152.711L229.065 158.737L213.019 154.956L175.45 145.977L162.587 142.787H160.805V143.85L171.502 154.366L191.242 172.089L215.82 195.011L217.094 200.682L213.91 205.172L210.599 204.699L188.949 188.394L180.544 181.069L161.696 165.118H160.422V166.772L164.752 173.152L187.803 207.771L188.949 218.405L187.294 221.832L181.308 223.959L174.813 222.777L161.187 203.754L147.305 182.486L136.098 163.345L134.745 164.2L128.075 235.42L125.019 239.082L117.887 241.8L111.902 237.31L108.718 229.984L111.902 215.452L115.722 196.547L118.779 181.541L121.58 162.873L123.291 156.636L123.14 156.219L121.773 156.449L107.699 175.752L86.304 204.699L69.3663 222.777L65.291 224.431L58.2867 220.768L58.9235 214.27L62.8713 208.48L86.304 178.705L100.44 160.155L109.551 149.507L109.462 147.967L108.959 147.924L46.6977 188.512L35.6182 189.93L30.7788 185.44L31.4156 178.115L33.7079 175.752L52.4285 162.873Z'/>";
}

com_ptr<ID2D1SolidColorBrush> solid(ID2D1DeviceContext* dc, uint32_t colour, float a = 1) {
    com_ptr<ID2D1SolidColorBrush> b;
    check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(colour, a), b.put()));
    return b;
}
void svg(ID2D1DeviceContext* dc, float x, float y, float w, float h, const char* box, const std::string& body) {
    const std::string doc = "<svg xmlns='http://www.w3.org/2000/svg' width='" + std::to_string(w) + "' height='" + std::to_string(h) +
        "' viewBox='0 0 " + box + "' fill='#fff'>" + body + "</svg>";
    com_ptr<IStream> stream;
    stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(doc.data()), (UINT)doc.size()));
    com_ptr<ID2D1DeviceContext5> dc5;
    check_hresult(dc->QueryInterface(dc5.put()));
    com_ptr<ID2D1SvgDocument> parsed;
    check_hresult(dc5->CreateSvgDocument(stream.get(), { w, h }, parsed.put()));
    D2D1_MATRIX_3X2_F old;
    dc->GetTransform(&old);
    dc->SetTransform(Matrix3x2F::Translation(x, y) * *static_cast<Matrix3x2F*>(&old));
    dc5->DrawSvgDocument(parsed.get());
    dc->SetTransform(old);
}

// ---------- the two interfaces the compositor wants from us ----------
struct GeometrySource : winrt::implements<GeometrySource, winrt::Windows::Graphics::IGeometrySource2D, ABI::Windows::Graphics::IGeometrySource2DInterop> {
    com_ptr<ID2D1Geometry> g;
    explicit GeometrySource(com_ptr<ID2D1Geometry> geometry) : g(std::move(geometry)) {}
    HRESULT __stdcall GetGeometry(ID2D1Geometry** out) noexcept override { g.copy_to(out); return S_OK; }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory*, ID2D1Geometry**) noexcept override { return E_NOTIMPL; }
};
CompositionPath compositionPath(com_ptr<ID2D1Geometry> g) { return CompositionPath(winrt::make<GeometrySource>(std::move(g))); }

// Direct2D's Gaussian blur, described to the compositor so that it runs it (no Win2D).
struct BlurEffect : winrt::implements<BlurEffect, winrt::Windows::Graphics::Effects::IGraphicsEffect,
    winrt::Windows::Graphics::Effects::IGraphicsEffectSource, fx::IGraphicsEffectD2D1Interop> {
    CompositionEffectSourceParameter source{ L"src" };
    winrt::hstring Name() const { return L"blur"; }
    void Name(winrt::hstring const&) {}
    HRESULT __stdcall GetEffectId(GUID* id) noexcept override { *id = CLSID_D2D1GaussianBlur; return S_OK; }
    HRESULT __stdcall GetNamedPropertyMapping(LPCWSTR name, UINT* index, fx::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override {
        if (wcscmp(name, L"BlurAmount")) return E_INVALIDARG;
        *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
        *mapping = fx::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
        return S_OK;
    }
    HRESULT __stdcall GetPropertyCount(UINT* count) noexcept override { *count = 3; return S_OK; }
    HRESULT __stdcall GetProperty(UINT index, ABI::Windows::Foundation::IPropertyValue** value) noexcept override try {
        using winrt::Windows::Foundation::PropertyValue;
        winrt::Windows::Foundation::IInspectable v{ nullptr };
        if (index == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION) v = PropertyValue::CreateSingle(0);
        else if (index == D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION) v = PropertyValue::CreateUInt32(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
        else if (index == D2D1_GAUSSIANBLUR_PROP_BORDER_MODE) v = PropertyValue::CreateUInt32(D2D1_BORDER_MODE_SOFT);
        else return E_BOUNDS;
        v.as<ABI::Windows::Foundation::IPropertyValue>().copy_to(value);
        return S_OK;
    } catch (...) { return winrt::to_hresult(); }
    HRESULT __stdcall GetSource(UINT index, fx::IGraphicsEffectSource** out) noexcept override {
        if (index) return E_BOUNDS;
        source.as<fx::IGraphicsEffectSource>().copy_to(out);
        return S_OK;
    }
    HRESULT __stdcall GetSourceCount(UINT* count) noexcept override { *count = 1; return S_OK; }
};

struct Img {
    SpriteVisual v{ nullptr };
    CompositionDrawingSurface surface{ nullptr };
    CompositionSurfaceBrush brush{ nullptr };
    int w = 0, h = 0;
};

// A button's picture on a node the mouse scales and dims. pic[1] is drawn kGrown large, so that a button that has grown
// is as sharp as at rest: its node is at 1 then, too.
struct Button {
    Control is = Control::None;
    ContainerVisual node{ nullptr };
    Img pic[2];
    float size = 1, dim = 1; // dim: stepped back as the mouse is on another, or dead
    CompositionColorBrush ink{ nullptr };   // a tinted one: its pictures are painted white and shown in this
    uint32_t colour = 0xffffff;
};

// A clipped line of text whose ends fade out (the mockup's .clip.fade).
struct Fade {
    Img img;
    CompositionLinearGradientBrush ramp{ nullptr };
    CompositionColorGradientStop stop[4]{ { nullptr }, { nullptr }, { nullptr }, { nullptr } };
};

// Content that can be blurred as one: shown directly when sharp, through the blur effect while arriving or leaving.
struct Group {
    ContainerVisual node{ nullptr }, content{ nullptr };
    SpriteVisual soft{ nullptr };
    CompositionVisualSurface source{ nullptr };
    CompositionEffectBrush brush{ nullptr };
    bool isSoft = false;
};

struct Style {
    com_ptr<IDWriteTextFormat3> format;
    float size = 0, spacing = 0, baseline = 0;   // baseline: below the top of its CSS line box
};

}

// ---------- what sits on the second circle. render_demo paints it in memory too, and measures where it lands ----------
namespace onCircle {
constexpr float kMid = shape::kPill / 2;   // its middle, DIP from the corner of its box

// a picture's surface on whole pixels of the circle's node, and how DIP from the box's corner are drawn on it
struct Patch { float left, top; int width, height; D2D1_MATRIX_3X2_F place; };
// side: the picture's, DIP; z: grown by that much about the middle. The box lies `across` and `down` of a pixel off the
// node's whole pixels: that is painted in, so that what is drawn is in the circle's middle and as sharp as on whole pixels.
Patch patch(float s, float across, float down, float side, float z) {
    const float lo = kMid - side * z / 2, hi = lo + side * z;
    const float ox = std::floor(lo * s + across), oy = std::floor(lo * s + down);
    return { ox, oy, (int)(std::ceil(hi * s + across) - ox), (int)(std::ceil(hi * s + down) - oy),
        Matrix3x2F::Scale(z, z, { kMid, kMid }) * Matrix3x2F::Scale(s, s) * Matrix3x2F::Translation(across - ox, down - oy) };
}
void ring(ID2D1DeviceContext* dc, uint32_t colour) {
    dc->DrawEllipse({ { 18.35f, 18.35f }, 11.6f, 11.6f }, solid(dc, colour).get(), 2.5f);
    svg(dc, 10.35f, 10.35f, 16, 16, "20 20", burst());   // wider than the ring needs: its rays are fine
}
// the song's cover, premultiplied BGRA of `size`, its corners round, `side` DIP wide from (at, at)
void cover(ID2D1DeviceContext* dc, ID2D1Factory* d2f, const std::vector<uint32_t>& bgra, D2D1_SIZE_U size, float at, float side, float radius) {
    if (bgra.empty()) return;
    com_ptr<ID2D1Bitmap1> bitmap;
    check_hresult(dc->CreateBitmap(size, bgra.data(), size.width * 4,
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bitmap.put()));
    const auto round = shape::geometry(d2f, shape::squircle(at, at, side, side, radius, radius));
    dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), round.get()), nullptr);
    dc->DrawBitmap(bitmap.get(), D2D1::RectF(at, at, at + side, at + side), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    dc->PopLayer();
}
}

struct Renderer::Impl {
    float s = 1, phase = 0;          // px per DIP; the fraction of a pixel the resting top lands on
    int half = 0, tall = 0;          // the stage: x = half is the screen's middle
    bool dark = false, reduced = false, dirty = true, painted = false;

    winrt::Windows::System::DispatcherQueueController queue{ nullptr };
    Compositor c{ nullptr };
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{ nullptr };
    com_ptr<ID3D11Device> d3d;
    com_ptr<ID2D1Factory1> d2f;
    com_ptr<ID2D1Device> d2d;
    CompositionGraphicsDevice gfx{ nullptr };
    com_ptr<IDWriteFactory6> dw;
    com_ptr<IDWriteInMemoryFontFileLoader> loader;
    com_ptr<IDWriteRenderingParams3> textParams;
    Style title, sub, lyric, name, small_, ask, time, bubble;
    CompositionEffectFactory blur{ nullptr };

    ContainerVisual root{ nullptr }, stage{ nullptr }, inside{ nullptr };
    SpriteVisual caster{ nullptr };
    DropShadow shadow{ nullptr };
    CompositionVisualSurface shadowMask{ nullptr };
    ShapeVisual fill{ nullptr }, light{ nullptr };
    CompositionPathGeometry outline{ nullptr }, ring{ nullptr };
    CompositionSpriteShape ringShape{ nullptr };
    Img spark;                        // the spark's light: a picture of the top edge, drawn only while it runs
    shape::Light lit;                 // where on the edge that picture's pixels lie
    std::array<float, 7> litFor{};    // the edge and the scale `lit` was worked out for

    Group lg, cg, sm, cl, sn, art, wave, circle;
    Group mg;                            // the right-click menu
    Button choice[18], sizeWord;         // its choices, in the order of Control from Size80 on, and the word "Size"
    int menuDrawn = -1;                  // what is on their surfaces
    ContainerVisual lower{ nullptr }, words{ nullptr };
    Fade titleText, artistText, nowText, nextText, lineText;
    Button seek, knob;                   // the large player's time bar with its two times, and the dot on it
    Img over, tag;                      // over the bar with the mouse on it; the label with the time there
    ContainerVisual above{ nullptr };    // the label's: as the card, but over everything on it
    float pointed = 0;                   // the mouse's place on the bar, and its time: kept while they fade away
    std::wstring said;
    bool barLit = false;
    Button big[5], mini[4];              // big: prev, pause, play, next, mic. mini: mic, pause, play, next
    Button shuf, rep, plus, check;       // "+" and check share one place
    Img head, question;
    Button go, row[4];
    Img mark, project, status;           // Claude's slim pill
    Button spotify, glyph, badge;        // "Open Spotify", and what sits on the circle
    std::vector<Button*> buttons;        // every one of the above, for the mouse
    // From the first time the mouse is on a button the pictures are painted grown as well. Not before: where a surface
    // lands in the atlas changes its rounding by a few levels, and without a mouse nothing may differ by one.
    bool hovered = false;
    int sizes() const { return hovered ? 2 : 1; }
    Img coverLarge, coverSlim;
    SpriteVisual coverView{ nullptr };
    ShapeVisual bars{ nullptr };
    CompositionRoundedRectangleGeometry barShape[6]{ { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr }, { nullptr } };
    CompositionLinearGradientBrush barColour{ nullptr };
    CompositionColorGradientStop barTop{ nullptr }, barFoot{ nullptr };

    // what is on the surfaces now
    unsigned version = 0, coverDrawn = 0, coverId = 0;
    std::vector<uint32_t> pixels;
    UINT32 pixelW = 0, pixelH = 0;
    Content now_;
    float titleW = 0, stateW = 0, nameW = 0, claudeH = 200, rowsTop = 83;
    float across = 0;                     // as phase, sideways: the fraction of a pixel the circle's pictures are painted with
    float circleX = 0;                    // where the circle's box is, px: no whole pixel
    winrt::Windows::System::DispatcherQueueTimer still{ nullptr };   // fires once the circle has lain still
    uint32_t ringColour = 0;
    bool sparkWas = false;
    std::wstring timesKey, rowKey[4];
    bool micGreen = false;
    int drawnSigns = -1;                  // what the signs' pictures show: shuffle on, loop on, loop one, mic on
    Frame shaped;                         // the frame the outline was built from
    bool haveShape = false;

    // ---------- setting up ----------
    void start(HWND hwnd) {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        const DispatcherQueueOptions options{ sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
        check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue))));
        c = Compositor();
        check_hresult(c.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>()->CreateDesktopWindowTarget(
            hwnd, TRUE, reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(winrt::put_abi(target))));

        D2D1_FACTORY_OPTIONS fo{};
        check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo, d2f.put_void()));
        device();
        auto interop = c.as<ABI::Windows::UI::Composition::ICompositorInterop>();
        check_hresult(interop->CreateGraphicsDevice(d2d.get(), reinterpret_cast<ABI::Windows::UI::Composition::ICompositionGraphicsDevice**>(winrt::put_abi(gfx))));
        gfx.RenderingDeviceReplaced([this](auto&&, auto&&) { dirty = true; });
        fonts();
        blur = c.CreateEffectFactory(winrt::make<BlurEffect>().as<winrt::Windows::Graphics::Effects::IGraphicsEffect>(), { L"blur.BlurAmount" });
        build();
        still = queue.DispatcherQueue().CreateTimer();
        still.IsRepeating(false);
        still.Interval(std::chrono::milliseconds(100));
        still.Tick([this](auto&&, auto&&) { settle(); });
    }

    // The circle has come to rest: its pictures are painted once for the fraction of a pixel it lies on, and its node
    // goes on the whole pixel. A frame at rest may be the last one for minutes, so no frame can be waited for.
    void settle() {
        const float left = circleX - std::floor(circleX);
        if (left == across) return;
        across = left;
        glyphPicture();
        badgePicture();
        circle.node.Offset({ circleX - across, circle.node.Offset().y, 0 });
        d3d.as<IDXGIDevice3>()->Trim();
    }

    void device() {
        d3d = nullptr;
        d2d = nullptr;
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED,
            nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr));
        check_hresult(d2f->CreateDevice(d3d.as<IDXGIDevice>().get(), d2d.put()));
    }

    void fonts() {
        check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory6), (IUnknown**)dw.put()));
        const HRSRC res = FindResourceW(nullptr, L"INTER", RT_RCDATA);
        if (!res) winrt::throw_last_error();
        const void* data = LockResource(LoadResource(nullptr, res));
        check_hresult(dw->CreateInMemoryFontFileLoader(loader.put()));
        check_hresult(dw->RegisterFontFileLoader(loader.get()));
        com_ptr<IDWriteFontFile> file;
        // an owner object means the loader reads the resource where it is instead of copying it
        check_hresult(loader->CreateInMemoryFontFileReference(dw.get(), data, SizeofResource(nullptr, res), dw.get(), file.put()));
        com_ptr<IDWriteFontSetBuilder1> builder;
        com_ptr<IDWriteFontSet> set;
        com_ptr<IDWriteFontCollection2> collection;
        check_hresult(dw->CreateFontSetBuilder(builder.put()));
        check_hresult(builder->AddFontFile(file.get()));
        check_hresult(builder->CreateFontSet(set.put()));
        check_hresult(dw->CreateFontCollectionFromFontSet(set.get(), DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, collection.put()));
        com_ptr<IDWriteFontFamily2> family;
        com_ptr<IDWriteLocalizedStrings> names;
        check_hresult(collection->GetFontFamily(0, family.put()));
        check_hresult(family->GetFamilyNames(names.put()));
        wchar_t familyName[128];
        check_hresult(names->GetString(0, familyName, 128));
        com_ptr<IDWriteFont> font;
        com_ptr<IDWriteFontFace> face;
        check_hresult(family.as<IDWriteFontFamily>()->GetFont(0, font.put()));
        check_hresult(font->CreateFontFace(face.put()));
        DWRITE_FONT_METRICS m;
        face->GetMetrics(&m);
        const float ascent = (float)m.ascent / m.designUnitsPerEm, descent = (float)m.descent / m.designUnitsPerEm;

        auto style = [&](float size, float weight, float opsz, float line, float spacing = 0) {
            Style st;
            st.size = size;
            st.spacing = spacing;
            st.baseline = (line - (ascent + descent) * size) / 2 + ascent * size;
            const DWRITE_FONT_AXIS_VALUE axes[] = { { DWRITE_FONT_AXIS_TAG_WEIGHT, weight }, { DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, opsz } };
            check_hresult(dw->CreateTextFormat(familyName, collection.get(), axes, 2, size, L"en-us", st.format.put()));
            st.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            st.format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, st.baseline);
            return st;
        };
        title = style(16.46f, 600, 17, 20.575f, .1f);
        sub = style(16.46f, 400, 17, 23);
        lyric = style(14.5f, 500, 17, 20.3f);
        name = style(14.5f, 600, 17, 20.3f);
        small_ = style(12.6f, 400, 17, 15.75f);
        ask = style(14.5f, 400, 17, 19);
        time = style(11.62f, 400, 14, 16.27f);
        bubble = style(12, 600, 14, 16.27f);
        check_hresult(dw->CreateCustomRenderingParams(1.8f, .5f, 1.f, 0, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_GRID_FIT_MODE_ENABLED, textParams.put()));
    }

    Img img(ContainerVisual const& parent = nullptr) {
        Img i;
        i.v = c.CreateSpriteVisual();
        i.brush = c.CreateSurfaceBrush();
        i.brush.Stretch(CompositionStretch::None);
        i.brush.HorizontalAlignmentRatio(0);
        i.brush.VerticalAlignmentRatio(0);
        i.v.Brush(i.brush);
        if (parent) parent.Children().InsertAtTop(i.v);
        return i;
    }

    Fade fade(ContainerVisual const& parent) {
        Fade f;
        f.img = img(parent);
        f.ramp = c.CreateLinearGradientBrush();
        f.ramp.MappingMode(CompositionMappingMode::Absolute);
        for (int i = 0; i < 4; i++) {
            f.stop[i] = c.CreateColorGradientStop(i / 3.f, rgba(0xffffff, i == 3 ? 0.f : 1.f));
            f.ramp.ColorStops().Append(f.stop[i]);
        }
        auto mask = c.CreateMaskBrush();
        mask.Source(f.img.brush);
        mask.Mask(f.ramp);
        f.img.v.Brush(mask);
        return f;
    }

    void button(Button& b, Control is, ContainerVisual const& parent) {
        b.is = is;
        b.node = c.CreateContainerVisual();
        parent.Children().InsertAtTop(b.node);
        for (Img& p : b.pic) p = img(b.node);
        b.pic[1].v.IsVisible(false);
        buttons.push_back(&b);
    }

    // Its colour changes without its pictures being painted again.
    void tinted(Button& b) {
        b.ink = c.CreateColorBrush(rgba(b.colour));
        for (Img& p : b.pic) {
            auto mask = c.CreateMaskBrush();
            mask.Source(b.ink);
            mask.Mask(p.brush);
            p.v.Brush(mask);
        }
    }
    // over 150 ms, on CSS's "ease"
    void colour(Button& b, uint32_t to) {
        if (to == b.colour) return;
        b.colour = to;
        auto a = c.CreateColorKeyFrameAnimation();
        a.InsertKeyFrame(1, rgba(to), c.CreateCubicBezierEasingFunction({ .25f, .1f }, { .25f, 1 }));
        a.InterpolationColorSpace(CompositionColorSpace::Rgb);
        a.Duration(std::chrono::milliseconds(150));
        b.ink.StartAnimation(L"Color", a);
    }

    Group group(ContainerVisual const& parent) {
        Group g;
        g.node = c.CreateContainerVisual();
        g.content = c.CreateContainerVisual();
        g.node.Children().InsertAtTop(g.content);
        g.source = c.CreateVisualSurface();
        g.source.SourceVisual(g.content);
        auto picture = c.CreateSurfaceBrush(g.source);
        picture.Stretch(CompositionStretch::None);
        picture.HorizontalAlignmentRatio(0);
        picture.VerticalAlignmentRatio(0);
        g.brush = blur.CreateBrush();
        g.brush.SetSourceParameter(L"src", picture);
        g.soft = c.CreateSpriteVisual();
        g.soft.Brush(g.brush);
        g.node.IsVisible(false);
        parent.Children().InsertAtTop(g.node);
        return g;
    }

    CompositionSpriteShape filled(ShapeVisual const& visual, CompositionGeometry const& g, CompositionBrush const& brush) {
        auto shape = c.CreateSpriteShape(g);
        shape.FillBrush(brush);
        visual.Shapes().Append(shape);
        return shape;
    }

    void build() {
        root = c.CreateContainerVisual();
        root.RelativeSizeAdjustment({ 1, 1 });
        target.Root(root);
        stage = c.CreateContainerVisual();
        stage.RelativeOffsetAdjustment({ .5f, 0, 0 });   // follows the window's middle however it is resized
        root.Children().InsertAtTop(stage);

        outline = c.CreatePathGeometry();
        caster = c.CreateSpriteVisual();
        shadow = c.CreateDropShadow();
        shadow.Color(rgba(0, .42f));
        caster.Shadow(shadow);
        stage.Children().InsertAtTop(caster);
        fill = c.CreateShapeVisual();
        filled(fill, outline, c.CreateColorBrush(rgba(0)));
        stage.Children().InsertAtTop(fill);
        shadowMask = c.CreateVisualSurface();
        shadowMask.SourceVisual(fill);
        shadow.Mask(c.CreateSurfaceBrush(shadowMask));

        inside = c.CreateContainerVisual();   // everything on the island is cut to its outline
        inside.Clip(c.CreateGeometricClip(outline));
        stage.Children().InsertAtTop(inside);

        lg = group(inside); cg = group(inside); sm = group(inside); cl = group(inside); sn = group(inside);
        art = group(inside); wave = group(inside); circle = group(inside);
        mg = group(inside);
        above = c.CreateContainerVisual();
        inside.Children().InsertAtTop(above);
        tag = img(above);
        tag.v.Opacity(0);
        for (int i = 0; i < 18; i++) button(choice[i], (Control)((int)Control::Size80 + i), mg.content);
        button(sizeWord, Control::None, mg.content);

        titleText = fade(lg.content);
        artistText = fade(lg.content);
        words = c.CreateContainerVisual();
        lg.content.Children().InsertAtTop(words);
        nowText = fade(words);
        nextText = fade(words);
        lower = c.CreateContainerVisual();
        lg.content.Children().InsertAtTop(lower);
        using C = Control;
        button(seek, C::Seek, lower);
        over = img(seek.node);
        over.v.Opacity(0);
        const C largeOnes[5] = { C::Prev, C::Toggle, C::Toggle, C::Next, C::Mode }, slimOnes[4] = { C::Mode, C::Toggle, C::Toggle, C::Next };
        for (int i = 0; i < 5; i++) button(big[i], largeOnes[i], i < 4 ? lower : lg.content);   // the microphone stays put
        button(knob, C::Seek, lower);
        button(shuf, C::Shuffle, lower);
        button(rep, C::Loop, lower);
        button(plus, C::Save, lg.content);
        button(check, C::Save, lg.content);

        head = img(cg.content);
        button(go, C::Open, cg.content);
        question = img(cg.content);
        for (int i = 0; i < 4; i++) button(row[i], (C)((int)C::Row0 + i), cg.content);

        lineText = fade(sm.content);
        for (int i = 0; i < 4; i++) button(mini[i], slimOnes[i], sm.content);
        for (Button* b : { &shuf, &rep, &big[4], &mini[0] }) tinted(*b);
        mark = img(cl.content);
        project = img(cl.content);
        status = img(cl.content);
        button(spotify, C::Spotify, sn.content);
        button(glyph, C::Circle, circle.content);
        button(badge, C::Circle, circle.content);

        coverLarge = img();
        coverSlim = img();
        coverView = c.CreateSpriteVisual();
        art.content.Children().InsertAtTop(coverView);

        bars = c.CreateShapeVisual();
        barColour = c.CreateLinearGradientBrush();
        barColour.MappingMode(CompositionMappingMode::Absolute);
        barTop = c.CreateColorGradientStop(0, rgba(0xffffff));
        barFoot = c.CreateColorGradientStop(1, rgba(0xffffff));
        barColour.ColorStops().Append(barTop);
        barColour.ColorStops().Append(barFoot);
        for (auto& g : barShape) {
            g = c.CreateRoundedRectangleGeometry();
            filled(bars, g, barColour);
        }
        wave.content.Children().InsertAtTop(bars);

        light = c.CreateShapeVisual();
        ring = c.CreatePathGeometry();
        ringShape = filled(light, ring, c.CreateColorBrush(rgba(0x3e3e3e)));
        inside.Children().InsertAtTop(light);
        spark = img(stage);   // not cut to the outline: its glow reaches past it
        size();
    }

    // everything that depends on the scale alone
    void size() {
        phase = kRestTop * s - std::floor(kRestTop * s);
        half = (int)std::ceil(260 * s);
        tall = (int)std::ceil(350 * s);
        const float2 whole{ 2.f * half, (float)tall };
        stage.Offset({ (float)-half, 0, 0 });
        stage.Size(whole);
        inside.Size(whole);
        fill.Size(whole);
        light.Size(whole);
        caster.Size(whole);
        shadowMask.SourceSize(whole);
        shadow.Offset({ 0, 4 * s, 0 });
        shadow.BlurRadius(36 * s);   // as soft as CSS's 24 px: there the number is two sigmas of the blur, here three
        haveShape = false;
        dirty = true;
    }

    // ---------- drawing on surfaces ----------
    // draw(dc): dc works in DIP, moved by `place` so that callers may use their own coordinates
    template <class F> void paint(Img& i, int w, int h, D2D1_MATRIX_3X2_F place, F draw) {
        w = std::clamp(w, 1, 16000);
        h = std::clamp(h, 1, 4000);
        if (!i.surface) {
            i.surface = gfx.CreateDrawingSurface({ (float)w, (float)h }, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
            i.brush.Surface(i.surface);
        } else if (w != i.w || h != i.h) i.surface.Resize({ w, h });
        i.w = w;
        i.h = h;
        auto interop = i.surface.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop>();
        com_ptr<ID2D1DeviceContext> dc;
        POINT at{};
        const HRESULT hr = interop->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &at);
        if (FAILED(hr)) {   // a lost device: make a new one, then RenderingDeviceReplaced redraws everything
            device();
            check_hresult(gfx.as<ABI::Windows::UI::Composition::ICompositionGraphicsDeviceInterop>()->SetRenderingDevice(d2d.get()));
            dirty = true;
            return;
        }
        dc->SetDpi(96, 96);
        dc->SetTransform(Matrix3x2F::Identity());
        dc->PushAxisAlignedClip(D2D1::RectF((float)at.x, (float)at.y, (float)at.x + w, (float)at.y + h), D2D1_ANTIALIAS_MODE_ALIASED);
        dc->Clear(D2D1::ColorF(0, 0.f));
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        dc->SetTextRenderingParams(textParams.get());
        dc->SetTransform(*static_cast<Matrix3x2F*>(&place) * Matrix3x2F::Translation((float)at.x, (float)at.y));
        draw(dc.get());
        dc->SetTransform(Matrix3x2F::Identity());
        dc->PopAxisAlignedClip();
        check_hresult(interop->EndDraw());
        painted = true;
    }

    Matrix3x2F scaled(float ox, float oy) const { return Matrix3x2F::Scale(s, s) * Matrix3x2F::Translation(ox, oy); }
    // what is drawn from here on is k times as large, around (x, y)
    static void zoom(ID2D1DeviceContext* dc, float k, float x = 0, float y = 0) {
        D2D1_MATRIX_3X2_F t;
        dc->GetTransform(&t);
        dc->SetTransform(Matrix3x2F::Scale(k, k, { x, y }) * *static_cast<Matrix3x2F*>(&t));
    }

    // An element at a fixed place in its group, pixel for pixel: draw() uses the group's DIP coordinates.
    template <class F> void put(Img& i, float x, float y, float w, float h, F draw) {
        const float ox = std::floor(x * s), oy = std::floor(y * s + phase);
        const int pw = (int)(std::ceil((x + w) * s) - ox), ph = (int)(std::ceil((y + h) * s + phase) - oy);
        paint(i, pw, ph, scaled(-ox, phase - oy), draw);
        i.v.Size({ (float)pw, (float)ph });
        i.v.Offset({ ox, oy, 0 });
    }
    // An element that moves as a whole: draw() works around its own centre; centre() places it.
    template <class F> void sprite(Img& i, float w, float h, F draw) {
        const int pw = (int)std::ceil(w * s / 2) * 2 + 2, ph = (int)std::ceil(h * s / 2) * 2 + 2;
        paint(i, pw, ph, scaled(pw / 2.f, ph / 2.f), draw);
        i.v.Size({ (float)pw, (float)ph });
        i.v.CenterPoint({ pw / 2.f, ph / 2.f, 0 });
    }
    void centre(Img& i, float cx, float cy) { i.v.Offset({ std::round(cx * s - i.w / 2.f), std::round(cy * s + phase - i.h / 2.f), 0 }); }
    void centre(Button& b, float cx, float cy) {
        for (Img& p : b.pic) centre(p, cx, cy);
        b.node.CenterPoint({ std::round(cx * s), std::round(cy * s + phase), 0 });
    }
    static void opacity(Button& b, float a) { for (Img& p : b.pic) p.v.Opacity(a); }
    // What sits on the circle, at rest and grown, both about the circle's middle.
    template <class F> void onTheCircle(Button& b, float side, F draw) {
        for (int g = 0; g < sizes(); g++) {
            const onCircle::Patch p = onCircle::patch(s, across, phase, side, g ? kGrown : 1);
            paint(b.pic[g], p.width, p.height, p.place, draw);
            b.pic[g].v.Size({ (float)p.width, (float)p.height });
            b.pic[g].v.Offset({ p.left, p.top, 0 });
        }
        b.node.CenterPoint({ onCircle::kMid * s + across, onCircle::kMid * s + phase, 0 });
    }
    void glyphPicture() {
        onTheCircle(glyph, shape::kPill, [&](ID2D1DeviceContext* dc) { onCircle::ring(dc, ringColour); });
    }
    void badgePicture() {
        onTheCircle(badge, 22, [&](ID2D1DeviceContext* dc) { onCircle::cover(dc, d2f.get(), pixels, { pixelW, pixelH }, 7.35f, 22, 5.5f); });
    }

    com_ptr<IDWriteTextLayout> layout(const std::wstring& text, const Style& st, float width = 100000, float height = 100) {
        com_ptr<IDWriteTextLayout> l;
        check_hresult(dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), st.format.get(), width, height, l.put()));
        if (st.spacing) l.as<IDWriteTextLayout1>()->SetCharacterSpacing(0, st.spacing, 0, { 0, (UINT32)text.size() });
        return l;
    }
    static float widthOf(IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS m{};
        l->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    }
    float textWidth(const std::wstring& text, const Style& st) { return widthOf(layout(text, st).get()); }

    void text(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, uint32_t colour, float a = 1) {
        dc->DrawTextLayout({ x, baseline - st.baseline }, layout(str, st).get(), solid(dc, colour, a).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
    // For what is HTML text in the mockup (not SVG): the browser puts its baseline on a pixel row a little above
    // the exact one. The bias is fitted to the mockup's rows at 125 %; times sit lower than words.
    void html(ID2D1DeviceContext* dc, const std::wstring& str, const Style& st, float x, float baseline, uint32_t colour, float a = 1) {
        text(dc, str, st, x, row_(dc, baseline, -.15f), colour, a);
    }
    static float row_(ID2D1DeviceContext* dc, float y, float bias) {
        D2D1_MATRIX_3X2_F t;
        dc->GetTransform(&t);
        return (std::floor(y * t._22 + t._32 + bias) - t._32) / t._22;
    }
    // The mockup's own figure cells: Inter's tabular "1" grows a foot the iPhone's does not have.
    static float cell(wchar_t ch) { return ch == L':' ? 3.4f : ch == L'-' ? 4.45f : 7.12f; }
    static float cellsWidth(const std::wstring& str) { float w = 0; for (wchar_t ch : str) w += cell(ch); return w; }
    void cells(ID2D1DeviceContext* dc, const std::wstring& str, float x, float baseline, uint32_t colour, float a = 1) {
        for (wchar_t ch : str) {
            const std::wstring one(1, ch);
            text(dc, one, time, x + cell(ch) / 2 - textWidth(one, time) / 2, baseline, colour, a);
            x += cell(ch);
        }
    }
    void icon(Button& b, float w, float h, const char* box, const std::string& body) {
        for (int g = 0; g < sizes(); g++) {
            const float k = g ? kGrown : 1, kw = w * k, kh = h * k;
            sprite(b.pic[g], kw, kh, [&](ID2D1DeviceContext* dc) { svg(dc, -kw / 2, -kh / 2, kw, kh, box, body); });
        }
    }
    // an icon that never moves: pixel for pixel at its exact place, and scaled around its own centre
    void iconAt(Button& b, float cx, float cy, float w, float h, const char* box, const std::string& body) {
        for (int g = 0; g < sizes(); g++) {
            Img& i = b.pic[g];
            const float k = g ? kGrown : 1, kw = w * k, kh = h * k;
            put(i, cx - kw / 2 - 1, cy - kh / 2 - 1, kw + 2, kh + 2, [&](ID2D1DeviceContext* dc) { svg(dc, cx - kw / 2, cy - kh / 2, kw, kh, box, body); });
            const float3 at = i.v.Offset();
            i.v.CenterPoint({ cx * s - at.x, cy * s + phase - at.y, 0 });
        }
        b.node.CenterPoint({ cx * s, cy * s + phase, 0 });
    }

    // ---------- what changes only with the content ----------
    void fadeText(Fade& f, const std::wstring& str, const Style& st, float x, float y, float baseline, uint32_t colour) {
        const float w = textWidth(str, st) + 2;
        const int ox = (int)std::floor(x * s), oy = (int)std::floor(y * s + phase);
        const float fx_ = x * s - ox, fy = y * s + phase - oy;
        paint(f.img, (int)std::ceil(std::min(w, 6000.f) * s) + 2, (int)std::ceil(24 * s) + 1, scaled(fx_, fy),
            [&](ID2D1DeviceContext* dc) { text(dc, str, st, 0, baseline, colour); });
        f.img.v.Offset({ (float)ox, (float)oy, 0 });
    }
    // width: of the clip; left: whether the left end fades too (a scrolling title)
    void clip(Fade& f, float width, bool left) {
        const float w = std::max(0.f, width * s);
        f.img.v.Size({ std::ceil(w), std::ceil(24 * s) + 1 });
        f.ramp.StartPoint({ 0, 0 });
        f.ramp.EndPoint({ std::max(1.f, w), 0 });
        f.stop[0].Color(rgba(0xffffff, left ? 0.f : 1.f));
        f.stop[1].Offset(w > 0 ? clamp01(7 * s / w) : 0);
        f.stop[2].Offset(w > 0 ? clamp01(1 - 8 * s / w) : 0);
    }

    void words_(const Content& k) {
        const std::wstring t = oneLine(k.title), a = oneLine(k.artist), l = oneLine(k.line), n = oneLine(k.nextLine);
        titleW = textWidth(t, title);
        // two copies 28 apart when it has to scroll, so the loop has no seam
        {
            const float x = 105.3f, y = 34;
            const int ox = (int)std::floor(x * s), oy = (int)std::floor(y * s + phase);
            const float w = titleW > kVis ? 2 * titleW + 30 : titleW + 2;
            paint(titleText.img, (int)std::ceil(std::min(w, 12000.f) * s) + 2, (int)std::ceil(24 * s) + 1, scaled(x * s - ox, y * s + phase - oy),
                [&](ID2D1DeviceContext* dc) {
                    text(dc, t, title, 0, 17.8f, 0xffffff);
                    if (titleW > kVis) text(dc, t, title, titleW + 28, 17.8f, 0xffffff);
                });
            titleText.img.v.Offset({ (float)ox, (float)oy, 0 });
        }
        clip(titleText, kVis, false);
        fadeText(artistText, a, sub, 105.3f, 53, 17.8f, 0x808080);
        clip(artistText, kVis, false);
        fadeText(nowText, l, title, 23.5f, 97, 18, 0xffffff);
        clip(nowText, kLW - 48, false);
        fadeText(nextText, n, sub, 23.5f, 119, 18, 0x808080);
        clip(nextText, kLW - 48, false);
        fadeText(lineText, l, lyric, 42.8f, 6.35f, 17.27f, 0xffffff);

        const auto prevNext = skip();
        iconAt(big[0], 124, 157.4f, 34, 19.39f, "34 19.39", "<g transform='matrix(-1 0 0 1 34 0)'>" + prevNext + "</g>");
        iconAt(big[1], 204, 157.4f, 22.7f, 30.4f, "22.7 30.4", kPause);
        iconAt(big[2], 204, 157.4f, 28.24f, 31.34f, "26 28.86", kPlay);
        iconAt(big[3], 284, 157.4f, 34, 19.39f, "34 19.39", prevNext);
        icon(knob, 12, 12, "12 12", "<circle cx='6' cy='6' r='6'/>");
        icon(mini[1], 22.7f * .48f, 30.4f * .48f, "22.7 30.4", kPause);
        icon(mini[2], 28.24f * .48f, 31.34f * .48f, "26 28.86", kPlay);
        icon(mini[3], 34 * .48f, 19.39f * .48f, "34 19.39", prevNext);
        const float open = textWidth(L"Open Spotify", name);
        for (int g = 0; g < sizes(); g++) {
            const float z = g ? kGrown : 1;
            sprite(spotify.pic[g], (open + 4) * z, 22 * z, [&](ID2D1DeviceContext* dc) {
                zoom(dc, z);
                html(dc, L"Open Spotify", name, -open / 2, -10.15f + name.baseline, 0xffffff);
            });
        }
    }
    // shuffle, loop, the microphone, "+" and check: they change with the state, not with the song
    void signs(int shown) {
        const bool shuffling = shown & 1, looping = shown & 2, one = shown & 4, green = shown & 8;
        iconAt(shuf, 43.2f, 157.4f, 24, 32, "24 32", sign(kShuffle, 2, shuffling));
        iconAt(rep, kLW - 43.2f, 157.4f, 24, 32, "24 32", sign(one ? std::string(kLoop) + kOne : kLoop, 2, looping));
        iconAt(big[4], kLW - 40.6f, 80, 24, 32, "24 32", sign(kMic, 2, green));
        icon(mini[0], 24 * .66f, 32 * .66f, "24 32", sign(kMic, 2.3f, green));
        iconAt(plus, kLW - 82, 55.4f, 24, 32, "24 32", sign(kPlus));
        iconAt(check, kLW - 82, 55.4f, 24, 32, "24 32", sign(kSaved));
    }

    void claude(const Content& k) {
        for (Img* i : { &head, &question, &mark, &project, &status })
            i->v.IsVisible(!k.sessions.empty());
        for (Button* b : { &go, &glyph }) b->node.IsVisible(!k.sessions.empty());
        if (k.sessions.empty()) {
            claudeH = 200;
            for (Button& r : row) r.node.IsVisible(false);
            return;
        }
        const Session& first = k.sessions[0];
        const uint32_t colour = stateColour(first.state);
        const std::wstring who = oneLine(first.project), state = stateWord(first.state);

        put(head, 0, 0, kLW, 83, [&](ID2D1DeviceContext* dc) {
            dc->FillEllipse({ { 48.5f, 41.5f }, 25, 25 }, solid(dc, 0x1c1c1e).get());
            svg(dc, 35, 28, 27, 27, "20 20", burst());
            html(dc, stateLine(first.state), small_, 85.5f, 23.34f + small_.baseline, 0x848484);
            dc->PushAxisAlignedClip({ 85.5f, 36, 339.5f, 64 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            html(dc, who, title, 85.5f, 39.09f + title.baseline, 0xffffff);
            dc->PopAxisAlignedClip();
        });
        for (int g = 0; g < sizes(); g++) {
            const float z = g ? kGrown : 1, r = 22.5f * z;
            put(go.pic[g], 362 - r, 41.5f - r, 2 * r, 2 * r, [&](ID2D1DeviceContext* dc) {
                zoom(dc, z, 362, 41.5f);
                dc->FillEllipse({ { 362, 41.5f }, 22.5f, 22.5f }, solid(dc, first.state == ClaudeState::Working ? 0x3a3a3c : colour).get());
                svg(dc, 351, 32.5f, 22, 18, "22 18", "<path d='M2 9h17M12 2l7 7-7 7' fill='none' stroke='#fff' stroke-width='2.6' stroke-linecap='round' stroke-linejoin='round'/>");
            });
        }
        go.node.CenterPoint({ 362 * s, 41.5f * s + phase, 0 });

        int asked = 0;   // the question's lines
        question.v.IsVisible(first.state == ClaudeState::Needs);
        if (first.state == ClaudeState::Needs) {
            const std::wstring q = oneLine(first.ask);
            const float step = std::round(19 * s) / s;   // lines step by whole pixels, as the browser's do
            auto l = layout(q, ask, kLW - 47, 3 * step + .5f);
            l->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, step, ask.baseline);
            com_ptr<IDWriteInlineObject> dots;
            check_hresult(dw->CreateEllipsisTrimmingSign(ask.format.get(), dots.put()));
            const DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            l->SetTrimming(&trim, dots.get());
            DWRITE_TEXT_METRICS m{};
            l->GetMetrics(&m);
            const float lines = std::min(3.f, (float)m.lineCount);
            put(question, 23.5f, 81, kLW - 47, lines * step, [&](ID2D1DeviceContext* dc) {
                dc->PushAxisAlignedClip({ 23.5f, 81, kLW - 23.5f, 81 + lines * step }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                dc->DrawTextLayout({ 23.5f, 81 }, l.get(), solid(dc, 0xebebf5, .6f).get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
                dc->PopAxisAlignedClip();
            });
            asked = (int)lines;
        }
        const int others = std::min<int>(4, (int)k.sessions.size() - 1);
        for (int i = 0; i < 4; i++) {
            row[i].node.IsVisible(i < others);
            rowKey[i].clear();
        }
        claudeH = claudeHeight(asked, others);
        rowsTop = claudeRows(asked);

        // the slim pill and the circle
        nameW = textWidth(who, name);
        stateW = textWidth(state, name);
        put(mark, 10, 8.35f, 20, 20, [&](ID2D1DeviceContext* dc) { svg(dc, 10, 8.35f, 20, 20, "20 20", burst()); });
        put(project, 38, 0, std::min(nameW + 2, 600.f), 36.7f, [&](ID2D1DeviceContext* dc) { html(dc, who, name, 38, 8.2f + name.baseline, 0xffffff); });
        sprite(status, stateW + 2, 22, [&](ID2D1DeviceContext* dc) { html(dc, state, name, -stateW / 2, -10.15f + name.baseline, colour); });
        ringColour = colour;
        glyphPicture();
    }

    void rows(const Content& k, const Frame& f) {
        for (int i = 0; i < 4 && i + 1 < (int)k.sessions.size(); i++) {
            const Session& r = k.sessions[i + 1];
            const bool pressed = f.pressed == (Control)((int)Control::Row0 + i);
            const std::wstring ran = minSec(f.now - r.since), key = ran + (pressed ? L"!" : L"");
            if (key == rowKey[i]) continue;
            rowKey[i] = key;
            const float y = rowsTop + i * 30, a = pressed ? .6f : 1;
            put(row[i].pic[0], 0, y, kLW, 30, [&](ID2D1DeviceContext* dc) {
                dc->FillEllipse({ { 27.5f, y + 15 }, 4, 4 }, solid(dc, stateColour(r.state), a).get());
                dc->PushAxisAlignedClip({ 41.5f, y, 256.5f, y + 30 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                html(dc, oneLine(r.project), ask, 41.5f, y + 4.85f + lyric.baseline, 0xffffff, a);
                dc->PopAxisAlignedClip();
                html(dc, stateWord(r.state), small_, 266.5f, y + 7.12f + small_.baseline, 0x848484, a);
                cells(dc, ran, 384.5f - cellsWidth(ran), row_(dc, y + 6.87f + time.baseline, .2f), 0x848484, a);
            });
        }
    }

    // The right-click menu: 300 wide, in the middle of the large look's 408. Redrawn only when it says something else.
    void drawMenu(const MenuText& m) {
        const int key = m.size * 8 + m.paused * 4 + m.startup * 2 + m.demo;
        if (key == menuDrawn) return;
        menuDrawn = key;
        constexpr float x0 = (kLW - kMenuWidth) / 2;
        const wchar_t* const labels[18] = { L"80%", L"90%", L"100%", L"110%",
            m.paused ? L"Resume the island" : L"Pause the island", L"Start with Windows", L"Quit",
            L"With lyrics", L"No lyrics", L"Long title", L"Playing", L"Paused", L"No music", L"Working", L"Needs you", L"Done", L"Two sessions", L"No Claude" };
        // the baseline that puts capitals in the middle of a box
        auto middle = [](const Style& st, float y, float high) { return y + high / 2 + .364f * st.size; };
        put(sizeWord.pic[0], x0, 16, 100, 40, [&](ID2D1DeviceContext* dc) { html(dc, L"Size", lyric, x0 + 23.5f, middle(lyric, 16, 40), 0xffffff); });
        for (int i = 0; i < 18; i++) {
            Button& b = choice[i];
            const bool sizing = b.is <= Control::Size110, onRow = !sizing && b.is <= Control::Quit;
            b.node.IsVisible(sizing || onRow || m.demo);
            if (!sizing && !onRow && !m.demo) continue;
            const MenuBox r = menuBox(b.is);
            const float x = x0 + r.x;
            const Style& st = sizing || onRow ? lyric : small_;
            const bool chosen = sizing && m.size == 80 + 10 * i;
            put(b.pic[0], x, r.y, r.w, r.h, [&](ID2D1DeviceContext* dc) {
                const float field = x + (r.w - 42) / 2;   // the white field is narrower than its choice, so that neighbours keep apart
                if (chosen) dc->FillRoundedRectangle({ { field, r.y, field + 42, r.y + r.h }, r.h / 2, r.h / 2 }, solid(dc, 0xffffff).get());
                html(dc, labels[i], st, onRow ? x + 23.5f : x + (r.w - textWidth(labels[i], st)) / 2, middle(st, r.y, r.h), chosen ? 0 : 0xffffff);
                if (b.is != Control::Startup) return;
                const float left = x + 240, top = r.y + 8;   // the switch ends where the last size's field ends
                dc->FillRoundedRectangle({ { left, top, left + 40, top + 24 }, 12, 12 }, solid(dc, m.startup ? 0x30d158 : 0x3a3a3c).get());
                dc->FillEllipse({ { left + (m.startup ? 28.f : 12.f), top + 12 }, 10, 10 }, solid(dc, 0xffffff).get());
            });
        }
    }

    // elapsed, remaining, the time bar, its dot and its label: painted anew only when they would look different
    void times(const Frame& f) {
        // a length that is not known (an advert) has nothing left to count down: no "-0:00"
        const std::wstring elapsed = minSec(f.pos), remain = f.dur > 0 ? L"-" + minSec(std::floor(f.dur) - std::floor(f.pos)) : L"";
        const auto along = [&](double t) { return f.dur > 0 ? lerp(kBarLeft, kBarRight, clamp01((float)(t / f.dur))) : kBarLeft; };
        const bool can = seekable(f.extras, f.dur);
        const float dot = along(f.pos);
        if (f.hover >= 0) pointed = along(f.hover), said = minSec(f.hover);
        knob.node.IsVisible(can);
        centre(knob, dot, kBarY);
        const std::wstring key = elapsed + remain + (can ? L"!" : L" ") + std::to_wstring((int)(dot * s * 4)) + L" " +
            std::to_wstring((int)(pointed * s * 4)) + said;
        if (key != timesKey) {
            timesKey = key;
            // 4 thick with round ends, on whole pixels so that the green lies exactly on the white. Nothing is painted under
            // the dot: stepped back, the bar would shine through it.
            const float left = can ? dot - 5.7f : dot, right = can ? dot + 5.7f : kBarLeft;
            auto stretch = [&](ID2D1DeviceContext* dc, float a, float b, uint32_t colour) {
                const D2D1_ROUNDED_RECT r{ { kBarLeft, row_(dc, kBarY - 2, .5f), kBarRight, row_(dc, kBarY + 2, .5f) }, 2, 2 };
                com_ptr<ID2D1RoundedRectangleGeometry> g;
                check_hresult(d2f->CreateRoundedRectangleGeometry(r, g.put()));
                dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), g.get()), nullptr);
                if (b > a) dc->FillRectangle({ a, r.rect.top, b, r.rect.bottom }, solid(dc, colour).get());
                dc->PopLayer();
            };
            put(seek.pic[0], 20, 100, 368, 24, [&](ID2D1DeviceContext* dc) {
                cells(dc, elapsed, 23.8f, 117.2f, 0x808080);
                cells(dc, remain, kLW - 25.7f - cellsWidth(remain), 117.2f, 0x808080);
                stretch(dc, right, kBarRight, 0x4d4d4d);
                stretch(dc, kBarLeft, left, 0xffffff);
            });
            put(over, 20, 100, 368, 24, [&](ID2D1DeviceContext* dc) {
                stretch(dc, right, pointed, 0xcacaca);   // as far as the mouse, where that is further on
                stretch(dc, kBarLeft, left, 0x1db954);
            });
            if (!said.empty()) {
                const float len = textWidth(said, bubble), w = said.size() > 4 ? len + 21 : 44;
                sprite(tag, w, 24, [&](ID2D1DeviceContext* dc) {
                    dc->FillRoundedRectangle({ { -w / 2, -12, w / 2, 12 }, 4, 4 }, solid(dc, 0x2a2a2a).get());
                    html(dc, said, bubble, -len / 2, .364f * bubble.size, 0xffffff);
                });
            }
        }
        // 24 high, its foot 4 above the bar. After the painting, which gives the picture its size.
        centre(tag, pointed, kBarY - 18 + 50 * f.ly);
    }

    void covers() {
        auto draw = [&](Img& i, float side, float radius) {
            const int px = (int)std::ceil(side * s);
            paint(i, px, px, scaled(0, 0), [&](ID2D1DeviceContext* dc) { onCircle::cover(dc, d2f.get(), pixels, { pixelW, pixelH }, 0, side, radius); });
        };
        draw(coverLarge, 64.7f, 16);
        draw(coverSlim, 23.4f, 5.7f);
        badgePicture();
    }

    // ---------- every frame ----------
    float X(float x) const { return std::round(half + x * s); }

    void show(Group& g, float opacity, float blurDip, float w, float h) {
        const bool visible = opacity > .01f;
        g.node.IsVisible(visible);
        if (!visible) return;
        g.node.Opacity(opacity);
        const bool soft = blurDip > .2f;
        if (soft != g.isSoft) {
            g.node.Children().RemoveAll();
            if (soft) g.node.Children().InsertAtTop(g.soft);
            else g.node.Children().InsertAtTop(g.content);
            g.isSoft = soft;
        }
        if (soft) {
            const float pad = std::ceil(32 * s);
            const float2 whole{ std::ceil(w * s) + 2 * pad, std::ceil(h * s) + 2 * pad };
            g.source.SourceOffset({ -pad, -pad });
            g.source.SourceSize(whole);
            g.soft.Offset({ -pad, -pad, 0 });
            g.soft.Size(whole);
            g.brush.Properties().InsertScalar(L"blur.BlurAmount", blurDip * s);
        }
    }

    void shapeOf(const Frame& f) {
        const bool same = haveShape && f.left == shaped.left && f.top == shaped.top && f.w == shaped.w && f.h == shaped.h &&
            f.rTop == shaped.rTop && f.rBottom == shaped.rBottom && f.split == shaped.split && f.stretch == shaped.stretch && f.torn == shaped.torn &&
            f.look == shaped.look;   // the outline goes by it too
        if (same) return;
        shaped = f;
        haveShape = true;
        const auto g = shape::geometry(d2f.get(), shape::outline(f));
        com_ptr<ID2D1TransformedGeometry> px;
        check_hresult(d2f->CreateTransformedGeometry(g.get(), scaled((float)half, 0), px.put()));
        outline.Path(compositionPath(px));

        if (dark && f.h > 20) {
            // the mockup strokes 3.2 and clips to the outline: the inner 1.6 is what shows
            com_ptr<ID2D1PathGeometry> wide, inner;
            com_ptr<ID2D1GeometrySink> sink;
            check_hresult(d2f->CreatePathGeometry(wide.put()));
            check_hresult(wide->Open(sink.put()));
            check_hresult(px->Widen(3.2f * s, nullptr, nullptr, sink.get()));
            check_hresult(sink->Close());
            sink = nullptr;
            check_hresult(d2f->CreatePathGeometry(inner.put()));
            check_hresult(inner->Open(sink.put()));
            check_hresult(wide->CombineWithGeometry(px.get(), D2D1_COMBINE_MODE_INTERSECT, nullptr, sink.get()));
            check_hresult(sink->Close());
            ring.Path(compositionPath(inner));
        }
    }

    // One light down both halves of the top edge, drawn pixel by pixel: a brightness without a step, at any head.
    void sparkOf(const Frame& f) {
        sparkWas = f.spark < .9f;
        spark.v.IsVisible(sparkWas);
        if (!sparkWas) {
            painted = true;   // trim once, now that it is over
            return;
        }
        const std::array<float, 7> edge{ f.left, f.top, f.w, f.h, f.rTop, f.rBottom, s };
        if (edge != litFor) lit = shape::sparkLight(f, s), litFor = edge;
        const std::vector<uint32_t> picture = shape::sparkPicture(lit, f.spark);
        const bool drew = painted;
        paint(spark, lit.width, lit.height, Matrix3x2F::Identity(), [&](ID2D1DeviceContext* dc) {
            com_ptr<ID2D1Bitmap1> bitmap;
            check_hresult(dc->CreateBitmap({ (UINT32)lit.width, (UINT32)lit.height }, picture.data(), lit.width * 4,
                D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), bitmap.put()));
            dc->DrawBitmap(bitmap.get(), nullptr, 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        });
        painted = drew;   // no trim between the spark's own frames
        spark.v.Size({ (float)lit.width, (float)lit.height });
        spark.v.Offset({ (float)(half + lit.left), (float)lit.top, 0 });
    }

    // The button the mouse is on grows and the others step back; one held down shrinks. All in 100 ms, on the curve of the
    // mockup's press. A button added to the list in build() takes part without a rule of its own.
    void mouse(const Frame& f) {
        const auto curve = [&] { return c.CreateCubicBezierEasingFunction({ 0, 0 }, { .58f, 1 }); };
        const auto fade = [&](Visual const& v, float to) {
            auto a = c.CreateScalarKeyFrameAnimation();
            a.InsertKeyFrame(1, to, curve());
            a.Duration(std::chrono::milliseconds(100));
            v.StartAnimation(L"Opacity", a);
        };
        for (Button* b : buttons) {
            // a row is as wide as the card, and the time bar nearly so: they never grow
            const bool wide = b == &seek || (b->is >= Control::Row0 && b->is <= Control::Row3);
            const bool item = menuItem(b->is);   // the menu's are text too: they never grow, and dim when held
            const bool text = item || b->is == Control::None;   // the word "Size" has no control: "nothing lit" must not be it
            // these keep the press they had; the time bar's dot is held, not pressed, and does not shrink
            const bool own = wide || text || b == &knob || b->is == Control::Open || b->is == Control::Circle;
            const bool off = dead(b->is, f.hasLyrics, f.extras);
            const float size = off ? 1 : f.pressed == b->is && !own ? .84f : f.lit == b->is && !wide && !text && !reduced ? kGrown : 1;
            // the circle never steps back, a dead button is dim already, and "Size" is part of its row
            const bool sizeRow = b->is == Control::None && f.lit >= Control::Size80 && f.lit <= Control::Size110;
            const float dim = off ? .3f : f.lit != Control::None && f.lit != b->is && b->is != Control::Circle && !sizeRow ? .5f : 1;
            if (item) opacity(*b, f.pressed == b->is ? .6f : 1);
            if (size != b->size) {
                const float was = b->size == kGrown ? kGrown : 1, drawn = size == kGrown ? kGrown : 1;   // each picture's own size
                auto a = c.CreateVector3KeyFrameAnimation();
                // the other picture takes over from what showed, stretched on the way only
                if (was != drawn) a.InsertExpressionKeyFrame(0, was < drawn ? L"this.StartingValue * 0.9090909" : L"this.StartingValue * 1.1");
                a.InsertKeyFrame(1, { size / drawn, size / drawn, 1 }, curve());
                a.Duration(std::chrono::milliseconds(100));
                b->node.StartAnimation(L"Scale", a);
                b->pic[0].v.IsVisible(drawn != kGrown);
                b->pic[1].v.IsVisible(drawn == kGrown);
                b->size = size;
            }
            if (dim != b->dim) fade(b->node, b->dim = dim);
        }
        // the time bar's green and its label come and go as the others step back
        if (const bool on = f.hover >= 0; on != barLit) {
            barLit = on;
            fade(over.v, on ? 1.f : 0.f), fade(tag.v, on ? 1.f : 0.f);
        }
        opacity(go, f.pressed == Control::Open ? .6f : 1);
    }

    // two pictures in one place change over (play and pause, "+" and check): the old one shrinks away in 100 ms, the new
    // one pops in over the next 400. g: seconds since the change
    static void flip(Button& on, Button& off, float g) {
        float offK = .3f, offA = 0, onK = 1, onA = 1;
        if (g < .1f) { offK = lerp(1, .3f, g / .1f); offA = 1 - g / .1f; }
        const float u = (g - .06f) / .4f;
        if (g < .46f) {
            if (u < 0) { onK = .3f; onA = 0; }
            else if (u < .42f) { onK = lerp(.3f, 1.08f, u / .42f); onA = u / .42f; }
            else onK = lerp(1.08f, 1, (u - .42f) / .58f);
        }
        for (Img& p : on.pic) p.v.Scale({ onK, onK, 1 });
        for (Img& p : off.pic) p.v.Scale({ offK, offK, 1 });
        opacity(on, onA);
        opacity(off, offA);
    }
    static void toggleGlyphs(Button& pauseG, Button& playG, const Frame& f) {
        const bool paused = f.music == Music::Paused;
        flip(paused ? playG : pauseG, paused ? pauseG : playG, f.glyph);
    }

    void frame(const Frame& f, const Content& k) {
        painted = false;
        if (!hovered && f.lit != Control::None) hovered = dirty = true;   // paint it all again, grown ones too
        if (dirty) {
            timesKey.clear();
            menuDrawn = -1;
            haveShape = false;
        }
        if (dirty || k.version != version) {
            words_(k);
            claude(k);
            version = k.version;
        }
        if (dirty || k.cover != coverDrawn) {
            covers();
            coverDrawn = k.cover;
        }
        // with another card in front the frame has no lyrics: the microphone keeps its look while ours fades out
        if (f.front == Front::Music) micGreen = f.lyrics;
        const int shown = (f.extras.shuffle ? 1 : 0) | (f.extras.loop != Repeat::Off ? 2 : 0) | (f.extras.loop == Repeat::One ? 4 : 0) | (micGreen ? 8 : 0);
        if (dirty || shown != drawnSigns) signs(drawnSigns = shown);
        colour(shuf, f.extras.shuffle ? 0x1ed760 : 0x808080);
        colour(rep, f.extras.loop != Repeat::Off ? 0x1ed760 : 0x808080);
        for (Button* b : { &big[4], &mini[0] }) colour(*b, micGreen ? 0x1ed760 : 0xffffff);
        dirty = false;

        shapeOf(f);
        // the wheel's squish: all of it as one picture, about the island's top edge and the screen's middle; 1 at rest
        stage.CenterPoint({ (float)half, f.top * s, 0 });
        stage.Scale({ 1 + f.squish / std::max(1.f, f.w + shape::kFar * f.split), 1 - f.squish / std::max(1.f, f.h), 1 });
        const float right = f.left + f.w, mid = f.left + f.w / 2;
        const float y = std::round(f.top * s - phase);
        const float shade = clamp01((f.h - 40) / 100);
        caster.IsVisible(shade > 0);
        shadow.Opacity(shade);
        ringShape.FillBrush().as<CompositionColorBrush>().Color(rgba(0x3e3e3e, dark && f.h > 20 ? 1.f : 0.f));

        // large: a fixed layout, scaled with the island around its top centre
        const float ly = f.ly;
        auto large = [&](Group& g, const Layer& l, float height) {
            show(g, l.opacity, l.blur, kLW, height);
            if (l.opacity <= .01f) return;
            float k_ = reduced ? 1 : std::clamp(f.h / height, .8f, 1.04f);
            if (std::fabs(k_ - 1) < .003f) k_ = 1;   // at rest the pixels must map one to one
            g.node.Offset({ X(mid - kLW / 2), y, 0 });
            g.node.CenterPoint({ kLW / 2 * s, 0, 0 });
            g.node.Scale({ k_, k_, 1 });
        };
        large(lg, f.largeMusic, 200.5f + 50 * ly);
        above.IsVisible(f.largeMusic.opacity > .01f);
        above.Offset(lg.node.Offset()), above.CenterPoint(lg.node.CenterPoint()), above.Scale(lg.node.Scale()), above.Opacity(lg.node.Opacity());
        if (f.largeMusic.opacity > .01f) {
            lower.Offset({ 0, std::floor(50 * ly * s), 0 });
            words.Opacity(clamp01(ly * 2 - 1));
            const float run = (titleW + 28) / 31, ph = std::fmod(f.marquee, 2.8f + run);
            const float off = titleW > kVis && ph > 2.8f ? (ph - 2.8f) * 31 : 0;
            titleText.img.brush.Offset({ -off * s, 0 });
            titleText.stop[0].Color(rgba(0xffffff, off > .5f ? 0.f : 1.f));
            const float rise = f.lineAge < .32f ? easeLine(std::max(0.f, f.lineAge) / .32f) : 1;
            for (Fade* t : { &nowText, &nextText }) {
                t->img.brush.Offset({ 0, (1 - rise) * 9 * s });
                t->img.v.Opacity(rise);
            }
            times(f);
            toggleGlyphs(big[1], big[2], f);
            const bool saved = f.extras.saved == Saved::Yes;
            for (Button* b : { &plus, &check }) b->node.IsVisible(f.extras.saved != Saved::Off);
            flip(saved ? check : plus, saved ? plus : check, f.saveAge);
        }
        large(cg, f.largeClaude, claudeH);
        if (f.largeClaude.opacity > .01f) rows(k, f);
        large(mg, f.largeMenu, menuHeight(k.menu.demo));
        if (f.largeMenu.opacity > .01f) drawMenu(k.menu);

        // slim
        show(sm, f.slimMusic.opacity, f.slimMusic.blur, f.w, 38);
        if (f.slimMusic.opacity > .01f) {
            sm.node.Offset({ X(f.left), y, 0 });
            const float x0 = lerp(f.w / 2 - 40, f.w - 104, f.lm);
            centre(mini[0], x0, .35f + 18);
            centre(mini[1], x0 + 40, .35f + 18);
            centre(mini[2], x0 + 40, .35f + 18);
            centre(mini[3], x0 + 80, .35f + 18);
            toggleGlyphs(mini[1], mini[2], f);
            clip(lineText, f.w - 120 - 42.8f - 6, false);
            const float rise = f.lineAge < .32f ? easeLine(std::max(0.f, f.lineAge) / .32f) : 1;
            lineText.img.brush.Offset({ 0, (1 - rise) * 9 * s });
            lineText.img.v.Opacity(clamp01(f.lm * 2 - 1) * rise);
        }
        show(cl, f.slimClaude.opacity, f.slimClaude.blur, f.w, 36.7f);
        if (f.slimClaude.opacity > .01f) {
            cl.node.Offset({ X(f.left), y, 0 });
            const float room = std::max(0.f, f.w - 38 - 12 - stateW - 14);
            project.v.Size({ std::min((float)project.w, std::round((38 + room) * s) - std::floor(38 * s)), (float)project.h });
            centre(status, f.w - 14 - stateW / 2, 8.2f + 10.15f);
        }
        show(sn, f.slimNone.opacity, f.slimNone.blur, f.w, 36.7f);
        if (f.slimNone.opacity > .01f) {
            sn.node.Offset({ X(f.left), y, 0 });
            centre(spotify, f.w / 2, 8.2f + 10.15f);
        }

        // cover and wave: the same elements in both looks, always in the top left and top right corners
        const float p = clamp01(f.p), here = f.shared.opacity * clamp01((f.h - 14) / 16);
        {
            const float side = lerp(23.4f, 64.7f, p);
            const bool slim = p < .001f;
            show(art, here * (1 - .56f * f.paused * p), f.shared.blur, side, side);
            art.node.Offset({ std::round(half + (f.left + lerp(9.4f, 24, p)) * s), std::round((f.top + lerp(6.65f, 24, p)) * s), 0 });
            art.node.CenterPoint({ side * s / 2, side * s / 2, 0 });
            const float k_ = 1 - .22f * f.paused * p;
            art.node.Scale({ k_, k_, 1 });
            Img& from = slim ? coverSlim : coverLarge;
            from.brush.Stretch(slim ? CompositionStretch::None : CompositionStretch::Fill);
            coverView.Brush(from.brush);
            coverView.Size(slim ? float2{ (float)coverSlim.w, (float)coverSlim.h } : float2{ side * s, side * s });
        }
        {
            const float bw = lerp(2.33f, 2.667f, p), pitch = lerp(3.667f, 4.667f, p), high = lerp(18, 33, p), cy = f.top + lerp(18.35f, 39.7f, p);
            const float x0 = right - lerp(9.7f, 27.6f, p) - (5 * pitch + bw);
            const float2 box{ 5 * pitch + bw + 4, high + 4 };
            show(wave, here * (1 - clamp01(f.lm) * (1 - p)), f.shared.blur, box.x, box.y);
            if (here > .01f) {
                const float ox = std::floor(half + (x0 - 2) * s), oy = std::floor((cy - high / 2 - 2) * s);
                const float dx = half + x0 * s - ox, dy = cy * s - oy;
                wave.node.Offset({ ox, oy, 0 });
                bars.Size({ std::ceil(box.x * s) + 2, std::ceil(box.y * s) + 2 });
                for (int i = 0; i < 6; i++) {
                    const float wd = lerp(2, bw, f.amp), bh = lerp(2, std::max(bw, f.bars[i] * high), f.amp);
                    barShape[i].Offset({ dx + (i * pitch + (bw - wd) / 2) * s, dy - bh / 2 * s });
                    barShape[i].Size({ wd * s, bh * s });
                    barShape[i].CornerRadius({ wd / 2 * s, wd / 2 * s });
                }
                barColour.StartPoint({ 0, dy - high / 2 * s });
                barColour.EndPoint({ 0, dy + high / 2 * s });
                auto mix = [&](const float (&colour)[3]) {   // grey #787878 when paused
                    auto ch = [&](int i) { return (uint8_t)std::lround(255 * lerp(120 / 255.f, colour[i], clamp01(f.amp))); };
                    return winrt::Windows::UI::Color{ 255, ch(0), ch(1), ch(2) };
                };
                barTop.Color(mix(k.waveTop));
                barFoot.Color(mix(k.waveFoot));
            }
        }
        // the second circle: its black disc is part of the outline, this is what sits on it
        {
            const float r2 = shape::circleRadius(f), born = clamp01((f.split - .15f) / .55f) * clamp01(r2 / 18.35f);
            show(circle, born, reduced ? 0 : (1 - born) * 6, shape::kPill, shape::kPill);
            // The node follows the circle's true place; its pictures are not painted again until that lies still. On a low
            // pill the circle is as high as the pill, and what sits on it shrinks with it about its middle.
            const float low = std::min(1.f, f.h / shape::kPill);
            const float x = half + (right - shape::kPill + shape::kFar * f.split - (1 - low) * (shape::kFar * f.split - onCircle::kMid)) * s;
            circle.node.Offset({ x - across, (f.top + (shape::circleMiddle(f) - onCircle::kMid)) * s - phase, 0 });
            circle.node.CenterPoint({ onCircle::kMid * s + across, onCircle::kMid * s + phase, 0 });
            circle.node.Scale({ low, low, 1 });
            if (x != circleX) circleX = x, still.Stop(), still.Start();
            opacity(glyph, 1 - f.circleCover);
            opacity(badge, f.circleCover);
        }

        if (f.spark < .9f || sparkWas) sparkOf(f);
        mouse(f);
        if (painted) d3d.as<IDXGIDevice3>()->Trim();
    }
};

Renderer::Renderer(HWND picture, float pxPerDip) : d(std::make_unique<Impl>()) {
    d->s = pxPerDip;
    d->start(picture);
}
Renderer::~Renderer() {
    if (d->still) d->still.Stop();
    if (d->loader) d->dw->UnregisterFontFileLoader(d->loader.get());
}

unsigned Renderer::cover(const uint32_t* bgra, int width, int height) {
    // keep at most about 200 px: the largest it is ever shown is 64.7 DIP
    const int step = std::max(1, std::min(width, height) / 192), w = width / step, h = height / step;
    d->pixels.assign((size_t)w * h, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            unsigned sum[4] = {};
            for (int j = 0; j < step; j++)
                for (int i = 0; i < step; i++) {
                    const uint32_t v = bgra[(size_t)(y * step + j) * width + x * step + i];
                    for (int k = 0; k < 4; k++) sum[k] += v >> (8 * k) & 255;
                }
            for (int k = 0; k < 4; k++) d->pixels[(size_t)y * w + x] |= (sum[k] / (step * step)) << (8 * k);
        }
    d->pixelW = w;
    d->pixelH = h;
    return ++d->coverId;
}

float Renderer::lineWidth(const std::wstring& line) { return d->textWidth(oneLine(line), d->lyric); }

Metrics Renderer::measure(const Content& c) {
    Metrics m;
    m.title = d->textWidth(oneLine(c.title), d->title);
    m.widestLine = std::max(lineWidth(c.line), lineWidth(c.nextLine));
    if (!c.sessions.empty()) {
        const Session& s = c.sessions[0];
        const float who = d->textWidth(oneLine(s.project), d->name), state = d->textWidth(stateWord(s.state), d->name);
        m.claudeSlim = std::clamp(10 + 20 + 8 + std::ceil(who) + 12 + std::round(state) + 14 + 12, 230.f, 300.f);
        int asked = 0;
        if (s.state == ClaudeState::Needs) {
            auto l = d->layout(oneLine(s.ask), d->ask, kLW - 47, 3 * 19 + .5f);
            l->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            DWRITE_TEXT_METRICS tm{};
            l->GetMetrics(&tm);
            asked = (int)std::min(3u, tm.lineCount);
        }
        m.claudeLarge = claudeHeight(asked, std::min<int>(4, (int)c.sessions.size() - 1));
    }
    return m;
}

void Renderer::draw(const Frame& f, const Content& c) { d->frame(f, c); }

void Renderer::redraw(float pxPerDip) {
    d->s = pxPerDip;
    d->size();
}
void Renderer::darkBehind(bool dark) {
    d->dark = dark;
    d->haveShape = false;
}
void Renderer::reducedMotion(bool on) { d->reduced = on; }
