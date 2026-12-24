// A new picture in the folder, heard of from Windows as claude.cpp hears of its files. Never by its name, which is in
// Windows' language: any picture that turns up and was made a moment ago.
#include "shots.h"
#include <shlobj.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <cstring>
#include <mutex>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "windowsapp.lib")

namespace {

constexpr int Side = 96;                               // of the small picture
constexpr ULONGLONG Fresh = 10ull * 10'000'000;        // made this long ago at most, in the file system's 100 ns
constexpr DWORD Again = 500;                           // ms: one that cannot be read yet is tried again

std::wstring windowsOwn() {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Screenshots, KF_FLAG_CREATE, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

bool aPicture(const std::filesystem::path& name) {
    const std::wstring kind = name.extension();
    return !_wcsicmp(kind.c_str(), L".png") || !_wcsicmp(kind.c_str(), L".jpg") || !_wcsicmp(kind.c_str(), L".jpeg");
}

ULONGLONG ticks(const FILETIME& t) { return ULONGLONG(t.dwHighDateTime) << 32 | t.dwLowDateTime; }

// The middle square of the picture, small. Nothing: it cannot be read.
std::shared_ptr<const Shots::Picture> thumbnail(HANDLE file) {
    try {
        const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        winrt::com_ptr<IWICBitmapClipper> middle;
        winrt::com_ptr<IWICBitmapScaler> smaller;
        winrt::com_ptr<IWICFormatConverter> bgra;
        winrt::check_hresult(wic->CreateDecoderFromFileHandle(reinterpret_cast<ULONG_PTR>(file), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()));
        winrt::check_hresult(decoder->GetFrame(0, frame.put()));
        UINT w = 0, h = 0;
        winrt::check_hresult(frame->GetSize(&w, &h));
        const int s = static_cast<int>(w < h ? w : h);
        const WICRect square{ (static_cast<int>(w) - s) / 2, (static_cast<int>(h) - s) / 2, s, s };
        winrt::check_hresult(wic->CreateBitmapClipper(middle.put()));
        winrt::check_hresult(middle->Initialize(frame.get(), &square));
        winrt::check_hresult(wic->CreateBitmapScaler(smaller.put()));
        winrt::check_hresult(smaller->Initialize(middle.get(), Side, Side, WICBitmapInterpolationModeFant));
        winrt::check_hresult(wic->CreateFormatConverter(bgra.put()));
        winrt::check_hresult(bgra->Initialize(smaller.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        auto out = std::make_shared<Shots::Picture>();
        out->side = Side;
        out->px.resize(Side * Side);
        winrt::check_hresult(bgra->CopyPixels(nullptr, Side * 4, Side * Side * 4, reinterpret_cast<BYTE*>(out->px.data())));
        return out;
    } catch (const winrt::hresult_error&) { return {}; }
}

// The picture at `path`, if it is a new screenshot. Nothing with `later`: its writer still has it.
std::shared_ptr<const Shots::Picture> look(const std::wstring& path, bool& later) {
    later = false;
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return {};
    // never one that would have to be downloaded, and only one made a moment ago: OneDrive brings old ones from other PCs
    if (a.dwFileAttributes & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) return {};
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    if (ticks(now) > ticks(a.ftCreationTime) + Fresh) return {};   // this also ends the retries
    later = true;
    // shared for reading only: refused while anybody still writes
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    auto picture = thumbnail(file);
    CloseHandle(file);
    later = !picture;
    return picture;
}

// What goes along under the mouse; if this fails, Windows shows its own.
void dragImage(IDataObject* data, const Shots::Picture& p) {
    winrt::com_ptr<IDragSourceHelper> helper;
    if (FAILED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(helper.put())))) return;
    const BITMAPINFO info{ { sizeof(BITMAPINFOHEADER), p.side, -p.side, 1, 32, BI_RGB } };   // top row first
    void* bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) return;
    std::memcpy(bits, p.px.data(), p.px.size() * 4);
    SHDRAGIMAGE image{ { p.side, p.side }, { p.side / 2, p.side / 2 }, bitmap, CLR_NONE };
    if (FAILED(helper->InitializeFromBitmap(&image, data))) DeleteObject(bitmap);
}

}  // namespace

struct Shots::Impl {
    const std::function<void()> changed;
    const std::filesystem::path folder;
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    mutable std::mutex mutex;   // over the next two
    News news;
    std::wstring file;          // of news.picture
    std::thread worker;

    Impl(std::function<void()> c, std::filesystem::path f) : changed(std::move(c)), folder(std::move(f)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(stop);
    }

    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const std::filesystem::path in = folder.empty() ? std::filesystem::path(windowsOwn()) : folder;
        const HANDLE dir = CreateFileW(in.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        OVERLAPPED io{};
        io.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        alignas(DWORD) char notes[4096];
        const auto arm = [&] {
            return ReadDirectoryChangesW(dir, notes, sizeof notes, FALSE,
                                         FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                                         nullptr, &io, nullptr) != 0;
        };
        std::wstring pending;   // a new one that could not be read yet
        const auto take = [&](const std::wstring& path) {
            bool later;
            if (auto picture = look(path, later)) {
                {
                    std::lock_guard lock(mutex);
                    ++news.arrived, news.waiting = true, news.picture = std::move(picture), file = path;
                }
                changed();
            }
            if (later) pending = path;
            else if (pending == path) pending.clear();
        };
        // ponytail: a folder that is moved or deleted meanwhile is watched again at the next start
        bool watching = dir != INVALID_HANDLE_VALUE && arm();
        const HANDLE waits[] = { stop, io.hEvent };
        for (;;) {
            const DWORD woke = WaitForMultipleObjects(watching ? 2 : 1, waits, FALSE, pending.empty() ? INFINITE : Again);
            if (woke == WAIT_OBJECT_0) break;
            if (woke == WAIT_TIMEOUT) take(std::wstring(pending));
            if (woke != WAIT_OBJECT_0 + 1) continue;
            DWORD bytes = 0;
            if (!GetOverlappedResult(dir, &io, &bytes, FALSE)) {
                watching = false;
                continue;
            }
            for (const char* at = notes; bytes;) {   // 0 bytes: too many changes at once to be told
                const auto* note = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(at);
                const std::filesystem::path name(std::wstring(note->FileName, note->FileNameLength / sizeof(wchar_t)));
                const std::wstring path = in / name;
                if (!aPicture(name)) {
                } else if (note->Action == FILE_ACTION_ADDED || note->Action == FILE_ACTION_RENAMED_NEW_NAME) {
                    take(path);
                } else if (note->Action == FILE_ACTION_MODIFIED) {
                    if (path == pending) take(path);
                } else {   // deleted, or moved away
                    bool was;
                    {
                        std::lock_guard lock(mutex);
                        was = news.waiting && file == path;
                        if (was) news.waiting = false;
                    }
                    if (was) changed();
                }
                if (!note->NextEntryOffset) break;
                at += note->NextEntryOffset;
            }
            watching = arm();
        }
        if (watching) {   // the pending read writes into notes and io until it has ended
            DWORD bytes = 0;
            CancelIo(dir);
            GetOverlappedResult(dir, &io, &bytes, TRUE);
        }
        if (dir != INVALID_HANDLE_VALUE) CloseHandle(dir);
        CloseHandle(io.hEvent);
        if (SUCCEEDED(com)) CoUninitialize();
    }
};

Shots::Shots(std::function<void()> changed, std::filesystem::path folder) : d(std::make_unique<Impl>(std::move(changed), std::move(folder))) {}
Shots::~Shots() = default;

Shots::News Shots::now() const {
    std::lock_guard lock(d->mutex);
    return d->news;
}

void Shots::gone() {
    std::lock_guard lock(d->mutex);
    d->news.waiting = false;
}

void Shots::open() {
    std::wstring file;
    {
        std::lock_guard lock(d->mutex);
        file = d->file;
        d->news.waiting = false;
    }
    if (!file.empty()) shellOpen(file);
}

bool Shots::drag(HWND from) {
    std::wstring file;
    std::shared_ptr<const Picture> picture;
    {
        std::lock_guard lock(d->mutex);
        file = d->file, picture = d->news.picture;
    }
    if (file.empty()) return false;
    [[maybe_unused]] static const HRESULT ole = OleInitialize(nullptr);   // once, on the one thread that drags
    winrt::com_ptr<IShellItem> item;
    winrt::com_ptr<IDataObject> data;
    if (FAILED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(item.put()))) ||
        FAILED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.put()))))
        return false;
    dragImage(data.get(), *picture);
    DWORD effect = DROPEFFECT_NONE;
    // a copy only: were a move allowed, Explorer would take the screenshot out of its folder
    if (SHDoDragDrop(from, data.get(), nullptr, DROPEFFECT_COPY, &effect) != DRAGDROP_S_DROP || effect == DROPEFFECT_NONE) return false;
    std::lock_guard lock(d->mutex);
    if (d->file == file) d->news.waiting = false;   // else a newer one came meanwhile
    return true;
}
