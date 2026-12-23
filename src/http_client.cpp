#include "http_client.h"

#include <windows.h>
#include <winhttp.h>

#include <cstdio>

namespace {

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    operator HINTERNET() const noexcept { return h; }
    explicit operator bool() const noexcept { return h != nullptr; }
};

std::wstring FormatWinHttpError(const wchar_t* stage, DWORD err) {
    switch (err) {
        case ERROR_WINHTTP_TIMEOUT:
            return std::wstring(stage) + L"超时";
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            return L"域名解析失败";
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return L"无法连接服务器";
        case ERROR_WINHTTP_SECURE_FAILURE:
            return L"HTTPS 连接失败";
        default: {
            wchar_t hex[32]{};
            std::swprintf(hex, ARRAYSIZE(hex), L"0x%08lX", static_cast<unsigned long>(err));
            return std::wstring(stage) + L"失败 (" + hex + L")";
        }
    }
}

bool IsProxyAutoDetectError(DWORD err) noexcept {
    return err == ERROR_WINHTTP_AUTODETECTION_FAILED ||
           err == ERROR_WINHTTP_AUTO_PROXY_SERVICE_ERROR ||
           err == ERROR_WINHTTP_BAD_AUTO_PROXY_SCRIPT ||
           err == ERROR_WINHTTP_UNABLE_TO_DOWNLOAD_SCRIPT;
}

bool HasHeader(const std::vector<std::pair<std::wstring, std::wstring>>& headers, const wchar_t* name) {
    for (const auto& [k, v] : headers) {
        (void)v;
        if (_wcsicmp(k.c_str(), name) == 0) return true;
    }
    return false;
}

HttpResponse HttpGetOnce(const std::wstring& url,
                         const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                         const std::atomic<bool>* cancel_flag,
                         bool enable_gzip,
                         DWORD access_type,
                         DWORD& out_winhttp_err) {
    out_winhttp_err = 0;
    HttpResponse resp;
    if (cancel_flag && cancel_flag->load()) {
        resp.error = L"已取消";
        return resp;
    }

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        resp.error = L"无效的 URL";
        return resp;
    }

    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo) {
        path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    if (path.empty()) path = L"/";
    const bool is_https = (uc.nScheme == INTERNET_SCHEME_HTTPS);

    WinHttpHandle session(WinHttpOpen(
        L"TaskbarWeather/1.0",
        access_type,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session) {
        out_winhttp_err = GetLastError();
        resp.error = FormatWinHttpError(L"初始化", out_winhttp_err);
        return resp;
    }

    WinHttpSetTimeouts(session, 8000, 8000, 8000, 15000);

    WinHttpHandle connect(WinHttpConnect(session, host.c_str(), uc.nPort, 0));
    if (!connect) {
        out_winhttp_err = GetLastError();
        resp.error = FormatWinHttpError(L"连接", out_winhttp_err);
        return resp;
    }

    DWORD flags = is_https ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(
        connect, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request) {
        out_winhttp_err = GetLastError();
        resp.error = FormatWinHttpError(L"创建请求", out_winhttp_err);
        return resp;
    }

    if (enable_gzip) {
        // Avoid WINHTTP_DECOMPRESSION_FLAG_ALL / DEFLATE which can abort with E_ABORT (0x80004004)
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_GZIP;
        WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
    }

    std::wstring header_block;
    for (const auto& [k, v] : headers) {
        header_block += k + L": " + v + L"\r\n";
    }
    if (!enable_gzip && !HasHeader(headers, L"Accept-Encoding")) {
        header_block += L"Accept-Encoding: identity\r\n";
    }
    if (!header_block.empty()) {
        WinHttpAddRequestHeaders(request, header_block.c_str(), static_cast<DWORD>(header_block.size()),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        out_winhttp_err = GetLastError();
        resp.error = FormatWinHttpError(L"发送", out_winhttp_err);
        return resp;
    }
    if (!WinHttpReceiveResponse(request, nullptr)) {
        out_winhttp_err = GetLastError();
        resp.error = FormatWinHttpError(L"响应", out_winhttp_err);
        return resp;
    }

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX)) {
        resp.status_code = status;
    }

    constexpr size_t kMaxResponseBytes = 2 * 1024 * 1024;
    char buf[16384];
    while (true) {
        if (cancel_flag && cancel_flag->load()) {
            resp.error = L"已取消";
            return resp;
        }
        DWORD read = 0;
        if (!WinHttpReadData(request, buf, sizeof(buf), &read)) {
            out_winhttp_err = GetLastError();
            resp.error = FormatWinHttpError(L"读取", out_winhttp_err);
            return resp;
        }
        if (read == 0) break;
        if (resp.body.size() + read > kMaxResponseBytes) {
            resp.error = L"响应过大";
            return resp;
        }
        resp.body.append(buf, read);
    }

    return resp;
}

} // namespace

HttpResponse HttpGet(const std::wstring& url,
                     const std::vector<std::pair<std::wstring, std::wstring>>& headers,
                     const std::atomic<bool>* cancel_flag,
                     bool enable_gzip) {
    DWORD err = 0;
    HttpResponse resp = HttpGetOnce(url, headers, cancel_flag, enable_gzip,
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, err);
    if (!resp.error.empty() && IsProxyAutoDetectError(err) &&
        !(cancel_flag && cancel_flag->load())) {
        resp = HttpGetOnce(url, headers, cancel_flag, enable_gzip,
                           WINHTTP_ACCESS_TYPE_NO_PROXY, err);
    }
    return resp;
}
