#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/container.hpp"
#include "core/services/service.hpp"

namespace {

// Test double: records its name into a shared log when started.
class RecordingService final : public totem::Service {
public:
    RecordingService(std::string name, std::vector<std::string>& log)
        : name_(std::move(name)), log_(log) {}
    const char* name() override { return name_.c_str(); }
    void start(totem::ServiceContext&) override { log_.push_back(name_); }

private:
    std::string name_;
    std::vector<std::string>& log_;
};

}  // namespace

TEST(Container, StartsServicesInOrder) {
    ferrum::Bus bus; totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};
    std::vector<std::string> order;
    totem::ServiceContainer c;
    c.add(std::make_unique<RecordingService>("a", order));
    c.add(std::make_unique<RecordingService>("b", order));
    c.startAll(ctx);
    EXPECT_EQ(order, (std::vector<std::string>{"a","b"}));
    EXPECT_EQ(c.size(), 2u);
}
