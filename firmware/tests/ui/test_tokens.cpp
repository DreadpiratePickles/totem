// Contract test for the luxe-tactical design tokens. Pins the type ramp, palette
// distinctness, semantic resolvers, and screen geometry. No LVGL.
#include <gtest/gtest.h>

#include "core/armory/signature.hpp"
#include "core/ui/tokens.hpp"

namespace t = totem::ui::tokens;
using totem::armory::Category;

TEST(Tokens, TypeRampStrictlyDescending) {
    EXPECT_GT(t::kTypeDisplay, t::kTypeTitle);
    EXPECT_GT(t::kTypeTitle, t::kTypeBody);
    EXPECT_GT(t::kTypeBody, t::kTypeLabel);
    EXPECT_GT(t::kTypeLabel, t::kTypeCaption);
}

TEST(Tokens, PaletteDistinctFromBackground) {
    EXPECT_EQ(t::kBg, 0u);
    for (uint32_t c : {t::kSurface, t::kTrack, t::kAccent, t::kWarn, t::kTextHi, t::kTextLo, t::kTextMut}) {
        EXPECT_NE(c, t::kBg);
    }
    EXPECT_NE(t::kTextHi, t::kTextLo);
    EXPECT_NE(t::kTextLo, t::kTextMut);
}

TEST(Tokens, SeverityResolver) {
    EXPECT_EQ(t::severityColor(t::Severity::Alert), t::kWarn);
    EXPECT_EQ(t::severityColor(t::Severity::Caution), t::kAccent);
    EXPECT_EQ(t::severityColor(t::Severity::Info), t::kAccent);
    EXPECT_EQ(t::severityColor(t::Severity::Neutral), t::kTextLo);
}

TEST(Tokens, CategoryResolver) {
    EXPECT_EQ(t::categoryColor(static_cast<int>(Category::Camera)), t::kWarn);
    EXPECT_EQ(t::categoryColor(static_cast<int>(Category::Bodycam)), t::kWarn);
    // A Tracker row means TrackerWatch saw a SEPARATED tracker that may be following the wearer --
    // a stalking threat that must get the alert glyph, not muted text.
    EXPECT_EQ(t::categoryColor(static_cast<int>(Category::Tracker)), t::kWarn);
    EXPECT_NE(t::categoryColor(static_cast<int>(Category::Unknown)), t::kWarn);
    EXPECT_EQ(t::categoryColor(static_cast<int>(Category::Drone)), t::kAccent);
    EXPECT_EQ(t::categoryColor(-1), t::kTextLo);
}

TEST(Tokens, ScreenGeometry) {
    EXPECT_EQ(t::kScreenW, 480);
    EXPECT_EQ(t::kScreenH, 480);
    EXPECT_EQ(t::kScreenW, t::kScreenH);
    // The content box corner has to sit inside the rounded bezel, not in the clipped corner.
    EXPECT_GT(t::kSafeInset, t::kCornerRadius * 29 / 100);
    EXPECT_LT(t::kSafeInset, t::kScreenW / 5);
    EXPECT_GT(t::kCornerRadius, t::kSafeInset);
}

TEST(Tokens, LegacyAliasesPreserved) {
    EXPECT_EQ(t::kSizeDisplay, t::kTypeDisplay);
    EXPECT_EQ(t::kSizeBody, t::kTypeBody);
    EXPECT_EQ(t::kSizeLabel, t::kTypeLabel);
    EXPECT_EQ(t::kSpaceUnit, 8);
}

TEST(Tokens, ShapeConstants) {
    EXPECT_GT(t::kRadiusCard, t::kRadiusChip);
    EXPECT_GT(t::kStrokeThick, t::kStrokeThin);
}
