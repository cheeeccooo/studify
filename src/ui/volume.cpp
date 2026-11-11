#include "ui/volume.hpp"

#include <atomic>
#include <chrono>
#include <thread>

#if defined(__APPLE__)
#include <CoreAudio/CoreAudio.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#else
#include <cstdio>
#include <cstdlib>
#include <string>
#endif

namespace sysvol {

namespace {

#if defined(__APPLE__)

int query() {
    AudioObjectPropertyAddress a{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0};
    AudioDeviceID dev = kAudioObjectUnknown;
    UInt32 size = sizeof dev;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, &dev) != noErr || dev == kAudioObjectUnknown) return -1;
    // Una proprietà sull'elemento principale o, se il dispositivo non ce l'ha, sui canali: found dice se c'era
    auto read = [&](AudioObjectPropertySelector sel, UInt32 element, void* out, UInt32 bytes) {
        AudioObjectPropertyAddress p{sel, kAudioDevicePropertyScopeOutput, element};
        UInt32 n = bytes;
        return AudioObjectHasProperty(dev, &p) && AudioObjectGetPropertyData(dev, &p, 0, nullptr, &n, out) == noErr;
    };
    bool known = false;
    UInt32 mute = 0;
    if (read(kAudioDevicePropertyMute, 0, &mute, sizeof mute)) {
        known = true;
        if (mute) return 1;
    } else {
        int channels = 0, off = 0;
        for (UInt32 ch = 1; ch <= 2; ++ch)
            if (read(kAudioDevicePropertyMute, ch, &mute, sizeof mute)) channels++, off += mute != 0;
        if (channels > 0) known = true;
        if (channels > 0 && off == channels) return 1;
    }
    Float32 v = 0;
    constexpr AudioObjectPropertySelector kVirtualMainVolume = 'vmvc'; // il volume che si vede nella barra dei menu
    if (read(kVirtualMainVolume, 0, &v, sizeof v) || read(kAudioDevicePropertyVolumeScalar, 0, &v, sizeof v)) return v <= 0.0001f ? 1 : 0;
    int channels = 0;
    Float32 loudest = 0;
    for (UInt32 ch = 1; ch <= 2; ++ch)
        if (read(kAudioDevicePropertyVolumeScalar, ch, &v, sizeof v)) channels++, loudest = v > loudest ? v : loudest;
    if (channels > 0) return loudest <= 0.0001f ? 1 : 0;
    return known ? 0 : -1;
}

#elif defined(_WIN32)

int query() {
    int out = -1;
    IMMDeviceEnumerator* devices = nullptr;
    IMMDevice* device = nullptr;
    IAudioEndpointVolume* volume = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&devices))) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&volume)))) {
        BOOL mute = FALSE;
        float level = 1;
        if (SUCCEEDED(volume->GetMute(&mute)) && SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level)))
            out = (mute || level <= 0.0001f) ? 1 : 0;
    }
    if (volume) volume->Release();
    if (device) device->Release();
    if (devices) devices->Release();
    return out;
}

#else

// L'uscita di un comando ("" se non c'è o fallisce). LC_ALL=C: le risposte in inglese
std::string run(const char* cmd) {
    std::string out;
    FILE* p = popen(cmd, "r");
    if (!p) return out;
    char buf[256];
    while (std::fgets(buf, sizeof buf, p)) out += buf;
    if (pclose(p) != 0) out.clear();
    return out;
}

// Le percentuali di una risposta: true se ce n'è almeno una e sono tutte zero
bool all_zero(const std::string& s) {
    bool any = false;
    for (size_t i = s.find('%'); i != std::string::npos; i = s.find('%', i + 1)) {
        size_t a = i;
        while (a > 0 && s[a - 1] >= '0' && s[a - 1] <= '9') a--;
        if (a == i) continue;
        any = true;
        if (std::atoi(s.substr(a, i - a).c_str()) > 0) return false;
    }
    return any;
}

int query() {
    std::string mute = run("LC_ALL=C pactl get-sink-mute @DEFAULT_SINK@ 2>/dev/null");
    if (!mute.empty()) {
        if (mute.find("yes") != std::string::npos) return 1;
        return all_zero(run("LC_ALL=C pactl get-sink-volume @DEFAULT_SINK@ 2>/dev/null")) ? 1 : 0;
    }
    std::string mixer = run("LC_ALL=C amixer get Master 2>/dev/null");
    if (mixer.empty()) return -1;
    if (mixer.find("[off]") != std::string::npos && mixer.find("[on]") == std::string::npos) return 1;
    return all_zero(mixer) ? 1 : 0;
}

#endif

std::atomic<int> state{-1};
std::atomic<bool> running{false};
std::thread worker;

} // namespace

void watch(bool on) {
    if (on == running.load()) return;
    running = on;
    if (!on) {
        if (worker.joinable()) worker.join();
        state = -1;
        return;
    }
    worker = std::thread([] {
#if defined(_WIN32)
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
        while (running) {
            state = query();
            for (int i = 0; i < 5 && running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
#if defined(_WIN32)
        if (SUCCEEDED(com)) CoUninitialize();
#endif
    });
}

int muted() { return state; }

} // namespace sysvol
