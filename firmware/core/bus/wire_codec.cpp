#include "core/bus/wire_codec.hpp"

#include <bit>
#include <cstring>

namespace ferrum::wire {

// The double path copies the host's native bytes; the wire (and the JS companion's little-endian
// DataView) are little-endian. Fail to compile on a big-endian target rather than silently swap.
static_assert(std::endian::native == std::endian::little,
              "wire_codec double encoding assumes a little-endian host");

namespace {

enum Tag : uint8_t { kNull = 0, kBool, kInt, kDouble, kString, kBytes, kMap, kArray };

// Minimal UTF-8 well-formedness check (rejects overlong forms, surrogates, > U+10FFFF). Wire
// strings are UTF-8 text; rejecting invalid bytes keeps the firmware and the companion (whose
// TextDecoder is strict) from decoding the same bytes to different strings.
bool isValidUtf8(const uint8_t* p, size_t n) {
    size_t i = 0;
    while (i < n) {
        const uint8_t c = p[i];
        size_t extra;
        uint32_t cp;
        uint32_t min;
        if (c < 0x80) {
            ++i;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            extra = 1; cp = c & 0x1F; min = 0x80;
        } else if ((c & 0xF0) == 0xE0) {
            extra = 2; cp = c & 0x0F; min = 0x800;
        } else if ((c & 0xF8) == 0xF0) {
            extra = 3; cp = c & 0x07; min = 0x10000;
        } else {
            return false;
        }
        if (n - i - 1 < extra) return false;  // i < n, so n-i-1 >= 0; no overflow
        for (size_t k = 1; k <= extra; ++k) {
            const uint8_t cc = p[i + k];
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;  // overlong/surrogate/range
        i += 1 + extra;
    }
    return true;
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
void putU64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}
void putBytes(std::vector<uint8_t>& out, const uint8_t* p, size_t n) {
    putU32(out, static_cast<uint32_t>(n));
    out.insert(out.end(), p, p + n);
}
void putStr(std::vector<uint8_t>& out, const std::string& s) {
    putBytes(out, reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

// Read cursor: every accessor is bounds-checked and returns false past the end.
struct Cursor {
    const uint8_t* p;
    size_t n;
    size_t i = 0;
    // All guards compare against the remaining bytes (n - i) WITHOUT adding to i. The invariant
    // i <= n always holds, so n - i never underflows; and len (an attacker-controlled u32) is never
    // added to i, so there is no 32-bit size_t overflow that could defeat the check on-device.
    bool u8(uint8_t& out) {
        if (n - i < 1) return false;
        out = p[i++];
        return true;
    }
    bool u32(uint32_t& out) {
        if (n - i < 4) return false;
        out = static_cast<uint32_t>(p[i]) | (static_cast<uint32_t>(p[i + 1]) << 8) |
              (static_cast<uint32_t>(p[i + 2]) << 16) | (static_cast<uint32_t>(p[i + 3]) << 24);
        i += 4;
        return true;
    }
    bool u64(uint64_t& out) {
        if (n - i < 8) return false;
        out = 0;
        for (int k = 0; k < 8; ++k) out |= static_cast<uint64_t>(p[i + k]) << (8 * k);
        i += 8;
        return true;
    }
    bool take(size_t len, const uint8_t*& out) {
        if (len > n - i) return false;
        out = p + i;
        i += len;
        return true;
    }
};

bool decStr(Cursor& c, std::string& out) {
    uint32_t len;
    const uint8_t* p;
    if (!c.u32(len) || !c.take(len, p)) return false;
    if (!isValidUtf8(p, len)) return false;  // wire strings are UTF-8 text; match the companion
    out.assign(reinterpret_cast<const char*>(p), len);
    return true;
}

bool decValue(Cursor& c, Value& out, int depth) {
    if (depth > kMaxDepth) return false;
    uint8_t tag;
    if (!c.u8(tag)) return false;
    switch (tag) {
        case kNull:
            out = Value();
            return true;
        case kBool: {
            uint8_t b;
            if (!c.u8(b)) return false;
            out = (b != 0);
            return true;
        }
        case kInt: {
            uint64_t bits;
            if (!c.u64(bits)) return false;
            out = static_cast<int64_t>(bits);
            return true;
        }
        case kDouble: {
            uint64_t bits;
            if (!c.u64(bits)) return false;
            double d;
            std::memcpy(&d, &bits, 8);
            out = d;
            return true;
        }
        case kString: {
            std::string s;
            if (!decStr(c, s)) return false;
            out = std::move(s);
            return true;
        }
        case kBytes: {
            uint32_t len;
            const uint8_t* p;
            if (!c.u32(len) || !c.take(len, p)) return false;
            out = Value::Bytes(p, p + len);
            return true;
        }
        case kMap: {
            uint32_t count;
            if (!c.u32(count)) return false;
            Value::Map m;
            bool first = true;
            std::string prevKey;
            for (uint32_t k = 0; k < count; ++k) {
                std::string key;
                Value val;
                if (!decStr(c, key)) return false;
                // Require strictly-increasing keys: canonical form, and it rejects duplicates. Both
                // stacks reject non-canonical maps identically (a duplicate key otherwise decodes to
                // first-wins in C++ but last-wins in JS).
                if (!first && !(prevKey < key)) return false;
                if (!decValue(c, val, depth + 1)) return false;
                prevKey = key;
                first = false;
                m.emplace(std::move(key), std::move(val));
            }
            out = std::move(m);
            return true;
        }
        case kArray: {
            uint32_t count;
            if (!c.u32(count)) return false;
            Value::Array a;
            for (uint32_t k = 0; k < count; ++k) {
                Value val;
                if (!decValue(c, val, depth + 1)) return false;
                a.push_back(std::move(val));
            }
            out = std::move(a);
            return true;
        }
        default:
            return false;
    }
}

}  // namespace

void encodeValue(std::vector<uint8_t>& out, const Value& v) {
    if (v.is<Value::Null>()) {
        out.push_back(kNull);
    } else if (v.is<bool>()) {
        out.push_back(kBool);
        out.push_back(v.as<bool>() ? 1 : 0);
    } else if (v.is<int64_t>()) {
        out.push_back(kInt);
        putU64(out, static_cast<uint64_t>(v.as<int64_t>()));
    } else if (v.is<double>()) {
        out.push_back(kDouble);
        uint64_t bits;
        double d = v.as<double>();
        std::memcpy(&bits, &d, 8);
        putU64(out, bits);
    } else if (v.is<std::string>()) {
        out.push_back(kString);
        putStr(out, v.as<std::string>());
    } else if (v.is<Value::Bytes>()) {
        out.push_back(kBytes);
        const auto& b = v.as<Value::Bytes>();
        putBytes(out, b.data(), b.size());
    } else if (v.is<Value::Map>()) {
        out.push_back(kMap);
        const auto& m = v.as<Value::Map>();
        putU32(out, static_cast<uint32_t>(m.size()));
        for (const auto& [key, val] : m) {  // std::map iterates in sorted key order
            putStr(out, key);
            encodeValue(out, val);
        }
    } else {  // Array
        out.push_back(kArray);
        const auto& a = v.as<Value::Array>();
        putU32(out, static_cast<uint32_t>(a.size()));
        for (const auto& val : a) encodeValue(out, val);
    }
}

std::vector<uint8_t> encodeCommand(const Command& c) {
    std::vector<uint8_t> out;
    putStr(out, c.action);
    out.push_back(static_cast<uint8_t>(c.tier));
    putU32(out, c.nonce);
    out.push_back(static_cast<uint8_t>(c.source));
    encodeValue(out, c.args);
    return out;
}

std::vector<uint8_t> encodeEvent(const Event& e) {
    std::vector<uint8_t> out;
    putStr(out, e.topic);
    encodeValue(out, e.data);
    return out;
}

std::optional<Value> decodeValue(const std::vector<uint8_t>& in) {
    Cursor c{in.data(), in.size()};
    Value v;
    if (!decValue(c, v, 0) || c.i != c.n) return std::nullopt;
    return v;
}

std::optional<Command> decodeCommand(const std::vector<uint8_t>& in) {
    Cursor c{in.data(), in.size()};
    Command cmd;
    uint8_t tier, source;
    if (!decStr(c, cmd.action) || !c.u8(tier) || !c.u32(cmd.nonce) || !c.u8(source)) return std::nullopt;
    if (tier > static_cast<uint8_t>(Tier::T3) || source > static_cast<uint8_t>(Source::Confirmed))
        return std::nullopt;
    cmd.tier = static_cast<Tier>(tier);
    cmd.source = static_cast<Source>(source);
    Value args;
    if (!decValue(c, args, 0) || c.i != c.n) return std::nullopt;
    cmd.args = std::move(args);
    return cmd;
}

std::optional<Event> decodeEvent(const std::vector<uint8_t>& in) {
    Cursor c{in.data(), in.size()};
    Event e;
    if (!decStr(c, e.topic)) return std::nullopt;
    Value data;
    if (!decValue(c, data, 0) || c.i != c.n) return std::nullopt;
    e.data = std::move(data);
    return e;
}

}  // namespace ferrum::wire
