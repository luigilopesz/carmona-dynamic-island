// Power comes as callbacks of the power manager, headphones and the microphone from the audio devices and their recording
// sessions, the camera from Media Foundation's activity monitor. Nothing is polled, and nothing is opened: only that the
// microphone or the camera is in use is known, never a sound or a picture.
#define INITGUID
#include "signals.h"
#include <windows.h>
#include <powersetting.h>
#include <powrprof.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audiopolicy.h>
#include <mfapi.h>
#include <mfidl.h>
#include <winrt/base.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <thread>

#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfsensorgroup.lib")

void SignalRules::resumed(uint64_t ms) { quiet_ = ms + 10000; }
void SignalRules::mains(bool on, uint64_t ms) {
    if (mains_ == 0 && on && ms >= quiet_) ++news.plugged;
    mains_ = on;
    news.power.plugged = on;
    if (on) floor_ = news.power.percent;
}
void SignalRules::percent(int p, uint64_t ms) {
    const bool onBattery = !news.power.plugged;
    if (onBattery && ((floor_ > 20 && p <= 20) || (floor_ > 10 && p <= 10)) && ms >= quiet_) ++news.low;
    floor_ = onBattery && floor_ >= 0 ? std::min(floor_, p) : p;
    news.power.percent = p;
}
std::wstring SignalRules::outputs(const std::vector<Output>& there, uint64_t ms) {
    std::set<std::wstring> bluetooth;
    std::wstring came;
    for (const Output& o : there) {
        if (o.bus.find(L"BTH") == std::wstring::npos || !bluetooth.insert(o.device).second) continue;
        if (!looked_ || devices_.contains(o.device) || ms < quiet_) continue;
        came = o.device;
        news.device = o.name;
        news.devicePercent = -1;
        ++news.connected;
    }
    devices_ = std::move(bluetooth);
    looked_ = true;
    return came;
}

namespace {

using winrt::com_ptr;

// What the audio devices call when something changed: it only wakes the thread that looks.
struct Ears : winrt::implements<Ears, IMMNotificationClient, IAudioSessionNotification, IAudioSessionEvents> {
    const HANDLE devices, sessions;
    Ears(HANDLE d, HANDLE s) : devices(d), sessions(s) {}
    HRESULT wake(HANDLE what) { SetEvent(what); return S_OK; }
    HRESULT __stdcall OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return wake(devices); }
    HRESULT __stdcall OnDeviceAdded(LPCWSTR) noexcept override { return wake(devices); }
    HRESULT __stdcall OnDeviceRemoved(LPCWSTR) noexcept override { return wake(devices); }
    HRESULT __stdcall OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) noexcept override { return S_OK; }
    HRESULT __stdcall OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) noexcept override { return S_OK; }
    HRESULT __stdcall OnSessionCreated(IAudioSessionControl*) noexcept override { return wake(sessions); }
    HRESULT __stdcall OnStateChanged(AudioSessionState) noexcept override { return wake(sessions); }
    HRESULT __stdcall OnSessionDisconnected(AudioSessionDisconnectReason) noexcept override { return wake(sessions); }
    HRESULT __stdcall OnDisplayNameChanged(LPCWSTR, LPCGUID) noexcept override { return S_OK; }
    HRESULT __stdcall OnIconPathChanged(LPCWSTR, LPCGUID) noexcept override { return S_OK; }
    HRESULT __stdcall OnSimpleVolumeChanged(float, BOOL, LPCGUID) noexcept override { return S_OK; }
    HRESULT __stdcall OnChannelVolumeChanged(DWORD, float[], DWORD, LPCGUID) noexcept override { return S_OK; }
    HRESULT __stdcall OnGroupingParamChanged(LPCGUID, LPCGUID) noexcept override { return S_OK; }
};

// The recording sessions of every microphone, each one listened to for as long as this lives.
class Microphones {
public:
    Microphones() = default;
    Microphones(const Microphones&) = delete;
    ~Microphones() { drop(); }

    // Listens to what is there now; true: one of them is recording.
    bool look(IMMDeviceEnumerator* all, Ears* ears) {
        drop();
        ears_.copy_from(ears);
        bool on = false;
        com_ptr<IMMDeviceCollection> list;
        UINT count = 0;
        if (SUCCEEDED(all->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, list.put()))) list->GetCount(&count);
        for (UINT i = 0; i < count; i++) {
            com_ptr<IMMDevice> one;
            com_ptr<IAudioSessionManager2> manager;
            com_ptr<IAudioSessionEnumerator> sessions;
            int n = 0;
            if (FAILED(list->Item(i, one.put())) || FAILED(one->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void()))) continue;
            manager->RegisterSessionNotification(ears);
            managers_.push_back(manager);
            // without this count Windows never says that a session was made
            if (FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&n))) continue;
            for (int j = 0; j < n; j++) {
                com_ptr<IAudioSessionControl> session;
                if (FAILED(sessions->GetSession(j, session.put()))) continue;
                session->RegisterAudioSessionNotification(ears);
                sessions_.push_back(session);
                AudioSessionState state = AudioSessionStateInactive;   // asked after listening, so no change falls between
                const auto more = session.try_as<IAudioSessionControl2>();
                DWORD program = 0;
                if (more) more->GetProcessId(&program);   // the island's own, a dictation, is no news to its owner
                on |= SUCCEEDED(session->GetState(&state)) && state == AudioSessionStateActive && !(more && more->IsSystemSoundsSession() == S_OK) &&
                      program != GetCurrentProcessId();
            }
        }
        return on;
    }

private:
    void drop() {
        for (const auto& s : sessions_) s->UnregisterAudioSessionNotification(ears_.get());
        for (const auto& m : managers_) m->UnregisterSessionNotification(ears_.get());
        sessions_.clear();
        managers_.clear();
    }
    com_ptr<Ears> ears_;
    std::vector<com_ptr<IAudioSessionManager2>> managers_;
    std::vector<com_ptr<IAudioSessionControl>> sessions_;
};

std::wstring property(IPropertyStore* from, const PROPERTYKEY& key) {
    PROPVARIANT v;
    PropVariantInit(&v);
    std::wstring text;
    if (SUCCEEDED(from->GetValue(key, &v))) {
        if (v.vt == VT_LPWSTR) text = v.pwszVal;
        else if (v.vt == VT_CLSID) {
            wchar_t id[40];
            StringFromGUID2(*v.puuid, id, 40);
            text = id;
        }
    }
    PropVariantClear(&v);
    return text;
}

// The sound outputs that are on now.
std::vector<SignalRules::Output> outputsNow(IMMDeviceEnumerator* all) {
    // of the adapter behind an output; on some PCs only these say that it is Bluetooth
    constexpr GUID kAdapter{ 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } };
    std::vector<SignalRules::Output> found;
    com_ptr<IMMDeviceCollection> list;
    UINT count = 0;
    if (SUCCEEDED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, list.put()))) list->GetCount(&count);
    for (UINT i = 0; i < count; i++) {
        com_ptr<IMMDevice> one;
        com_ptr<IPropertyStore> store;
        if (FAILED(list->Item(i, one.put())) || FAILED(one->OpenPropertyStore(STGM_READ, store.put()))) continue;
        found.push_back({ property(store.get(), reinterpret_cast<const PROPERTYKEY&>(DEVPKEY_Device_ContainerId)),
            property(store.get(), PKEY_DeviceInterface_FriendlyName),
            property(store.get(), PKEY_Device_EnumeratorName) + property(store.get(), { kAdapter, 2 }) + property(store.get(), { kAdapter, 39 }) });
    }
    return found;
}

// The number Windows has for this device's battery, or -1. It lies on one of the device's Bluetooth service nodes, under
// a key no header names. A node's id holds the device's address: it goes nowhere.
int batteryOf(const std::wstring& device) {
    const DEVPROPKEY kBattery{ { 0x104ea319, 0x6ee2, 0x4701, { 0xbd, 0x47, 0x8d, 0xdb, 0xf4, 0x25, 0xbb, 0xe5 } }, 2 };
    GUID box{};
    ULONG length = 0;
    if (FAILED(CLSIDFromString(device.c_str(), &box)) ||
        CM_Get_Device_ID_List_SizeW(&length, L"BTHENUM", CM_GETIDLIST_FILTER_ENUMERATOR) != CR_SUCCESS) return -1;
    std::vector<wchar_t> ids(length);
    if (CM_Get_Device_ID_ListW(L"BTHENUM", ids.data(), length, CM_GETIDLIST_FILTER_ENUMERATOR) != CR_SUCCESS) return -1;
    for (wchar_t* id = ids.data(); *id; id += wcslen(id) + 1) {
        DEVINST node = 0;
        DEVPROPTYPE type = 0;
        GUID of{};
        BYTE percent = 0;
        ULONG size = sizeof of;
        if (CM_Locate_DevNodeW(&node, id, CM_LOCATE_DEVNODE_PHANTOM) != CR_SUCCESS ||
            CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_ContainerId, &type, reinterpret_cast<BYTE*>(&of), &size, 0) != CR_SUCCESS || of != box) continue;
        size = sizeof percent;
        if (CM_Get_DevNode_PropertyW(node, &kBattery, &type, &percent, &size, 0) == CR_SUCCESS && type == DEVPROP_TYPE_BYTE && percent <= 100) return percent;
    }
    return -1;
}

}  // namespace

struct Signals::Impl {
    const std::function<void()> changed;
    mutable std::mutex mutex;   // over rules and cameras
    SignalRules rules;
    std::map<std::wstring, bool> cameras;   // by camera: is a program taking pictures from it
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE devices = CreateEventW(nullptr, FALSE, FALSE, nullptr);    // a sound device came or went
    const HANDLE sessions = CreateEventW(nullptr, FALSE, FALSE, nullptr);   // a recording began or ended, perhaps
    std::thread worker;

    // Media Foundation's word on the cameras
    struct Lens : winrt::implements<Lens, IMFSensorActivitiesReportCallback> {
        Impl* const d;
        explicit Lens(Impl* owner) : d(owner) {}
        HRESULT __stdcall OnActivitiesReport(IMFSensorActivitiesReport* report) noexcept override {
            ULONG count = 0;
            report->GetCount(&count);
            bool on = false;
            {
                std::lock_guard lock(d->mutex);
                if (!count) d->cameras.clear();   // an empty report: nothing is streaming
                for (ULONG i = 0; i < count; i++) {
                    com_ptr<IMFSensorActivityReport> camera;
                    wchar_t link[1024]{};
                    ULONG written = 0;
                    ULONG programs = 0;
                    if (FAILED(report->GetActivityReport(i, camera.put()))) continue;
                    camera->GetSymbolicLink(link, 1024, &written);
                    camera->GetProcessCount(&programs);
                    bool streaming = false;   // a program may open a camera only to list it
                    for (ULONG j = 0; j < programs; j++) {
                        com_ptr<IMFSensorProcessActivity> program;
                        BOOL now = FALSE;
                        if (SUCCEEDED(camera->GetProcessActivity(j, program.put())) && SUCCEEDED(program->GetStreamingState(&now))) streaming |= now != FALSE;
                    }
                    d->cameras[link] = streaming;
                }
                for (const auto& [link, streaming] : d->cameras) on |= streaming;
            }
            d->set(&Signals::News::camera, on);
            return S_OK;
        }
    };

    explicit Impl(std::function<void()> c) : changed(std::move(c)), worker([this] { run(); }) {}
    ~Impl() {
        SetEvent(stop);
        worker.join();
        CloseHandle(sessions);
        CloseHandle(devices);
        CloseHandle(stop);
    }

    template <class F> void tell(F feed) {
        {
            std::lock_guard lock(mutex);
            feed(rules);
        }
        changed();
    }
    template <class T> void set(T Signals::News::* field, T value) {
        {
            std::lock_guard lock(mutex);
            if (rules.news.*field == value) return;
            rules.news.*field = value;
        }
        changed();
    }

    static ULONG CALLBACK power(void* self, ULONG type, void* setting) {
        const auto* s = static_cast<const POWERBROADCAST_SETTING*>(setting);
        if (type != PBT_POWERSETTINGCHANGE || s->DataLength < sizeof(DWORD)) return 0;
        const DWORD value = *reinterpret_cast<const DWORD*>(s->Data);
        static_cast<Impl*>(self)->tell([&](SignalRules& r) {
            if (s->PowerSetting == GUID_ACDC_POWER_SOURCE) r.mains(value == PoAc, GetTickCount64());
            else if (s->PowerSetting == GUID_BATTERY_PERCENTAGE_REMAINING) r.percent(static_cast<int>(value), GetTickCount64());
            else r.news.power.saver = value != 0;
        });
        return 0;
    }

    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        // the power manager says each of these once at once: the first values
        DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS to{ power, this };
        std::vector<HPOWERNOTIFY> registered;
        for (const GUID* setting : { &GUID_ACDC_POWER_SOURCE, &GUID_BATTERY_PERCENTAGE_REMAINING, &GUID_POWER_SAVING_STATUS }) {
            HPOWERNOTIFY one = nullptr;
            if (PowerSettingRegisterNotification(setting, DEVICE_NOTIFY_CALLBACK, &to, &one) == ERROR_SUCCESS) registered.push_back(one);
        }
        listen();
        for (const HPOWERNOTIFY one : registered) PowerSettingUnregisterNotification(one);
        if (SUCCEEDED(com)) CoUninitialize();
    }

    // Until stop. Whatever Windows does not give is left out, without a word.
    void listen() {
        const bool media = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
        {
            com_ptr<IMFSensorActivityMonitor> monitor;
            if (media && SUCCEEDED(MFCreateSensorActivityMonitor(winrt::make<Lens>(this).get(), monitor.put()))) monitor->Start();

            com_ptr<IMMDeviceEnumerator> all;
            const auto ears = winrt::make_self<Ears>(devices, sessions);
            Microphones microphones;
            std::wstring headphones;   // the ones whose battery is to be asked for once more
            if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(all.put())))) {
                all->RegisterEndpointNotificationCallback(ears.get());
                const auto there = outputsNow(all.get());   // asked outside the lock, as everything here
                tell([&](SignalRules& r) { r.outputs(there, GetTickCount64()); });
                set(&Signals::News::mic, microphones.look(all.get(), ears.get()));
            }

            ULONGLONG settle = 0, again = 0;   // when to look at the devices, when to ask for the battery again; 0: never
            for (;;) {
                const ULONGLONG t = GetTickCount64(), due = std::min(settle ? settle : ~0ull, again ? again : ~0ull);
                const HANDLE waits[] = { stop, devices, sessions };
                const DWORD woke = WaitForMultipleObjects(3, waits, FALSE, due == ~0ull ? INFINITE : static_cast<DWORD>(due > t ? due - t : 0));
                if (woke == WAIT_OBJECT_0) break;
                if (woke == WAIT_OBJECT_0 + 1) settle = GetTickCount64() + 1500;   // one device says it many times over
                if (!all) continue;
                if (woke == WAIT_OBJECT_0 + 2) set(&Signals::News::mic, microphones.look(all.get(), ears.get()));
                if (settle && GetTickCount64() >= settle) {
                    settle = 0;
                    const auto there = outputsNow(all.get());
                    std::wstring came;
                    tell([&](SignalRules& r) { came = r.outputs(there, GetTickCount64()); });
                    if (!came.empty()) {   // the headphones may say their battery only a little after connecting
                        set(&Signals::News::devicePercent, batteryOf(came));
                        headphones = came, again = GetTickCount64() + 3000;
                    }
                    set(&Signals::News::mic, microphones.look(all.get(), ears.get()));
                }
                if (again && GetTickCount64() >= again) {
                    again = 0;
                    set(&Signals::News::devicePercent, batteryOf(headphones));
                }
            }
            if (all) all->UnregisterEndpointNotificationCallback(ears.get());
            if (monitor) {
                monitor->Stop();
                if (const auto closing = monitor.try_as<IMFShutdown>()) closing->Shutdown();
            }
        }
        if (media) MFShutdown();
    }
};

Signals::Signals(std::function<void()> changed) : d(std::make_unique<Impl>(std::move(changed))) {}
Signals::~Signals() = default;

void Signals::resumed() {
    {
        std::lock_guard lock(d->mutex);
        d->rules.resumed(GetTickCount64());
    }
    SetEvent(d->sessions);   // Windows may have stopped telling of new recordings: listen afresh
}

Signals::News Signals::now() const {
    std::lock_guard lock(d->mutex);
    return d->rules.news;
}
