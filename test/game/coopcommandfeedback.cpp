/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "reone/game/coopcommand.h"
#include "reone/game/coopcommandfeedback.h"
#include "reone/net/protocol.h"

using namespace reone;
using namespace reone::game;

namespace {

// v0.2.14 playtest: a guest's press showed nothing until the host's state
// came back (a round trip plus the picture's delay), and a refused one
// ("command 17 rejected: target_invalid") showed nothing at all. These run
// CoopCommandFeedback on a fake clock: what the guest keeps about a command
// from the press to the host's answer.

constexpr float kFrame = 1.0f / 60.0f;
constexpr uint32_t kActor = 9002;
constexpr uint32_t kFoe = 9001;

net::Command command(net::CommandType type, uint32_t target = 0, int32_t param = 0, const std::string &item = std::string()) {
    net::Command result;
    result.type = type;
    result.actor = kActor;
    result.target = target;
    result.param = param;
    result.item = item;
    return result;
}

/** A guest's side of the link: numbers what the tracker lets through, as CoopSession::submitCommand does. */
struct Guest {
    CoopCommandFeedback feedback;
    uint32_t nextSeq {1};
    std::vector<net::Command> wire;

    /** The sequence number the press goes by; 0 for one that was dropped. */
    uint32_t press(net::Command command, std::optional<net::QueueEntry> shownAs = std::nullopt) {
        auto admission = feedback.admit(command);
        if (admission.verdict == CoopCommandFeedback::Verdict::Coalesced) {
            return admission.seq;
        }
        if (admission.verdict == CoopCommandFeedback::Verdict::Throttled) {
            return 0;
        }
        command.seq = nextSeq++;
        feedback.sent(command, shownAs);
        wire.push_back(command);
        return command.seq;
    }

    void answer(uint32_t seq, bool accepted, uint32_t hostTick, net::CommandReject reason = net::CommandReject::None) {
        feedback.result(net::CommandResult {seq, accepted, accepted ? net::CommandReject::None : reason, hostTick});
    }
};

} // namespace

TEST(CoopCommandFeedback, an_order_is_pending_from_the_press_until_the_picture_reaches_the_host_s_tick) {
    Guest guest;
    const uint32_t seq = guest.press(command(net::CommandType::UseFeat, kFoe, 28));
    ASSERT_NE(0u, seq);

    auto queue = guest.feedback.queue({});
    ASSERT_EQ(1u, queue.size());
    EXPECT_TRUE(queue[0].pending);
    EXPECT_EQ(net::kQueueFeat, queue[0].entry.kind);
    EXPECT_EQ(28, queue[0].entry.param);

    // Frames pass with nothing from the host: still pending.
    for (int i = 0; i < 5; ++i) {
        guest.feedback.update(kFrame, 100);
    }
    EXPECT_EQ(1u, guest.feedback.queue({}).size());

    // Accepted before host tick 104; the picture plays ticks 101..103 first.
    guest.answer(seq, true, 104);
    for (uint32_t tick = 101; tick < 104; ++tick) {
        guest.feedback.update(kFrame, tick);
        queue = guest.feedback.queue({});
        ASSERT_EQ(1u, queue.size()) << "at tick " << tick;
        EXPECT_TRUE(queue[0].pending);
    }

    // Tick 104 is the first whose queue lists it: the pending entry goes as
    // the host's arrives, so the icon neither doubles nor blinks.
    guest.feedback.update(kFrame, 104);
    const std::vector<net::QueueEntry> host {net::QueueEntry {net::kQueueFeat, 28}};
    queue = guest.feedback.queue(host);
    ASSERT_EQ(1u, queue.size());
    EXPECT_FALSE(queue[0].pending);
    EXPECT_EQ(0u, guest.feedback.pendingEntries());
}

TEST(CoopCommandFeedback, pending_orders_follow_the_host_s_queue_and_never_pass_four_slots) {
    Guest guest;
    const std::vector<net::QueueEntry> host {net::QueueEntry {net::kQueueAttack, 0}, net::QueueEntry {net::kQueueSpell, 7}};
    guest.press(command(net::CommandType::Attack, kFoe));
    guest.press(command(net::CommandType::UsePower, kFoe, 12));
    guest.press(command(net::CommandType::SwitchWeapons));
    auto queue = guest.feedback.queue(host);
    ASSERT_EQ(net::kMaxQueueEntries, queue.size());
    EXPECT_FALSE(queue[0].pending);
    EXPECT_FALSE(queue[1].pending);
    EXPECT_TRUE(queue[2].pending);
    EXPECT_EQ(net::kQueueAttack, queue[2].entry.kind);
    EXPECT_TRUE(queue[3].pending);
    EXPECT_EQ(net::kQueueSpell, queue[3].entry.kind);
    EXPECT_EQ(12, queue[3].entry.param);

    // What the queue never shows adds nothing: a door, a form (a power with no
    // target), and an item use whose sender does not say which spell it casts.
    Guest other;
    other.press(command(net::CommandType::OpenDoor, 5));
    other.press(command(net::CommandType::UseItem, 0, 44, "g_i_medeqpmnt01"));
    other.press(command(net::CommandType::UsePower, 0, 258));
    EXPECT_TRUE(other.feedback.queue({}).empty());
    EXPECT_EQ(3u, other.wire.size());
}

// v0.2.17 playtest, Alex as the guest: "guest threw a grenade, didnt see it
// queed or thrown, it blew up". An attack showed in the queue from the press;
// an item use showed nothing, for the command names the item (host item id
// and tag) and not the spell the host's queue lists it by: the cast of
// ITEM_ABILITY_GRENADE_FRAGMENTATION, spells.2da row 87 ("3:87" in the
// guest's recording while the grenade waited for its round).
TEST(CoopCommandFeedback, a_grenade_thrown_shows_in_the_queue_from_the_press_as_the_host_lists_it) {
    constexpr uint16_t kFragGrenade = 87;
    const net::QueueEntry throwing = coopItemUseQueueEntry(kFragGrenade);
    EXPECT_EQ(net::kQueueSpell, throwing.kind) << "the host lists an item use as the cast of its spell (combatqueue::entryFor)";
    EXPECT_EQ(kFragGrenade, throwing.param);

    Guest guest;
    const uint32_t seq = guest.press(command(net::CommandType::UseItem, kFoe, 4412, "g_w_fraggren01"), throwing);
    ASSERT_NE(0u, seq);
    auto queue = guest.feedback.queue({});
    ASSERT_EQ(1u, queue.size()) << "the throw shows at once, as an attack does";
    EXPECT_TRUE(queue[0].pending);
    EXPECT_EQ(throwing, queue[0].entry);

    // The host takes it at tick 61714 and lists it from there: one icon, the host's.
    guest.answer(seq, true, 61714);
    guest.feedback.update(kFrame, 61714);
    const std::vector<net::QueueEntry> host {net::QueueEntry {net::kQueueSpell, kFragGrenade}};
    queue = guest.feedback.queue(host);
    ASSERT_EQ(1u, queue.size());
    EXPECT_FALSE(queue[0].pending);
    EXPECT_EQ(throwing, queue[0].entry);

    // A grenade the host refuses goes from the queue at once.
    const uint32_t refused = guest.press(command(net::CommandType::UseItem, kFoe, 4413, "g_w_stungren01"), coopItemUseQueueEntry(88));
    ASSERT_EQ(1u, guest.feedback.pendingEntries());
    auto outcome = guest.feedback.result(net::CommandResult {refused, false, net::CommandReject::ItemUnavailable, 61720});
    EXPECT_TRUE(outcome.pendingRemoved);
    EXPECT_EQ(0u, guest.feedback.pendingEntries());
}

TEST(CoopCommandFeedback, a_refusal_takes_the_pending_order_off_at_once) {
    Guest guest;
    const uint32_t seq = guest.press(command(net::CommandType::Attack, kFoe));
    ASSERT_EQ(1u, guest.feedback.queue({}).size());
    auto outcome = guest.feedback.result(net::CommandResult {seq, false, net::CommandReject::TargetInvalid, 900});
    EXPECT_TRUE(outcome.known);
    EXPECT_TRUE(outcome.pendingRemoved);
    EXPECT_EQ(net::CommandType::Attack, outcome.command.type);
    EXPECT_EQ(kFoe, outcome.command.target);
    EXPECT_TRUE(guest.feedback.queue({}).empty()) << "with no frame in between, whatever tick the picture shows";

    // An answer for a command this never sent changes nothing.
    outcome = guest.feedback.result(net::CommandResult {77, false, net::CommandReject::Busy, 900});
    EXPECT_FALSE(outcome.known);
}

TEST(CoopCommandFeedback, an_accepted_order_the_host_never_lists_stops_showing) {
    Guest guest;
    const uint32_t seq = guest.press(command(net::CommandType::Attack, kFoe));
    guest.answer(seq, true, 500);
    // The picture stalls at tick 100 (the host's snapshots stopped coming).
    float waited = 0.0f;
    while (waited < kCoopPendingSettleSeconds + 0.1f) {
        guest.feedback.update(kFrame, 100);
        waited += kFrame;
    }
    EXPECT_TRUE(guest.feedback.queue({}).empty());
}

TEST(CoopCommandFeedback, the_same_press_again_is_not_sent_twice) {
    Guest guest;
    // A double click on a foe: one attack.
    const uint32_t attack = guest.press(command(net::CommandType::Attack, kFoe));
    EXPECT_EQ(attack, guest.press(command(net::CommandType::Attack, kFoe)));
    guest.feedback.update(kFrame, 0);
    EXPECT_EQ(attack, guest.press(command(net::CommandType::Attack, kFoe))) << "a frame later is still the same press";
    EXPECT_EQ(1u, guest.wire.size());
    EXPECT_EQ(1u, guest.feedback.queue({}).size());

    // Another foe, or another feat, is another order.
    EXPECT_NE(attack, guest.press(command(net::CommandType::Attack, kFoe + 1)));
    EXPECT_NE(attack, guest.press(command(net::CommandType::UseFeat, kFoe, 3)));
    EXPECT_EQ(3u, guest.wire.size());

    // The same attack a moment later queues another, answered or not.
    guest.feedback.update(kCoopRepeatInterval, 0);
    const uint32_t second = guest.press(command(net::CommandType::Attack, kFoe));
    EXPECT_NE(0u, second);
    EXPECT_NE(attack, second);
    EXPECT_EQ(4u, guest.wire.size());
    EXPECT_EQ(2u, guest.feedback.coalesced());
}

TEST(CoopCommandFeedback, a_use_is_sent_once_until_the_host_has_answered_it) {
    Guest guest;
    const uint32_t door = guest.press(command(net::CommandType::OpenDoor, 5));
    // The player keeps clicking the door for half a second of a slow round trip.
    for (int i = 0; i < 30; ++i) {
        guest.feedback.update(kFrame, 0);
        EXPECT_EQ(door, guest.press(command(net::CommandType::OpenDoor, 5)));
    }
    EXPECT_EQ(1u, guest.wire.size());
    // Another door meanwhile is its own order.
    EXPECT_NE(door, guest.press(command(net::CommandType::OpenDoor, 6)));
    // Answered (the door was locked, say): the next click asks again.
    guest.answer(door, true, 10);
    const uint32_t again = guest.press(command(net::CommandType::OpenDoor, 5));
    EXPECT_NE(door, again);
    EXPECT_NE(0u, again);
    EXPECT_EQ(3u, guest.wire.size());
}

TEST(CoopCommandFeedback, one_reply_pick_is_out_at_a_time_whatever_row_is_pressed) {
    Guest guest;
    const uint32_t pick = guest.press(command(net::CommandType::PickReply, 0, 1));
    EXPECT_EQ(pick, guest.press(command(net::CommandType::PickReply, 0, 1)));
    EXPECT_EQ(pick, guest.press(command(net::CommandType::PickReply, 0, 2))) << "another row would answer the next entry";
    guest.feedback.update(1.0f, 0);
    EXPECT_EQ(pick, guest.press(command(net::CommandType::PickReply, 0, 1))) << "however long the host takes";
    EXPECT_EQ(1u, guest.wire.size());
    guest.answer(pick, true, 10);
    EXPECT_NE(pick, guest.press(command(net::CommandType::PickReply, 0, 0)));
    EXPECT_EQ(2u, guest.wire.size());
}

TEST(CoopCommandFeedback, clearing_one_action_is_sent_every_time_and_takes_the_last_pending_order_off) {
    Guest guest;
    guest.press(command(net::CommandType::Attack, kFoe));
    guest.press(command(net::CommandType::UseFeat, kFoe, 3));
    ASSERT_EQ(2u, guest.feedback.queue({}).size());

    const uint32_t first = guest.press(command(net::CommandType::Cancel, 0, 2));
    auto queue = guest.feedback.queue({});
    ASSERT_EQ(1u, queue.size());
    EXPECT_EQ(net::kQueueAttack, queue[0].entry.kind);
    const uint32_t second = guest.press(command(net::CommandType::Cancel, 0, 2));
    EXPECT_NE(first, second) << "each press clears another";
    EXPECT_TRUE(guest.feedback.queue({}).empty());

    // Cancel Combat clears every pending order, and is one order however often it is pressed.
    guest.feedback.update(kCoopRepeatInterval, 0);
    guest.press(command(net::CommandType::Attack, kFoe));
    guest.press(command(net::CommandType::UsePower, kFoe, 9));
    const uint32_t clear = guest.press(command(net::CommandType::Cancel, 0, 1));
    EXPECT_EQ(clear, guest.press(command(net::CommandType::Cancel, 0, 1)));
    EXPECT_TRUE(guest.feedback.queue({}).empty());
}

TEST(CoopCommandFeedback, orders_stay_under_the_host_s_rate_limit_and_session_requests_are_never_held_back) {
    ASSERT_LT(kCoopClientOrdersPerSecond, kCoopMaxCommandsPerSecond);
    Guest guest;
    int sent = 0;
    for (int i = 0; i < 100; ++i) {
        // A different target each time: none is a repeat.
        if (guest.press(command(net::CommandType::UseObject, 100 + static_cast<uint32_t>(i))) != 0) {
            ++sent;
        }
    }
    EXPECT_EQ(kCoopClientOrdersPerSecond, sent);
    EXPECT_EQ(static_cast<uint64_t>(100 - kCoopClientOrdersPerSecond), guest.feedback.throttled());

    // Closing a container or a store, or answering a prompt, goes whatever the rate.
    EXPECT_NE(0u, guest.press(command(net::CommandType::CloseContainer, 5)));
    EXPECT_NE(0u, guest.press(command(net::CommandType::StoreClose, 6)));
    EXPECT_NE(0u, guest.press(command(net::CommandType::Ready, 1, 1)));
    EXPECT_NE(0u, guest.press(command(net::CommandType::Pause, 0, 1)));

    // A second later the orders flow again.
    guest.feedback.update(1.0f, 0);
    EXPECT_NE(0u, guest.press(command(net::CommandType::UseObject, 999)));

    // Over ten seconds of a held key, never more than the host allows in any one second.
    Guest held;
    std::vector<float> times;
    float now = 0.0f;
    for (int frame = 0; frame < 600; ++frame) {
        net::Command walk = command(net::CommandType::MoveTo);
        walk.point = {static_cast<float>(frame), 0.0f, 0.0f};
        const size_t before = held.wire.size();
        held.press(walk);
        if (held.wire.size() > before) {
            times.push_back(now);
        }
        held.feedback.update(kFrame, 0);
        now += kFrame;
    }
    EXPECT_GT(times.size(), 60u) << "the key is not dead either";
    for (size_t i = 0; i + static_cast<size_t>(kCoopMaxCommandsPerSecond) < times.size(); ++i) {
        EXPECT_GT(times[i + static_cast<size_t>(kCoopMaxCommandsPerSecond)] - times[i], 1.0f)
            << "a sixteenth order within a second of order " << i;
    }
}

TEST(CoopCommandFeedback, a_slow_answer_is_told_once_and_a_lost_command_is_given_up) {
    Guest guest;
    const uint32_t seq = guest.press(command(net::CommandType::Attack, kFoe));
    ASSERT_NE(0u, seq);
    EXPECT_FALSE(guest.feedback.takeSlow());

    int told = 0;
    int lost = 0;
    float waited = 0.0f;
    while (waited < kCoopCommandLostSeconds + 0.5f) {
        guest.feedback.update(kFrame, 0);
        waited += kFrame;
        if (guest.feedback.takeSlow()) {
            ++told;
            EXPECT_GE(waited, kCoopCommandSlowSeconds - kFrame);
            EXPECT_LT(waited, kCoopCommandSlowSeconds + 2.0f * kFrame);
        }
        lost += guest.feedback.takeLost();
    }
    EXPECT_EQ(1, told) << "one notice for the wait, not one a frame";
    EXPECT_EQ(1, lost);
    EXPECT_EQ(0u, guest.feedback.unanswered());
    EXPECT_TRUE(guest.feedback.queue({}).empty()) << "nothing stays pending for good";
    EXPECT_EQ(1u, guest.feedback.lost());

    // The order can be given again, and a later wait is told again.
    const uint32_t again = guest.press(command(net::CommandType::Attack, kFoe));
    EXPECT_NE(0u, again);
    EXPECT_NE(seq, again);
    guest.feedback.update(kCoopCommandSlowSeconds + kFrame, 0);
    EXPECT_TRUE(guest.feedback.takeSlow());

    // A quick answer is no wait at all.
    Guest quick;
    const uint32_t fast = quick.press(command(net::CommandType::Attack, kFoe));
    quick.feedback.update(0.05f, 0);
    quick.answer(fast, true, 3);
    quick.feedback.update(2.0f, 0);
    EXPECT_FALSE(quick.feedback.takeSlow());
    EXPECT_EQ(0, quick.feedback.takeLost());
    EXPECT_NEAR(0.05f, quick.feedback.lastAnswerSeconds(), 0.001f);
}

TEST(CoopCommandFeedback, the_same_notice_is_raised_once_in_a_while) {
    CoopCommandFeedback feedback;
    const auto text = coopRejectionNotice(net::CommandReject::TargetInvalid);
    ASSERT_FALSE(text.empty());
    EXPECT_TRUE(feedback.noticeDue(text));
    EXPECT_FALSE(feedback.noticeDue(text));
    EXPECT_TRUE(feedback.noticeDue(coopRejectionNotice(net::CommandReject::TargetTooFar))) << "another reason is another notice";
    feedback.update(kCoopNoticeRepeatSeconds * 0.5f, 0);
    EXPECT_FALSE(feedback.noticeDue(text));
    feedback.update(kCoopNoticeRepeatSeconds * 0.5f + kFrame, 0);
    EXPECT_TRUE(feedback.noticeDue(text));
    EXPECT_FALSE(feedback.noticeDue(std::string())) << "no text, no notice";
}

TEST(CoopCommandFeedback, every_refusal_of_an_order_has_words_for_the_player) {
    for (auto reason : {net::CommandReject::NoSlot, net::CommandReject::NotControlled, net::CommandReject::ActorUnavailable,
                        net::CommandReject::TargetInvalid, net::CommandReject::TargetTooFar, net::CommandReject::PointInvalid,
                        net::CommandReject::Busy, net::CommandReject::RateLimited, net::CommandReject::NotSupported,
                        net::CommandReject::FeatUnavailable, net::CommandReject::PowerUnavailable,
                        net::CommandReject::SkillUnavailable}) {
        EXPECT_FALSE(coopRejectionNotice(reason).empty()) << net::commandRejectName(reason);
    }
    EXPECT_TRUE(coopRejectionNotice(net::CommandReject::None).empty());
}

TEST(CoopCommandFeedback, a_new_module_or_connection_forgets_what_was_on_its_way) {
    Guest guest;
    guest.feedback.setEpoch(3, 0);
    const uint32_t door = guest.press(command(net::CommandType::OpenDoor, 5));
    guest.press(command(net::CommandType::Attack, kFoe));
    ASSERT_EQ(2u, guest.feedback.unanswered());
    guest.feedback.setEpoch(3, 0);
    EXPECT_EQ(2u, guest.feedback.unanswered()) << "the same world: nothing changes";

    guest.feedback.setEpoch(4, 0); // the host loaded another module: it answers none of the old commands
    EXPECT_EQ(0u, guest.feedback.unanswered());
    EXPECT_TRUE(guest.feedback.queue({}).empty());
    EXPECT_NE(door, guest.press(command(net::CommandType::OpenDoor, 5))) << "the same ids name other objects now";
    EXPECT_FALSE(guest.feedback.takeSlow());

    guest.feedback.setEpoch(4, 1); // reconnected
    EXPECT_EQ(0u, guest.feedback.unanswered());
}
