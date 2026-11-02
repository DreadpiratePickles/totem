#include "core/bus/value.hpp"

namespace ferrum {

const Value* Value::get(const std::string& key) const {
    const Map* m = std::get_if<Map>(&v_);
    if (m == nullptr) {
        return nullptr;
    }
    auto it = m->find(key);
    return it == m->end() ? nullptr : &it->second;
}

}  // namespace ferrum
