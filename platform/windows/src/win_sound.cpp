#include "win_sound.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <cmath>
#include <cstddef>

namespace lotus::win {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t kSampleRate = 22050;

void append_u16_le(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void append_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void append_fourcc(std::vector<uint8_t>& buf, const char* tag) {
    buf.push_back(static_cast<uint8_t>(tag[0]));
    buf.push_back(static_cast<uint8_t>(tag[1]));
    buf.push_back(static_cast<uint8_t>(tag[2]));
    buf.push_back(static_cast<uint8_t>(tag[3]));
}

void synthesize_note(
    std::vector<int16_t>& pcm,
    double freq_hz,
    double duration_sec,
    double amplitude
) {
    const size_t total_samples = static_cast<size_t>(duration_sec * static_cast<double>(kSampleRate));
    const size_t fade_samples = static_cast<size_t>(0.006 * static_cast<double>(kSampleRate));
    for (size_t i = 0; i < total_samples; ++i) {
        double t = static_cast<double>(i) / static_cast<double>(kSampleRate);
        double env = 1.0;
        if (i < fade_samples && fade_samples > 0) {
            double p = static_cast<double>(i) / static_cast<double>(fade_samples);
            env = 0.5 * (1.0 - std::cos(kPi * p));
        } else {
            double tail = static_cast<double>(total_samples - i) / static_cast<double>(total_samples);
            env = std::pow(tail, 0.85);
        }

        // Gentle fundamental + subtle 2nd harmonic warmth
        double wave = 0.85 * std::sin(2.0 * kPi * freq_hz * t) +
                      0.15 * std::sin(2.0 * kPi * (freq_hz * 2.0) * t);
        double val = wave * amplitude * env * 32767.0;
        if (val > 32767.0) val = 32767.0;
        if (val < -32768.0) val = -32768.0;
        pcm.push_back(static_cast<int16_t>(val));
    }
}

} // namespace

WinSound::WinSound()
    : wav_vi_(build_toggle_wav(true)),
      wav_en_(build_toggle_wav(false)) {}

WinSound::~WinSound() {
    shutdown();
}

void WinSound::set_enabled(bool enabled) {
    enabled_.store(enabled, std::memory_order_release);
}

void WinSound::set_headless(bool headless) {
    headless_.store(headless, std::memory_order_release);
}

std::vector<uint8_t> WinSound::build_toggle_wav(bool vietnamese_on) {
    std::vector<int16_t> pcm;
    pcm.reserve(static_cast<size_t>(kSampleRate * 0.10));

    if (vietnamese_on) {
        // Higher ascending gentle chime (E5 -> A5, ~85ms total)
        synthesize_note(pcm, 659.25, 0.035, 0.16);
        synthesize_note(pcm, 880.00, 0.050, 0.18);
    } else {
        // Lower soft descending tone (C5 -> G4, ~80ms total)
        synthesize_note(pcm, 523.25, 0.035, 0.14);
        synthesize_note(pcm, 392.00, 0.045, 0.15);
    }

    const uint32_t data_bytes = static_cast<uint32_t>(pcm.size() * sizeof(int16_t));
    const uint32_t riff_size = 36u + data_bytes;

    std::vector<uint8_t> wav;
    wav.reserve(44u + data_bytes);

    append_fourcc(wav, "RIFF");
    append_u32_le(wav, riff_size);
    append_fourcc(wav, "WAVE");

    append_fourcc(wav, "fmt ");
    append_u32_le(wav, 16u);                  // PCM fmt chunk size
    append_u16_le(wav, 1u);                   // AudioFormat = 1 (PCM)
    append_u16_le(wav, 1u);                   // NumChannels = 1 (Mono)
    append_u32_le(wav, kSampleRate);          // SampleRate
    append_u32_le(wav, kSampleRate * 2u);     // ByteRate = SampleRate * BlockAlign
    append_u16_le(wav, 2u);                   // BlockAlign = 2 bytes
    append_u16_le(wav, 16u);                  // BitsPerSample = 16

    append_fourcc(wav, "data");
    append_u32_le(wav, data_bytes);

    for (int16_t s : pcm) {
        append_u16_le(wav, static_cast<uint16_t>(s));
    }

    return wav;
}

void WinSound::ensure_worker_started() {
    if (worker_started_) return;
    stop_ = false;
    worker_started_ = true;
    worker_ = std::thread(&WinSound::worker_loop, this);
}

void WinSound::worker_loop() {
    while (true) {
        bool play_vi = true;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [this]() { return stop_ || has_pending_; });
            if (stop_) {
                break;
            }
            play_vi = pending_vi_;
            has_pending_ = false;
        }

        if (headless_.load(std::memory_order_acquire)) {
            suppressed_count_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        if (waveOutGetNumDevs() == 0) {
            suppressed_count_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        const std::vector<uint8_t>& wav = play_vi ? wav_vi_ : wav_en_;
        if (!wav.empty()) {
            PlaySoundW(nullptr, nullptr, 0);
            if (PlaySoundW(
                    reinterpret_cast<LPCWSTR>(wav.data()),
                    nullptr,
                    SND_MEMORY | SND_ASYNC | SND_NODEFAULT
                ) != FALSE) {
                last_played_vi_.store(play_vi, std::memory_order_release);
                played_count_.fetch_add(1, std::memory_order_relaxed);
            } else {
                suppressed_count_.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
}

void WinSound::play_toggle(bool vietnamese_on) {
    if (!enabled_.load(std::memory_order_acquire)) {
        suppressed_count_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    if (headless_.load(std::memory_order_acquire)) {
        last_played_vi_.store(vietnamese_on, std::memory_order_release);
        suppressed_count_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    std::lock_guard<std::mutex> lock(mu_);
    if (stop_) return;
    ensure_worker_started();
    pending_vi_ = vietnamese_on;
    has_pending_ = true;
    cv_.notify_one();
}

void WinSound::shutdown() {
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!worker_started_) {
            return;
        }
        stop_ = true;
        has_pending_ = false;
        cv_.notify_all();
        to_join = std::move(worker_);
        worker_started_ = false;
    }

    if (to_join.joinable()) {
        to_join.join();
    }

    if (played_count_.load(std::memory_order_acquire) > 0 || !headless_.load(std::memory_order_acquire)) {
        PlaySoundW(nullptr, nullptr, 0);
    }
}

} // namespace lotus::win
