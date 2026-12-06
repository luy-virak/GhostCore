#include "core/logger.hpp"

#include <Windows.h>
#include <ShlObj.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <regex>

namespace ghostcore::win32 {

namespace {

constexpr std::uintmax_t kMaxLogBytes = 2u * 1024u * 1024u;  // 2 MB
constexpr int kMaxRotations = 3;

std::mutex g_logMutex;
std::filesystem::path g_logDir;
std::filesystem::path g_logFile;
bool g_initialized = false;

std::string currentUtcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_s(&utc, &tt);
    char buf[32]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "%04d-%02d-%02dT%02d:%02d:%02dZ",
        utc.tm_year + 1900,
        utc.tm_mon + 1,
        utc.tm_mday,
        utc.tm_hour,
        utc.tm_min,
        utc.tm_sec);
    return buf;
}

const char* levelName(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
    }
    return "INFO";
}

void rotateIfNeededLocked() {
    std::error_code ec;
    if (!std::filesystem::exists(g_logFile, ec)) {
        return;
    }
    if (std::filesystem::file_size(g_logFile, ec) < kMaxLogBytes || ec) {
        return;
    }

    for (int i = kMaxRotations; i >= 1; --i) {
        const auto dst = g_logFile.string() + "." + std::to_string(i);
        const auto src =
            (i == 1) ? g_logFile.string() : (g_logFile.string() + "." + std::to_string(i - 1));
        if (std::filesystem::exists(src, ec)) {
            std::filesystem::remove(dst, ec);
            std::filesystem::rename(src, dst, ec);
        }
    }
}

LONG WINAPI unhandledExceptionHandler(EXCEPTION_POINTERS* info) {
    if (g_logDir.empty()) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    const auto crashPath = g_logDir / ("crash-" + std::to_string(secs) + ".log");

    std::ofstream out(crashPath, std::ios::binary | std::ios::trunc);
    if (out) {
        out << "GhostCore Fatal Crash Report\n";
        out << "Timestamp: " << currentUtcTimestamp() << "\n";
        out << "ThreadId: " << GetCurrentThreadId() << "\n";
        if (info != nullptr && info->ExceptionRecord != nullptr) {
            char line[128]{};
            std::snprintf(
                line,
                sizeof(line),
                "ExceptionCode: 0x%08lX\nExceptionAddress: 0x%p\n",
                info->ExceptionRecord->ExceptionCode,
                info->ExceptionRecord->ExceptionAddress);
            out << line;
        }
        out.flush();
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

std::filesystem::path Logger::defaultLogDirectory() {
    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) &&
        appDataPath != nullptr) {
        const std::filesystem::path dir =
            std::filesystem::path(appDataPath) / L"GhostCore" / L"logs";
        CoTaskMemFree(appDataPath);
        return dir;
    }
    return std::filesystem::current_path() / L"logs";
}

void Logger::initialize() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_initialized) {
        return;
    }

    g_logDir = defaultLogDirectory();
    std::error_code ec;
    std::filesystem::create_directories(g_logDir, ec);
    g_logFile = g_logDir / L"ghostcore.log";
    g_initialized = true;

    SetUnhandledExceptionFilter(&unhandledExceptionHandler);
}

void Logger::shutdown() noexcept {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_initialized = false;
}

std::string Logger::redactSensitive(std::string_view input) {
    std::string out(input);

    // Redact Bearer tokens, OpenAI/Anthropic/Google API key prefixes, DPAPI blobs, and prompts.
    static const std::regex kBearerRe(R"(Bearer\s+[A-Za-z0-9_\-\.=]+)", std::regex::icase);
    static const std::regex kKeyPrefixRe(R"(\b(sk-|AIza|gsk_|or-)[A-Za-z0-9_\-]{8,})");
    static const std::regex kJsonSecretRe(
        R"re("(api_key|api_key_dpapi|prompt|lastQuickPrompt)"\s*:\s*"[^"]*")re",
        std::regex::icase);

    out = std::regex_replace(out, kBearerRe, "Bearer [REDACTED]");
    out = std::regex_replace(out, kKeyPrefixRe, "$1[REDACTED]");
    out = std::regex_replace(out, kJsonSecretRe, "\"$1\":\"[REDACTED]\"");
    return out;
}

void Logger::log(LogLevel level, std::string_view message) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_initialized) {
        return;
    }

    rotateIfNeededLocked();

    const std::string safeMessage = redactSensitive(message);
    std::ofstream file(g_logFile, std::ios::binary | std::ios::app);
    if (!file) {
        return;
    }
    file << "[" << currentUtcTimestamp() << "] [" << levelName(level) << "] " << safeMessage
         << "\n";
}

}  // namespace ghostcore::win32
