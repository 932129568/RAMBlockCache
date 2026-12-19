#include "driver_bridge_client.hpp"
#include <winhttp.h>
#include <mutex>
#include <vector>

namespace rbc {

namespace {
struct LoopbackSession {
    std::mutex mu;
    HINTERNET hSession = nullptr;
    HINTERNET hConnect = nullptr;

    ~LoopbackSession() {
        if (hConnect) WinHttpCloseHandle(hConnect);
        if (hSession) WinHttpCloseHandle(hSession);
    }

    HINTERNET EnsureConnect(uint32_t timeoutMs) {
        if (!hSession) {
            hSession = WinHttpOpen(L"RAMBlockCacheHost/11.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        }
        if (!hSession) return nullptr;
        WinHttpSetTimeouts(hSession, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
        if (!hConnect) {
            hConnect = WinHttpConnect(hSession, L"127.0.0.1", 5199, 0);
        }
        return hConnect;
    }
};

LoopbackSession& GetLoopbackSession() {
    static LoopbackSession s;
    return s;
}

std::string HttpGetLoopback(const wchar_t* path, uint32_t timeoutMs, DWORD* outStatus,
                            bool readBody = true) {
    if (outStatus) *outStatus = 0;
    auto& sess = GetLoopbackSession();
    std::lock_guard<std::mutex> lock(sess.mu);
    HINTERNET hConnect = sess.EnsureConnect(timeoutMs);
    if (!hConnect) return {};

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    std::string body;
    const BOOL reqOk = hRequest &&
        WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr);
    if (!reqOk && sess.hConnect) {
        WinHttpCloseHandle(sess.hConnect);
        sess.hConnect = nullptr;
    }
    if (reqOk) {
        DWORD statusCode = 0;
        DWORD size = sizeof(statusCode);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &size, WINHTTP_NO_HEADER_INDEX)) {
            if (outStatus) *outStatus = statusCode;
        }
        DWORD avail = 0;
        while (readBody && WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
            std::vector<char> chunk(avail);
            DWORD readBytes = 0;
            if (WinHttpReadData(hRequest, chunk.data(), avail, &readBytes) && readBytes > 0) {
                body.append(chunk.data(), readBytes);
            } else {
                break;
            }
        }
    }
    if (hRequest) WinHttpCloseHandle(hRequest);
    return body;
}
} // namespace

bool DriverBridgeClient::PingReady(uint32_t timeoutMs) {
    DWORD status = 0;
    HttpGetLoopback(L"/api/ready", timeoutMs, &status, false);
    if (status == 404) {
        HttpGetLoopback(L"/api/health", timeoutMs, &status, false);
    }
    return status == 200;
}

std::string DriverBridgeClient::GetStatusJson(uint32_t timeoutMs) {
    DWORD status = 0;
    std::string json = HttpGetLoopback(L"/api/status", timeoutMs, &status);
    if (status == 200 && !json.empty()) {
        return json;
    }
    return "{}";
}

} // namespace rbc
