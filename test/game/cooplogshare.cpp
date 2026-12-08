/* Copyright (c) 2026 The reone project contributors */

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

#include <gtest/gtest.h>

#include "reone/game/cooplogshare.h"

using namespace reone;
using namespace reone::game;
using namespace reone::net;

namespace {

class TemporaryFolder {
public:
    TemporaryFolder() :
        path(std::filesystem::temp_directory_path() /
             ("reone-logshare-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        std::filesystem::create_directories(path);
    }

    ~TemporaryFolder() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::filesystem::path path;
};

void append(const std::filesystem::path &file, const std::string &text) {
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out << text;
}

std::string read(const std::filesystem::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

/** Everything the outbox has for now, joined, and checks the numbering on the way. */
std::string drain(CoopLogOutbox &outbox, LogFile file, uint32_t &seq) {
    std::string text;
    while (auto chunk = outbox.next()) {
        EXPECT_EQ(file, chunk->file);
        EXPECT_EQ(seq, chunk->seq);
        EXPECT_LE(chunk->text.size(), kMaxLogChunkText);
        ++seq;
        text += chunk->text;
    }
    return text;
}

} // namespace

TEST(CoopLogShare, consent_is_opt_in_and_survives_a_restart) {
    TemporaryFolder folder;
    auto file = folder.path / kCoopLogConsentFileName;

    auto fresh = loadCoopLogConsent(file);
    EXPECT_FALSE(fresh.share) << "nothing is shared before the player agrees";
    EXPECT_TRUE(fresh.askAtStart) << "the prompt shows by default";

    ASSERT_TRUE(saveCoopLogConsent(file, CoopLogConsent {true, false}));
    auto saved = loadCoopLogConsent(file);
    EXPECT_TRUE(saved.share);
    EXPECT_FALSE(saved.askAtStart);

    append(file, "not json");
    auto broken = loadCoopLogConsent(file);
    EXPECT_FALSE(broken.share) << "an unreadable answer falls back to not sharing";
    EXPECT_TRUE(broken.askAtStart);
}

TEST(CoopLogShare, redaction_replaces_the_home_folder_and_the_user_name) {
    std::vector<std::string> secrets {"C:\\Users\\Alexa", "C:/Users/Alexa", "Alexa"};
    EXPECT_EQ("loading <home>\\Games\\swkotor and <home>/x for <user>",
              redactCoopLog("loading c:\\users\\alexa\\Games\\swkotor and C:/Users/Alexa/x for ALEXA", secrets));
    EXPECT_EQ("nothing to hide", redactCoopLog("nothing to hide", secrets));
    EXPECT_EQ("Al", redactCoopLog("Al", {"Al"})) << "a name under three characters is left alone";
}

TEST(CoopLogShare, previous_log_is_kept_and_named_beside_the_log) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    EXPECT_EQ(folder.path / "engine.prev.log", previousLogPath(log));

    keepPreviousLog(log); // no log yet: nothing happens
    EXPECT_FALSE(std::filesystem::exists(previousLogPath(log)));

    append(log, "last run\n");
    keepPreviousLog(log);
    EXPECT_FALSE(std::filesystem::exists(log));
    EXPECT_EQ("last run\n", read(previousLogPath(log)));
}

TEST(CoopLogShare, outbox_sends_whole_lines_and_follows_the_log) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    append(log, "first line\nsecond li");
    CoopLogOutbox outbox({{LogFile::Current, log}}, {}, kCoopLogShareMaxBytes, 64);
    uint32_t seq = 0;

    EXPECT_EQ("first line\n", drain(outbox, LogFile::Current, seq)) << "a line still being written waits";
    append(log, "ne\n");
    EXPECT_EQ("second line\n", drain(outbox, LogFile::Current, seq));
    EXPECT_FALSE(outbox.next());

    std::string longLine(200, 'z');
    append(log, longLine + "\n");
    EXPECT_EQ(longLine + "\n", drain(outbox, LogFile::Current, seq)) << "a line longer than a chunk goes in pieces";
    EXPECT_EQ(std::string("first line\nsecond line\n").size() + longLine.size() + 1, outbox.bytesSent());

    outbox.restartNumbering();
    append(log, "after a reconnect\n");
    auto chunk = outbox.next();
    ASSERT_TRUE(chunk);
    EXPECT_EQ(0u, chunk->seq);
    EXPECT_EQ("after a reconnect\n", chunk->text);
}

TEST(CoopLogShare, outbox_sends_the_previous_log_first_and_once) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    auto previous = previousLogPath(log);
    append(log, "this run\n");
    append(previous, "the crash\nno newline at the end");
    CoopLogOutbox outbox({{LogFile::Current, log}, {LogFile::Previous, previous}}, {});

    auto first = outbox.next();
    ASSERT_TRUE(first);
    EXPECT_EQ(LogFile::Previous, first->file);
    EXPECT_EQ("the crash\nno newline at the end", first->text) << "the previous log is whole, its last line too";
    auto second = outbox.next();
    ASSERT_TRUE(second);
    EXPECT_EQ(LogFile::Current, second->file);
    EXPECT_EQ(0u, second->seq) << "each log is numbered on its own";
    EXPECT_FALSE(outbox.next());

    append(previous, "\nwritten later\n");
    EXPECT_FALSE(outbox.next()) << "the previous log goes once";
}

TEST(CoopLogShare, outbox_sends_only_the_newest_part_of_a_long_log_and_redacts) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    for (int i = 0; i < 100; ++i) {
        append(log, "line " + std::to_string(i) + " in C:\\Users\\Alexa\n");
    }
    CoopLogOutbox outbox({{LogFile::Current, log}}, {"C:\\Users\\Alexa"}, 200);
    uint32_t seq = 0;
    auto text = drain(outbox, LogFile::Current, seq);
    EXPECT_EQ(std::string::npos, text.find("Alexa"));
    EXPECT_NE(std::string::npos, text.find("line 99 in <home>\n"));
    EXPECT_EQ(std::string::npos, text.find("line 0 ")) << "only the newest part of a log past the cap";
    EXPECT_EQ(0u, text.find("line ")) << "it starts on a whole line";
    EXPECT_LE(outbox.bytesSent(), 200u);
}

TEST(CoopLogShare, inbox_writes_in_order_and_refuses_a_gap_or_a_replay) {
    TemporaryFolder folder;
    CoopLogInbox inbox(folder.path / "Stone_Fletcher", 16);

    EXPECT_EQ(CoopLogInbox::Result::Written, inbox.accept(LogChunk {LogFile::Current, 0, "one\n"}));
    EXPECT_EQ(CoopLogInbox::Result::Written, inbox.accept(LogChunk {LogFile::Previous, 0, "old\n"}));
    EXPECT_EQ(CoopLogInbox::Result::Written, inbox.accept(LogChunk {LogFile::Current, 1, "two\n"}));
    EXPECT_EQ(CoopLogInbox::Result::OutOfOrder, inbox.accept(LogChunk {LogFile::Current, 1, "two\n"})) << "a replay";
    EXPECT_EQ(CoopLogInbox::Result::OutOfOrder, inbox.accept(LogChunk {LogFile::Current, 5, "five\n"})) << "a gap";
    EXPECT_EQ(CoopLogInbox::Result::Full, inbox.accept(LogChunk {LogFile::Current, 2, "more than the cap\n"}));

    EXPECT_EQ("one\ntwo\n", read(folder.path / "Stone_Fletcher" / "engine.log"));
    EXPECT_EQ("old\n", read(folder.path / "Stone_Fletcher" / "engine.prev.log"));
    EXPECT_EQ(12u, inbox.bytesWritten());
}

TEST(CoopLogShare, folder_names_are_safe) {
    EXPECT_EQ("Stone_Fletcher", coopLogFolderName("Stone Fletcher"));
    EXPECT_EQ("evil", coopLogFolderName("..\\..\\evil/"));
    EXPECT_EQ("player", coopLogFolderName("..."));
    EXPECT_EQ("player", coopLogFolderName(""));
    EXPECT_EQ(32u, coopLogFolderName(std::string(64, 'a')).size());
}

TEST(CoopLogShare, outbox_detects_truncation_to_zero_and_regrowth_to_same_size) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    append(log, "first!\n");
    CoopLogOutbox outbox({{LogFile::Current, log}}, {});

    auto first = outbox.next();
    ASSERT_TRUE(first);
    EXPECT_EQ("first!\n", first->text);
    EXPECT_FALSE(outbox.next());

    // Truncate to empty, observe empty, then write the exact same byte count.
    {
        std::ofstream truncated(log, std::ios::binary | std::ios::trunc);
    }
    EXPECT_FALSE(outbox.next());
    append(log, "again!\n");
    auto second = outbox.next();
    ASSERT_TRUE(second);
    EXPECT_EQ("again!\n", second->text);
}

TEST(CoopLogShare, feed_reads_on_a_background_thread_and_restarts_numbering_for_preread_chunks) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    auto previous = previousLogPath(log);
    append(previous, "previous run\n");
    append(log, "first line\n");

    auto outbox = std::make_unique<CoopLogOutbox>(
        std::vector<CoopLogOutbox::Source> {{LogFile::Current, log}, {LogFile::Previous, previous}},
        std::vector<std::string> {},
        kCoopLogShareMaxBytes,
        64);
    CoopLogFeed feed(std::move(outbox), 4, std::chrono::milliseconds(10));

    // Previous log goes first, then current; each file is numbered from 0 on take().
    ASSERT_TRUE(feed.waitReady(std::chrono::seconds(2)));
    EXPECT_TRUE(feed.hasReady());
    auto first = feed.take();
    ASSERT_TRUE(first);
    EXPECT_EQ(LogFile::Previous, first->file);
    EXPECT_EQ(0u, first->seq);
    EXPECT_EQ("previous run\n", first->text);

    ASSERT_TRUE(feed.waitReady(std::chrono::seconds(2)));
    auto second = feed.take();
    ASSERT_TRUE(second);
    EXPECT_EQ(LogFile::Current, second->file);
    EXPECT_EQ(0u, second->seq);
    EXPECT_EQ("first line\n", second->text);
    EXPECT_FALSE(feed.take());

    // Pre-read chunks already waiting in the queue still start from 0 after a reconnect.
    append(log, "after reconnect\n");
    ASSERT_TRUE(feed.waitReady(std::chrono::seconds(2)));
    feed.restartNumbering();
    auto third = feed.take();
    ASSERT_TRUE(third);
    EXPECT_EQ(LogFile::Current, third->file);
    EXPECT_EQ(0u, third->seq);
    EXPECT_EQ("after reconnect\n", third->text);
}

TEST(CoopLogShare, feed_pauses_on_consent_withdrawal_and_resumes_in_sequence) {
    TemporaryFolder folder;
    auto log = folder.path / "engine.log";
    append(log, "before pause\n");

    auto outbox = std::make_unique<CoopLogOutbox>(
        std::vector<CoopLogOutbox::Source> {{LogFile::Current, log}},
        std::vector<std::string> {},
        kCoopLogShareMaxBytes,
        64);
    // readAhead == 1: once the first chunk is ready, the reader cannot start another until it is taken.
    CoopLogFeed feed(std::move(outbox), 1, std::chrono::milliseconds(10));

    ASSERT_TRUE(feed.waitReady(std::chrono::seconds(2)));
    feed.setPaused(true);

    auto first = feed.take();
    ASSERT_TRUE(first);
    EXPECT_EQ(LogFile::Current, first->file);
    EXPECT_EQ(0u, first->seq);
    EXPECT_EQ("before pause\n", first->text);

    // While paused (consent withdrawn), new log lines are not read.
    append(log, "written while paused\n");
    EXPECT_FALSE(feed.waitReady(std::chrono::milliseconds(50)));
    EXPECT_FALSE(feed.hasReady());
    EXPECT_FALSE(feed.take());

    // Resuming (consent restored) picks up where it left off with continuous sequence numbering.
    feed.setPaused(false);
    ASSERT_TRUE(feed.waitReady(std::chrono::seconds(2)));
    auto second = feed.take();
    ASSERT_TRUE(second);
    EXPECT_EQ(LogFile::Current, second->file);
    EXPECT_EQ(1u, second->seq);
    EXPECT_EQ("written while paused\n", second->text);
}
