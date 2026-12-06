#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace ghostcore::win32 {

enum class LogLevel {
    Info,
    Warn,
    Error,
};

// Rotating file logger (%APPDATA%\GhostCore\logs\ghostcore.log) with automatic
// redaction of API keys, DPAPI blobs, and private prompt fields, plus a Win32
// SetUnhandledExceptionFilter crash reporter.
class Logger final {
public:
    static void initialize();
    static void shutdown() noexcept;

    static void log(LogLevel level, std::string_view message);
    static void info(std::string_view message) { log(LogLevel::Info, message); }
    static void warn(std::string_view message) { log(LogLevel::Warn, message); }
    static void error(std::string_view message) { log(LogLevel::Error, message); }

    [[nodiscard]] static std::string redactSensitive(std::string_view input);
    [[nodiscard]] static std::filesystem::path defaultLogDirectory();
};

}  // namespace ghostcore::win32
