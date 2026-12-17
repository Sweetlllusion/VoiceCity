// See audio.h.
#include "audio.h"

#include <windows.h>
#include <objbase.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Only what we use: WASAPI, WAV decoding, the engine. No encoders, generators, other formats or backends.
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_WASAPI
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_MP3
#define MA_NO_FLAC
#define MINIAUDIO_IMPLEMENTATION
#pragma warning(push, 0)
#include "third_party/miniaudio.h"
#pragma warning(pop)

namespace audio {
namespace {

constexpr int kMicRate = 16000;
constexpr size_t kMaxWavBytes = 24u * 1024 * 1024;   // a spoken line is a few hundred KB
constexpr double kMaxRecordMs = 20000;

std::mutex g_mu;
ma_uint64 g_tailFrames = 0;  // engine time at which the last queued sound ends (guarded by g_engMu)
std::mutex g_engMu;  // the engine: playing a sound, and closing it for a reload, must not overlap
std::condition_variable g_cv;
std::deque<std::function<void()>> g_tasks;
bool g_threadStarted = false;
std::atomic<bool> g_ready{false}, g_stopWorker{false};
bool g_shut = false;
HMODULE g_self = nullptr;  // our own reference to this DLL, held by the worker thread until it ends

ma_engine g_engine;
bool g_engineOk = false;
ma_device g_mic;
bool g_micOk = false, g_micRunning = false;
std::string g_outName, g_inName;
float g_volume = 1.0f;

// A WAV being played: the decoder owns a copy of the bytes.
struct Voice {
    std::string data;
    ma_decoder decoder;
    ma_sound sound;
    bool decoderOk = false, soundOk = false;
    ~Voice() {
        if (soundOk) ma_sound_uninit(&sound);
        if (decoderOk) ma_decoder_uninit(&decoder);
    }
};
std::vector<std::unique_ptr<Voice>> g_voices;  // guarded by g_mu
std::atomic<float> g_pan{0.f}, g_gain{1.f};     // where the NPC's voice is (setPlacement)

// The microphone's samples, while recording.
std::vector<int16_t> g_rec;
std::atomic<bool> g_recording{false};
std::atomic<float> g_level{0.f};
std::atomic<int> g_recPeak{0};
size_t g_recMax = static_cast<size_t>(kMicRate * kMaxRecordMs / 1000);

void micCallback(ma_device*, void*, const void* in, ma_uint32 frames) {
    if (!g_recording || !in) return;
    const int16_t* s = static_cast<const int16_t*>(in);
    int peak = 0;
    for (ma_uint32 i = 0; i < frames; i++) peak = std::max(peak, std::abs(static_cast<int>(s[i])));
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_rec.size() + frames > g_recMax) return;  // the longest a take may be
    g_rec.insert(g_rec.end(), s, s + frames);
    g_recPeak = std::max(g_recPeak.load(), peak);
    g_level = peak / 32768.f;
}

void openDevices();
void post(std::function<void()> f) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_tasks.push_back(std::move(f));
        if (!g_threadStarted) {
            g_threadStarted = true;
            // The thread holds the DLL: ViceHook's hot reload frees the plugin, and a thread still running its code
            // would crash. It lets go with FreeLibraryAndExitThread, which runs nothing of ours afterwards.
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&openDevices), &g_self);
            std::thread([] {
                // COM for WASAPI, on the thread that touches the devices.
                CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                for (;;) {
                    std::function<void()> t;
                    {
                        std::unique_lock<std::mutex> lk(g_mu);
                        g_cv.wait(lk, [] { return g_stopWorker || !g_tasks.empty(); });
                        if (g_stopWorker) break;
                        t = std::move(g_tasks.front());
                        g_tasks.pop_front();
                    }
                    t();
                }
                if (g_self) FreeLibraryAndExitThread(g_self, 0);
            }).detach();
        }
    }
    g_cv.notify_one();
}

std::string deviceName(ma_device* d, ma_device_type t) {
    char n[256] = {};
    ma_device_get_name(d, t, n, sizeof(n), nullptr);
    return n;
}

void openDevices() {
    ma_engine_config ec = ma_engine_config_init();
    ec.channels = 2;  // a mono voice is put on both
    ec.noAutoStart = MA_FALSE;
    if (ma_engine_init(&ec, &g_engine) == MA_SUCCESS) {
        g_engineOk = true;
        ma_engine_set_volume(&g_engine, g_volume);
        g_outName = deviceName(ma_engine_get_device(&g_engine), ma_device_type_playback);
    }
    ma_device_config dc = ma_device_config_init(ma_device_type_capture);
    dc.capture.format = ma_format_s16;
    dc.capture.channels = 1;
    dc.sampleRate = kMicRate;
    dc.dataCallback = micCallback;
    dc.periodSizeInMilliseconds = 20;
    if (ma_device_init(nullptr, &dc, &g_mic) == MA_SUCCESS) {
        g_micOk = true;
        g_inName = deviceName(&g_mic, ma_device_type_capture);
    }
    g_ready = g_engineOk;
}

void wavHeader(std::string& out, uint32_t dataBytes, uint32_t rate, uint16_t channels) {
    auto u32 = [&](uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.append(reinterpret_cast<const char*>(&v), 2); };
    out += "RIFF";
    u32(36 + dataBytes);
    out += "WAVEfmt ";
    u32(16), u16(1), u16(channels), u32(rate), u32(rate * channels * 2), u16(channels * 2), u16(16);
    out += "data";
    u32(dataBytes);
}

void sweepVoices() {  // finished sounds are freed on our thread; called with g_mu held
    for (size_t i = 0; i < g_voices.size();) {
        if (g_voices[i]->soundOk && ma_sound_at_end(&g_voices[i]->sound)) g_voices.erase(g_voices.begin() + static_cast<long>(i));
        else i++;
    }
}
}  // namespace

void shutdown() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_shut || !g_threadStarted) return;
        g_shut = true;
    }
    g_recording = false, g_ready = false;
    post([] {
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_voices.clear();
        }
        if (g_micOk) {
            if (g_micRunning) ma_device_stop(&g_mic);
            ma_device_uninit(&g_mic);
        }
        {
            std::lock_guard<std::mutex> engine(g_engMu);
            if (g_engineOk) ma_engine_uninit(&g_engine);
            g_engineOk = false;
        }
        g_micOk = g_engineOk = g_micRunning = false;
        g_stopWorker = true;
    });
}

void start(float volume) {
    g_volume = volume;
    static bool once = false;
    if (once) return;
    once = true;
    post(openDevices);
}

bool ready() { return g_ready; }

void setVolume(float volume) {
    g_volume = volume;
    if (g_ready) ma_engine_set_volume(&g_engine, volume);
}

double play(const std::string& wav, std::string& err, bool queue, double* startInMs) {
    std::lock_guard<std::mutex> engine(g_engMu);
    if (!g_ready) return err = "the audio output is not open", 0;
    if (wav.size() < 44 || wav.size() > kMaxWavBytes || memcmp(wav.data(), "RIFF", 4) != 0) {
        err = "not a WAV (" + std::to_string(wav.size()) + " bytes)";
        return 0;
    }
    auto v = std::make_unique<Voice>();
    v->data = wav;
    ma_decoder_config dcfg = ma_decoder_config_init(ma_format_f32, 2, ma_engine_get_sample_rate(&g_engine));
    if (ma_decoder_init_memory(v->data.data(), v->data.size(), &dcfg, &v->decoder) != MA_SUCCESS) {
        err = "the WAV does not decode";
        return 0;
    }
    v->decoderOk = true;
    ma_uint64 frames = 0;
    ma_decoder_get_length_in_pcm_frames(&v->decoder, &frames);
    if (ma_sound_init_from_data_source(&g_engine, &v->decoder, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &v->sound) != MA_SUCCESS) {
        err = "the sound does not start";
        return 0;
    }
    v->soundOk = true;
    ma_sound_set_pan(&v->sound, g_pan);
    ma_sound_set_volume(&v->sound, g_gain);
    ma_uint32 rate = ma_engine_get_sample_rate(&g_engine);
    double ms = 1000.0 * static_cast<double>(frames) / rate;
    if (queue) {  // right after the last queued sound, or at once when none is left
        ma_uint64 now = ma_engine_get_time_in_pcm_frames(&g_engine), start = now + rate / 50;  // 20 ms to be sure of the time
        if (g_tailFrames > start) start = g_tailFrames;
        ma_sound_set_start_time_in_pcm_frames(&v->sound, start);
        g_tailFrames = start + frames;
        if (startInMs) *startInMs = 1000.0 * static_cast<double>(start - now) / rate;
    } else if (startInMs) {
        *startInMs = 0;
    }
    ma_sound_start(&v->sound);
    std::lock_guard<std::mutex> lk(g_mu);
    sweepVoices();
    g_voices.push_back(std::move(v));
    return ms > 0 ? ms : 1;
}

bool playing() {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& v : g_voices)
        if (v->soundOk && !ma_sound_at_end(&v->sound)) return true;
    return false;
}

void setPlacement(float pan, float gain) {
    g_pan = pan, g_gain = gain;
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& v : g_voices)
        if (v->soundOk) ma_sound_set_pan(&v->sound, pan), ma_sound_set_volume(&v->sound, gain);
}

void stopPlaying() {
    {
        std::lock_guard<std::mutex> engine(g_engMu);
        g_tailFrames = 0;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    g_voices.clear();
}

bool beginRecording() {
    if (!g_micOk || g_recording || g_shut) return false;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_rec.clear();
    }
    g_recPeak = 0, g_level = 0.f;
    g_recording = true;
    post([] {
        if (!g_micRunning && g_recording) g_micRunning = ma_device_start(&g_mic) == MA_SUCCESS;
    });
    return true;
}

bool recording() { return g_recording; }
float level() { return g_level; }
double recordedMs() {
    std::lock_guard<std::mutex> lk(g_mu);
    return 1000.0 * static_cast<double>(g_rec.size()) / kMicRate;
}

bool endRecording(std::string& wav, double& ms, float& peak, std::string& err) {
    if (!g_recording) return err = "not recording", false;
    g_recording = false;
    post([] {
        if (g_micRunning) ma_device_stop(&g_mic), g_micRunning = false;
    });
    std::vector<int16_t> s;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        s.swap(g_rec);
    }
    ms = 1000.0 * static_cast<double>(s.size()) / kMicRate;
    peak = g_recPeak / 32768.f;
    if (s.empty()) return err = "nothing was recorded (is the microphone open?)", false;
    wav.clear();
    wavHeader(wav, static_cast<uint32_t>(s.size() * 2), kMicRate, 1);
    wav.append(reinterpret_cast<const char*>(s.data()), s.size() * 2);
    return true;
}

void cancelRecording() {
    std::string w, e;
    double ms;
    float p;
    if (g_recording) endRecording(w, ms, p, e);
}

std::string debugState() {
    if (!g_engineOk) return "no engine";
    char b[256];
    std::lock_guard<std::mutex> lk(g_mu);
    ma_device* d = ma_engine_get_device(&g_engine);
    const char* st = ma_device_get_state(d) == ma_device_state_started ? "started" : "not started";
    ma_uint64 cur = 0;
    bool play = false, end = false;
    if (!g_voices.empty() && g_voices.back()->soundOk) {
        ma_sound_get_cursor_in_pcm_frames(&g_voices.back()->sound, &cur);
        play = ma_sound_is_playing(&g_voices.back()->sound), end = ma_sound_at_end(&g_voices.back()->sound);
    }
    snprintf(b, sizeof(b), "device %s, %u Hz, %u ch, %zu sounds, last: playing %d, at end %d, cursor %llu, volume %.2f", st,
             ma_engine_get_sample_rate(&g_engine), ma_engine_get_channels(&g_engine), g_voices.size(), play, end,
             static_cast<unsigned long long>(cur), static_cast<double>(ma_engine_get_volume(&g_engine)));
    return b;
}

std::string outputName() { return g_outName; }
std::string inputName() { return g_inName; }

}  // namespace audio
