#ifndef LOTUSKEY_WIN_SOUND_H
#define LOTUSKEY_WIN_SOUND_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace lotus::win {

class WinSound {
public:
    WinSound();
    ~WinSound();

    WinSound(const WinSound&) = delete;
    WinSound& operator=(const WinSound&) = delete;

    void set_enabled(bool enabled);
    bool is_enabled() const { return enabled_.load(std::memory_order_acquire); }

    /// When headless is true (used in unit tests or headless CI), play_toggle() skips OS audio APIs.
    void set_headless(bool headless);
    bool is_headless() const { return headless_.load(std::memory_order_acquire); }

    /// Non-blocking toggle feedback chime (never blocks UI or WH_KEYBOARD_LL hook thread).
    /// `vietnamese_on == true` plays a higher ascending chime; `false` plays a lower soft tone.
    void play_toggle(bool vietnamese_on);

    /// Stops any queued/active sound and joins the worker thread cleanly.
    void shutdown();

    uint64_t played_count() const { return played_count_.load(std::memory_order_acquire); }
    uint64_t suppressed_count() const { return suppressed_count_.load(std::memory_order_acquire); }
    bool last_played_vietnamese() const { return last_played_vi_.load(std::memory_order_acquire); }

    /// Generates an in-memory 16-bit mono 22050Hz PCM WAV buffer for subtle toggle feedback.
    static std::vector<uint8_t> build_toggle_wav(bool vietnamese_on);

private:
    void ensure_worker_started();
    void worker_loop();

    std::atomic<bool> enabled_{ true };
    std::atomic<bool> headless_{ false };
    std::atomic<uint64_t> played_count_{ 0 };
    std::atomic<uint64_t> suppressed_count_{ 0 };
    std::atomic<bool> last_played_vi_{ true };

    std::vector<uint8_t> wav_vi_;
    std::vector<uint8_t> wav_en_;

    std::mutex mu_;
    std::condition_variable cv_;
    bool stop_ = false;
    bool has_pending_ = false;
    bool pending_vi_ = true;
    bool worker_started_ = false;
    std::thread worker_;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_SOUND_H
