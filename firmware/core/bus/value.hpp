#pragma once

// ferrum::Value - the CBOR/JSON-compatible payload type carried by the service bus.
//
// A closed variant over:
//   null (std::monostate), bool, int64_t, double, string, bytes, map, array.
// Map and Array are recursive (they hold Values). std::map and std::vector are
// instantiated with Value still incomplete; that is permitted for vector (C++17) and
// supported in practice by every standard library we build with for map.

#include <concepts>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ferrum {

class Value {
public:
    using Null = std::monostate;
    using Bytes = std::vector<uint8_t>;
    using Map = std::map<std::string, Value>;
    using Array = std::vector<Value>;

    // Null by default.
    Value() = default;

    // Implicit conversions from each alternative.
    Value(Null n) : v_(n) {}
    Value(bool b) : v_(b) {}
    Value(int64_t i) : v_(i) {}
    Value(double d) : v_(d) {}
    Value(std::string s) : v_(std::move(s)) {}
    Value(const char* s) : v_(std::string(s)) {}  // avoid const char* -> bool
    Value(Bytes b) : v_(std::move(b)) {}
    Value(Map m) : v_(std::move(m)) {}
    Value(Array a) : v_(std::move(a)) {}

    // Any other integral type (int, long, uint32_t, ...) is stored as int64_t. bool is
    // excluded so it keeps its own alternative.
    template <std::integral I>
        requires(!std::same_as<I, bool> && !std::same_as<I, int64_t>)
    Value(I i) : v_(static_cast<int64_t>(i)) {}

    // True when the Value currently holds alternative T.
    template <typename T>
    bool is() const noexcept {
        return std::holds_alternative<T>(v_);
    }

    // The held alternative T. Throws std::bad_variant_access on type mismatch.
    template <typename T>
    const T& as() const {
        return std::get<T>(v_);
    }
    template <typename T>
    T& as() {
        return std::get<T>(v_);
    }

    // Map lookup. Returns nullptr when this is not a map or the key is absent.
    // Never throws for a missing key / non-map.
    const Value* get(const std::string& key) const;

    friend bool operator==(const Value& a, const Value& b) { return a.v_ == b.v_; }

private:
    std::variant<Null, bool, int64_t, double, std::string, Bytes, Map, Array> v_;
};

}  // namespace ferrum
