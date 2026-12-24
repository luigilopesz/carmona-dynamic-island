// The screenshot source, as tests, on a folder of its own under build\shots\ with pictures made here. The owner's
// Screenshots folder is never looked at. Nothing is opened or dragged: ShellExecuteExW and SHDoDragDrop of this program
// only take notes.
#include "../src/shots.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "windowsapp.lib")

namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    fflush(stdout);
    failures += !ok;
}
template <class F> bool until(F&& true_, double most = 3) {
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(most * 1000); !true_(); Sleep(5))
        if (GetTickCount64() > end) return false;
    return true;
}

// ---------------------------------------------------------------- pictures

// Three upright thirds: red, green, blue. The middle square of a wide one is all green.
void png(const fs::path& to, UINT w = 300, UINT h = 100) {
    std::vector<uint32_t> px(size_t(w) * h);
    for (size_t i = 0; i < px.size(); ++i) px[i] = i % w < w / 3 ? 0xffff0000 : i % w < 2 * w / 3 ? 0xff00ff00 : 0xff0000ff;
    const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
    winrt::com_ptr<IWICStream> stream;
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    winrt::check_hresult(wic->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(to.c_str(), GENERIC_WRITE));
    winrt::check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->SetSize(w, h));
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    winrt::check_hresult(frame->SetPixelFormat(&format));
    winrt::check_hresult(frame->WritePixels(h, w * 4, w * h * 4, reinterpret_cast<BYTE*>(px.data())));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}

// ---------------------------------------------------------------- the shell, made up

// Points this program's imports of a function of shell32 somewhere else; false: it has none. Found by its address:
// SHDoDragDrop is imported by number, not by name.
bool redirect(const char* function, void* to) {
    const auto real = reinterpret_cast<ULONGLONG>(GetProcAddress(GetModuleHandleW(L"shell32.dll"), function));
    BYTE* const base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const DWORD imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    bool found = false;
    for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports); dll->Name; dll++)
        for (auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk); slot->u1.Function; slot++) {
            if (slot->u1.Function != real) continue;
            DWORD old = 0;
            VirtualProtect(&slot->u1.Function, sizeof to, PAGE_READWRITE, &old);
            slot->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(&slot->u1.Function, sizeof to, old, &old);
            found = true;
        }
    return found;
}

std::mutex openedMutex;
std::wstring opened;   // what the shell was last asked to open
BOOL WINAPI shellStub(SHELLEXECUTEINFOW* go) {
    std::lock_guard lock(openedMutex);
    opened = go->lpFile;
    return TRUE;
}
std::wstring lastOpened() {
    std::lock_guard lock(openedMutex);
    return opened;
}

HRESULT dragEnds = DRAGDROP_S_CANCEL;
DWORD allowed = 0;
fs::path dragged;       // the one file of the drag
int drags = 0;
std::function<void()> meanwhile;   // what happens during a drag
HRESULT STDAPICALLTYPE dragStub(HWND, IDataObject* data, IDropSource*, DWORD effects, DWORD* effect) {
    ++drags, allowed = effects;
    if (meanwhile) meanwhile();
    dragged.clear();
    FORMATETC format{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM medium{};
    wchar_t path[MAX_PATH];
    if (SUCCEEDED(data->GetData(&format, &medium))) {
        const auto drop = static_cast<HDROP>(medium.hGlobal);
        if (DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0) == 1 && DragQueryFileW(drop, 0, path, MAX_PATH)) dragged = path;
        ReleaseStgMedium(&medium);
    }
    *effect = dragEnds == DRAGDROP_S_DROP ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    return dragEnds;
}

}  // namespace

int main() {
    winrt::check_hresult(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    const fs::path base = fs::absolute(L"build/shots/run"), folder = base / L"watched", side = base / L"side";
    fs::remove_all(base);
    fs::create_directories(folder), fs::create_directories(side);
    png(folder / L"there.png");

    std::atomic<int> changes{ 0 };
    {
        Shots shots([&] { ++changes; }, folder);
        Sleep(300);
        check(shots.now().arrived == 0 && !shots.now().waiting, "what lies there at the start is no news");

        png(folder / L"Captura de tela 1.png");
        check(until([&] { return shots.now().arrived == 1; }), "a new picture arrives");
        const auto news = shots.now();
        check(news.waiting && changes > 0, "it waits, and that was told");
        const auto* p = news.picture.get();
        check(p && p->side == 96 && p->px.size() == 96 * 96 && p->px[0] == 0xff00ff00 && p->px.back() == 0xff00ff00,
              "its picture is the middle square, 96 across");

        // held by its writer, as the capture tool holds it, and in two halves
        png(side / L"whole.png");
        std::ifstream in(side / L"whole.png", std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<char>(in), {});
        const HANDLE held = CreateFileW((folder / L"held.png").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
        DWORD wrote = 0;
        WriteFile(held, bytes.data(), static_cast<DWORD>(bytes.size() / 2), &wrote, nullptr);
        Sleep(1200);
        check(shots.now().arrived == 1, "one that is still being written waits");
        WriteFile(held, bytes.data() + bytes.size() / 2, static_cast<DWORD>(bytes.size() - bytes.size() / 2), &wrote, nullptr);
        CloseHandle(held);
        check(until([&] { return shots.now().arrived == 2; }), "and arrives once it is closed; a newer one replaces the older");

        // made empty, closed, and filled a moment later
        CloseHandle(CreateFileW((folder / L"empty.png").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr));
        Sleep(800);
        check(shots.now().arrived == 2, "one with nothing in it waits");
        std::ofstream(folder / L"empty.png", std::ios::binary) << bytes;
        check(until([&] { return shots.now().arrived == 3; }), "and arrives once it is filled");

        png(side / L"small.JPG", 30, 90);   // a JPG by its name, and a tall one
        fs::rename(side / L"small.JPG", folder / L"small.JPG");
        check(until([&] { return shots.now().arrived == 4; }), "a .JPG moved in arrives too");

        png(side / L"text.png");
        fs::rename(side / L"text.png", folder / L"notes.txt");
        Sleep(800);
        check(shots.now().arrived == 4, "a file of another kind is left alone");

        png(side / L"old.png");
        {
            const HANDLE h = CreateFileW((side / L"old.png").c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            ULARGE_INTEGER t;
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            t.LowPart = now.dwLowDateTime, t.HighPart = now.dwHighDateTime;
            t.QuadPart -= 3600ull * 10'000'000;
            const FILETIME then{ t.LowPart, t.HighPart };
            SetFileTime(h, &then, nullptr, nullptr);
            CloseHandle(h);
        }
        fs::rename(side / L"old.png", folder / L"old.png");
        Sleep(800);
        check(shots.now().arrived == 4, "one made an hour ago is no new screenshot");

        png(side / L"cloud.png");
        SetFileAttributesW((side / L"cloud.png").c_str(), FILE_ATTRIBUTE_OFFLINE);
        fs::rename(side / L"cloud.png", folder / L"cloud.png");
        Sleep(800);
        check(shots.now().arrived == 4, "one that would have to be downloaded is left alone");

        shots.gone();
        check(!shots.now().waiting, "gone(): it waits no longer");

        png(folder / L"doomed.png");
        check(until([&] { return shots.now().arrived == 5; }) && shots.now().waiting, "the next one waits again");
        const int before = changes;
        fs::remove(folder / L"doomed.png");
        check(until([&] { return !shots.now().waiting && changes > before; }), "deleted: it waits no longer, and that is told");   // told after the lock is let go

        const bool quiet = redirect("ShellExecuteExW", reinterpret_cast<void*>(&shellStub));
        const bool still = redirect("SHDoDragDrop", reinterpret_cast<void*>(&dragStub));
        check(quiet && still, "the shell and the drag are the test's own");
        if (quiet && still) {   // else the real ones would show something
            const fs::path last = folder / L"last.png";
            png(last);
            check(until([&] { return shots.now().arrived == 6; }), "one more, to drag and to open");

            dragEnds = DRAGDROP_S_CANCEL;
            check(!shots.drag(nullptr) && drags == 1 && shots.now().waiting, "a drag that is let go of nowhere: it stays");
            check(!dragged.empty() && fs::equivalent(dragged, last), "what is dragged is the file");
            check(allowed == DROPEFFECT_COPY, "a copy only, so the file stays where it is");
            dragEnds = DRAGDROP_S_DROP;
            check(shots.drag(nullptr) && !shots.now().waiting, "dropped: it waits no longer");
            check(fs::exists(last), "and the file is still there");
            meanwhile = [&] {
                png(folder / L"newer.png");
                until([&] { return shots.now().arrived == 7; });
            };
            check(shots.drag(nullptr) && shots.now().arrived == 7 && shots.now().waiting, "a newer one that comes during a drag still waits");
            meanwhile = nullptr;

            png(folder / L"click.png");
            check(until([&] { return shots.now().arrived == 8; }), "one more");
            shots.open();
            check(until([&] { return !lastOpened().empty(); }) && fs::equivalent(lastOpened(), folder / L"click.png"), "open() shows that file");
            check(!shots.now().waiting, "and it waits no longer");
        }
    }
    const int after = changes;
    png(folder / L"late.png");
    Sleep(500);
    check(changes == after, "after its end nothing is told");

    fs::remove_all(base);
    printf(failures ? "%d failures\n" : "OK: 0 failures\n", failures);
    return failures != 0;
}
