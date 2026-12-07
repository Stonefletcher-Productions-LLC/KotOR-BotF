/* Copyright (c) 2026 The reone project contributors */

// Co-op guest frame hitches (playtest 2026-12-06): the first state of a module
// visit is applied behind the loading screen (cooparrival.h), and a replica
// conversation's voice is decoded off the main thread (gui/pendingclip.h).

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/game/cooparrival.h"
#include "reone/game/gui/pendingclip.h"

#include <map>

using namespace reone;
using namespace reone::game;

namespace {

// Clips that take a number of asks to decode, as a worker thread would.
class SlowClips : public resource::IAudioClips {
public:
    void clear() override {}

    std::shared_ptr<audio::AudioClip> get(const std::string &key) override {
        ++synchronousGets;
        return clipOf(key);
    }

    std::shared_ptr<audio::AudioClip> getInBackground(const std::string &key, bool &pending) override {
        ++backgroundAsks;
        auto left = asksLeft.find(key);
        if (left != asksLeft.end() && left->second > 0) {
            --left->second;
            pending = true;
            return nullptr;
        }
        pending = false;
        return clipOf(key);
    }

    bool hasMp3(const std::string &) override { return false; }

    std::shared_ptr<audio::AudioClip> clipOf(const std::string &key) {
        if (missing == key) {
            return nullptr;
        }
        auto &clip = clips[key];
        if (!clip) {
            clip = std::make_shared<audio::AudioClip>();
        }
        return clip;
    }

    std::map<std::string, int> asksLeft;
    std::map<std::string, std::shared_ptr<audio::AudioClip>> clips;
    std::string missing;
    int synchronousGets {0};
    int backgroundAsks {0};
};

} // namespace

TEST(CoopArrivalHold, the_loading_screen_stays_until_the_host_s_first_state_is_in) {
    CoopArrivalHold hold;
    EXPECT_FALSE(hold.held());
    EXPECT_FALSE(hold.release(true, true, 10.0)) << "nothing held: nothing to release";

    hold.begin(100.0);
    EXPECT_TRUE(hold.held());
    EXPECT_FALSE(hold.release(true, false, 100.0));
    EXPECT_FALSE(hold.release(true, false, 101.5)) << "the state is still on its way";
    EXPECT_TRUE(hold.held());
    EXPECT_TRUE(hold.release(true, true, 101.6)) << "the first state is applied: the world shows";
    EXPECT_FALSE(hold.timedOut(101.6));
    EXPECT_FALSE(hold.held());
    EXPECT_FALSE(hold.release(true, true, 101.7)) << "released once";
}

TEST(CoopArrivalHold, a_host_that_sends_nothing_does_not_keep_the_loading_screen_up) {
    CoopArrivalHold hold;
    hold.begin(100.0);
    EXPECT_FALSE(hold.release(true, false, 100.0 + CoopArrivalHold::kMaxSeconds - 0.01));
    EXPECT_TRUE(hold.release(true, false, 100.0 + CoopArrivalHold::kMaxSeconds));
    EXPECT_TRUE(hold.timedOut(100.0 + CoopArrivalHold::kMaxSeconds));
    EXPECT_FALSE(hold.held());
}

TEST(CoopArrivalHold, a_session_that_ended_lets_go_at_once) {
    CoopArrivalHold hold;
    hold.begin(100.0);
    EXPECT_TRUE(hold.release(false, false, 100.1)) << "no longer a guest: nothing to wait for";

    hold.begin(200.0);
    hold.cancel();
    EXPECT_FALSE(hold.held());
    EXPECT_FALSE(hold.release(true, true, 200.1));
}

TEST(CoopArrivalHold, a_new_load_starts_the_wait_over) {
    CoopArrivalHold hold;
    hold.begin(100.0);
    hold.begin(104.0); // the host moved on before its first state came
    EXPECT_FALSE(hold.release(true, false, 105.5)) << "counted from the later load";
    EXPECT_TRUE(hold.release(true, false, 109.0));
}

TEST(PendingClip, a_clip_still_decoding_is_given_once_when_it_is_ready) {
    SlowClips clips;
    clips.asksLeft["n_line01"] = 3;
    PendingClip pending;

    EXPECT_EQ(nullptr, pending.request(clips, "n_line01"));
    EXPECT_TRUE(pending.waiting());
    EXPECT_EQ("n_line01", pending.resRef());
    EXPECT_EQ(nullptr, pending.poll(clips));
    EXPECT_EQ(nullptr, pending.poll(clips));
    EXPECT_TRUE(pending.waiting());

    auto clip = pending.poll(clips);
    EXPECT_EQ(clips.clips["n_line01"], clip);
    ASSERT_NE(nullptr, clip);
    EXPECT_FALSE(pending.waiting());
    EXPECT_EQ(nullptr, pending.poll(clips)) << "given once";
    EXPECT_EQ(0, clips.synchronousGets) << "never decoded on the caller's thread";
}

TEST(PendingClip, a_clip_already_there_is_given_at_the_request) {
    SlowClips clips;
    PendingClip pending;
    auto clip = pending.request(clips, "n_cached");
    EXPECT_NE(nullptr, clip);
    EXPECT_FALSE(pending.waiting());
    const int asks = clips.backgroundAsks;
    EXPECT_EQ(nullptr, pending.poll(clips));
    EXPECT_EQ(asks, clips.backgroundAsks) << "nothing waited for: the provider is not asked";
}

TEST(PendingClip, a_cancelled_or_replaced_clip_never_plays) {
    SlowClips clips;
    clips.asksLeft["n_line01"] = 1;
    clips.asksLeft["n_line02"] = 1;
    PendingClip pending;

    EXPECT_EQ(nullptr, pending.request(clips, "n_line01"));
    pending.cancel(); // the host ended the entry before its voice was decoded
    EXPECT_FALSE(pending.waiting());
    EXPECT_EQ(nullptr, pending.poll(clips));

    clips.asksLeft["n_line01"] = 1;
    EXPECT_EQ(nullptr, pending.request(clips, "n_line01"));
    EXPECT_EQ(nullptr, pending.request(clips, "n_line02")) << "the next line replaces the one waited for";
    EXPECT_EQ(clips.clips["n_line02"], pending.poll(clips));
    EXPECT_EQ(0u, clips.clips.count("n_line01"));
}

TEST(PendingClip, a_line_without_a_clip_waits_for_nothing) {
    SlowClips clips;
    clips.missing = "n_missing";
    clips.asksLeft["n_missing"] = 1;
    PendingClip pending;

    EXPECT_EQ(nullptr, pending.request(clips, ""));
    EXPECT_FALSE(pending.waiting());
    EXPECT_EQ(nullptr, pending.request(clips, "n_missing"));
    EXPECT_TRUE(pending.waiting());
    EXPECT_EQ(nullptr, pending.poll(clips)) << "decoded to nothing";
    EXPECT_FALSE(pending.waiting()) << "and not asked for again";
}
