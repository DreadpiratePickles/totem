#include "core/bus/wire_codec.hpp"

#include <cstring>

namespace ferrum::wire {

namespace {

enum Tag : uint8_t { kNull = 0, kBool, kInt, kDouble, kString, kBytes, kMap, kArray };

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
    bool u8(uint8_t& out) {
        if (i + 1 > n) return false;
        out = p[i++];
        return true;
    }
    bool u32(uint32_t& out) {
        if (i + 4 > n) return false;
        out = static_cast<uint32_t>(p[i]) | (static_cast<uint32_t>(p[i + 1]) << 8) |
              (static_cast<uint32_t>(p[i + 2]) << 16) | (static_cast<uint32_t>(p[i + 3]) << 24);
        i += 4;
        return true;
    }
    bool u64(uint64_t& out) {
        if (i + 8 > n) return false;
        out = 0;
        for (int k = 0; k < 8; ++k) out |= static_cast<uint64_t>(p[i + k]) << (8 * k);
        i += 8;
        return true;
    }
    bool take(size_t len, const uint8_t*& out) {
        if (i + len > n) return false;
        out = p + i;
        i += len;
        return true;
    }
};

bool decStr(Cursor& c, std::string& out) {
    uint32_t len;
    const uint8_t* p;
    if (!c.u32(len) || !c.take(len, p)) return false;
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
            for (uint32_t k = 0; k < count; ++k) {
                std::string key;
                Value val;
                if (!decStr(c, key) || !decValue(c, val, depth + 1)) return false;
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
