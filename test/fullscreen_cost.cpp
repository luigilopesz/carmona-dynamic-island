// What the island's line costs a game: a borderless Direct3D 11 game with and without build\island.exe over it.
//   fullscreen_cost            takes the whole screen and the keyboard for about 50 s; the owner starts it. Esc ends it,
//                              and so does the game not being in front, at the start or later: Esc could not reach it.
//   fullscreen_cost --small    a 640 x 360 window that takes nothing, about 3 s: shows that it runs and prints
// Any other argument only prints how it is used.
// It starts and closes island.exe itself, so no island may be running.
#include "../src/app.h"   // the island's Quit command
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <winrt/base.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace {

const char* over;   // why it ends before its last block; null while it goes on

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // once it is not in front, Esc would not reach it and it would measure something else
    if (m == WM_KEYDOWN && w == VK_ESCAPE) over = "Esc was pressed";
    if (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) over = "the game is no longer in front, so Esc could not reach it";
    if (m == WM_CLOSE) over = "it was asked to close";
    return DefWindowProcW(h, m, w, l);
}

double clockMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Block {
    std::vector<double> ms;                // each frame's time
    int shown[4] = {};                     // by DXGI_FRAME_PRESENTATION_MODE
};

// A full-screen triangle whose every pixel loops `steps` times: the load.
const char kShader[] = R"(
cbuffer c : register(b0) { uint steps; };
float4 vs(uint i : SV_VertexID) : SV_Position { return float4((i >> 1) * 4.0 - 1, (i & 1) * 4.0 - 1, 0, 1); }   // clockwise
float4 ps(float4 p : SV_Position) : SV_Target {
    float x = p.x * .001 + p.y * .002;
    [loop] for (uint i = 0; i < steps; ++i) x = frac(x * 1.0137 + .3171);
    return float4(x * .2, .05, .1, 1);
})";

struct Game {
    HWND window = nullptr;
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<IDXGISwapChain1> chain;
    winrt::com_ptr<ID3D11RenderTargetView> target;
    winrt::com_ptr<ID3D11Buffer> work;
    UINT steps = 100, presentFlags = 0;

    explicit Game(bool brief) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FullscreenCost";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        const int w = brief ? 640 : GetSystemMetrics(SM_CXSCREEN), h = brief ? 360 : GetSystemMetrics(SM_CYSCREEN);
        const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
        window = CreateWindowExW(brief ? WS_EX_NOACTIVATE : 0, wc.lpszClassName, L"full screen cost", WS_POPUP, x, y, w, h,
            nullptr, nullptr, wc.hInstance, nullptr);
        ShowWindow(window, brief ? SW_SHOWNOACTIVATE : SW_SHOW);
        if (!brief) SetForegroundWindow(window);

        // the default graphics card, as a game would take it
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
            device.put(), nullptr, context.put()));
        winrt::com_ptr<IDXGIAdapter> adapter;
        winrt::check_hresult(device.as<IDXGIDevice>()->GetAdapter(adapter.put()));
        DXGI_ADAPTER_DESC card{};
        adapter->GetDesc(&card);
        winrt::com_ptr<IDXGIFactory5> factory;
        winrt::check_hresult(adapter->GetParent(__uuidof(IDXGIFactory5), factory.put_void()));
        BOOL tearing = FALSE;
        factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing);
        presentFlags = tearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
        printf("card: %ls, window %d x %d, tearing %s\n", card.Description, w, h, tearing ? "allowed" : "NOT supported");

        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        d.Flags = tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        winrt::check_hresult(factory->CreateSwapChainForHwnd(device.get(), window, &d, nullptr, nullptr, chain.put()));
        factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
        winrt::com_ptr<ID3D11Texture2D> back;
        winrt::check_hresult(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), back.put_void()));
        winrt::check_hresult(device->CreateRenderTargetView(back.get(), nullptr, target.put()));

        winrt::com_ptr<ID3DBlob> vs, ps;
        winrt::check_hresult(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, vs.put(), nullptr));
        winrt::check_hresult(D3DCompile(kShader, sizeof kShader - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, ps.put(), nullptr));
        winrt::com_ptr<ID3D11VertexShader> vertex;
        winrt::com_ptr<ID3D11PixelShader> pixel;
        winrt::check_hresult(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertex.put()));
        winrt::check_hresult(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixel.put()));
        const D3D11_BUFFER_DESC constants{ 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
        winrt::check_hresult(device->CreateBuffer(&constants, nullptr, work.put()));
        const D3D11_VIEWPORT all{ 0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1 };
        context->RSSetViewports(1, &all);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.get(), nullptr, 0);
        context->PSSetShader(pixel.get(), nullptr, 0);
        ID3D11Buffer* buffer = work.get();
        context->PSSetConstantBuffers(0, 1, &buffer);
    }

    void frame() {
        const UINT constants[4] = { steps };
        context->UpdateSubresource(work.get(), 0, nullptr, constants, 0, 0);
        ID3D11RenderTargetView* view = target.get();
        context->OMSetRenderTargets(1, &view, nullptr);   // flip model: unbound again by every Present
        context->Draw(3, 0);
        winrt::check_hresult(chain->Present(0, presentFlags));
    }

    // Draws for `length` seconds, timing each frame into `block` if there is one. False once it is over.
    bool run(double length, Block* block) {
        const auto media = chain.as<IDXGISwapChainMedia>();
        const double end = clockMs() + length * 1000;
        for (double before = clockMs(); !over && clockMs() < end;) {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            frame();
            const double now = clockMs();
            if (block) {
                block->ms.push_back(now - before);
                DXGI_FRAME_STATISTICS_MEDIA s{};
                if (SUCCEEDED(media->GetFrameStatisticsMedia(&s)) && s.CompositionMode < 4) ++block->shown[s.CompositionMode];
            }
            before = now;
        }
        return !over;
    }
};

// build\island.exe in its own process. The job closes it if this program ends in any other way.
struct Island {
    std::wstring exe;
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    PROCESS_INFORMATION process{};

    Island() {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        exe = path;
        exe.replace(exe.find_last_of(L'\\') + 1, std::wstring::npos, L"island.exe");
    }
    HWND window() const {
        for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"CarmonaIsland", L"island input")) != nullptr;) {
            DWORD id = 0;
            GetWindowThreadProcessId(h, &id);
            if (id == process.dwProcessId) return h;
        }
        return nullptr;
    }
    void start() {
        STARTUPINFOW si{ sizeof si };
        std::wstring line = L"\"" + exe + L"\" --demo";   // never the owner's player or sessions
        if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &process))
            winrt::throw_last_error();
        AssignProcessToJobObject(job, process.hProcess);
        ResumeThread(process.hThread);
    }
    void stop() {
        if (!process.hProcess) return;
        if (const HWND h = window()) PostMessageW(h, kChosen, static_cast<WPARAM>(Command::Quit), 0);
        if (WaitForSingleObject(process.hProcess, 2000) != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        process = {};
    }
    // The input window is as high as the island's shape, and as high as the zone of the line when only that shows.
    bool lineOnly() const {
        const HWND h = window();
        RECT r{};
        return h && GetWindowRect(h, &r) && r.bottom - r.top <= MulDiv(20, GetDpiForWindow(h), 96);
    }
};

void report(int number, bool island, const Block& b) {
    std::vector<double> ms = b.ms;
    std::sort(ms.begin(), ms.end(), std::greater<>());
    double total = 0, slow = 0;
    for (double t : ms) total += t;
    const size_t worst = std::max<size_t>(1, ms.size() / 100);
    for (size_t i = 0; i < worst && i < ms.size(); ++i) slow += ms[i];
    slow /= worst;
    const int answered = b.shown[0] + b.shown[1] + b.shown[2] + b.shown[3];
    std::string how;
    const char* names[4] = { "composed", "direct (overlay)", "none", "composition failure" };
    for (int i = 0; i < 4; ++i)
        if (b.shown[i]) how += (how.empty() ? "" : ", ") + std::string(names[i]) + " " + std::to_string(100 * b.shown[i] / answered) + " %";
    printf("%d  %-16s %6.1f fps, slowest 1 %% %6.2f ms (%3.0f fps), shown: %s\n", number, island ? "with the line" : "without the line",
        ms.size() * 1000 / total, slow, 1000 / slow, how.empty() ? "no answer" : how.c_str());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const bool brief = argc == 2 && !wcscmp(argv[1], L"--small");
    if (argc > 1 && !brief) {   // a slip of the hand must not take the screen
        printf("usage: fullscreen_cost [--small]   without it: the whole screen for about 50 s, Esc ends it\n");
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FindWindowW(L"CarmonaIsland", L"island input")) {
        printf("an island is running already: quit it first\n");
        return 2;
    }
    Island island;
    if (GetFileAttributesW(island.exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
        printf("%ls is not there: run build.cmd first\n", island.exe.c_str());
        return 2;
    }
    // never longer than a minute, whatever goes wrong; island.exe goes with the job
    std::thread([] { Sleep(59000); ExitProcess(3); }).detach();
    setvbuf(stdout, nullptr, _IONBF, 0);
    Game game(brief);
    if (!brief && GetForegroundWindow() != game.window) over = "the game window is not in front, so Esc could not reach it";

    // The load: so many steps that a frame takes about 7 ms. Raised little by little and never past a bound, so that no
    // frame can ever take long enough for Windows to reset the graphics card.
    for (int i = 0; i < 8; ++i) {
        Block b;
        game.run(.1, &b);
        if (b.ms.size() < 2) continue;
        std::sort(b.ms.begin(), b.ms.end());
        game.steps = static_cast<UINT>(std::clamp(game.steps * std::clamp(7 / b.ms[b.ms.size() / 2], .25, 4.), 1., 5e4));
    }
    printf("load: %u steps a pixel\n", game.steps);

    const int pairs = brief ? 1 : 4;
    const double length = brief ? .6 : 5, settle = brief ? .3 : 1;
    bool noticed = true;
    double fps[2] = {};
    int done = 0;
    for (; done < 2 * pairs; ++done) {
        const bool with = done % 2;
        if (with) {
            island.start();
            for (int i = 0; i < 30 && !IsWindowVisible(island.window()) && game.run(.1, nullptr); ++i) {}
        } else island.stop();
        // no window, no line: what is measured then must not be printed or compared as "with the line"
        const auto there = [&] {
            if (!with || IsWindowVisible(island.window())) return true;
            printf("island.exe shows no window (it failed to start, or ended): nothing to compare\n");
            return false;
        };
        Block b;
        if (!game.run(settle, nullptr) || !there() || !game.run(length, &b) || !there()) break;
        if (with) noticed = island.lineOnly() && noticed;
        report(done + 1, with, b);
        double total = 0;
        for (double t : b.ms) total += t;
        fps[with] += b.ms.size() * 1000 / total / pairs;
    }
    if (done == 2 * pairs) {
        printf("mean: %.1f fps without the line, %.1f with it (%+.1f %%)\n", fps[0], fps[1], 100 * (fps[1] / fps[0] - 1));
        ShowWindow(game.window, SW_HIDE);   // the game is over: the island should come back
        Sleep(brief ? 500 : 2000);   // not game.run: hiding it has just taken it out of the front, which ends that
        printf("noticed full screen (line only): %s%s\n", noticed ? "yes" : "no", brief ? " (a small window is not full screen)" : "");
        printf("came back afterwards: %s\n", island.window() && !island.lineOnly() ? "yes" : "no");
    } else printf("ended early%s%s\n", over ? ": " : "", over ? over : "");
    island.stop();
    DestroyWindow(game.window);
    return done == 2 * pairs ? 0 : 1;
}
