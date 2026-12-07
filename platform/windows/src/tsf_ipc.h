#ifndef LOTUSKEY_WIN_TSF_IPC_H
#define LOTUSKEY_WIN_TSF_IPC_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>

namespace lotus::win {

inline constexpr uint32_t kTsfIpcMagic = 0x4C545346u; // "LTSF"
inline constexpr uint32_t kTsfIpcVersion = 3u;
inline constexpr uint32_t kTsfIpcDefaultTimeoutMs = 50u;
inline constexpr uint64_t kTsfIpcDefaultFreshnessMs = 30000u;

enum TsfIpcOp : uint32_t {
    TSF_IPC_PING = 0u,
    TSF_IPC_KEY_TEST = 1u,
    TSF_IPC_KEY_DOWN = 2u,
    TSF_IPC_KEY_UP = 3u,
    TSF_IPC_RESET = 4u,
    TSF_IPC_FOCUS = 5u,
    TSF_IPC_COMMIT = 6u
};

enum TsfIpcAction : uint32_t {
    TSF_IPC_ACTION_PASSTHROUGH = 0u,
    TSF_IPC_ACTION_UPDATE_COMPOSING = 1u,
    TSF_IPC_ACTION_COMMIT = 2u,
    TSF_IPC_ACTION_CANCEL_END = 3u,
    TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH = 4u
};

enum TsfIpcModFlags : uint32_t {
    TSF_IPC_MOD_SHIFT = 1u << 0,
    TSF_IPC_MOD_CTRL = 1u << 1,
    TSF_IPC_MOD_ALT = 1u << 2,
    TSF_IPC_MOD_WIN = 1u << 3,
    TSF_IPC_MOD_CAPSLOCK = 1u << 4
};

enum TsfIpcReqFlags : uint32_t {
    TSF_IPC_FLAG_FOCUSED = 1u << 0,
    TSF_IPC_FLAG_COMPOSING_ACTIVE = 1u << 1,
    TSF_IPC_FLAG_PASSWORD = 1u << 2,
    TSF_IPC_FLAG_NON_ASCII_OR_DEAD = 1u << 3
};

enum TsfIpcSlotState : LONG {
    TSF_IPC_SLOT_IDLE = 0,
    TSF_IPC_SLOT_REQ_PENDING = 1,
    TSF_IPC_SLOT_PROCESSING = 2,
    TSF_IPC_SLOT_RESP_READY = 3,
    TSF_IPC_SLOT_TIMED_OUT = 4
};

/// Architecture-independent POD layout shared between 32-bit/64-bit TSF DLLs and 64-bit LotusKey.exe.
/// Uses strictly fixed-width integer types and 16-bit wchar_t buffers (no pointers, HWND, or size_t).
struct TsfIpcRequest {
    uint32_t op = TSF_IPC_PING;
    uint32_t client_pid = 0;
    uint32_t hwnd_low32 = 0;
    uint32_t vk_code = 0;
    uint32_t scan_code = 0;
    uint32_t modifiers = 0;
    uint32_t char_code = 0;
    uint32_t flags = 0;
    uint64_t timestamp_ms = 0;
    wchar_t exe_name[64]{};
    wchar_t window_class[128]{};
    wchar_t focus_class[128]{};
};

struct TsfIpcResponse {
    int32_t status = 0;
    uint32_t consumed = 0;
    uint32_t policy_active = 0;
    uint32_t engine_enabled = 0;
    uint32_t action = TSF_IPC_ACTION_PASSTHROUGH;
    uint32_t composing_len = 0;
    uint32_t commit_len = 0;
    uint32_t replace_before_chars = 0; // Optional backward shift count for non-composing replacement (e.g. off-mode macro)
    wchar_t composing_utf16[256]{};
    wchar_t commit_utf16[512]{};
    uint32_t server_config_gen = 0;
    uint32_t server_flags = 0; // bit 0: global_use_ime, bit 1: global_enabled
};

struct TsfIpcSharedMemory {
    uint32_t magic = 0;
    uint32_t version = 0;
    volatile LONG slot_state = TSF_IPC_SLOT_IDLE;
    uint32_t seq_id = 0;
    uint32_t resp_seq_id = 0;
    uint32_t server_alive = 0;
    uint32_t server_pid = 0;
    uint32_t active_client_pid = 0;
    uint32_t active_hwnd_low32 = 0;
    uint32_t active_client_focused = 0;
    uint64_t server_heartbeat_ms = 0;
    uint64_t active_client_heartbeat_ms = 0;
    TsfIpcRequest req{};
    TsfIpcResponse resp{};
    uint32_t global_use_ime = 1;
    uint32_t global_enabled = 1;
    uint32_t server_config_gen = 0;
    uint32_t server_flags = 0; // bit 0: global_use_ime, bit 1: global_enabled
};

struct TsfIpcFastState {
    uint32_t magic = 0;
    uint32_t version = 0;
    volatile LONG server_alive = 0;
    volatile LONG global_use_ime = 1;
    volatile LONG global_enabled = 1;
    volatile LONG server_config_gen = 0;
};

static_assert(sizeof(wchar_t) == 2, "Windows UTF-16 wchar_t must be 2 bytes");
static_assert(sizeof(LONG) == 4, "Win32 LONG must be 4 bytes");
static_assert(std::is_standard_layout_v<TsfIpcRequest>, "TsfIpcRequest must be standard layout");
static_assert(std::is_standard_layout_v<TsfIpcResponse>, "TsfIpcResponse must be standard layout");
static_assert(std::is_standard_layout_v<TsfIpcSharedMemory>, "TsfIpcSharedMemory must be standard layout");
static_assert(std::is_standard_layout_v<TsfIpcFastState>, "TsfIpcFastState must be standard layout");
static_assert(std::is_trivially_copyable_v<TsfIpcRequest>, "TsfIpcRequest must be trivially copyable");
static_assert(std::is_trivially_copyable_v<TsfIpcResponse>, "TsfIpcResponse must be trivially copyable");
static_assert(sizeof(TsfIpcRequest) == 680, "TsfIpcRequest size must match across x86 and x64");
static_assert(sizeof(TsfIpcResponse) == 1576, "TsfIpcResponse size must match across x86 and x64");
static_assert(sizeof(TsfIpcSharedMemory) == 2328, "TsfIpcSharedMemory size must match across x86 and x64");
static_assert(sizeof(TsfIpcFastState) == 24, "TsfIpcFastState size must match across x86 and x64");
static_assert(offsetof(TsfIpcSharedMemory, req) == 56, "TsfIpcSharedMemory::req offset invariant");
static_assert(offsetof(TsfIpcSharedMemory, resp) == 736, "TsfIpcSharedMemory::resp offset invariant");

struct TsfIpcNames {
    std::wstring memory_name;
    std::wstring fast_memory_name;
    std::wstring mutex_name;
    std::wstring req_event_name;
    std::wstring resp_event_name;
    std::wstring pipe_name;

    static std::wstring default_user_session_suffix();
    static TsfIpcNames with_suffix(const std::wstring& suffix = std::wstring{});
};

/// Copies a null-terminated wide string into a fixed-size wchar_t buffer safely.
void tsf_copy_wstr(wchar_t* dst, size_t dst_cap, const wchar_t* src);

/// Clamps response string lengths to buffer bounds and ensures null-termination.
void sanitize_tsf_response(TsfIpcResponse& resp);

/// Client-side shared memory IPC (with AppContainer-reachable Named Pipe fallback) used inside lotuskey_tsf32/64.dll.
class TsfIpcClient {
public:
    explicit TsfIpcClient(
        const TsfIpcNames& names = TsfIpcNames::with_suffix(),
        uint32_t timeout_ms = kTsfIpcDefaultTimeoutMs
    );
    ~TsfIpcClient();

    TsfIpcClient(const TsfIpcClient&) = delete;
    TsfIpcClient& operator=(const TsfIpcClient&) = delete;

    void set_names(const TsfIpcNames& names);
    void set_timeout_ms(uint32_t timeout_ms) { timeout_ms_ = timeout_ms; }
    uint32_t timeout_ms() const { return timeout_ms_; }
    void set_force_pipe_mode(bool force_pipe);
    bool is_using_pipe() const { return use_pipe_; }

    bool is_server_alive() const;
    bool read_fast_state(uint32_t& out_use_ime, uint32_t& out_enabled, uint32_t& out_config_gen);
    void disconnect();

    bool send_request(const TsfIpcRequest& req, TsfIpcResponse& out_resp);

private:
    bool ensure_connected();

    TsfIpcNames names_;
    uint32_t timeout_ms_ = kTsfIpcDefaultTimeoutMs;
    uint32_t next_seq_ = 1u;
    bool use_pipe_ = false;
    bool force_pipe_mode_ = false;

    HANDLE map_handle_ = nullptr;
    TsfIpcSharedMemory* view_ = nullptr;
    HANDLE fast_map_handle_ = nullptr;
    const TsfIpcFastState* fast_view_ = nullptr;
    HANDLE mutex_handle_ = nullptr;
    HANDLE req_event_ = nullptr;
    HANDLE resp_event_ = nullptr;
    HANDLE pipe_handle_ = INVALID_HANDLE_VALUE;
    bool have_pipe_fast_state_ = false;
    uint32_t pipe_fast_use_ime_ = 1u;
    uint32_t pipe_fast_enabled_ = 1u;
    uint32_t pipe_fast_config_gen_ = 0u;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_TSF_IPC_H
