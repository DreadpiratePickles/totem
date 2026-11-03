// LVGL-free formatter tests: formatBytes thresholds/rounding, rssiBars clamp/monotonic,
// truncateEllipsis char budget + empty/0 edges.
#include <gtest/gtest.h>

#include <string>

#include "core/ui/format.hpp"

using namespace totem::ui;

namespace {
const std::string kEllipsis = "\xE2\x80\xA6";  // U+2026, 3 UTF-8 bytes, ONE character
}

TEST(Format, BytesUnderKb) {
    EXPECT_EQ(formatBytes(0), "0 B");
    EXPECT_EQ(formatBytes(900), "900 B");
    EXPECT_EQ(formatBytes(1023), "1023 B");
}

TEST(Format, BytesKb) {
    EXPECT_EQ(formatBytes(1024), "1.0 KB");
    EXPECT_EQ(formatBytes(1536), "1.5 KB");
}

TEST(Format, BytesMb) {
    EXPECT_EQ(formatBytes(1536000), "1.5 MB");
    EXPECT_EQ(formatBytes(2u * 1024 * 1024), "2.0 MB");
    EXPECT_EQ(formatBytes(1024ull * 1024), "1.0 MB");
}

TEST(Format, BytesRoundingBoundaryPromotes) {
    // 1048575 B = 1023.999 KB would round to "1024.0 KB"; must promote to MB instead.
    EXPECT_EQ(formatBytes(1024ull * 1024 - 1), "1.0 MB");
}

TEST(Format, BytesHuge) {
    EXPECT_FALSE(formatBytes(~0ull).empty());
}

TEST(Format, RssiBarsEndpoints) {
    EXPECT_EQ(rssiBars(-100, 5), 0);
    EXPECT_EQ(rssiBars(-40, 5), 5);
}

TEST(Format, RssiBarsMidAndMonotonic) {
    int mid = rssiBars(-70, 5);
    EXPECT_GT(mid, 0);
    EXPECT_LT(mid, 5);
    int prev = -1;
    for (int r = -100; r <= -40; ++r) {
        int b = rssiBars(r, 5);
        EXPECT_GE(b, prev);
        prev = b;
    }
}

TEST(Format, RssiBarsClamp) {
    EXPECT_EQ(rssiBars(-120, 5), 0);
    EXPECT_EQ(rssiBars(0, 5), 5);
    EXPECT_EQ(rssiBars(-70, 0), 0);
    EXPECT_EQ(rssiBars(-70, -3), 0);
}

TEST(Format, TruncateNoChange) {
    EXPECT_EQ(truncateEllipsis("abc", 5), "abc");
    EXPECT_EQ(truncateEllipsis("abcde", 5), "abcde");
}

TEST(Format, TruncateAddsEllipsisWithinBudget) {
    // maxChars=4 -> 3 kept chars + 1 ellipsis char (4 characters total).
    std::string r = truncateEllipsis("abcdef", 4);
    EXPECT_EQ(r, "abc" + kEllipsis);
    ASSERT_GE(r.size(), kEllipsis.size());
    EXPECT_EQ(r.substr(r.size() - kEllipsis.size()), kEllipsis);
}

TEST(Format, TruncateEdges) {
    EXPECT_EQ(truncateEllipsis("", 3), "");
    EXPECT_EQ(truncateEllipsis("abc", 0), "");
    EXPECT_EQ(truncateEllipsis("", 0), "");
    EXPECT_EQ(truncateEllipsis("abcdef", 1), kEllipsis);
}
