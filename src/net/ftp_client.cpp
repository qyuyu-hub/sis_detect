#include "net/ftp_client.hpp"

#include "sis_eval/file_util.hpp"

#include <array>
#include <fstream>

#include <windows.h>
#include <wininet.h>

namespace sis_eval::net::detail {
namespace {

class WinInetHandle {
public:
    explicit WinInetHandle(HINTERNET handle) : handle_(handle) {}
    ~WinInetHandle() { if (handle_ != nullptr) InternetCloseHandle(handle_); }
    WinInetHandle(const WinInetHandle&) = delete;
    WinInetHandle& operator=(const WinInetHandle&) = delete;
    [[nodiscard]] HINTERNET get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }
private:
    HINTERNET handle_ = nullptr;
};

std::wstring to_wide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring output(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), output.data(), length);
    return output;
}

std::string windows_error(const std::string& prefix) {
    const DWORD code = GetLastError();
    return prefix + " (Windows error " + std::to_string(code) + ")";
}

}  // namespace

TransferResult transfer_ftp(const std::string& url, const std::filesystem::path* destination,
                            const config::SourceConfig& options) {
    TransferResult result;
    result.effective_url = url;
    result.status_code = 200;
    const std::wstring user_agent = to_wide(options.user_agent);
    WinInetHandle session(InternetOpenW(user_agent.c_str(), INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0));
    if (!session) {
        result.error = windows_error("InternetOpen failed");
        return result;
    }
    DWORD timeout = static_cast<DWORD>(options.request_timeout_sec * 1000);
    InternetSetOptionW(session.get(), INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
    InternetSetOptionW(session.get(), INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    WinInetHandle file(InternetOpenUrlW(session.get(), to_wide(url).c_str(), nullptr, 0,
                                        INTERNET_FLAG_RELOAD | INTERNET_FLAG_PASSIVE | INTERNET_FLAG_NO_CACHE_WRITE, 0));
    if (!file) {
        result.error = windows_error("FTP open failed for " + url);
        return result;
    }
    std::ofstream output;
    if (destination != nullptr) {
        io::ensure_directory(destination->parent_path());
        output.open(*destination, std::ios::binary | std::ios::trunc);
        if (!output) {
            result.error = "cannot open FTP destination file: " + io::path_to_utf8(*destination);
            return result;
        }
    }
    std::array<char, 64U * 1024U> buffer{};
    DWORD read = 0;
    while (InternetReadFile(file.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read) && read > 0) {
        result.bytes_transferred += read;
        if (destination != nullptr) {
            output.write(buffer.data(), read);
        } else {
            result.body.insert(result.body.end(), buffer.begin(), buffer.begin() + read);
        }
    }
    if (destination != nullptr) {
        output.close();
        if (!output) {
            result.error = "FTP write failed";
            return result;
        }
    }
    result.ok = true;
    return result;
}

}  // namespace sis_eval::net::detail

