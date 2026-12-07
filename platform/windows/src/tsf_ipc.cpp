#include "tsf_ipc.h"

#include <sddl.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace lotus::win {

std::wstring TsfIpcNames::default_user_session_suffix() {
    DWORD session_id = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session_id);

    uint64_t sid_hash = 0xcbf29ce484222325ULL;
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) && token) {
        DWORD needed = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
        if (needed > 0) {
            std::vector<uint8_t> buf(needed);
            if (GetTokenInformation(token, TokenUser, buf.data(), needed, &needed)) {
                const auto* tu = reinterpret_cast<const TOKEN_USER*>(buf.data());
                LPWSTR sid_w = nullptr;
                if (tu->User.Sid && ConvertSidToStringSidW(tu->User.Sid, &sid_w) && sid_w) {
                    for (const wchar_t* p = sid_w; *p != L'\0'; ++p) {
                        sid_hash ^= static_cast<uint64_t>(*p);
                        sid_hash *= 0x100000001b3ULL;
                    }
                    LocalFree(sid_w);
                }
            }
        }
        CloseHandle(token);
    }

    wchar_t buf[48]{};
    std::swprintf(
        buf,
        sizeof(buf) / sizeof(buf[0]),
        L"_s%lu_%016llx",
        static_cast<unsigned long>(session_id),
        static_cast<unsigned long long>(sid_hash)
    );
    return std::wstring(buf);
}

TsfIpcNames TsfIpcNames::with_suffix(const std::wstring& suffix) {
    const std::wstring eff = suffix.empty() ? default_user_session_suffix() : suffix;
    TsfIpcNames n;
    n.memory_name = L"Local\\LotusKey_TsfIpcMem_v1" + eff;
    n.fast_memory_name = L"Local\\LotusKey_TsfFast_v1" + eff;
    n.mutex_name = L"Local\\LotusKey_TsfIpcMutex_v1" + eff;
    n.req_event_name = L"Local\\LotusKey_TsfIpcReq_v1" + eff;
    n.resp_event_name = L"Local\\LotusKey_TsfIpcResp_v1" + eff;
    n.pipe_name = L"\\\\.\\pipe\\LotusKey_TsfIpc_v1" + eff;
    return n;
}

void tsf_copy_wstr(wchar_t* dst, size_t dst_cap, const wchar_t* src) {
    if (!dst || dst_cap == 0) return;
    if (!src) {
        dst[0] = L'\0';
        return;
    }
    size_t i = 0;
    while (i + 1 < dst_cap && src[i] != L'\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = L'\0';
}

void sanitize_tsf_response(TsfIpcResponse& resp) {
    constexpr uint32_t kMaxComposingChars = static_cast<uint32_t>((sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0])) - 1u);
    constexpr uint32_t kMaxCommitChars = static_cast<uint32_t>((sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0])) - 1u);
    if (resp.composing_len > kMaxComposingChars) {
        resp.composing_len = kMaxComposingChars;
    }
    resp.composing_utf16[resp.composing_len] = L'\0';
    resp.composing_utf16[kMaxComposingChars] = L'\0';

    if (resp.commit_len > kMaxCommitChars) {
        resp.commit_len = kMaxCommitChars;
    }
    resp.commit_utf16[resp.commit_len] = L'\0';
    resp.commit_utf16[kMaxCommitChars] = L'\0';

    if (resp.replace_before_chars > kMaxCommitChars) {
        resp.replace_before_chars = kMaxCommitChars;
    }
}

TsfIpcClient::TsfIpcClient(const TsfIpcNames& names, uint32_t timeout_ms)
    : names_(names),
      timeout_ms_(timeout_ms),
      next_seq_(((static_cast<uint32_t>(GetCurrentProcessId()) & 0xFFFFu) << 16) | 1u) {}

TsfIpcClient::~TsfIpcClient() {
    disconnect();
}

void TsfIpcClient::set_names(const TsfIpcNames& names) {
    disconnect();
    names_ = names;
}

void TsfIpcClient::set_force_pipe_mode(bool force_pipe) {
    force_pipe_mode_ = force_pipe;
    if (force_pipe_mode_) {
        disconnect();
        use_pipe_ = true;
    }
}

void TsfIpcClient::disconnect() {
    use_pipe_ = false;
    have_pipe_fast_state_ = false;
    if (pipe_handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(pipe_handle_);
        pipe_handle_ = INVALID_HANDLE_VALUE;
    }
    if (fast_view_) {
        UnmapViewOfFile(fast_view_);
        fast_view_ = nullptr;
    }
    if (fast_map_handle_) {
        CloseHandle(fast_map_handle_);
        fast_map_handle_ = nullptr;
    }
    if (view_) {
        UnmapViewOfFile(view_);
        view_ = nullptr;
    }
    if (map_handle_) {
        CloseHandle(map_handle_);
        map_handle_ = nullptr;
    }
    if (mutex_handle_) {
        CloseHandle(mutex_handle_);
        mutex_handle_ = nullptr;
    }
    if (req_event_) {
        CloseHandle(req_event_);
        req_event_ = nullptr;
    }
    if (resp_event_) {
        CloseHandle(resp_event_);
        resp_event_ = nullptr;
    }
}

bool TsfIpcClient::ensure_connected() {
    if (force_pipe_mode_) {
        use_pipe_ = !names_.pipe_name.empty();
        return use_pipe_;
    }

    if (view_ && map_handle_ && mutex_handle_ && req_event_ && resp_event_) {
        if (view_->magic == kTsfIpcMagic &&
            view_->version == kTsfIpcVersion &&
            view_->server_alive != 0) {
            use_pipe_ = false;
            return true;
        }
        disconnect();
    }

    map_handle_ = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, names_.memory_name.c_str());
    if (!map_handle_) {
        disconnect();
        if (!names_.pipe_name.empty() &&
            (WaitNamedPipeW(names_.pipe_name.c_str(), 1) || GetLastError() == ERROR_PIPE_BUSY)) {
            use_pipe_ = true;
            return true;
        }
        return false;
    }

    view_ = static_cast<TsfIpcSharedMemory*>(
        MapViewOfFile(map_handle_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(TsfIpcSharedMemory))
    );
    if (!view_) {
        disconnect();
        return false;
    }

    if (view_->magic != kTsfIpcMagic ||
        view_->version != kTsfIpcVersion ||
        view_->server_alive == 0) {
        disconnect();
        return false;
    }

    mutex_handle_ = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, names_.mutex_name.c_str());
    req_event_ = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, names_.req_event_name.c_str());
    resp_event_ = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, names_.resp_event_name.c_str());
    if (!mutex_handle_ || !req_event_ || !resp_event_) {
        disconnect();
        if (!names_.pipe_name.empty() &&
            (WaitNamedPipeW(names_.pipe_name.c_str(), 1) || GetLastError() == ERROR_PIPE_BUSY)) {
            use_pipe_ = true;
            return true;
        }
        return false;
    }

    use_pipe_ = false;
    return true;
}

bool TsfIpcClient::is_server_alive() const {
    if (use_pipe_) return !names_.pipe_name.empty();
    if (!view_) return false;
    return view_->magic == kTsfIpcMagic &&
           view_->version == kTsfIpcVersion &&
           view_->server_alive != 0;
}

bool TsfIpcClient::read_fast_state(uint32_t& out_use_ime, uint32_t& out_enabled, uint32_t& out_config_gen) {
    if (force_pipe_mode_ || use_pipe_) {
        if (have_pipe_fast_state_) {
            out_use_ime = pipe_fast_use_ime_;
            out_enabled = pipe_fast_enabled_;
            out_config_gen = pipe_fast_config_gen_;
            return true;
        }
        return false;
    }

    if (!fast_view_ && !names_.fast_memory_name.empty()) {
        fast_map_handle_ = OpenFileMappingW(FILE_MAP_READ, FALSE, names_.fast_memory_name.c_str());
        if (fast_map_handle_) {
            fast_view_ = static_cast<const TsfIpcFastState*>(
                MapViewOfFile(fast_map_handle_, FILE_MAP_READ, 0, 0, sizeof(TsfIpcFastState))
            );
            if (!fast_view_) {
                CloseHandle(fast_map_handle_);
                fast_map_handle_ = nullptr;
            }
        }
    }
    if (fast_view_) {
        if (fast_view_->magic == kTsfIpcMagic &&
            fast_view_->version == kTsfIpcVersion &&
            fast_view_->server_alive != 0) {
            out_use_ime = static_cast<uint32_t>(fast_view_->global_use_ime);
            out_enabled = static_cast<uint32_t>(fast_view_->global_enabled);
            out_config_gen = static_cast<uint32_t>(fast_view_->server_config_gen);
            return true;
        }
        UnmapViewOfFile(fast_view_);
        fast_view_ = nullptr;
        if (fast_map_handle_) {
            CloseHandle(fast_map_handle_);
            fast_map_handle_ = nullptr;
        }
    }

    if (!ensure_connected() || use_pipe_ || !view_) {
        return false;
    }
    out_use_ime = view_->global_use_ime;
    out_enabled = view_->global_enabled;
    out_config_gen = view_->server_config_gen;
    return view_->server_alive != 0;
}

bool TsfIpcClient::send_request(const TsfIpcRequest& req, TsfIpcResponse& out_resp) {
    out_resp = TsfIpcResponse{};

    if (!ensure_connected()) {
        return false;
    }

    DWORD wait_timeout = (timeout_ms_ > 0) ? timeout_ms_ : kTsfIpcDefaultTimeoutMs;

    if (use_pipe_) {
        auto open_persistent_pipe = [&]() -> bool {
            if (pipe_handle_ != INVALID_HANDLE_VALUE) return true;
            if (names_.pipe_name.empty()) return false;
            HANDLE h = CreateFileW(
                names_.pipe_name.c_str(),
                GENERIC_READ | GENERIC_WRITE,
                0,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr
            );
            if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY) {
                if (WaitNamedPipeW(names_.pipe_name.c_str(), wait_timeout)) {
                    h = CreateFileW(
                        names_.pipe_name.c_str(),
                        GENERIC_READ | GENERIC_WRITE,
                        0,
                        nullptr,
                        OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL,
                        nullptr
                    );
                }
            }
            if (h == INVALID_HANDLE_VALUE) return false;
            DWORD mode = PIPE_READMODE_MESSAGE;
            if (!SetNamedPipeHandleState(h, &mode, nullptr, nullptr)) {
                CloseHandle(h);
                return false;
            }
            pipe_handle_ = h;
            return true;
        };

        bool pipe_ok = false;
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (!open_persistent_pipe()) break;
            DWORD bytes_read = 0;
            BOOL ok_tx = TransactNamedPipe(
                pipe_handle_,
                const_cast<TsfIpcRequest*>(&req),
                static_cast<DWORD>(sizeof(req)),
                &out_resp,
                static_cast<DWORD>(sizeof(out_resp)),
                &bytes_read,
                nullptr
            );
            if (ok_tx && bytes_read == sizeof(out_resp)) {
                pipe_ok = true;
                break;
            }
            DWORD err = GetLastError();
            CloseHandle(pipe_handle_);
            pipe_handle_ = INVALID_HANDLE_VALUE;
            if (err != ERROR_BROKEN_PIPE && err != ERROR_PIPE_NOT_CONNECTED && err != ERROR_NO_DATA) {
                break;
            }
        }
        if (pipe_ok) {
            sanitize_tsf_response(out_resp);
            if (out_resp.server_config_gen != 0u) {
                pipe_fast_use_ime_ = (out_resp.server_flags & 1u) != 0u ? 1u : 0u;
                pipe_fast_enabled_ = (out_resp.server_flags & 2u) != 0u ? 1u : 0u;
                pipe_fast_config_gen_ = out_resp.server_config_gen;
                have_pipe_fast_state_ = true;
            }
            return true;
        }
        out_resp = TsfIpcResponse{};
        have_pipe_fast_state_ = false;
        if (!force_pipe_mode_) {
            use_pipe_ = false;
        }
        return false;
    }

    DWORD mwait = WaitForSingleObject(mutex_handle_, wait_timeout);
    if (mwait != WAIT_OBJECT_0 && mwait != WAIT_ABANDONED) {
        return false;
    }

    if (view_->magic != kTsfIpcMagic ||
        view_->version != kTsfIpcVersion ||
        view_->server_alive == 0) {
        ReleaseMutex(mutex_handle_);
        disconnect();
        return false;
    }

    // Wait briefly if a previously timed-out request is still finishing inside the server thread
    DWORD spin_start = GetTickCount();
    while (true) {
        LONG cur = InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_IDLE);
        if (cur != TSF_IPC_SLOT_PROCESSING && cur != TSF_IPC_SLOT_TIMED_OUT) {
            break;
        }
        if (GetTickCount() - spin_start >= wait_timeout) {
            ReleaseMutex(mutex_handle_);
            return false;
        }
        Sleep(1);
    }

    uint32_t low = (next_seq_ + 1u) & 0xFFFFu;
    if (low == 0u) low = 1u;
    next_seq_ = ((static_cast<uint32_t>(GetCurrentProcessId()) & 0xFFFFu) << 16) | low;
    uint32_t seq = next_seq_;

    InterlockedExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE);
    view_->seq_id = seq;
    view_->resp_seq_id = 0;
    view_->req = req;
    view_->resp = TsfIpcResponse{};
    ResetEvent(resp_event_);

    InterlockedExchange(&view_->slot_state, TSF_IPC_SLOT_REQ_PENDING);
    SetEvent(req_event_);

    DWORD rwait = WaitForSingleObject(resp_event_, wait_timeout);
    bool ok = false;
    if (rwait == WAIT_OBJECT_0) {
        LONG state = InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_RESP_READY);
        if (state == TSF_IPC_SLOT_RESP_READY && view_->resp_seq_id == seq) {
            out_resp = view_->resp;
            ok = true;
        }
    } else {
        if (InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_REQ_PENDING) != TSF_IPC_SLOT_REQ_PENDING) {
            InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_TIMED_OUT, TSF_IPC_SLOT_PROCESSING);
        }
    }

    ReleaseMutex(mutex_handle_);

    if (ok) {
        sanitize_tsf_response(out_resp);
    } else if (view_ && view_->server_alive == 0) {
        disconnect();
    }
    return ok;
}

} // namespace lotus::win
