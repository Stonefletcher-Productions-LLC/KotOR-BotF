/* Copyright (c) 2026 The reone project contributors */

// The map's return trip rules (eval/spec/return_trip.md). The co-op request
// and the replicated button are tested in coopnet.cpp's session suites; the
// wire format in net/roundtrip.cpp.

#include <gtest/gtest.h>

#include "reone/game/returntrip.h"

using namespace reone::game;

TEST(ReturnTripRules, travel_refuses_in_the_maps_order) {
    returntrip::Situation open;
    EXPECT_EQ(returntrip::Refusal::None, returntrip::travelRefusal(open));

    auto everything = open;
    everything.unescapable = true;
    everything.partyTogether = false;
    everything.enemySeesMember = true;
    EXPECT_EQ(returntrip::Refusal::Unescapable, returntrip::travelRefusal(everything));

    everything.unescapable = false;
    EXPECT_EQ(returntrip::Refusal::PartyApart, returntrip::travelRefusal(everything));

    everything.partyTogether = true;
    EXPECT_EQ(returntrip::Refusal::EnemiesNear, returntrip::travelRefusal(everything));
}

TEST(ReturnTripRules, the_offer_matters_only_once_travel_is_open) {
    returntrip::Situation situation;
    situation.offered = false;
    // Party selection is open; the return is "Transit Disabled".
    EXPECT_EQ(returntrip::Refusal::None, returntrip::travelRefusal(situation));
    EXPECT_EQ(returntrip::Refusal::NotOffered, returntrip::returnRefusal(situation));

    // A closed area says so first, offered or not.
    situation.enemySeesMember = true;
    EXPECT_EQ(returntrip::Refusal::EnemiesNear, returntrip::returnRefusal(situation));

    returntrip::Situation offered;
    EXPECT_EQ(returntrip::Refusal::None, returntrip::returnRefusal(offered));
}

TEST(ReturnTripRules, each_refusal_shows_its_tlk_line) {
    EXPECT_EQ(0, returntrip::refusalStrRef(returntrip::Refusal::None));
    EXPECT_EQ(38451, returntrip::refusalStrRef(returntrip::Refusal::Unescapable));
    EXPECT_EQ(38451, returntrip::refusalStrRef(returntrip::Refusal::NotOffered));
    EXPECT_EQ(38452, returntrip::refusalStrRef(returntrip::Refusal::PartyApart));
    EXPECT_EQ(38462, returntrip::refusalStrRef(returntrip::Refusal::EnemiesNear));
}

TEST(ReturnTripRules, the_trip_heals_the_party_then_the_other_players_once_each) {
    EXPECT_EQ((std::vector<uint32_t> {5, 6, 7, 9}),
              returntrip::healTargets({5, 6, 7}, {6, 9, 0, 9}))
        << "a slot's companion is already a party member; a stand-in (9) is added once";
    EXPECT_EQ((std::vector<uint32_t> {4}), returntrip::healTargets({0, 4}, {}));
    EXPECT_TRUE(returntrip::healTargets({}, {}).empty());
}

TEST(ReturnTripRules, the_host_answers_a_guests_press) {
    using returntrip::HostAnswer;
    using returntrip::Refusal;
    EXPECT_EQ(HostAnswer::Start, returntrip::hostAnswer(false, false, Refusal::None));
    EXPECT_EQ(HostAnswer::Refused, returntrip::hostAnswer(false, false, Refusal::EnemiesNear));
    EXPECT_EQ(HostAnswer::Refused, returntrip::hostAnswer(false, false, Refusal::NotOffered));
    EXPECT_EQ(HostAnswer::Busy, returntrip::hostAnswer(false, true, Refusal::None));
    // The session option first: in a host-only session no guest starts any trip.
    EXPECT_EQ(HostAnswer::HostOnly, returntrip::hostAnswer(true, true, Refusal::EnemiesNear));
}
