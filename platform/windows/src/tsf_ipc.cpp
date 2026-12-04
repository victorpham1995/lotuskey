#include "tsf_ipc.h"

#include <cstring>

namespace lotus::win {

TsfIpcNames TsfIpcNames::with_suffix(const std::wstring& suffix) {
    TsfIpcNames n;
    n.memory_name = L"Local\\LotusKey_TsfIpcMem_v1" + suffix;
    n.mutex_name = L"Local\\LotusKey_TsfIpcMutex_v1" + suffix;
    n.req_event_name = L"Local\\LotusKey_TsfIpcReq_v1" + suffix;
    n.resp_event_name = L"Local\\LotusKey_TsfIpcResp_v1" + suffix;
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

TsfIpcClient::TsfIpcClient(const TsfIpcNames& names, uint32_t timeout_ms)
    : names_(names), timeout_ms_(timeout_ms) {}

TsfIpcClient::~TsfIpcClient() {
    disconnect();
}

void TsfIpcClient::set_names(const TsfIpcNames& names) {
    disconnect();
    names_ = names;
}

void TsfIpcClient::disconnect() {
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
    if (view_ && map_handle_ && mutex_handle_ && req_event_ && resp_event_) {
        if (view_->magic == kTsfIpcMagic &&
            view_->version == kTsfIpcVersion &&
            view_->server_alive != 0) {
            return true;
        }
        disconnect();
    }

    map_handle_ = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, names_.memory_name.c_str());
    if (!map_handle_) {
        disconnect();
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
        return false;
    }

    return true;
}

bool TsfIpcClient::is_server_alive() const {
    if (!view_) return false;
    return view_->magic == kTsfIpcMagic &&
           view_->version == kTsfIpcVersion &&
           view_->server_alive != 0;
}

bool TsfIpcClient::send_request(const TsfIpcRequest& req, TsfIpcResponse& out_resp) {
    out_resp = TsfIpcResponse{};

    if (!ensure_connected()) {
        return false;
    }

    DWORD wait_timeout = (timeout_ms_ > 0) ? timeout_ms_ : kTsfIpcDefaultTimeoutMs;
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

    uint32_t seq = next_seq_++;
    if (seq == 0) {
        seq = next_seq_++;
    }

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
        InterlockedExchange(&view_->slot_state, TSF_IPC_SLOT_TIMED_OUT);
    }

    ReleaseMutex(mutex_handle_);

    if (!ok && view_ && view_->server_alive == 0) {
        disconnect();
    }
    return ok;
}

} // namespace lotus::win
