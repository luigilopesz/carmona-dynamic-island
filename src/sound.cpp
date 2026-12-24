#include "sound.h"
#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib, "mmdevapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowsapp.lib")   // what winrt/base.h needs

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr int Hop = Splitter::Rate / 30;                     // new heights every 33 ms, as often as the iPhone's wave changes
constexpr double Centre[6] = { 70, 180, 450, 1100, 2800, 8000 };   // Hz, bass to treble
constexpr double Narrow = .9;                                // the Q of each of a band's two filters
// Where a band stands when it is as loud as it usually is. The iPhone's median heights are .63 .38 .81 .58 .47 .16; these
// are set on real music so that the bars land near them, after the logic's smoothing.
constexpr double Aim[6] = { .64, .35, .82, .58, .47, .09 };
constexpr double Reach = 2.5;                                // how many of its usual swings take a bar 3/4 of the way up or down
constexpr double Least = 6;                                  // dB: the same for a band that holds still, so as not to blow it up
constexpr double Rise = 4, Fall = 10;                        // seconds in which "usual" follows louder and quieter sound

// The one of the processes of this name that did not come from another of them: its tree holds the one that plays.
DWORD root(const std::wstring& exe) {
    const winrt::file_handle all{ CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if (!all) return 0;
    std::vector<std::pair<DWORD, DWORD>> same;   // process, parent
    PROCESSENTRY32W e{ sizeof e };
    for (BOOL more = Process32FirstW(all.get(), &e); more; more = Process32NextW(all.get(), &e))
        if (!_wcsicmp(e.szExeFile, exe.c_str())) same.emplace_back(e.th32ProcessID, e.th32ParentProcessID);
    for (const auto& [id, parent] : same)
        if (std::none_of(same.begin(), same.end(), [from = parent](const auto& other) { return other.first == from; })) return id;
    return 0;
}

winrt::handle event(bool staysSet) { return winrt::handle{ CreateEventW(nullptr, staysSet, FALSE, nullptr) }; }

// Windows answers the asking for a capture here, on a thread of its own.
struct Answer : winrt::implements<Answer, IActivateAudioInterfaceCompletionHandler> {
    winrt::handle came = event(true);
    HRESULT __stdcall ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) noexcept final {
        SetEvent(came.get());
        return S_OK;
    }
};

}  // namespace

struct Sound::Impl {
    std::wstring exe;
    winrt::handle wake = event(false);   // set when `on` or `stop` changes
    std::atomic<bool> on = false, stop = false;
    std::atomic<unsigned> wakes = 0;
    std::mutex m;                        // guards the three below
    float bars[6] = {};
    bool heard = false;                  // the capture runs and what it hears is not exact silence
    ULONGLONG at = 0;                    // when the bars came
    std::thread thread;
    Splitter split;                      // the thread's. It stays across off and on: the balance is right at once

    DWORD wait(DWORD n, const HANDLE* handles, DWORD ms) {
        const DWORD which = WaitForMultipleObjects(n, handles, FALSE, ms);
        ++wakes;
        return which;
    }

    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        while (!stop) {
            if (on)
                if (const DWORD process = root(exe)) capture(process);
            // off: until told otherwise. No such process, or no capture of it: look again in a second.
            const HANDLE told = wake.get();
            if (!stop) wait(1, &told, on ? 1000 : INFINITE);
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }

    // Until told to stop listening, the process ends or the capture fails.
    void capture(DWORD process) {
        const winrt::handle alive{ OpenProcess(SYNCHRONIZE, FALSE, process) };
        if (!alive) return;
        try {
            AUDIOCLIENT_ACTIVATION_PARAMS what{ AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK };
            what.ProcessLoopbackParams = { process, PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE };
            PROPVARIANT blob{};
            blob.vt = VT_BLOB;
            blob.blob = { sizeof what, reinterpret_cast<BYTE*>(&what) };
            const auto answer = winrt::make_self<Answer>();
            winrt::com_ptr<IActivateAudioInterfaceAsyncOperation> asking;
            winrt::check_hresult(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &blob,
                                                             answer.get(), asking.put()));
            if (WaitForSingleObject(answer->came.get(), 2000) != WAIT_OBJECT_0) return;
            HRESULT made = E_FAIL;
            winrt::com_ptr<::IUnknown> got;
            winrt::check_hresult(asking->GetActivateResult(&made, got.put()));
            winrt::check_hresult(made);
            const auto client = got.as<IAudioClient>();
            // such a capture has no format of its own to ask for: this is the one we want, and Windows converts to it
            const WAVEFORMATEX format{ WAVE_FORMAT_IEEE_FLOAT, 1, Splitter::Rate, Splitter::Rate * 4, 4, 32, 0 };
            winrt::check_hresult(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
                2'000'000, 0, &format, nullptr));   // room for 0.2 s
            // Not Windows' own event: that one wakes this thread every 10 ms, for heights that are made every 33. The timer is a
            // little quicker than that, so no two heights come at once.
            const winrt::handle tick{ CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS) };
            const LARGE_INTEGER soon{ .QuadPart = -1 };
            if (!tick || !SetWaitableTimer(tick.get(), &soon, 30, nullptr, nullptr, FALSE)) winrt::throw_last_error();
            winrt::com_ptr<IAudioCaptureClient> from;
            winrt::check_hresult(client->GetService(__uuidof(IAudioCaptureClient), from.put_void()));
            winrt::check_hresult(client->Start());

            // Windows does not say on the capture that the process has ended, so its end is waited for too
            const HANDLE either[] = { wake.get(), alive.get(), tick.get() };
            while (on && !stop && wait(3, either, INFINITE) != WAIT_OBJECT_0 + 1) {
                for (;;) {
                    UINT32 frames = 0;
                    winrt::check_hresult(from->GetNextPacketSize(&frames));
                    if (!frames) break;
                    BYTE* data = nullptr;
                    DWORD flags = 0;
                    winrt::check_hresult(from->GetBuffer(&data, &frames, &flags, nullptr, nullptr));
                    float now[6];
                    const bool fresh = split.add(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : reinterpret_cast<const float*>(data), frames, now);
                    winrt::check_hresult(from->ReleaseBuffer(frames));
                    if (!fresh) continue;
                    const std::lock_guard lock(m);
                    std::copy_n(now, 6, bars);
                    heard = split.heard();
                    at = GetTickCount64();
                }
            }
        } catch (const winrt::hresult_error&) {}   // no capture: nothing is heard, and it is tried again
        const std::lock_guard lock(m);
        heard = false;
    }
};

Sound::Sound(std::wstring exe) : d(std::make_shared<Impl>()) {
    d->exe = std::move(exe);
    d->thread = std::thread([own = d] { own->run(); });
}

Sound::~Sound() {
    d->stop = true;
    SetEvent(d->wake.get());
    // Windows can hold a call for as long as it likes: then the thread ends alone, with its own share of what it uses
    if (WaitForSingleObject(d->thread.native_handle(), 400) == WAIT_OBJECT_0) d->thread.join();
    else d->thread.detach();
}

void Sound::listen(bool on) {
    if (d->on.exchange(on) != on) SetEvent(d->wake.get());
}

bool Sound::levels(float (&bars)[6]) const {
    const std::lock_guard lock(d->m);
    if (!d->on || !d->heard || GetTickCount64() - d->at > 1000) return false;
    std::copy_n(d->bars, 6, bars);
    return true;
}

unsigned Sound::wakes() const { return d->wakes; }

Splitter::Splitter() {
    for (int i = 0; i < 6; ++i) {
        const double w = 2 * Pi * Centre[i] / Rate, alpha = std::sin(w) / (2 * Narrow);
        band_[i].b = alpha / (1 + alpha);
        band_[i].a1 = -2 * std::cos(w) / (1 + alpha);
        band_[i].a2 = (1 - alpha) / (1 + alpha);
    }
}

// Each band is balanced by itself, against its own loudness of late and how far it usually strays from that, so the bass
// cannot pin its bar and every bar moves: from where it usually stands towards 1 or towards 0. Nothing here depends on
// the volume.
bool Splitter::add(const float* in, size_t n, float (&bars)[6]) {
    bool written = false;
    for (size_t k = 0; k < n; ++k) {
        const double x = in && std::isfinite(in[k]) ? in[k] : 0;   // one NaN would stay in the filters for ever
        zeros_ = x ? 0 : zeros_ + 1;
        for (Band& band : band_) {
            double v = x;
            for (int s = 0; s < 4; s += 2) {
                const double y = band.b * v + band.z[s];
                band.z[s] = band.z[s + 1] - band.a1 * y;
                band.z[s + 1] = -band.b * v - band.a2 * y;
                v = y;
            }
            band.sum += v * v;
        }
        if (++in_ < Hop) continue;
        in_ = 0;
        written = true;
        const bool sound = zeros_ < Hop;   // exact silence teaches nothing
        if (sound) age_ += Hop;
        for (int i = 0; i < 6; ++i) {
            Band& band = band_[i];
            const double level = 10 * std::log10(band.sum / Hop + 1e-20);
            band.sum = 0;
            for (double& z : band.z)
                if (std::abs(z) < 1e-30) z = 0;   // a tail dying away in silence would end in numbers that are slow to work with
            if (sound) {
                // At first the average of all heard, then of the last seconds. A near silence counts as 24 dB down at most.
                const auto share = [&](double seconds) { return Hop / std::min(static_cast<double>(age_), Rate * seconds); };
                band.usual += std::max(level - band.usual, -24.0) * share(level > band.usual ? Rise : Fall);
                band.swing += (std::min(std::abs(level - band.usual), 24.0) - band.swing) * share(Fall);
            }
            const double away = std::tanh((level - band.usual) / std::max(Reach * band.swing, Least));
            bars[i] = static_cast<float>(Aim[i] + away * (away > 0 ? 1 - Aim[i] : Aim[i]));
        }
    }
    return written;
}
