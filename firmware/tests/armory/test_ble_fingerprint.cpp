#include <gtest/gtest.h>

#include "core/armory/ble_fingerprint.hpp"

using namespace totem::armory;

namespace {

// A device with a distinctive-but-stable advertising shape.
BleAdv device() {
    BleAdv a;
    a.addr = {0x40, 0x11, 0x22, 0x33, 0x44, 0x55};
    a.name = "Model-X";
    a.serviceUuids = {0x180F, 0xFE6B};
    a.companyId = 0x004C;
    a.mfrData = {0x12, 0xAA, 0xBB, 0xCC};
    a.serviceData = {ServiceData{0xFCB2, {0x01, 0x02}}};
    a.txPower = -8;
    a.phy = BlePhy::Le1M;
    a.addrType = BleAddrType::RandomResolvable;
    return a;
}

}  // namespace

TEST(BleFingerprint, SurvivesAddressRotationAndMfrContentChange) {
    BleAdv a = device();
    uint32_t fp = adStructureFingerprint(a);

    // A MAC rotation changes the address; same device, same shape -> same fingerprint.
    BleAdv rotated = a;
    rotated.addr = {0x7E, 0x99, 0x88, 0x77, 0x66, 0x55};
    EXPECT_EQ(adStructureFingerprint(rotated), fp);

    // Manufacturer-data CONTENT rotates too (its bytes carry the rotating id). Same length -> same
    // fingerprint; only its length is mixed, never its bytes.
    BleAdv newPayload = a;
    newPayload.mfrData = {0x12, 0x11, 0x22, 0x33};
    EXPECT_EQ(adStructureFingerprint(newPayload), fp);
}

TEST(BleFingerprint, ServiceUuidOrderDoesNotMatter) {
    BleAdv a = device();
    BleAdv reordered = a;
    reordered.serviceUuids = {0xFE6B, 0x180F};  // same set, different order
    EXPECT_EQ(adStructureFingerprint(reordered), adStructureFingerprint(a));
}

TEST(BleFingerprint, DistinctShapesDiffer) {
    uint32_t base = adStructureFingerprint(device());

    BleAdv diffName = device();
    diffName.name = "Model-Y";
    EXPECT_NE(adStructureFingerprint(diffName), base);

    BleAdv diffUuids = device();
    diffUuids.serviceUuids = {0x180F};
    EXPECT_NE(adStructureFingerprint(diffUuids), base);

    BleAdv diffCompany = device();
    diffCompany.companyId = 0x0059;
    EXPECT_NE(adStructureFingerprint(diffCompany), base);

    BleAdv diffMfrLen = device();
    diffMfrLen.mfrData = {0x12, 0xAA};  // different length
    EXPECT_NE(adStructureFingerprint(diffMfrLen), base);

    BleAdv noTxPower = device();
    noTxPower.txPower.reset();
    EXPECT_NE(adStructureFingerprint(noTxPower), base);
}

TEST(BleFingerprint, TagIsTildePlusEightLowerHex) {
    EXPECT_EQ(fingerprintTag(0xA1B2C3D4u), "~a1b2c3d4");
    EXPECT_EQ(fingerprintTag(0x0u), "~00000000");
    EXPECT_EQ(fingerprintTag(0xFFFFFFFFu), "~ffffffff");
}
