#include <gtest/gtest.h>

#include <cmath>

#include "core/wellness/thermal_strain.hpp"

using namespace totem::wellness;

// GOLDEN: HR 60,80,100,120,140,160 fed once each through the pinned ECTemp recurrence
// (a=-4.5714 b=384.4286 c=-7887.1, gamma=0.000484, sigma2=18.88^2, CT0=37.0, v0=0.02 -- the de Korte
// et al. 2022 validated init; the higher starting variance lets the filter adapt to the rising HR
// instead of over-trusting its prior). Core temperature here is an ESTIMATE, not a measurement.
static constexpr double kGoldenCt = 37.31288;

TEST(ThermalStrain, EkfDeterministicGolden) {
    ThermalStrain t;
    for (int hr : {60, 80, 100, 120, 140, 160}) t.updateHr(hr);
    const double ct = t.coreTempC();
    EXPECT_TRUE(std::isfinite(ct));
    EXPECT_NEAR(ct, kGoldenCt, 0.01);
    EXPECT_GE(ct, 36.5);
    EXPECT_LE(ct, 40.0);

    // Determinism: a second instance fed the same input lands on the identical value.
    ThermalStrain u;
    for (int hr : {60, 80, 100, 120, 140, 160}) u.updateHr(hr);
    EXPECT_EQ(u.coreTempC(), ct);
}

TEST(ThermalStrain, InitialStateIsNominal) {
    ThermalStrain t;
    EXPECT_DOUBLE_EQ(t.coreTempC(), ThermalStrain::kInitCt);  // 37.0 (de Korte 2022 init)
    EXPECT_NEAR(t.psi(), 0.0, 0.2);
}

TEST(ThermalStrain, SteadyRestingStaysNominal) {
    // The pinned observation model maps HR 60 to about 36.6 C and HR 83 to about 37.1 C, so a
    // steady 60 bpm settles near 36.61 C. Documented band for 60 bpm: [36.5, 37.6].
    ThermalStrain t;
    for (int i = 0; i < 200; ++i) t.updateHr(60);
    EXPECT_TRUE(std::isfinite(t.coreTempC()));
    EXPECT_GE(t.coreTempC(), 36.5);
    EXPECT_LE(t.coreTempC(), 37.6);

    // At the HR the model associates with 37.1 C the estimate holds near 37.1 (band [36.8, 37.6]).
    ThermalStrain n;
    for (int i = 0; i < 200; ++i) n.updateHr(83);
    EXPECT_GE(n.coreTempC(), 36.8);
    EXPECT_LE(n.coreTempC(), 37.6);
}

TEST(ThermalStrain, PsiClampsAndRests) {
    // Hot series: CT and HR both high -> PSI stays within [0, 10].
    ThermalStrain hot;
    for (int i = 0; i < 300; ++i) hot.updateHr(190);
    EXPECT_TRUE(std::isfinite(hot.psi()));
    EXPECT_GE(hot.psi(), 0.0);
    EXPECT_LE(hot.psi(), 10.0);

    // Resting: CT about 37.1 and HR equal to HR0 -> PSI about 0.
    ThermalStrain rest;
    rest.setBaselines(37.1, 60);
    rest.updateHr(60);
    EXPECT_NEAR(rest.psi(), 0.0, 0.2);
}

TEST(ThermalStrain, PsiFormulaMatchesMoran) {
    // CT0 = 37.0, HR0 = 60, one update at HR 120 from the 37.1 init state.
    ThermalStrain t;
    t.setBaselines(37.0, 60);
    t.updateHr(120);
    const double expected =
        5.0 * (t.coreTempC() - 37.0) / (39.5 - 37.0) + 5.0 * (120 - 60) / (180.0 - 60.0);
    EXPECT_NEAR(t.psi(), expected, 1e-9);
}

TEST(ThermalStrain, PsiClampsToTen) {
    ThermalStrain t;
    t.setBaselines(37.1, 60);
    for (int i = 0; i < 400; ++i) t.updateHr(250);
    EXPECT_DOUBLE_EQ(t.psi(), 10.0);
}

TEST(ThermalStrain, DegenerateBaselinesNeverNanOrInf) {
    ThermalStrain t;
    t.setBaselines(39.5, 180);  // both denominators zero
    t.updateHr(150);
    EXPECT_TRUE(std::isfinite(t.psi()));
    EXPECT_GE(t.psi(), 0.0);
    EXPECT_LE(t.psi(), 10.0);

    t.setBaselines(45.0, 200);  // both denominators negative
    EXPECT_TRUE(std::isfinite(t.psi()));
    EXPECT_GE(t.psi(), 0.0);
    EXPECT_LE(t.psi(), 10.0);

    t.setBaselines(std::nan(""), -5);
    EXPECT_TRUE(std::isfinite(t.psi()));
    EXPECT_GE(t.psi(), 0.0);
    EXPECT_LE(t.psi(), 10.0);
}

TEST(ThermalStrain, ExtremeHrStaysFinite) {
    ThermalStrain t;
    for (int hr : {0, -100, 1000000, 255, 0, 2000000000}) t.updateHr(hr);
    EXPECT_TRUE(std::isfinite(t.coreTempC()));
    EXPECT_TRUE(std::isfinite(t.psi()));
}
