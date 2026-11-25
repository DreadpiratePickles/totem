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
//   sealed_log.tsl1.bin   SealedLog::exportSignedBlob (TSL1 envelope), X25519 profile (0x01)
//   sealed_log_hybrid.tsl1.bin   the same envelope, X-Wing profile (0x02), two segments
//   ble.pcap              classic pcap, linktype 256 (BLE LL PHDR)
//   wifi.pcap             classic pcap, linktype 127 (radiotap)
//   manifest.json         the known inputs/keys/expected values the tests assert against

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "core/bus/wire_codec.hpp"
#include "core/capture/pcap_writer.hpp"
#include "core/crypto/primitives.hpp"
#include "core/security/real_sealer.hpp"
#include "core/security/sealed_log.hpp"
#include "core/security/xwing_sealer.hpp"
#include "core/ui/layout.hpp"
#include "fixtures/seeded_entropy.hpp"
#include "fixtures/xwing_owner.hpp"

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
    totem::fixtures::SeededEntropy entropy(1);  // fixed, so the fixtures are reproducible

    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    const Key32 devicePub = totem::crypto::ed25519PublicKey(deviceSeed);

    const std::vector<std::string> plaintexts = {
        "totem sealed record 0", "second entry", "the third and final record"};

    // --- Sealed log ---
    totem::security::RealSealer sealer(entropy);
    totem::security::SealedLog log(sealer, std::vector<uint8_t>(ownerPub.begin(), ownerPub.end()));
    for (const auto& p : plaintexts) log.append(bytesOf(p));
    const std::vector<uint8_t> tsl1 = log.exportSignedBlob(deviceSeed);
    writeFile(outDir + "/sealed_log.tsl1.bin", tsl1);

    // --- Sealed log, hybrid profile: three records, a segment boundary, two records ---
    Key32 ownerXWingSeed{};  // owner's X-Wing decapsulation key (held only off-device)
    for (int i = 0; i < 32; ++i) ownerXWingSeed[i] = static_cast<uint8_t>(0x51 + i);
    const totem::fixtures::XWingOwner hybridOwner(ownerXWingSeed);
    totem::fixtures::SeededEntropy hybridEntropy(2);
    totem::security::XWingSealer hybridSealer(hybridEntropy);
    totem::security::SealedLog hybridLog(hybridSealer, hybridOwner.publicKey());
    const std::vector<std::string> hybridPlaintexts = {"hybrid record 0", "hybrid record 1", "",
                                                       "hybrid record 3, second segment", "last"};
    for (size_t i = 0; i < hybridPlaintexts.size(); ++i) {
        if (i == 3) hybridLog.closeSegment();
        if (hybridLog.append(bytesOf(hybridPlaintexts[i])) != totem::security::SealedLog::Append::Ok) {
            std::fprintf(stderr, "hybrid log: append failed\n");
            return 1;
        }
    }
    writeFile(outDir + "/sealed_log_hybrid.tsl1.bin", hybridLog.exportSignedBlob(deviceSeed));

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
    m += "  \"ownerXWingSeedHex\": \"" + toHex(ownerXWingSeed) + "\",\n";
    m += "  \"ownerXWingPubHex\": \"" + toHex(hybridOwner.publicKey()) + "\",\n";
    m += "  \"hybridLog\": {\n";
    m += "    \"file\": \"sealed_log_hybrid.tsl1.bin\",\n";
    m += "    \"count\": " + std::to_string(hybridPlaintexts.size()) + ",\n";
    m += "    \"segments\": 2,\n";
    m += "    \"plaintexts\": [";
    for (size_t i = 0; i < hybridPlaintexts.size(); ++i) {
        m += (i ? ", " : "");
        m += "\"" + toHex(bytesOf(hybridPlaintexts[i])) + "\"";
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
        {480, 16, 8, 3}, {480, 16, 8, 2}, {480, 16, 8, 4}, {10, 16, 8, 3}, {480, 0, 0, 5}};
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

    // --- Bus wire codec golden vectors (R8c) ---
    auto valHex = [](const ferrum::Value& v) {
        std::vector<uint8_t> out;
        ferrum::wire::encodeValue(out, v);
        return toHex(out);
    };
    ferrum::Value::Map argMap;
    argMap.emplace("submode", ferrum::Value(int64_t{3}));
    ferrum::Value::Map evMap;
    evMap.emplace("linktype", ferrum::Value(int64_t{256}));
    evMap.emplace("bytes", ferrum::Value(int64_t{41}));
    ferrum::Value::Map mixedMap;
    mixedMap.emplace("submode", ferrum::Value(int64_t{6}));
    mixedMap.emplace("name", ferrum::Value(std::string("tracker")));

    ferrum::Command cmd;
    cmd.action = "armory.enable";
    cmd.tier = ferrum::Tier::T1;
    cmd.nonce = 0xABCDEF01u;
    cmd.source = ferrum::Source::Local;
    cmd.args = ferrum::Value(argMap);
    ferrum::Event ev;
    ev.topic = "capture.exported";
    ev.data = ferrum::Value(evMap);

    std::string B = "{\n";
    B += "  \"values\": {\n";
    B += "    \"null\": \"" + valHex(ferrum::Value()) + "\",\n";
    B += "    \"boolTrue\": \"" + valHex(ferrum::Value(true)) + "\",\n";
    B += "    \"boolFalse\": \"" + valHex(ferrum::Value(false)) + "\",\n";
    B += "    \"intSix\": \"" + valHex(ferrum::Value(int64_t{6})) + "\",\n";
    B += "    \"intNeg\": \"" + valHex(ferrum::Value(int64_t{-123456789012345LL})) + "\",\n";
    B += "    \"intMax\": \"" + valHex(ferrum::Value(int64_t{0x7FFFFFFFFFFFFFFFLL})) + "\",\n";
    B += "    \"double\": \"" + valHex(ferrum::Value(3.141592653589793)) + "\",\n";
    B += "    \"string\": \"" + valHex(ferrum::Value(std::string("tracker"))) + "\",\n";
    B += "    \"bytes\": \"" + valHex(ferrum::Value(ferrum::Value::Bytes{0xDE, 0xAD})) + "\",\n";
    B += "    \"array\": \"" +
         valHex(ferrum::Value(ferrum::Value::Array{ferrum::Value(true), ferrum::Value(int64_t{2}),
                                                   ferrum::Value(std::string("x"))})) + "\",\n";
    B += "    \"map\": \"" + valHex(ferrum::Value(mixedMap)) + "\"\n";
    B += "  },\n";
    B += "  \"command\": \"" + toHex(ferrum::wire::encodeCommand(cmd)) + "\",\n";
    B += "  \"event\": \"" + toHex(ferrum::wire::encodeEvent(ev)) + "\"\n";
    B += "}\n";
    writeFile(outDir + "/bus.json", std::vector<uint8_t>(B.begin(), B.end()));

    std::printf("wrote fixtures to %s (tsl1=%zu bytes)\n", outDir.c_str(), tsl1.size());
    return 0;
}
