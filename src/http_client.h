#pragma once

#include <atomic>
#include <string>
#include <utility>
#include <vector>

struct HttpResponse {
    unsigned long status_code = 0;
    std::string body;
    std::wstring error;

    bool ok() const noexcept { return error.empty() && status_code >= 200 && status_code < 300; }
};

HttpResponse HttpGet(const std::wstring& url,
                     const std::vector<std::pair<std::wstring, std::wstring>>& headers = {},
                     const std::atomic<bool>* cancel_flag = nullptr,
                     bool enable_gzip = false);
