#include "ghostcore_ai/encoding.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

TEST_CASE("base64_encode matches RFC 4648 test vectors", "[encoding]") {
    auto encodeStr = [](std::string_view s) {
        std::vector<std::uint8_t> bytes(s.begin(), s.end());
        return ghostcore_ai::base64_encode(bytes);
    };

    REQUIRE(encodeStr("") == "");
    REQUIRE(encodeStr("f") == "Zg==");
    REQUIRE(encodeStr("fo") == "Zm8=");
    REQUIRE(encodeStr("foo") == "Zm9v");
    REQUIRE(encodeStr("foob") == "Zm9vYg==");
    REQUIRE(encodeStr("fooba") == "Zm9vYmE=");
    REQUIRE(encodeStr("foobar") == "Zm9vYmFy");

    // Binary JPEG header bytes (FF D8 FF E0)
    const std::vector<std::uint8_t> jpegMagic = {0xFF, 0xD8, 0xFF, 0xE0};
    REQUIRE(ghostcore_ai::base64_encode(jpegMagic) == "/9j/4A==");
}

TEST_CASE("normalize_utf8_to_utf16_for_typing handles CRLF, English, Chinese, Khmer, and emoji", "[encoding]") {
    // CRLF normalization: strips '\r', keeps '\n'
    const std::u16string lines =
        ghostcore_ai::normalize_utf8_to_utf16_for_typing("Line1\r\nLine2\rLine3\n");
    REQUIRE(lines == u"Line1\nLine2Line3\n");

    // English + Chinese ("你好") + Khmer ("សួស្តី") + supplementary emoji (U+1F47B ghost)
    const std::string mixedUtf8 =
        "Hi \xE4\xBD\xA0\xE5\xA5\xBD "
        "\xE1\x9E\x9F\xE1\x9E\xBD\xE1\x9E\x9F\xE1\x9F\x92\xE1\x9E\x8F\xE1\x9E\xB8 "
        "\xF0\x9F\x91\xBB";

    const std::u16string mixedUtf16 =
        ghostcore_ai::normalize_utf8_to_utf16_for_typing(mixedUtf8);

    const std::u16string expected = {
        u'H', u'i', u' ',
        static_cast<char16_t>(0x4F60), static_cast<char16_t>(0x597D), u' ',
        static_cast<char16_t>(0x179F), static_cast<char16_t>(0x17BD),
        static_cast<char16_t>(0x179F), static_cast<char16_t>(0x17D2),
        static_cast<char16_t>(0x178F), static_cast<char16_t>(0x17B8), u' ',
        static_cast<char16_t>(0xD83D), static_cast<char16_t>(0xDC7B),
    };

    REQUIRE(mixedUtf16 == expected);
}
