#include "ghostcore_ai/encoding.hpp"

namespace ghostcore_ai {

namespace {

constexpr char kBase64Table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void append_codepoint_utf16(std::u16string& out, std::uint32_t cp) {
    if (cp == '\r') {
        return;
    }
    if (cp <= 0xFFFFu) {
        if (cp >= 0xD800u && cp <= 0xDFFFu) {
            out.push_back(u'\uFFFD');
        } else {
            out.push_back(static_cast<char16_t>(cp));
        }
    } else if (cp <= 0x10FFFFu) {
        const std::uint32_t adjusted = cp - 0x10000u;
        out.push_back(static_cast<char16_t>(0xD800u + (adjusted >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00u + (adjusted & 0x3FFu)));
    } else {
        out.push_back(u'\uFFFD');
    }
}

}  // namespace

std::string base64_encode(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return {};
    }

    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);

    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const std::uint32_t triple =
            (static_cast<std::uint32_t>(bytes[i]) << 16) |
            (static_cast<std::uint32_t>(bytes[i + 1]) << 8) |
            static_cast<std::uint32_t>(bytes[i + 2]);

        out.push_back(kBase64Table[(triple >> 18) & 0x3Fu]);
        out.push_back(kBase64Table[(triple >> 12) & 0x3Fu]);
        out.push_back(kBase64Table[(triple >> 6) & 0x3Fu]);
        out.push_back(kBase64Table[triple & 0x3Fu]);
        i += 3;
    }

    const std::size_t remaining = bytes.size() - i;
    if (remaining == 1) {
        const std::uint32_t v = static_cast<std::uint32_t>(bytes[i]) << 16;
        out.push_back(kBase64Table[(v >> 18) & 0x3Fu]);
        out.push_back(kBase64Table[(v >> 12) & 0x3Fu]);
        out.push_back('=');
        out.push_back('=');
    } else if (remaining == 2) {
        const std::uint32_t v =
            (static_cast<std::uint32_t>(bytes[i]) << 16) |
            (static_cast<std::uint32_t>(bytes[i + 1]) << 8);
        out.push_back(kBase64Table[(v >> 18) & 0x3Fu]);
        out.push_back(kBase64Table[(v >> 12) & 0x3Fu]);
        out.push_back(kBase64Table[(v >> 6) & 0x3Fu]);
        out.push_back('=');
    }

    return out;
}

std::u16string normalize_utf8_to_utf16_for_typing(std::string_view utf8) {
    std::u16string out;
    out.reserve(utf8.size());

    std::size_t i = 0;
    const std::size_t n = utf8.size();

    while (i < n) {
        const auto b0 = static_cast<std::uint8_t>(utf8[i]);

        if (b0 < 0x80u) {
            append_codepoint_utf16(out, b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i + 1 >= n) {
                append_codepoint_utf16(out, 0xFFFDu);
                break;
            }
            const auto b1 = static_cast<std::uint8_t>(utf8[i + 1]);
            if ((b1 & 0xC0u) != 0x80u) {
                append_codepoint_utf16(out, 0xFFFDu);
                ++i;
                continue;
            }
            const std::uint32_t cp =
                ((static_cast<std::uint32_t>(b0 & 0x1Fu)) << 6) |
                static_cast<std::uint32_t>(b1 & 0x3Fu);
            append_codepoint_utf16(out, cp < 0x80u ? 0xFFFDu : cp);
            i += 2;
        } else if ((b0 & 0xF0u) == 0xE0u) {
            if (i + 2 >= n) {
                append_codepoint_utf16(out, 0xFFFDu);
                break;
            }
            const auto b1 = static_cast<std::uint8_t>(utf8[i + 1]);
            const auto b2 = static_cast<std::uint8_t>(utf8[i + 2]);
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
                append_codepoint_utf16(out, 0xFFFDu);
                ++i;
                continue;
            }
            const std::uint32_t cp =
                ((static_cast<std::uint32_t>(b0 & 0x0Fu)) << 12) |
                ((static_cast<std::uint32_t>(b1 & 0x3Fu)) << 6) |
                static_cast<std::uint32_t>(b2 & 0x3Fu);
            append_codepoint_utf16(out, cp < 0x800u ? 0xFFFDu : cp);
            i += 3;
        } else if ((b0 & 0xF8u) == 0xF0u) {
            if (i + 3 >= n) {
                append_codepoint_utf16(out, 0xFFFDu);
                break;
            }
            const auto b1 = static_cast<std::uint8_t>(utf8[i + 1]);
            const auto b2 = static_cast<std::uint8_t>(utf8[i + 2]);
            const auto b3 = static_cast<std::uint8_t>(utf8[i + 3]);
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
                append_codepoint_utf16(out, 0xFFFDu);
                ++i;
                continue;
            }
            const std::uint32_t cp =
                ((static_cast<std::uint32_t>(b0 & 0x07u)) << 18) |
                ((static_cast<std::uint32_t>(b1 & 0x3Fu)) << 12) |
                ((static_cast<std::uint32_t>(b2 & 0x3Fu)) << 6) |
                static_cast<std::uint32_t>(b3 & 0x3Fu);
            append_codepoint_utf16(out, (cp < 0x10000u || cp > 0x10FFFFu) ? 0xFFFDu : cp);
            i += 4;
        } else {
            append_codepoint_utf16(out, 0xFFFDu);
            ++i;
        }
    }

    return out;
}

}  // namespace ghostcore_ai
