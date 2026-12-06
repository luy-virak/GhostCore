#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ghostcore_ai {

// Standard RFC 4648 Base64 encoding in RAM (zero temp files).
[[nodiscard]] std::string base64_encode(std::span<const std::uint8_t> bytes);

// Decodes UTF-8 (including English, Chinese, Khmer, and supplementary emoji/planes)
// into normalized UTF-16 for clipboard-free simulated typing:
// - skips '\r' (normalizing CRLF -> LF)
// - preserves '\n' (replayed as VK_RETURN by the typer)
// - replaces invalid UTF-8 sequences with U+FFFD
[[nodiscard]] std::u16string normalize_utf8_to_utf16_for_typing(std::string_view utf8);

}  // namespace ghostcore_ai
