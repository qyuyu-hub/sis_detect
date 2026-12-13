#include "sis_eval/http_client.hpp"

#include "sis_eval/file_util.hpp"
#include "net/ftp_client.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <thread>

#include <windows.h>
#include <winhttp.h>
namespace sis_eval::net {
namespace {

class WinHttpHandle {
public:
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : handle_(handle) {}
    ~WinHttpHandle() { reset(); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    WinHttpHandle(WinHttpHandle&& other) noexcept : handle_(other.handle_) { other.handle_ = nullptr; }
    WinHttpHandle& operator=(WinHttpHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }
    [[nodiscard]] HINTERNET get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }
    void reset(HINTERNET handle = nullptr) {
        if (handle_ != nullptr) {
            WinHttpCloseHandle(handle_);
        }
        handle_ = handle;
    }
private:
    HINTERNET handle_ = nullptr;
};

std::wstring to_wide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        throw std::runtime_error("cannot convert UTF-8 text to UTF-16");
    }
    std::wstring output(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), output.data(), length);
    return output;
}

std::string to_utf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        throw std::runtime_error("cannot convert UTF-16 text to UTF-8");
    }
    std::string output(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), output.data(), length, nullptr, nullptr);
    return output;
}

std::string windows_error(const std::string& prefix) {
    const DWORD code = GetLastError();
    LPWSTR buffer = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                            FORMAT_MESSAGE_IGNORE_INSERTS,
                                        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string detail;
    if (length > 0 && buffer != nullptr) {
        detail = to_utf8(std::wstring(buffer, length));
        while (!detail.empty() && (detail.back() == '\r' || detail.back() == '\n')) {
            detail.pop_back();
        }
    }
    LocalFree(buffer);
    return prefix + " (Windows error " + std::to_string(code) + (detail.empty() ? ")" : ": " + detail + ")");
}

std::string query_header(HINTERNET request, DWORD query, const wchar_t* name = nullptr) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, query, name, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        return {};
    }
    std::wstring buffer(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(request, query, name, buffer.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    buffer.resize(size / sizeof(wchar_t));
    while (!buffer.empty() && buffer.back() == L'\0') {
        buffer.pop_back();
    }
    return to_utf8(buffer);
}

bool is_redirect(long status) {
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

std::string origin_of(const std::string& url) {
    const auto scheme_end = url.find("://");
    if (scheme_end == std::string::npos) {
        return {};
    }
    const auto path_begin = url.find_first_of("/?#", scheme_end + 3);
    return path_begin == std::string::npos ? url : url.substr(0, path_begin);
}

std::string percent_decode(std::string text) {
    std::string output;
    output.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            auto hex = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const int high = hex(text[i + 1]);
            const int low = hex(text[i + 2]);
            if (high >= 0 && low >= 0) {
                output.push_back(static_cast<char>(high * 16 + low));
                i += 2;
                continue;
            }
        }
        output.push_back(text[i]);
    }
    return output;
}

std::filesystem::path file_url_to_path(const std::string& url) {
    std::string value = url.substr(5);
    if (value.starts_with("//")) {
        value.erase(0, 2);
    }
    if (value.size() >= 3 && value[0] == '/' && std::isalpha(static_cast<unsigned char>(value[1])) && value[2] == ':') {
        value.erase(0, 1);
    }
    const std::string decoded = percent_decode(value);
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(decoded.data()), decoded.size()));
}

TransferResult transfer_file(const std::string& url, const std::filesystem::path* destination) {
    TransferResult result;
    result.effective_url = url;
    result.status_code = 200;
    try {
        const auto path = file_url_to_path(url);
        if (destination != nullptr) {
            io::ensure_directory(destination->parent_path());
            std::error_code error;
            std::filesystem::copy_file(path, *destination, std::filesystem::copy_options::overwrite_existing, error);
            if (error) {
                throw std::runtime_error("cannot copy local test source: " + error.message());
            }
            result.bytes_transferred = io::file_size(*destination);
        } else {
            result.body = io::read_binary(path);
            result.bytes_transferred = result.body.size();
        }
        result.ok = true;
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

TransferResult perform_winhttp_once(const std::string& url, const std::string& method, const std::string& body,
                                    const std::filesystem::path* destination, const config::SourceConfig& options) {
    TransferResult result;
    result.effective_url = url;
    const std::wstring wide_url = to_wide(url);
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwSchemeLength = static_cast<DWORD>(-1);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide_url.c_str(), static_cast<DWORD>(wide_url.size()), 0, &components)) {
        result.error = windows_error("invalid URL " + url);
        return result;
    }
    const std::wstring host(components.lpszHostName, components.dwHostNameLength);
    std::wstring target(components.lpszUrlPath, components.dwUrlPathLength);
    if (target.empty()) {
        target = L"/";
    }
    if (components.dwExtraInfoLength > 0) {
        target.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }
    const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring user_agent = to_wide(options.user_agent);
    WinHttpHandle session(WinHttpOpen(user_agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        result.error = windows_error("WinHttpOpen failed");
        return result;
    }
    DWORD timeout = static_cast<DWORD>(options.request_timeout_sec * 1000);
    WinHttpSetTimeouts(session.get(), timeout, timeout, timeout, timeout);
    WinHttpHandle connection(WinHttpConnect(session.get(), host.c_str(), components.nPort, 0));
    if (!connection) {
        result.error = windows_error("WinHttpConnect failed for host " + to_utf8(host));
        return result;
    }
    const std::wstring wide_method = to_wide(method);
    WinHttpHandle request(WinHttpOpenRequest(connection.get(), wide_method.c_str(), target.c_str(), nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request) {
        result.error = windows_error("WinHttpOpenRequest failed");
        return result;
    }
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));
    if (secure && !options.verify_tls) {
        DWORD security_flags = 0;
        DWORD size = sizeof(security_flags);
        if (WinHttpQueryOption(request.get(), WINHTTP_OPTION_SECURITY_FLAGS, &security_flags, &size)) {
            security_flags |= SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                              SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
            WinHttpSetOption(request.get(), WINHTTP_OPTION_SECURITY_FLAGS, &security_flags, sizeof(security_flags));
        }
    }
    std::wstring headers;
    if (method == "POST") {
        headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
    }
    const DWORD body_size = static_cast<DWORD>(body.size());
    if (!WinHttpSendRequest(request.get(), headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headers.empty() ? 0 : static_cast<DWORD>(headers.size()),
                            body.empty() ? nullptr : const_cast<char*>(body.data()), body_size, body_size, 0)) {
        result.error = windows_error("WinHttpSendRequest failed for " + url);
        return result;
    }
    if (!WinHttpReceiveResponse(request.get(), nullptr)) {
        result.error = windows_error("WinHttpReceiveResponse failed for " + url);
        return result;
    }
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX)) {
        result.error = windows_error("WinHttpQueryHeaders status failed");
        return result;
    }
    result.status_code = static_cast<long>(status);
    result.content_type = query_header(request.get(), WINHTTP_QUERY_CONTENT_TYPE);
    result.content_disposition = query_header(request.get(), WINHTTP_QUERY_CUSTOM, L"Content-Disposition");
    const std::string location = query_header(request.get(), WINHTTP_QUERY_LOCATION);
    if (is_redirect(result.status_code) && !location.empty()) {
        result.effective_url = HttpClient::resolve_url(url, location);
        result.ok = true;
        return result;
    }
    if (result.status_code < 200 || result.status_code >= 300) {
        result.error = "HTTP status " + std::to_string(result.status_code) + " for " + url;
        return result;
    }
    std::ofstream output;
    if (destination != nullptr) {
        io::ensure_directory(destination->parent_path());
        output.open(*destination, std::ios::binary | std::ios::trunc);
        if (!output) {
            result.error = "cannot open destination file: " + io::path_to_utf8(*destination);
            return result;
        }
    }
    std::array<std::uint8_t, 64U * 1024U> buffer{};
    DWORD available = 0;
    while (WinHttpQueryDataAvailable(request.get(), &available) && available > 0) {
        const DWORD to_read = std::min<DWORD>(available, static_cast<DWORD>(buffer.size()));
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), to_read, &read)) {
            result.error = windows_error("WinHttpReadData failed for " + url);
            return result;
        }
        if (read == 0) {
            break;
        }
        result.bytes_transferred += read;
        if (destination != nullptr) {
            output.write(reinterpret_cast<const char*>(buffer.data()), read);
        } else {
            result.body.insert(result.body.end(), buffer.begin(), buffer.begin() + read);
        }
    }
    if (destination != nullptr) {
        output.close();
        if (!output) {
            result.error = "destination write failed: " + io::path_to_utf8(*destination);
            return result;
        }
    }
    result.ok = true;
    return result;
}

}  // namespace

HttpClient::HttpClient(const config::SourceConfig& options) : options_(options) {}

std::string HttpClient::url_scheme(const std::string& url) {
    const auto separator = url.find("://");
    if (separator != std::string::npos) {
        std::string scheme = url.substr(0, separator);
        std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return scheme;
    }
    if (url.starts_with("file:")) {
        return "file";
    }
    return {};
}

bool HttpClient::protocol_allowed(const std::string& url) const {
    const std::string scheme = url_scheme(url);
    return std::any_of(options_.allowed_protocols.begin(), options_.allowed_protocols.end(),
                       [&](const std::string& allowed) {
                           std::string lower_allowed = allowed;
                           std::transform(lower_allowed.begin(), lower_allowed.end(), lower_allowed.begin(),
                                          [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                           return scheme == lower_allowed;
                       });
}

std::string HttpClient::resolve_url(const std::string& base, const std::string& reference) {
    if (!url_scheme(reference).empty()) {
        return reference;
    }
    if (reference.starts_with("//")) {
        const auto separator = base.find("://");
        return separator == std::string::npos ? reference : base.substr(0, separator + 1) + reference;
    }
    const std::string origin = origin_of(base);
    if (!origin.empty() && reference.starts_with("/")) {
        return origin + reference;
    }
    const auto query = base.find_first_of("?#");
    const std::string without_query = query == std::string::npos ? base : base.substr(0, query);
    const auto slash = without_query.find_last_of('/');
    const std::string directory = slash == std::string::npos ? without_query + "/" : without_query.substr(0, slash + 1);
    return directory + reference;
}

TransferResult HttpClient::transfer_once(const std::string& url, const std::string& method, const std::string& body,
                                         const std::filesystem::path* destination) const {
    if (!protocol_allowed(url)) {
        TransferResult result;
        result.error = "protocol not allowed for URL: " + url;
        return result;
    }
    const std::string scheme = url_scheme(url);
    if (scheme == "http" || scheme == "https") {
        return perform_winhttp_once(url, method, body, destination, options_);
    }
    if (scheme == "ftp") {
        return detail::transfer_ftp(url, destination, options_);
    }
    if (scheme == "file") {
        return transfer_file(url, destination);
    }
    TransferResult result;
    result.error = "unsupported URL scheme: " + scheme;
    return result;
}

TransferResult HttpClient::transfer(const std::string& initial_url, const std::string& method, const std::string& body,
                                    const std::filesystem::path* destination) const {
    TransferResult final_result;
    for (int attempt = 1; attempt <= options_.retries + 1; ++attempt) {
        std::string current_url = initial_url;
        std::string current_method = method;
        std::string current_body = body;
        bool chain_ok = false;
        std::string chain_error;
        for (int redirects = 0; redirects < options_.max_redirects; ++redirects) {
            if (destination != nullptr) {
                std::error_code error;
                std::filesystem::remove(*destination, error);
            }
            TransferResult result = transfer_once(current_url, current_method, current_body, destination);
            result.attempts = attempt;
            if (!result.ok) {
                chain_error = result.error;
                break;
            }
            if (is_redirect(result.status_code) && result.effective_url != current_url) {
                current_url = result.effective_url;
                if (result.status_code == 301 || result.status_code == 302 || result.status_code == 303) {
                    current_method = "GET";
                    current_body.clear();
                }
                continue;
            }
            chain_ok = true;
            final_result = std::move(result);
            final_result.attempts = attempt;
            break;
        }
        if (chain_ok) {
            return final_result;
        }
        if (chain_error.empty()) {
            chain_error = "too many redirects for " + initial_url;
        }
        final_result = TransferResult{};
        final_result.error = chain_error;
        final_result.attempts = attempt;
        if (attempt <= options_.retries) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300 * attempt));
        }
    }
    if (destination != nullptr) {
        std::error_code error;
        std::filesystem::remove(*destination, error);
    }
    return final_result;
}

TransferResult HttpClient::get(const std::string& url) const {
    return transfer(url, "GET", {}, nullptr);
}

TransferResult HttpClient::post_json(const std::string& url, const std::string& body) const {
    return transfer(url, "POST", body, nullptr);
}

TransferResult HttpClient::download_to_file(const std::string& url, const std::filesystem::path& destination) const {
    return transfer(url, "GET", {}, &destination);
}

}  // namespace sis_eval::net




