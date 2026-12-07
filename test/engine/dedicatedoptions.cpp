/* Copyright (c) 2026 The reone project contributors */

// --dedicated through the command line and reone.cfg (docs/dedicated_host.md).

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "../../src/apps/engine/optionsparser.h"

using namespace reone;

namespace {

std::unique_ptr<Options> parseArgs(std::vector<std::string> args) {
    args.insert(args.begin(), "engine");
    std::vector<char *> argv;
    for (auto &arg : args) {
        argv.push_back(arg.data());
    }
    OptionsParser parser(static_cast<int>(argv.size()), argv.data());
    return parser.parse();
}

// Each test runs in a scratch directory, so any reone.cfg there is its own.
class DedicatedOptionsParse : public testing::Test {
protected:
    void SetUp() override {
        _previous = std::filesystem::current_path();
        _dir = _previous /
               (std::string("reone_dedopts_") + testing::UnitTest::GetInstance()->current_test_info()->name());
        std::filesystem::remove_all(_dir);
        std::filesystem::create_directories(_dir);
        std::filesystem::current_path(_dir);
    }

    void TearDown() override {
        std::filesystem::current_path(_previous);
        std::error_code ec;
        std::filesystem::remove_all(_dir, ec);
    }

    void writeConfig(const std::string &text) {
        std::ofstream(_dir / "reone.cfg") << text;
    }

private:
    std::filesystem::path _previous;
    std::filesystem::path _dir;
};

} // namespace

TEST_F(DedicatedOptionsParse, off_by_default_and_normal_hosting_is_unchanged) {
    auto options = parseArgs({"--host", "28000"});
    EXPECT_FALSE(options->dedicated.enabled);
    EXPECT_FALSE(options->graphics.headless);
    EXPECT_EQ(28000, options->coop.hostPort);
    EXPECT_EQ("paired", options->coop.mode) << "Host Co-op by default (issue #245)";
    EXPECT_TRUE(options->coop.password.empty());
}

TEST_F(DedicatedOptionsParse, dedicated_cli_and_config_are_explicitly_rejected) {
    for (const auto &args : std::vector<std::vector<std::string>> {
             {"--dedicated"}, {"--dedicated", "--host", "28001", "--coop-max-players", "3"}}) {
        try {
            parseArgs(args);
            FAIL() << "dedicated hosting must not be accepted";
        } catch (const std::invalid_argument &error) {
            EXPECT_NE(std::string::npos, std::string(error.what()).find("retired"));
        }
    }
    writeConfig("dedicated=true\ncoop-max-players=3\nhost=29000\n");
    EXPECT_THROW(parseArgs({}), std::invalid_argument);
}

TEST_F(DedicatedOptionsParse, free_mode_cli_and_config_are_rejected) {
    EXPECT_THROW(parseArgs({"--coop-mode", "free"}), std::invalid_argument);
    writeConfig("coop-mode=free\n");
    EXPECT_THROW(parseArgs({}), std::invalid_argument);
}

TEST_F(DedicatedOptionsParse, headless_host_is_still_available_for_validation) {
    auto options = parseArgs({"--host", "28000", "--headless", "1", "--coop-mode", "paired"});
    EXPECT_TRUE(options->graphics.headless);
    EXPECT_FALSE(options->dedicated.enabled);
    EXPECT_EQ("paired", options->coop.mode);
    EXPECT_EQ(28000, options->coop.hostPort);
}

// Issue #245: Bonds of the Force is two-player only. An older shortcut or
// reone.cfg that still asks for Host Three-Player hosts Host Co-op instead.
TEST_F(DedicatedOptionsParse, a_three_player_mode_from_the_cli_or_config_hosts_host_co_op) {
    auto cli = parseArgs({"--host", "28000", "--coop-mode", "story"});
    EXPECT_EQ("paired", cli->coop.mode);
    writeConfig("coop-mode=story\nhost=28000\n");
    auto config = parseArgs({});
    EXPECT_EQ("paired", config->coop.mode);
    EXPECT_EQ(28000, config->coop.hostPort);
}

TEST_F(DedicatedOptionsParse, a_password_alone_applies_to_a_normal_host_and_to_a_guest) {
    auto host = parseArgs({"--host", "--coop-password", "tableword"});
    EXPECT_EQ("tableword", host->coop.password);
    auto guest = parseArgs({"--join", "127.0.0.1:27015", "--coop-password", "tableword"});
    EXPECT_EQ("tableword", guest->coop.password);
}
