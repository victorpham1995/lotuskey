#ifndef LOTUSKEY_WIN_INPUT_SENDER_H
#define LOTUSKEY_WIN_INPUT_SENDER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lotus::win {

/// Unique signature embedded in INPUT::ki.dwExtraInfo / KBDLLHOOKSTRUCT::dwExtraInfo
/// so LotusKey's WH_KEYBOARD_LL hook immediately ignores its own synthetic keystrokes.
inline constexpr ULONG_PTR LOTUSKEY_INJECTED_TAG = static_cast<ULONG_PTR>(0x4C54534BU); // "LTSK"

struct TextDiff {
    size_t common_prefix_bytes = 0;
    size_t backspace_count = 0;
    std::string append_utf8;
};

struct SendOptions {
    bool browser_mitigation = false;  // Chrome/Edge/Firefox omnibox inline-autocomplete safe delete
    bool release_left_shift = false;  // Temporarily lift LShift around VK_BACK so Shift+BS isn't triggered
    bool release_right_shift = false; // Temporarily lift RShift around VK_BACK so Shift+BS isn't triggered
};

class IInputTransport {
public:
    virtual ~IInputTransport() = default;
    virtual bool send_inputs(const std::vector<INPUT>& inputs) = 0;
    virtual size_t send_inputs_counted(const std::vector<INPUT>& inputs) {
        return send_inputs(inputs) ? inputs.size() : 0;
    }
};

class Win32InputTransport final : public IInputTransport {
public:
    bool send_inputs(const std::vector<INPUT>& inputs) override;
    size_t send_inputs_counted(const std::vector<INPUT>& inputs) override;
};

class RecordingInputTransport final : public IInputTransport {
public:
    std::vector<INPUT> events;

    bool send_inputs(const std::vector<INPUT>& inputs) override;
    size_t send_inputs_counted(const std::vector<INPUT>& inputs) override;
    void clear();

    size_t backspace_press_count() const;
    bool all_events_tagged() const;
    std::vector<uint16_t> unicode_units_pressed() const;
    std::string decode_unicode_utf8() const;
};

class InputSender {
public:
    explicit InputSender(IInputTransport* transport = nullptr);

    void set_transport(IInputTransport* transport);
    IInputTransport* transport() const { return transport_; }
    size_t last_sent_input_count() const { return last_sent_input_count_; }

    /// Computes minimal UTF-8 diff preserving longest valid UTF-8 codepoint prefix.
    static TextDiff compute_diff(const std::string& old_utf8, const std::string& new_utf8);

    /// Encodes UTF-8 text into UTF-16 code units, splitting supplementary codepoints into surrogate pairs.
    static std::vector<uint16_t> utf8_to_utf16(const std::string& utf8);

    /// Builds tagged Win32 INPUT sequence for `backspace_count` deletions + UTF-16 Unicode insertion.
    static std::vector<INPUT> build_replacement_inputs(
        size_t backspace_count,
        const std::string& append_utf8,
        const SendOptions& opts = SendOptions{}
    );

    bool send_backspaces(size_t count, const SendOptions& opts = SendOptions{});
    bool send_utf8_text(const std::string& utf8);
    bool send_virtual_key(WORD vk, bool extended = false);
    bool send_text_replacement(
        size_t backspace_count,
        const std::string& append_utf8,
        const SendOptions& opts = SendOptions{}
    );
    bool apply_diff(
        const std::string& old_utf8,
        const std::string& new_utf8,
        const SendOptions& opts = SendOptions{}
    );

    static bool is_browser_window_class(const std::string& class_name);
    static bool is_browser_process_name(const std::string& exe_name_lower);
    static bool is_url_bar_focus_class(const std::string& focus_class);

private:
    Win32InputTransport default_transport_;
    IInputTransport* transport_ = nullptr;
    size_t last_sent_input_count_ = 0;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_INPUT_SENDER_H
