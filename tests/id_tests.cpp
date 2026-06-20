#include "test_harness.hpp"

#include <zgui/ids.hpp>

#include <utility>

void run_id_tests() {
    zgui::IdStack ids;
    const auto root_button = ids.make("button");
    ids.push("panel");
    const auto panel_button = ids.make("button");
    ids.pop();
    EXPECT_TRUE(root_button != panel_button);
    EXPECT_EQ(root_button, ids.make("button"));
    EXPECT_EQ(zgui::hash_id("stable"), zgui::hash_id("stable"));

    const auto root = ids.current();
    {
        auto panel = ids.scoped("panel");
        EXPECT_TRUE(ids.current() != root);
        const auto panel_current = ids.current();
        {
            auto row = ids.scoped("row");
            EXPECT_TRUE(ids.current() != panel_current);
        }
        EXPECT_EQ(ids.current(), panel_current);
        auto moved = std::move(panel);
        EXPECT_EQ(ids.current(), panel_current);
    }
    EXPECT_EQ(ids.current(), root);
}
