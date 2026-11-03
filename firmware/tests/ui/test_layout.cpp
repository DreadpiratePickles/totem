// LVGL-free layout-math tests: gridCells equal-width fit, barFillPx clamping.
#include <gtest/gtest.h>

#include "core/ui/layout.hpp"

using namespace totem::ui;

TEST(Layout, GridThreeCols) {
    auto c = gridCells(410, 16, 8, 3);
    ASSERT_EQ(c.size(), 3u);
    EXPECT_EQ(c[0].x, 16);
    EXPECT_EQ(c[0].w, c[1].w);
    EXPECT_EQ(c[1].w, c[2].w);
    for (size_t i = 0; i + 1 < c.size(); ++i) EXPECT_EQ(c[i + 1].x - c[i].x, c[0].w + 8);
    EXPECT_LE(c[2].x + c[2].w, 410 - 16);
}

TEST(Layout, GridTwoCols) {
    auto c = gridCells(410, 16, 8, 2);
    ASSERT_EQ(c.size(), 2u);
    EXPECT_EQ(c[0].w, c[1].w);
    EXPECT_EQ(c[0].x, 16);
    EXPECT_LE(c[1].x + c[1].w, 410 - 16);
}

TEST(Layout, GridZeroOrNegativeColsEmpty) {
    EXPECT_TRUE(gridCells(410, 16, 8, 0).empty());
    EXPECT_TRUE(gridCells(410, 16, 8, -2).empty());
}

TEST(Layout, GridDegenerateWidthNeverNegative) {
    auto c = gridCells(10, 16, 8, 3);
    ASSERT_EQ(c.size(), 3u);
    for (auto& cell : c) EXPECT_GE(cell.w, 0);
}

TEST(Layout, BarFill) {
    EXPECT_EQ(barFillPx(0, 100, 200), 0);
    EXPECT_EQ(barFillPx(50, 100, 200), 100);
    EXPECT_EQ(barFillPx(100, 100, 200), 200);
    EXPECT_EQ(barFillPx(150, 100, 200), 200);
}

TEST(Layout, BarFillSafe) {
    EXPECT_EQ(barFillPx(5, 0, 200), 0);
    EXPECT_EQ(barFillPx(5, 10, 0), 0);
    EXPECT_EQ(barFillPx(5, 10, -4), 0);
    EXPECT_EQ(barFillPx(1, 3, 100), 33);  // rounds to nearest
    EXPECT_EQ(barFillPx(2, 3, 100), 67);
}
