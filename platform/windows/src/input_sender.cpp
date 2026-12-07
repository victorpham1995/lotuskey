#include "input_sender.h"

#include <cstring>

#include "lotus_engine_rules.h"

namespace lotus::win {

namespace {

INPUT make_vk_input(WORD vk, WORD scan, DWORD flags) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = scan;
    in.ki.dwFlags = flags;
    in.ki.time = 0;
    in.ki.dwExtraInfo = LOTUSKEY_INJECTED_TAG;
    return in;
}

INPUT make_unicode_input(uint16_t code_unit, bool key_up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = 0;
    in.ki.wScan = code_unit;
    in.ki.dwFlags = KEYEVENTF_UNICODE | (key_up ? KEYEVENTF_KEYUP : 0u);
    in.ki.time = 0;
    in.ki.dwExtraInfo = LOTUSKEY_INJECTED_TAG;
    return in;
}

bool ascii_iequals(const std::string& a, const char* b) {
    if (!b) return false;
    size_t blen = std::strlen(b);
    if (a.size() != blen) return false;
    for (size_t i = 0; i < blen; ++i) {
        char ca = (a[i] >= 'A' && a[i] <= 'Z') ? static_cast<char>(a[i] - 'A' + 'a') : a[i];
        char cb = (b[i] >= 'A' && b[i] <= 'Z') ? static_cast<char>(b[i] - 'A' + 'a') : b[i];
        if (ca != cb) return false;
    }
    return true;
}

bool contains_ci(const std::string& haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return false;
    size_t nlen = std::strlen(needle);
    if (haystack.size() < nlen) return false;
    for (size_t i = 0; i + nlen <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            char ca = haystack[i + j];
            char cb = needle[j];
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
            if (ca != cb) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

} // namespace

size_t Win32InputTransport::send_inputs_counted(const std::vector<INPUT>& inputs) {
    if (inputs.empty()) return 0;
    static constexpr size_t kMaxSendInputBatch = 512;
    size_t total_sent = 0;
    while (total_sent < inputs.size()) {
        size_t chunk = inputs.size() - total_sent;
        if (chunk > kMaxSendInputBatch) {
            chunk = kMaxSendInputBatch;
            // Never split a keydown/keyup pair or UTF-16 surrogate pair across SendInput batches.
            auto is_key_up = [](const INPUT& ev) -> bool {
                return ev.type == INPUT_KEYBOARD && (ev.ki.dwFlags & KEYEVENTF_KEYUP) != 0u;
            };
            auto is_unicode_down = [](const INPUT& ev) -> bool {
                return ev.type == INPUT_KEYBOARD &&
                       (ev.ki.dwFlags & KEYEVENTF_UNICODE) != 0u &&
                       (ev.ki.dwFlags & KEYEVENTF_KEYUP) == 0u;
            };
            // Back off if we landed mid-keydown/keyup pair (next event is KEYUP for same key/unit)
            while (chunk > 2 && is_key_up(inputs[total_sent + chunk])) {
                --chunk;
            }
            // Back off if the last pair in this chunk is a high surrogate (0xD800..0xDBFF)
            // whose matching low surrogate starts at total_sent + chunk
            if (chunk >= 2) {
                const INPUT& tail_prev = inputs[total_sent + chunk - 2];
                const INPUT& next_head = inputs[total_sent + chunk];
                if (is_unicode_down(tail_prev) &&
                    tail_prev.ki.wScan >= 0xD800u && tail_prev.ki.wScan <= 0xDBFFu &&
                    is_unicode_down(next_head) &&
                    next_head.ki.wScan >= 0xDC00u && next_head.ki.wScan <= 0xDFFFu) {
                    if (chunk > 2) {
                        chunk -= 2;
                    }
                }
            }
        }
        UINT sent = ::SendInput(
            static_cast<UINT>(chunk),
            const_cast<INPUT*>(inputs.data() + total_sent),
            static_cast<int>(sizeof(INPUT))
        );
        total_sent += static_cast<size_t>(sent);
        if (static_cast<size_t>(sent) < chunk) {
            break;
        }
    }
    return total_sent;
}

bool Win32InputTransport::send_inputs(const std::vector<INPUT>& inputs) {
    if (inputs.empty()) return true;
    return send_inputs_counted(inputs) == inputs.size();
}

bool RecordingInputTransport::send_inputs(const std::vector<INPUT>& inputs) {
    events.insert(events.end(), inputs.begin(), inputs.end());
    return true;
}

size_t RecordingInputTransport::send_inputs_counted(const std::vector<INPUT>& inputs) {
    events.insert(events.end(), inputs.begin(), inputs.end());
    return inputs.size();
}

void RecordingInputTransport::clear() {
    events.clear();
}

size_t RecordingInputTransport::backspace_press_count() const {
    size_t count = 0;
    for (const auto& ev : events) {
        if (ev.type == INPUT_KEYBOARD &&
            ev.ki.wVk == VK_BACK &&
            (ev.ki.dwFlags & KEYEVENTF_KEYUP) == 0 &&
            (ev.ki.dwFlags & KEYEVENTF_UNICODE) == 0) {
            ++count;
        }
    }
    return count;
}

bool RecordingInputTransport::all_events_tagged() const {
    for (const auto& ev : events) {
        if (ev.type != INPUT_KEYBOARD || ev.ki.dwExtraInfo != LOTUSKEY_INJECTED_TAG) {
            return false;
        }
    }
    return true;
}

std::vector<uint16_t> RecordingInputTransport::unicode_units_pressed() const {
    std::vector<uint16_t> units;
    for (const auto& ev : events) {
        if (ev.type == INPUT_KEYBOARD &&
            (ev.ki.dwFlags & KEYEVENTF_UNICODE) != 0 &&
            (ev.ki.dwFlags & KEYEVENTF_KEYUP) == 0) {
            units.push_back(ev.ki.wScan);
        }
    }
    return units;
}

std::string RecordingInputTransport::decode_unicode_utf8() const {
    std::vector<uint16_t> units = unicode_units_pressed();
    std::string out;
    for (size_t i = 0; i < units.size(); ++i) {
        uint32_t cp = units[i];
        if (cp >= 0xD800u && cp <= 0xDBFFu && i + 1 < units.size()) {
            uint16_t lo = units[i + 1];
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }
    return out;
}

InputSender::InputSender(IInputTransport* transport)
    : transport_(transport ? transport : &default_transport_) {}

void InputSender::set_transport(IInputTransport* transport) {
    transport_ = transport ? transport : &default_transport_;
}

TextDiff InputSender::compute_diff(const std::string& old_utf8, const std::string& new_utf8) {
    TextDiff diff;
    diff.common_prefix_bytes = lotus_utf8_common_prefix_bytes(old_utf8.c_str(), new_utf8.c_str());
    diff.backspace_count = lotus_utf8_codepoint_count(old_utf8.c_str() + diff.common_prefix_bytes);
    if (diff.common_prefix_bytes < new_utf8.size()) {
        diff.append_utf8 = new_utf8.substr(diff.common_prefix_bytes);
    }
    return diff;
}

std::vector<uint16_t> InputSender::utf8_to_utf16(const std::string& utf8) {
    std::vector<uint16_t> units;
    units.reserve(utf8.size());

    const size_t n = utf8.size();
    size_t i = 0;
    while (i < n) {
        uint8_t b0 = static_cast<uint8_t>(utf8[i]);
        uint32_t cp = 0xFFFDu;

        if ((b0 & 0x80u) == 0u) {
            cp = b0;
            i += 1;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i + 1 < n && (static_cast<uint8_t>(utf8[i + 1]) & 0xC0u) == 0x80u) {
                cp = ((b0 & 0x1Fu) << 6) | (static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu);
                if (cp < 0x80u) cp = 0xFFFDu;
                i += 2;
            } else {
                i += 1;
            }
        } else if ((b0 & 0xF0u) == 0xE0u) {
            if (i + 2 < n &&
                (static_cast<uint8_t>(utf8[i + 1]) & 0xC0u) == 0x80u &&
                (static_cast<uint8_t>(utf8[i + 2]) & 0xC0u) == 0x80u) {
                cp = ((b0 & 0x0Fu) << 12) |
                     ((static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu) << 6) |
                     (static_cast<uint8_t>(utf8[i + 2]) & 0x3Fu);
                if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) cp = 0xFFFDu;
                i += 3;
            } else {
                i += 1;
            }
        } else if ((b0 & 0xF8u) == 0xF0u) {
            if (i + 3 < n &&
                (static_cast<uint8_t>(utf8[i + 1]) & 0xC0u) == 0x80u &&
                (static_cast<uint8_t>(utf8[i + 2]) & 0xC0u) == 0x80u &&
                (static_cast<uint8_t>(utf8[i + 3]) & 0xC0u) == 0x80u) {
                cp = ((b0 & 0x07u) << 18) |
                     ((static_cast<uint8_t>(utf8[i + 1]) & 0x3Fu) << 12) |
                     ((static_cast<uint8_t>(utf8[i + 2]) & 0x3Fu) << 6) |
                     (static_cast<uint8_t>(utf8[i + 3]) & 0x3Fu);
                if (cp < 0x10000u || cp > 0x10FFFFu) cp = 0xFFFDu;
                i += 4;
            } else {
                i += 1;
            }
        } else {
            i += 1;
        }

        if (cp <= 0xFFFFu) {
            units.push_back(static_cast<uint16_t>(cp));
        } else {
            uint32_t adj = cp - 0x10000u;
            uint16_t hi = static_cast<uint16_t>(0xD800u + ((adj >> 10) & 0x3FFu));
            uint16_t lo = static_cast<uint16_t>(0xDC00u + (adj & 0x3FFu));
            units.push_back(hi);
            units.push_back(lo);
        }
    }
    return units;
}

std::vector<INPUT> InputSender::build_replacement_inputs(
    size_t backspace_count,
    const std::string& append_utf8,
    const SendOptions& opts
) {
    std::vector<INPUT> inputs;
    std::vector<uint16_t> utf16_units = utf8_to_utf16(append_utf8);
    inputs.reserve(backspace_count * 2 + utf16_units.size() * 2 + 8);

    if (backspace_count > 0) {
        if (opts.release_left_shift) {
            inputs.push_back(make_vk_input(VK_LSHIFT, 0x2A, KEYEVENTF_KEYUP));
        }
        if (opts.release_right_shift) {
            inputs.push_back(make_vk_input(VK_RSHIFT, 0x36, KEYEVENTF_KEYUP));
        }

        size_t total_bs = backspace_count;
        if (opts.browser_mitigation) {
            // Insert a space first so Chromium/Firefox omnibox inline-autocomplete selection
            // is replaced cleanly instead of absorbing the first VK_BACK.
            inputs.push_back(make_unicode_input(0x0020u, false));
            inputs.push_back(make_unicode_input(0x0020u, true));
            total_bs += 1;
        }

        for (size_t i = 0; i < total_bs; ++i) {
            inputs.push_back(make_vk_input(VK_BACK, 0x0E, 0));
            inputs.push_back(make_vk_input(VK_BACK, 0x0E, KEYEVENTF_KEYUP));
        }

        if (opts.release_right_shift) {
            inputs.push_back(make_vk_input(VK_RSHIFT, 0x36, 0));
        }
        if (opts.release_left_shift) {
            inputs.push_back(make_vk_input(VK_LSHIFT, 0x2A, 0));
        }
    }

    for (uint16_t unit : utf16_units) {
        inputs.push_back(make_unicode_input(unit, false));
        inputs.push_back(make_unicode_input(unit, true));
    }

    return inputs;
}

bool InputSender::send_backspaces(size_t count, const SendOptions& opts) {
    last_sent_input_count_ = 0;
    if (count == 0) return true;
    return send_text_replacement(count, std::string{}, opts);
}

bool InputSender::send_utf8_text(const std::string& utf8) {
    last_sent_input_count_ = 0;
    if (utf8.empty()) return true;
    return send_text_replacement(0, utf8, SendOptions{});
}

bool InputSender::send_virtual_key(WORD vk, bool extended) {
    last_sent_input_count_ = 0;
    DWORD flags = extended ? KEYEVENTF_EXTENDEDKEY : 0u;
    WORD scan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    std::vector<INPUT> inputs = {
        make_vk_input(vk, scan, flags),
        make_vk_input(vk, scan, flags | KEYEVENTF_KEYUP)
    };
    size_t sent = transport_ ? transport_->send_inputs_counted(inputs) : 0;
    last_sent_input_count_ = sent;
    return sent == inputs.size();
}

bool InputSender::send_text_replacement(
    size_t backspace_count,
    const std::string& append_utf8,
    const SendOptions& opts
) {
    last_sent_input_count_ = 0;
    std::vector<INPUT> inputs = build_replacement_inputs(backspace_count, append_utf8, opts);
    if (inputs.empty()) return true;
    size_t sent = transport_ ? transport_->send_inputs_counted(inputs) : 0;
    last_sent_input_count_ = sent;
    return sent == inputs.size();
}

bool InputSender::apply_diff(
    const std::string& old_utf8,
    const std::string& new_utf8,
    const SendOptions& opts
) {
    last_sent_input_count_ = 0;
    TextDiff diff = compute_diff(old_utf8, new_utf8);
    if (diff.backspace_count == 0 && diff.append_utf8.empty()) {
        return true;
    }
    return send_text_replacement(diff.backspace_count, diff.append_utf8, opts);
}

bool InputSender::is_browser_window_class(const std::string& class_name) {
    return contains_ci(class_name, "Chrome_OmniboxView") ||
           contains_ci(class_name, "Omnibox") ||
           contains_ci(class_name, "MozillaURLBar");
}

bool InputSender::is_url_bar_focus_class(const std::string& focus_class) {
    return contains_ci(focus_class, "Chrome_OmniboxView") ||
           contains_ci(focus_class, "Omnibox") ||
           contains_ci(focus_class, "MozillaURLBar") ||
           contains_ci(focus_class, "AddressDisplay") ||
           contains_ci(focus_class, "SearchEditBox");
}

bool InputSender::is_browser_process_name(const std::string& exe_name_lower) {
    static const char* const kBrowsers[] = {
        "chrome.exe", "msedge.exe", "firefox.exe", "brave.exe",
        "opera.exe", "vivaldi.exe", "coccoc.exe", "browser.exe",
        "thorium.exe", "arc.exe", "zen.exe", "waterfox.exe"
    };
    for (const char* name : kBrowsers) {
        if (ascii_iequals(exe_name_lower, name)) {
            return true;
        }
    }
    return false;
}

} // namespace lotus::win
