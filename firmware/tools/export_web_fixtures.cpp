// Golden-vector exporter for the TOTEM web companion (R8a).
//
// Writes the canonical byte fixtures the companion's codec tests consume, straight from the
// firmware's own encoders, so parity is mechanical: if a firmware format changes, re-running this
// regenerates the fixture and the companion test that reads it breaks. NOT part of the normal
// build/test; built on demand via the `export_web_fixtures` target and run with an output dir:
//
//     cmake --build build --target export_web_fixtures
//     ./build/export_web_fixtures ../web/fixtures
//
// Outputs (into <outdir>):
//   sealed_log.tsl1.bin   SealedLog::exportSignedBlob (TSL1 envelope)
//   ble.pcap              classic pcap, linktype 256 (BLE LL PHDR)
//   wifi.pcap             classic pcap, linktype 127 (radiotap)
//   manifest.json         the known inputs/keys/expected values the tests assert against

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "core/capture/pcap_writer.hpp"
#include "core/crypto/primitives.hpp"
#include "core/security/real_sealer.hpp"
#include "core/security/sealed_log.hpp"
#include "core/ui/layout.hpp"

namespace {

using totem::crypto::Key32;

std::string toHex(const uint8_t* p, size_t n) {
    static const char* kHex = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.push_back(kHex[p[i] >> 4]);
        s.push_back(kHex[p[i] & 0xF]);
    }
    return s;
}
template <size_t N>
std::string toHex(const std::array<uint8_t, N>& a) { return toHex(a.data(), N); }
std::string toHex(const std::vector<uint8_t>& v) { return toHex(v.data(), v.size()); }

void writeFile(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::vector<uint8_t> bytesOf(const std::string& s) { return {s.begin(), s.end()}; }

}  // namespace

int main(int argc, char** argv) {
    const std::string outDir = argc > 1 ? argv[1] : ".";

    // --- Known inputs (documented in the manifest; reproducible) ---
    Key32 ownerSk{};    // owner's X25519 secret (held only off-device / in the companion)
    for (int i = 0; i < 32; ++i) ownerSk[i] = static_cast<uint8_t>(0x11 + i);
    Key32 deviceSeed{};  // device's Ed25519 signing seed
    for (int i = 0; i < 32; ++i) deviceSeed[i] = static_cast<uint8_t>(0xA0 + i);
    Key32 sealerSeed{};  // RealSealer ephemeral-key DRBG seed (fixed for reproducibility)
    for (int i = 0; i < 32; ++i) sealerSeed[i] = static_cast<uint8_t>(i);

    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    const Key32 devicePub = totem::crypto::ed25519PublicKey(deviceSeed);

    const std::vector<std::string> plaintexts = {
        "totem sealed record 0", "second entry", "the third and final record"};

    // --- Sealed log ---
    totem::security::RealSealer sealer(sealerSeed);
    totem::security::SealedLog log(sealer, std::vector<uint8_t>(ownerPub.begin(), ownerPub.end()));
    for (const auto& p : plaintexts) log.append(bytesOf(p));
    const std::vector<uint8_t> tsl1 = log.exportSignedBlob(deviceSeed);
    writeFile(outDir + "/sealed_log.tsl1.bin", tsl1);

    // --- PCAPs (classic libpcap). Packet bytes are arbitrary-but-fixed; the test checks framing. ---
    struct Pkt { uint64_t t_us; std::vector<uint8_t> bytes; };
    const std::vector<Pkt> blePkts = {{1000, {0x01, 0x02, 0x03, 0x04}}, {2500000, {0xAA, 0xBB}}};
    const std::vector<Pkt> wifiPkts = {{42, {0xDE, 0xAD, 0xBE, 0xEF}}};

    totem::capture::PcapWriter ble(totem::capture::kLinktypeBleLlPhdr);
    for (const auto& p : blePkts) ble.append(p.t_us, p.bytes);
    writeFile(outDir + "/ble.pcap", ble.bytes());

    totem::capture::PcapWriter wifi(totem::capture::kLinktypeRadiotap);
    for (const auto& p : wifiPkts) wifi.append(p.t_us, p.bytes);
    writeFile(outDir + "/wifi.pcap", wifi.bytes());

    // --- Manifest ---
    std::string m;
    m += "{\n";
    m += "  \"note\": \"Golden vectors emitted by firmware/tools/export_web_fixtures.cpp. Regenerate with the export_web_fixtures target; do not hand-edit.\",\n";
    m += "  \"ownerSkHex\": \"" + toHex(ownerSk) + "\",\n";
    m += "  \"ownerPubHex\": \"" + toHex(ownerPub) + "\",\n";
    m += "  \"deviceSeedHex\": \"" + toHex(deviceSeed) + "\",\n";
    m += "  \"devicePubHex\": \"" + toHex(devicePub) + "\",\n";
    m += "  \"sealedLog\": {\n";
    m += "    \"file\": \"sealed_log.tsl1.bin\",\n";
    m += "    \"count\": " + std::to_string(plaintexts.size()) + ",\n";
    m += "    \"plaintexts\": [";
    for (size_t i = 0; i < plaintexts.size(); ++i) {
        m += (i ? ", " : "");
        m += "\"" + toHex(bytesOf(plaintexts[i])) + "\"";
    }
    m += "]\n  },\n";
    auto pcapEntry = [](const std::string& file, uint32_t lt, const std::vector<Pkt>& pk) {
        std::string s = "{ \"file\": \"" + file + "\", \"linktype\": " + std::to_string(lt) +
                        ", \"packets\": [";
        for (size_t i = 0; i < pk.size(); ++i) {
            s += (i ? ", " : "");
            s += "{ \"tsUs\": " + std::to_string(pk[i].t_us) + ", \"dataHex\": \"" + toHex(pk[i].bytes) + "\" }";
        }
        s += "] }";
        return s;
    };
    m += "  \"ble\": " + pcapEntry("ble.pcap", totem::capture::kLinktypeBleLlPhdr, blePkts) + ",\n";
    m += "  \"wifi\": " + pcapEntry("wifi.pcap", totem::capture::kLinktypeRadiotap, wifiPkts) + "\n";
    m += "}\n";
    writeFile(outDir + "/manifest.json", std::vector<uint8_t>(m.begin(), m.end()));

    // --- Layout golden coordinates (web companion face editor parity, R8b) ---
    struct GridCase { int screenW, margin, gap, cols; };
    const std::vector<GridCase> gridCases = {
        {410, 16, 8, 3}, {410, 16, 8, 2}, {410, 16, 8, 4}, {10, 16, 8, 3}, {410, 0, 0, 5}};
    struct BarCase { uint64_t value, max; int trackPx; };
    const std::vector<BarCase> barCases = {{0, 100, 200},  {50, 100, 200}, {100, 100, 200},
                                           {150, 100, 200}, {1, 3, 100},    {2, 3, 100},
                                           {5, 0, 200}};
    std::string L = "{\n  \"gridCells\": [\n";
    for (size_t i = 0; i < gridCases.size(); ++i) {
        const auto& g = gridCases[i];
        const auto cells = totem::ui::gridCells(g.screenW, g.margin, g.gap, g.cols);
        L += "    { \"screenW\": " + std::to_string(g.screenW) + ", \"margin\": " +
             std::to_string(g.margin) + ", \"gap\": " + std::to_string(g.gap) + ", \"cols\": " +
             std::to_string(g.cols) + ", \"cells\": [";
        for (size_t j = 0; j < cells.size(); ++j) {
            L += (j ? ", " : "");
            L += "{ \"x\": " + std::to_string(cells[j].x) + ", \"w\": " + std::to_string(cells[j].w) + " }";
        }
        L += "] }";
        L += (i + 1 < gridCases.size() ? ",\n" : "\n");
    }
    L += "  ],\n  \"barFillPx\": [\n";
    for (size_t i = 0; i < barCases.size(); ++i) {
        const auto& b = barCases[i];
        const int fill = totem::ui::barFillPx(b.value, b.max, b.trackPx);
        L += "    { \"value\": " + std::to_string(b.value) + ", \"max\": " + std::to_string(b.max) +
             ", \"trackPx\": " + std::to_string(b.trackPx) + ", \"fill\": " + std::to_string(fill) + " }";
        L += (i + 1 < barCases.size() ? ",\n" : "\n");
    }
    L += "  ]\n}\n";
    writeFile(outDir + "/layout.json", std::vector<uint8_t>(L.begin(), L.end()));

    std::printf("wrote fixtures to %s (tsl1=%zu bytes)\n", outDir.c_str(), tsl1.size());
    return 0;
}
