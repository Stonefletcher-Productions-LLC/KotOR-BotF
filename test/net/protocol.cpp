/* Copyright (c) 2026 The reone project contributors */

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "reone/net/bytes.h"
#include "reone/net/fingerprint.h"
#include "reone/net/joincode.h"
#include "reone/net/protocol.h"
#include "reone/net/transport.h"

using namespace reone::net;

namespace {

EntityState sampleEntity() {
    EntityState s;
    s.id = 42;
    s.type = 5;
    s.key = "5:end_sith2:end_sith02:123:456";
    s.tag = "end_sith2";
    s.resref = "end_sith02";
    s.appearance = 6;
    s.gender = 0;
    s.displayName = "Carth";
    s.position = {1.5f, -2.25f, 0.125f};
    s.facing = dequantizeFacing(quantizeFacing(1.0f));
    s.anim = "g8a1";
    s.animTime = 0.5f;
    s.animFlags = 3;
    s.animSpeed = 1.25f;
    s.hp = 12;
    s.maxHp = 20;
    s.dead = false;
    s.rightWeapon = "g_w_blstrpstl001";
    s.leftWeapon = "";
    s.armor = "g_a_clothes01";
    s.headgear = "g_i_mask01";
    s.open = true;
    s.locked = false;
    s.doorState = 1;
    s.doorTransition = 0;
    s.flags = kFlagVisible | kFlagSelectable;
    s.attackTarget = 7;
    s.faction = 1; // Hostile_1
    s.progress = kProgressLevelUp;
    s.goodEvil = 12;
    s.lit = kLitRight;
    s.queue = {{kQueueAttack, 0}, {kQueueFeat, 28}, {kQueueSpell, 70}};
    return s;
}

Snapshot sampleSnapshot() {
    Snapshot snapshot;
    snapshot.tick = 1234;
    snapshot.generation = 2;
    snapshot.baseTick = 0; // full
    snapshot.worldFields = kWorldAllMask;
    snapshot.world.screen = 4;
    snapshot.world.fadeOpacity = 0.5f;
    snapshot.world.fadeColor = {0.0f, 0.0f, 0.0f};
    snapshot.world.movie = false;
    snapshot.world.cameraType = 1;
    snapshot.world.battleMusic = true;
    snapshot.world.conversation.active = true;
    snapshot.world.conversation.dialog = "end_trask01";
    snapshot.world.conversation.entry = 3;
    snapshot.world.conversation.owner = 9;
    snapshot.world.conversation.speaker = "end_trask";
    snapshot.world.conversation.replies = {90, 92};
    snapshot.world.conversation.entryEnded = true;
    snapshot.world.conversation.placeableCamera = 22;
    snapshot.world.party = {{-1, 3}, {0, 9}};
    snapshot.world.leader = 3;
    snapshot.world.movieName = "01a";
    snapshot.world.paused = true;
    snapshot.world.pausedBy = "Guest";
    snapshot.world.areaMusic.musicDay = 12;
    snapshot.world.areaMusic.musicNight = 13;
    snapshot.world.areaMusic.musicBattle = 30;
    snapshot.world.areaMusic.musicDelay = 90000;
    snapshot.world.areaMusic.musicPlaying = true;
    snapshot.world.areaMusic.ambientDay = 7;
    snapshot.world.areaMusic.ambientNight = 8;
    snapshot.world.areaMusic.ambientDayVolume = 60;
    snapshot.world.areaMusic.ambientPlaying = true;
    snapshot.world.traps = {{77, 3, {1.0f, 2.0f, 0.5f}}, {78, 0, {-4.0f, 0.0f, 0.0f}}};
    EntityRecord full;
    full.fields = static_cast<uint16_t>(kFieldAllMask & ~kFieldRemoved);
    full.state = sampleEntity();
    snapshot.entities.push_back(full);
    EntityRecord moved;
    moved.fields = kFieldPosition;
    moved.state.id = 43;
    moved.state.position = {10.0f, 20.0f, 0.0f};
    snapshot.entities.push_back(moved);
    EntityRecord removed;
    removed.fields = kFieldRemoved;
    removed.state.id = 44;
    snapshot.entities.push_back(removed);
    return snapshot;
}

EventBatch sampleEvents() {
    EventBatch snapshot;
    snapshot.generation = 2;
    snapshot.tick = 1234;
    NetEvent vfx;
    vfx.kind = EventKind::VfxBegin;
    vfx.handle = 1;
    vfx.row = 1007;
    vfx.a = 42;
    vfx.location = {1.0f, 2.0f, 3.0f};
    vfx.facing = 0.5f;
    snapshot.events.push_back(vfx);
    NetEvent end;
    end.kind = EventKind::VfxEnd;
    end.handle = 1;
    snapshot.events.push_back(end);
    NetEvent shot;
    shot.kind = EventKind::Projectile;
    shot.a = 42;
    shot.b = 3;
    shot.flags = 2;
    snapshot.events.push_back(shot);
    return snapshot;
}

template <class T>
void expectEveryTruncationRejected(const std::vector<uint8_t> &bytes) {
    for (size_t length = 0; length < bytes.size(); ++length) {
        std::vector<uint8_t> prefix(bytes.begin(), bytes.begin() + length);
        T out;
        EXPECT_FALSE(decode(prefix, out)) << "a " << length << "-byte prefix of " << bytes.size() << " decoded";
    }
    auto longer = bytes;
    longer.push_back(0);
    T out;
    EXPECT_FALSE(decode(longer, out)) << "a trailing byte was accepted";
}

} // namespace

TEST(NetBytes, round_trips_every_width_little_endian) {
    ByteWriter w;
    w.u8(0xab);
    w.u16(0x1234);
    w.u32(0xdeadbeef);
    w.u64(0x0102030405060708ull);
    w.i16(-2);
    w.i32(-3);
    w.f32(1.5f);
    w.boolean(true);
    w.str("tag");
    EXPECT_EQ(0x34, w.bytes()[1]); // little-endian
    ByteReader r(w.bytes());
    EXPECT_EQ(0xab, r.u8());
    EXPECT_EQ(0x1234, r.u16());
    EXPECT_EQ(0xdeadbeefu, r.u32());
    EXPECT_EQ(0x0102030405060708ull, r.u64());
    EXPECT_EQ(-2, r.i16());
    EXPECT_EQ(-3, r.i32());
    EXPECT_EQ(1.5f, r.f32());
    EXPECT_TRUE(r.boolean());
    EXPECT_EQ("tag", r.str());
    EXPECT_TRUE(r.ok());
    EXPECT_TRUE(r.atEnd());
}

TEST(NetBytes, reading_past_the_end_fails_and_stays_failed) {
    ByteWriter w;
    w.u16(7);
    ByteReader r(w.bytes());
    EXPECT_EQ(0u, r.u32());
    EXPECT_FALSE(r.ok());
    EXPECT_EQ(0, r.u8());
    EXPECT_FALSE(r.ok());
}

TEST(NetBytes, rejects_long_strings_non_finite_floats_and_bad_booleans) {
    ByteWriter w;
    w.str(std::string(300, 'x'));
    ByteReader longString(w.bytes(), 256);
    longString.str();
    EXPECT_FALSE(longString.ok());

    ByteWriter nan;
    nan.f32(std::numeric_limits<float>::quiet_NaN());
    ByteReader nanReader(nan.bytes());
    nanReader.f32();
    EXPECT_FALSE(nanReader.ok());

    ByteWriter inf;
    inf.f32(std::numeric_limits<float>::infinity());
    ByteReader infReader(inf.bytes());
    infReader.f32();
    EXPECT_FALSE(infReader.ok());

    std::vector<uint8_t> two {2};
    ByteReader boolReader(two);
    boolReader.boolean();
    EXPECT_FALSE(boolReader.ok());
}

TEST(NetBytes, fnv1a_matches_the_reference_vectors) {
    Fnv1a64 empty;
    EXPECT_EQ(14695981039346656037ull, empty.value());
    Fnv1a64 a;
    a.update("a");
    EXPECT_EQ(0xaf63dc4c8601ec8cull, a.value());
}

TEST(NetProtocol, hello_round_trips) {
    Hello hello;
    hello.build = "reone-coop/p1/0123456789abcdef";
    hello.mode = "story";
    hello.playerName = "Revan";
    hello.k1 = {true, 1, 2, 3};
    hello.k2 = {false, 0, 0, 0};
    auto bytes = encode(hello);
    Hello out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(kProtocolVersion, out.protocol);
    EXPECT_EQ(hello.build, out.build);
    EXPECT_EQ("story", out.mode);
    EXPECT_EQ("Revan", out.playerName);
    EXPECT_EQ(hello.k1, out.k1);
    EXPECT_EQ(hello.k2, out.k2);
    expectEveryTruncationRejected<Hello>(bytes);
}

TEST(NetProtocol, handshake_replies_round_trip) {
    Welcome welcome {7, 1000, 30, "story", 0x1122334455667788ull};
    Welcome welcomeOut;
    ASSERT_TRUE(decode(encode(welcome), welcomeOut));
    EXPECT_EQ(0x1122334455667788ull, welcomeOut.rejoinToken);
    EXPECT_EQ(7u, welcomeOut.clientId);
    EXPECT_EQ(1000u, welcomeOut.hostTick);
    EXPECT_EQ(30, welcomeOut.tickRate);
    expectEveryTruncationRejected<Welcome>(encode(welcome));

    Reject reject {RejectReason::FilesMismatchK1, "K1 install differs: tlk"};
    Reject rejectOut;
    ASSERT_TRUE(decode(encode(reject), rejectOut));
    EXPECT_EQ(RejectReason::FilesMismatchK1, rejectOut.reason);
    EXPECT_EQ(reject.detail, rejectOut.detail);

    // Protocol 28 (issue #245): a slot request is its type byte alone; a 27
    // client's companion tag after it is refused as trailing bytes.
    SlotRequest request;
    SlotRequest requestOut;
    auto requestBytes = encode(request);
    ASSERT_EQ(1u, requestBytes.size());
    ASSERT_TRUE(decode(requestBytes, requestOut));
    auto withTag = requestBytes;
    const std::string tag = "end_trask";
    withTag.push_back(static_cast<uint8_t>(tag.size()));
    withTag.push_back(0);
    withTag.insert(withTag.end(), tag.begin(), tag.end());
    EXPECT_FALSE(decode(withTag, requestOut));

    Reject unchecked {RejectReason::FilesUnchecked, "guest"};
    Reject uncheckedOut;
    ASSERT_TRUE(decode(encode(unchecked), uncheckedOut));
    EXPECT_EQ(RejectReason::FilesUnchecked, uncheckedOut.reason);
    EXPECT_EQ("guest", uncheckedOut.detail);
    EXPECT_STREQ("files_unchecked", rejectReasonName(RejectReason::FilesUnchecked));
    auto pastUnchecked = encode(unchecked);
    pastUnchecked[1] = static_cast<uint8_t>(RejectReason::FilesUnchecked) + 1;
    EXPECT_FALSE(decode(pastUnchecked, uncheckedOut)) << "no reject reason past FilesUnchecked";

    SlotAssign slot {SlotStatus::Assigned, 0, 9, "end_trask"};
    SlotAssign slotOut;
    ASSERT_TRUE(decode(encode(slot), slotOut));
    EXPECT_EQ(SlotStatus::Assigned, slotOut.status);
    EXPECT_EQ(9u, slotOut.creatureId);
    EXPECT_EQ("end_trask", slotOut.tag);
    expectEveryTruncationRejected<SlotAssign>(encode(slot));

    // 5 was Story Mode's StandIn: refused since protocol 28.
    auto standIn = encode(slot);
    standIn[1] = 5;
    EXPECT_FALSE(decode(standIn, slotOut));
    auto guestSlot = encode(SlotAssign {SlotStatus::Guest, -1, 12, "coop_guest_1"});
    ASSERT_TRUE(decode(guestSlot, slotOut));
    EXPECT_EQ(SlotStatus::Guest, slotOut.status);
}

TEST(NetProtocol, handshake_decoders_reject_invalid_values) {
    Reject reject {RejectReason::Declined, ""};
    auto bytes = encode(reject);
    bytes[1] = 0;
    Reject rejectOut;
    EXPECT_FALSE(decode(bytes, rejectOut));
    bytes[1] = 200;
    EXPECT_FALSE(decode(bytes, rejectOut));

    // An assignment must name a creature.
    SlotAssign slot {SlotStatus::Assigned, 0, 0, "end_trask"};
    SlotAssign slotOut;
    EXPECT_FALSE(decode(encode(slot), slotOut));

    Welcome welcome {1, 0, 0, "story"};
    Welcome welcomeOut;
    EXPECT_FALSE(decode(encode(welcome), welcomeOut));

    // The wrong message type in the first byte.
    Hello hello;
    auto helloBytes = encode(hello);
    Welcome wrong;
    EXPECT_FALSE(decode(helloBytes, wrong));
}

TEST(NetProtocol, module_info_accepts_only_resref_names) {
    ModuleInfo info;
    info.generation = 3;
    info.module = "end_m01aa";
    info.player = {5, 91, 0, "Harness"};
    ModuleInfo out;
    ASSERT_TRUE(decode(encode(info), out));
    EXPECT_EQ(3u, out.generation);
    EXPECT_EQ("end_m01aa", out.module);
    EXPECT_EQ(5u, out.player.hostId);
    EXPECT_EQ(91, out.player.appearance);
    EXPECT_EQ("Harness", out.player.name);
    expectEveryTruncationRejected<ModuleInfo>(encode(info));

    for (auto bad : {"", "../../boot", "end m01aa", "a_very_long_module_name", "c:\\x"}) {
        info.module = bad;
        EXPECT_FALSE(decode(encode(info), out)) << bad;
    }
    info.module = "end_m01aa";
    info.player.appearance = -1;
    EXPECT_FALSE(decode(encode(info), out));
}

TEST(NetProtocol, snapshot_round_trips_every_field) {
    auto snapshot = sampleSnapshot();
    auto bytes = encode(snapshot);
    Snapshot out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(1234u, out.tick);
    EXPECT_EQ(2u, out.generation);
    EXPECT_TRUE(out.full());
    EXPECT_EQ(kWorldAllMask, out.worldFields);
    EXPECT_EQ(4, out.world.screen);
    EXPECT_EQ(0.5f, out.world.fadeOpacity);
    EXPECT_EQ(snapshot.world.conversation, out.world.conversation);
    EXPECT_EQ(snapshot.world.party, out.world.party);
    EXPECT_EQ(3u, out.world.leader);
    EXPECT_TRUE(out.world.battleMusic);
    EXPECT_EQ("01a", out.world.movieName);
    EXPECT_TRUE(out.world.paused);
    EXPECT_EQ("Guest", out.world.pausedBy);
    EXPECT_EQ(snapshot.world.areaMusic, out.world.areaMusic);
    EXPECT_EQ(snapshot.world.traps, out.world.traps);

    ASSERT_EQ(3u, out.entities.size());
    const auto &a = out.entities[0].state;
    auto b = sampleEntity();
    EXPECT_EQ(0, diffEntity(b, a));
    EXPECT_EQ(b.key, a.key);
    EXPECT_EQ(b.animTime, a.animTime);
    EXPECT_EQ(b.animSpeed, a.animSpeed);
    EXPECT_EQ(b.armor, a.armor);
    EXPECT_EQ(b.headgear, a.headgear);
    EXPECT_EQ(b.faction, a.faction);
    EXPECT_EQ(b.progress, a.progress);
    EXPECT_EQ(b.goodEvil, a.goodEvil);
    EXPECT_EQ(b.lit, a.lit);
    EXPECT_EQ(b.queue, a.queue);
    EXPECT_EQ(kFieldPosition, out.entities[1].fields);
    EXPECT_EQ(10.0f, out.entities[1].state.position.x);
    EXPECT_EQ(kFieldRemoved, out.entities[2].fields);
    EXPECT_EQ(44u, out.entities[2].state.id);

    // N3: a delta names its base, an earlier tick of the same visit.
    snapshot.baseTick = 1200;
    ASSERT_TRUE(decode(encode(snapshot), out));
    EXPECT_EQ(1200u, out.baseTick);
    EXPECT_FALSE(out.full());
    snapshot.baseTick = 1234;
    EXPECT_FALSE(decode(encode(snapshot), out)) << "a base must be older than the snapshot";
    snapshot.baseTick = 0;
    snapshot.tick = 0;
    EXPECT_FALSE(decode(encode(snapshot), out));
}

TEST(NetProtocol, events_travel_on_their_own_and_are_checked) {
    auto batch = sampleEvents();
    auto bytes = encode(batch);
    EventBatch out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(2u, out.generation);
    EXPECT_EQ(1234u, out.tick);
    ASSERT_EQ(3u, out.events.size());
    EXPECT_EQ(EventKind::VfxBegin, out.events[0].kind);
    EXPECT_EQ(1007u, out.events[0].row);
    EXPECT_EQ(42u, out.events[0].a);
    EXPECT_EQ(EventKind::VfxEnd, out.events[1].kind);
    EXPECT_EQ(EventKind::Projectile, out.events[2].kind);
    EXPECT_EQ(2, out.events[2].flags);
    expectEveryTruncationRejected<EventBatch>(bytes);
    batch.events[2].flags = 7;
    EXPECT_FALSE(decode(encode(batch), out));
}

TEST(NetProtocol, a_vfx_begin_carries_its_beam_source_and_body_node) {
    // eval/spec/v14_programmed_effects.md, section 6: guests draw beams.
    EventBatch batch;
    batch.generation = 1;
    batch.tick = 5;
    NetEvent beam;
    beam.kind = EventKind::VfxBegin;
    beam.handle = 9;
    beam.row = 2038;
    beam.a = 42;
    beam.b = 77;
    beam.flags = 4; // BodyNode::HandRight
    batch.events.push_back(beam);
    auto bytes = encode(batch);
    EventBatch out;
    ASSERT_TRUE(decode(bytes, out));
    ASSERT_EQ(1u, out.events.size());
    EXPECT_EQ(2038u, out.events[0].row);
    EXPECT_EQ(42u, out.events[0].a);
    EXPECT_EQ(77u, out.events[0].b);
    EXPECT_EQ(4, out.events[0].flags);
    expectEveryTruncationRejected<EventBatch>(bytes);
    batch.events[0].flags = kMaxVfxBodyNode + 1;
    EXPECT_FALSE(decode(encode(batch), out)) << "no such body node";
    EXPECT_GE(kProtocolVersion, 4) << "older peers would misread the event";
}

TEST(NetProtocol, a_visual_at_a_point_carries_its_row_and_point) {
    // A script's ApplyEffectAtLocation on the host (the Endar Spire's
    // explosions) reaches guests as VfxAt: the row and the point, no target.
    EventBatch batch;
    batch.generation = 3;
    batch.tick = 77;
    NetEvent at;
    at.kind = EventKind::VfxAt;
    at.row = 3003; // VFX_FNF_GRENADE_FRAGMENTATION
    at.location = {15.25f, -20.5f, 0.75f};
    batch.events.push_back(at);
    NetEvent end;
    end.kind = EventKind::VfxEnd;
    end.handle = 4;
    batch.events.push_back(end);
    auto bytes = encode(batch);
    EventBatch out;
    ASSERT_TRUE(decode(bytes, out));
    ASSERT_EQ(2u, out.events.size());
    EXPECT_EQ(EventKind::VfxAt, out.events[0].kind);
    EXPECT_EQ(0u, out.events[0].handle);
    EXPECT_EQ(3003u, out.events[0].row);
    EXPECT_EQ(15.25f, out.events[0].location.x);
    EXPECT_EQ(-20.5f, out.events[0].location.y);
    EXPECT_EQ(0.75f, out.events[0].location.z);
    EXPECT_EQ(0u, out.events[0].a) << "a point, not an object";
    EXPECT_EQ(EventKind::VfxEnd, out.events[1].kind) << "the next event reads from the right place";
    EXPECT_EQ(4u, out.events[1].handle);
    expectEveryTruncationRejected<EventBatch>(bytes);

    batch.events[0].location.y = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(decode(encode(batch), out)) << "no such point";
    batch.events[0].location.y = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(decode(encode(batch), out));

    auto unknown = encode(batch);
    unknown[11] = static_cast<uint8_t>(EventKind::CombatText) + 1; // generation, tick, count, then the first kind
    EXPECT_FALSE(decode(unknown, out)) << "kinds after CombatText are unknown";
    EXPECT_GE(kProtocolVersion, 27) << "a 26 peer would refuse the event kind";
}

TEST(NetProtocol, a_spell_projectile_carries_its_spell_ends_path_and_flight) {
    // v0.2.17 playtest: a guest's grenade blew up with nothing thrown. The
    // host's spell projectiles (a grenade's arc) reach guests as SpellProjectile.
    EventBatch batch;
    batch.generation = 3;
    batch.tick = 77;
    NetEvent shot;
    shot.kind = EventKind::SpellProjectile;
    shot.row = 87; // ITEM_ABILITY_GRENADE_FRAGMENTATION
    shot.a = 3491;
    shot.b = 3500;
    shot.location = {88.5f, 100.25f, 0.5f};
    shot.mode = 11; // ProjectilePathType::Grenade
    shot.duration = 1.25f;
    batch.events.push_back(shot);
    NetEvent end;
    end.kind = EventKind::VfxEnd;
    end.handle = 4;
    batch.events.push_back(end);
    auto bytes = encode(batch);
    EventBatch out;
    ASSERT_TRUE(decode(bytes, out));
    ASSERT_EQ(2u, out.events.size());
    EXPECT_EQ(EventKind::SpellProjectile, out.events[0].kind);
    EXPECT_EQ(87u, out.events[0].row);
    EXPECT_EQ(3491u, out.events[0].a);
    EXPECT_EQ(3500u, out.events[0].b);
    EXPECT_EQ(88.5f, out.events[0].location.x);
    EXPECT_EQ(100.25f, out.events[0].location.y);
    EXPECT_EQ(0.5f, out.events[0].location.z);
    EXPECT_EQ(11, out.events[0].mode);
    EXPECT_EQ(1.25f, out.events[0].duration);
    EXPECT_EQ(EventKind::VfxEnd, out.events[1].kind) << "the next event reads from the right place";
    EXPECT_EQ(4u, out.events[1].handle);
    expectEveryTruncationRejected<EventBatch>(bytes);

    auto bad = batch;
    bad.events[0].mode = kMaxProjectilePath + 1;
    EXPECT_FALSE(decode(encode(bad), out)) << "no such path";
    bad = batch;
    bad.events[0].duration = -1.0f;
    EXPECT_FALSE(decode(encode(bad), out)) << "no such flight";
    bad.events[0].duration = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(decode(encode(bad), out));
    bad = batch;
    bad.events[0].location.x = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(decode(encode(bad), out)) << "no such point";
    EXPECT_GE(kProtocolVersion, 30) << "a 29 peer would refuse the event kind";
}

TEST(NetProtocol, a_combat_text_event_carries_the_target_the_dealer_the_amount_and_the_side) {
    // A hit or a miss by a player's side on the host reaches guests as
    // CombatText, so a guest floats its own hits and the other player's.
    EventBatch batch;
    batch.generation = 3;
    batch.tick = 78;
    NetEvent hit;
    hit.kind = EventKind::CombatText;
    hit.a = 9001;
    hit.b = 340;
    hit.row = 17;
    hit.flags = kCombatTextGuestSide;
    batch.events.push_back(hit);
    NetEvent miss;
    miss.kind = EventKind::CombatText;
    miss.a = 9001;
    miss.b = 9002;
    miss.flags = kCombatTextHostSide | kCombatTextMiss;
    batch.events.push_back(miss);
    NetEvent end;
    end.kind = EventKind::VfxEnd;
    end.handle = 4;
    batch.events.push_back(end);
    auto bytes = encode(batch);
    EventBatch out;
    ASSERT_TRUE(decode(bytes, out));
    ASSERT_EQ(3u, out.events.size());
    EXPECT_EQ(EventKind::CombatText, out.events[0].kind);
    EXPECT_EQ(9001u, out.events[0].a);
    EXPECT_EQ(340u, out.events[0].b);
    EXPECT_EQ(17u, out.events[0].row);
    EXPECT_EQ(kCombatTextGuestSide, out.events[0].flags);
    EXPECT_EQ(EventKind::CombatText, out.events[1].kind);
    EXPECT_EQ(9002u, out.events[1].b);
    EXPECT_EQ(0u, out.events[1].row);
    EXPECT_EQ(kCombatTextHostSide | kCombatTextMiss, out.events[1].flags);
    EXPECT_EQ(EventKind::VfxEnd, out.events[2].kind) << "the next event reads from the right place";
    EXPECT_EQ(4u, out.events[2].handle);
    expectEveryTruncationRejected<EventBatch>(bytes);

    batch.events[0].flags = 0;
    EXPECT_FALSE(decode(encode(batch), out)) << "nobody's side";
    batch.events[0].flags = 3;
    EXPECT_FALSE(decode(encode(batch), out)) << "no such side";
    batch.events[0].flags = kCombatTextGuestSide | 0x08;
    EXPECT_FALSE(decode(encode(batch), out)) << "no such flag";
    EXPECT_GE(kProtocolVersion, 31) << "a 30 peer would refuse the event kind";
}

TEST(NetProtocol, snapshot_acks_are_small_and_checked) {
    SnapshotAck ack {3, 99};
    auto bytes = encode(ack);
    EXPECT_EQ(9u, bytes.size());
    SnapshotAck out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(3u, out.generation);
    EXPECT_EQ(99u, out.tick);
    expectEveryTruncationRejected<SnapshotAck>(bytes);
    SnapshotAck zero {3, 0};
    EXPECT_FALSE(decode(encode(zero), out));
    EXPECT_TRUE(isClientMessage(MessageType::SnapshotAck));
    EXPECT_TRUE(isHostMessage(MessageType::Events));
}

TEST(NetProtocol, a_combat_queue_change_is_its_own_field) {
    auto a = sampleEntity();
    auto b = a;
    b.queue.push_back({kQueueFeat, 29});
    EXPECT_EQ(kFieldQueue, exactDiffEntity(a, b));
    EXPECT_EQ(kFieldQueue, diffEntity(a, b));
    auto merged = a;
    mergeEntity(merged, b, kFieldQueue);
    EXPECT_EQ(b.queue, merged.queue);
    b.queue.clear(); // the fight ended
    EXPECT_EQ(kFieldQueue, exactDiffEntity(a, b));
    EXPECT_LE(kFieldQueue, kFieldAllMask) << "the field is inside the mask the reader accepts";
}

TEST(NetProtocol, exact_diffs_see_every_change_and_restarts) {
    auto a = sampleEntity();
    auto b = a;
    EXPECT_EQ(0, exactDiffEntity(a, b));
    b.position.x += 0.0001f; // below the replication tolerance, but a change
    EXPECT_EQ(kFieldPosition, exactDiffEntity(a, b));
    EXPECT_EQ(0, diffEntity(a, b));
    b = a;
    b.animSerial = a.animSerial + 1; // the same clip started again
    EXPECT_EQ(kFieldAnim, exactDiffEntity(a, b));
    b = a;
    b.animSentTick = 77; // host bookkeeping only
    EXPECT_EQ(0, exactDiffEntity(a, b));

    WorldState w;
    WorldState v = w;
    EXPECT_EQ(0, exactDiffWorld(w, v));
    v.fadeOpacity = 0.001f;
    v.pausedBy = "Guest";
    EXPECT_EQ(kWorldFade | kWorldPause, exactDiffWorld(w, v));
    mergeWorld(w, v, kWorldPause);
    EXPECT_EQ("Guest", w.pausedBy);
    EXPECT_EQ(0.0f, w.fadeOpacity);

    // Battle music on/off (17).
    v = w;
    v.battleMusic = true;
    EXPECT_EQ(kWorldBattleMusic, exactDiffWorld(w, v));
    mergeWorld(w, v, kWorldBattleMusic);
    EXPECT_TRUE(w.battleMusic);

    // The area's music and ambient tracks, and the traps the party sees (17).
    v = w;
    v.areaMusic.musicBattle = 31;
    v.traps.push_back({5, 2, {1.0f, 1.0f, 0.0f}});
    EXPECT_EQ(kWorldAreaMusic | kWorldTraps, exactDiffWorld(w, v));
    mergeWorld(w, v, kWorldAreaMusic);
    EXPECT_EQ(31, w.areaMusic.musicBattle);
    EXPECT_TRUE(w.traps.empty());
    mergeWorld(w, v, kWorldTraps);
    EXPECT_EQ(v.traps, w.traps);
}

TEST(NetProtocol, world_area_music_and_traps_refuse_bad_values) {
    Snapshot snapshot;
    snapshot.tick = 5;
    snapshot.worldFields = kWorldAreaMusic | kWorldTraps;
    snapshot.world.areaMusic.ambientDayVolume = 101;
    Snapshot out;
    EXPECT_FALSE(decode(encode(snapshot), out)) << "ambient volume above 100";
    snapshot.world.areaMusic.ambientDayVolume = 100;
    snapshot.world.traps = {{1, -1, {0.0f, 0.0f, 0.0f}}};
    EXPECT_FALSE(decode(encode(snapshot), out)) << "negative trap type";
    snapshot.world.traps[0].trapType = 4;
    ASSERT_TRUE(decode(encode(snapshot), out));
    EXPECT_EQ(snapshot.world.traps, out.world.traps);
    // Over the cap: the writer sends the first kMaxTrapMarkers.
    snapshot.world.traps.assign(kMaxTrapMarkers + 3, TrapMarker {2, 1, {0.0f, 0.0f, 0.0f}});
    ASSERT_TRUE(decode(encode(snapshot), out));
    EXPECT_EQ(kMaxTrapMarkers, out.world.traps.size());
}

TEST(NetJoinCode, codes_ignore_case_and_one_dash_and_refuse_look_alikes) {
    EXPECT_EQ("K7QM4TXR", normalizeJoinCode("k7qm-4txr"));
    EXPECT_EQ("K7QM4TXR", normalizeJoinCode(" K7QM4TXR  "));
    EXPECT_EQ("K7QM-4TXR", displayJoinCode("K7QM4TXR"));
    EXPECT_EQ("", normalizeJoinCode("K7QM-4TX"));   // seven characters
    EXPECT_EQ("", normalizeJoinCode("K7QM-4TXO"));  // O is not in the alphabet
    EXPECT_EQ("", normalizeJoinCode("K7QM-4TX1"));
    EXPECT_EQ("", normalizeJoinCode("K7Q-M4-TXR")); // two dashes
    EXPECT_EQ("", normalizeJoinCode("127.0.0.1:27015"));
    for (char c : std::string("01OIL")) {
        EXPECT_EQ(nullptr, std::strchr(kJoinCodeAlphabet, c)) << c;
    }
    EXPECT_TRUE(looksLikeAddress("127.0.0.1:27015"));
    EXPECT_TRUE(looksLikeAddress("host.example:1"));
    EXPECT_FALSE(looksLikeAddress("K7QM-4TXR"));
    EXPECT_FALSE(looksLikeAddress("host:"));
}

TEST(NetJoinCode, peer_invites_carry_numeric_addresses_without_a_service) {
    EXPECT_EQ(std::vector<std::string>{"192.168.1.8:27015"}, peerInviteAddresses("BOTF-192.168.1.8:27015"));
    EXPECT_EQ(std::vector<std::string>{"100.77.158.113:27015"}, peerInviteAddresses("BoTf-100.77.158.113:27015"));
    EXPECT_EQ(std::vector<std::string>{"[2001:db8::12]:27015"}, peerInviteAddresses("BOTF-[2001:DB8::12]:27015"));
    EXPECT_TRUE(peerInviteAddresses("BOTF-example.org:27015").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-tcp://127.0.0.1:27015").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-127.0.0.1:65536").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-127.0.0.1:0").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-2001:DB8::12:27015").empty());
    EXPECT_TRUE(peerInviteAddresses("K7QM-4TXR").empty());
    const std::vector<std::string> both {"[2001:db8::12]:27015", "8.8.4.4:49155"};
    EXPECT_EQ(both, peerInviteAddresses("BOTF-[2001:DB8::12]:27015,8.8.4.4:49155"));
    EXPECT_TRUE(peerInviteAddresses("BOTF-[2001:DB8::12]:27015,").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-8.8.4.4:49155,8.8.4.4:49155").empty());
    EXPECT_EQ("BOTF-[2001:db8::12]:27015,8.8.4.4:49155",
              combinePeerInvites("BOTF-[2001:DB8::12]:27015", "BOTF-8.8.4.4:49155"));
    EXPECT_EQ("BOTF-8.8.4.4:49155", combinePeerInvites({}, "BOTF-8.8.4.4:49155"));
    EXPECT_EQ("BOTF-[2001:db8::12]:27015", combinePeerInvites("BOTF-[2001:db8::12]:27015", {}));
    EXPECT_TRUE(combinePeerInvites({}, {}).empty());
}

TEST(NetJoinCode, internet_invites_append_lan_routes_up_to_the_cap) {
    // Public routes first, then LAN routes for a guest on the host's network.
    const std::vector<std::string> lan {"BOTF-192.168.1.10:27015", "BOTF-[fd12:3456::10]:27015"};
    const auto invite = combinePeerInvites("BOTF-[2001:db8::12]:27015", "BOTF-8.8.4.4:49155", lan);
    EXPECT_EQ("BOTF-[2001:db8::12]:27015,8.8.4.4:49155,192.168.1.10:27015,[fd12:3456::10]:27015", invite);
    const std::vector<std::string> routes {"[2001:db8::12]:27015", "8.8.4.4:49155", "192.168.1.10:27015", "[fd12:3456::10]:27015"};
    EXPECT_EQ(routes, peerInviteAddresses(invite));
    EXPECT_EQ(invite, normalizePeerInvite(invite));
    EXPECT_EQ(invite, sanitizeJoinEntry("join: " + invite + " see you there"));

    // Only the mapped IPv4 route: LAN routes follow it.
    EXPECT_EQ("BOTF-8.8.4.4:49155,192.168.1.10:27015", combinePeerInvites({}, "BOTF-8.8.4.4:49155", {lan.front()}));
    // Without a public route the internet invite stays empty: the LAN invite covers that.
    EXPECT_TRUE(combinePeerInvites({}, {}, lan).empty());
    // A repeated, malformed or surplus route is dropped, never the public ones.
    EXPECT_EQ("BOTF-8.8.4.4:49155,192.168.1.10:27015,10.0.0.2:27015,172.16.0.2:27015",
              combinePeerInvites({}, "BOTF-8.8.4.4:49155",
                                 {"BOTF-192.168.1.10:27015", "BOTF-8.8.4.4:49155", "garbage", "BOTF-10.0.0.2:27015",
                                  "BOTF-172.16.0.2:27015", "BOTF-192.168.0.2:27015"}));
}

TEST(NetJoinCode, multi_route_invites_stay_bounded_and_parse_old_forms) {
    // One- and two-route invites from earlier builds still parse unchanged.
    EXPECT_EQ("BOTF-192.168.1.8:27015", normalizePeerInvite("BOTF-192.168.1.8:27015"));
    EXPECT_EQ("BOTF-[2001:db8::12]:27015,8.8.4.4:49155", normalizePeerInvite("BOTF-[2001:DB8::12]:27015,8.8.4.4:49155"));
    // Three or four routes of any family mix.
    EXPECT_EQ(3u, peerInviteAddresses("BOTF-[2001:DB8::12]:27015,8.8.4.4:49155,127.0.0.1:99").size());
    EXPECT_EQ(2u, peerInviteAddresses("BOTF-8.8.4.4:49155,192.168.1.10:27015").size());
    // More than kMaxPeerInviteCandidates, a repeat in any position, or an empty route: invalid.
    EXPECT_TRUE(peerInviteAddresses("BOTF-1.1.1.1:1,2.2.2.2:2,3.3.3.3:3,4.4.4.4:4,5.5.5.5:5").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-1.1.1.1:1,2.2.2.2:2,1.1.1.1:1").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-[2001:db8::1]:1,2.2.2.2:2,[2001:DB8:0::1]:1").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-1.1.1.1:1,,2.2.2.2:2").empty());
    EXPECT_TRUE(peerInviteAddresses("BOTF-1.1.1.1:1,2.2.2.2:2,example.org:3").empty());
    // The longest possible invite (four full IPv6 routes) fits the length bound.
    std::string longest = "BOTF-";
    for (int i = 0; i < 4; ++i) {
        longest += (i ? "," : "") + std::string("[fd00:1111:2222:3333:4444:5555:6666:777") + std::to_string(i) + "]:65535";
    }
    ASSERT_LE(longest.size(), kMaxPeerInviteLength);
    EXPECT_EQ(4u, peerInviteAddresses(longest).size());
    EXPECT_EQ(longest, sanitizeJoinEntry(longest));
    EXPECT_TRUE(peerInviteAddresses(longest + std::string(kMaxPeerInviteLength, ' ')).size() == 4u)
        << "surrounding whitespace is trimmed before the length check";
    // A partially typed long invite is kept while the player types it.
    const auto partial = longest.substr(0, longest.size() - 3);
    EXPECT_EQ(partial.size(), sanitizeJoinEntry(partial).size());
}

TEST(NetJoinCode, peer_invite_input_boundaries_and_canonical_ipv6) {
    for (auto invalid : {"BOTF-", "BOTF-[]:1", "BOTF-[1.2.3.4]:27015", "BOTF-[::1]", "BOTF-1.2.3.4:27015/", "BOTF-1.2.3.4: 27015"}) {
        EXPECT_TRUE(normalizePeerInvite(invalid).empty()) << invalid;
    }
    EXPECT_TRUE(normalizePeerInvite("BOTF-" + std::string(1000, '1') + ":27015").empty());
    EXPECT_EQ("BOTF-192.168.1.8:27015", normalizePeerInvite("  BOTF-192.168.1.8:27015 \n"));
    EXPECT_EQ(normalizePeerInvite("BOTF-[2001:DB8::12]:27015"), normalizePeerInvite("botf-[2001:db8:0:0:0:0:0:12]:27015"));
}

TEST(NetJoinCode, extracts_chat_invites_without_combining_words) {
    EXPECT_EQ("BOTF-[2001:db8::1]:27015,8.8.4.4:49155", sanitizeJoinEntry("join: BOTF-[2001:DB8::1]:27015,8.8.4.4:49155 thanks"));
    EXPECT_EQ("BOTF-1.2.3.4:27015", sanitizeJoinEntry("join me: BOTF-1.2.3.4:27015 thanks!"));
    EXPECT_EQ("BOTF-[2001:db8::1]:27015", sanitizeJoinEntry("join me: botf-[2001:DB8::1]:27015\n"));
    // Sentence punctuation after the invite is not part of it.
    EXPECT_EQ("BOTF-1.2.3.4:27015", sanitizeJoinEntry("Join me at BOTF-1.2.3.4:27015."));
    EXPECT_EQ("BOTF-1.2.3.4:27015", sanitizeJoinEntry("BOTF-1.2.3.4:27015, see you there"));
    EXPECT_EQ("BOTF-1.2.3.4:27015", sanitizeJoinEntry("invite: BOTF-1.2.3.4:27015:"));
    EXPECT_EQ("BOTF-[2001:db8::1]:27015,8.8.4.4:49155", sanitizeJoinEntry("Use BOTF-[2001:DB8::1]:27015,8.8.4.4:49155..."));
    // A player typing a two-endpoint invite keeps the separator they just typed.
    EXPECT_EQ("BOTF-1.2.3.4:27015,", sanitizeJoinEntry("BOTF-1.2.3.4:27015,"));
    EXPECT_EQ("BOTF-[2001:DB8::1]:27015,", sanitizeJoinEntry("botf-[2001:db8::1]:27015,"));
    EXPECT_EQ("K7QM-4TXR", sanitizeJoinEntry("  k7qm-4txr  "));
    EXPECT_EQ("BOTF-", sanitizeJoinEntry("botf-"));
    EXPECT_TRUE(sanitizeJoinEntry(std::string(1000, 'A')).empty());
    EXPECT_TRUE(normalizeJoinCode(sanitizeJoinEntry("K7QM 4TXR")).empty());
}

TEST(NetJoinCode, selects_ipv4_gateway_before_virtual_or_ipv6_adapters) {
    std::vector<PeerInviteCandidate> candidates {
        {"172.20.0.1", false, 1, true},
        {"192.168.56.1", false, 1, true},
        {"2001:db8::1", true, 1},
        {"2001::1", true, 1},
        {"2002::1", true, 1},
        {"192.168.1.20", false, 1},
        {"192.168.1.10", true, 25},
        {"10.10.0.1", true, 1, true},
        {"100.77.1.2", false, 1, true, true}};
    auto invites = selectPeerInvites(candidates, 27015);
    EXPECT_EQ("BOTF-192.168.1.10:27015", invites.direct);
    EXPECT_EQ("BOTF-[2001:db8::1]:27015", invites.globalIpv6);
    EXPECT_TRUE(selectPeerInvites({{"2001::1"}, {"2002::1"}}, 27015).globalIpv6.empty());
    EXPECT_EQ("BOTF-100.77.1.2:27015", invites.tailscale);
    std::reverse(candidates.begin(), candidates.end());
    EXPECT_EQ(invites.direct, selectPeerInvites(candidates, 27015).direct);
    candidates.push_back({"192.168.2.10", true, 10});
    EXPECT_EQ("BOTF-192.168.2.10:27015", selectPeerInvites(candidates, 27015).direct);
    EXPECT_TRUE(selectPeerInvites({{"2001:db8::1", true}, {"127.0.0.1"}, {"169.254.1.2"}, {"224.0.0.1"}}, 27015).direct.empty());
    EXPECT_EQ("BOTF-192.168.1.20:27015", selectPeerInvites({{"192.168.1.20"}}, 27015).direct);
}

TEST(NetJoinCode, selects_private_lan_routes_for_the_internet_invite) {
    std::vector<PeerInviteCandidate> candidates {
        {"127.0.0.1", true, 1},
        {"169.254.10.2", true, 1},
        {"100.77.1.2", false, 1, true, true},          // Tailscale
        {"100.64.0.5", true, 1},                       // carrier-grade NAT on the WAN side
        {"203.0.113.7", true, 1},                      // public, not a LAN route
        {"192.168.56.1", false, 1, true},              // virtual switch
        {"fd7a:115c:a1e0::12", false, 1, false, true}, // Tailscale ULA
        {"fd7a:115c:a1e0::13", false, 1},              // Tailscale ULA, adapter not flagged
        {"fe80::1", true, 1},
        {"fd00:aa::1", false, 1, true},                // ULA on a virtual adapter
        {"2001:db8::1", true, 1},
        {"172.31.255.9", false, 50},
        {"fd12:3456::10", true, 30},
        {"10.1.2.3", true, 40},
        {"172.32.0.1", true, 1},                       // just outside 172.16.0.0/12
        {"192.168.1.10", true, 25}};
    auto invites = selectPeerInvites(candidates, 27015);
    // The best IPv4 adapter first, then one ULA, capped.
    const std::vector<std::string> lan {"BOTF-192.168.1.10:27015", "BOTF-[fd12:3456::10]:27015"};
    EXPECT_EQ(lan, invites.lan);
    ASSERT_LE(invites.lan.size(), kMaxLanInviteCandidates);
    std::reverse(candidates.begin(), candidates.end());
    EXPECT_EQ(lan, selectPeerInvites(candidates, 27015).lan);

    // No ULA: the second IPv4 adapter fills the slot.
    EXPECT_EQ((std::vector<std::string> {"BOTF-10.1.2.3:27015", "BOTF-172.31.255.9:27015"}),
              selectPeerInvites({{"172.31.255.9", false, 50}, {"10.1.2.3", true, 40}}, 27015).lan);
    // ULA-only networks still get a LAN route.
    EXPECT_EQ(std::vector<std::string> {"BOTF-[fd12:3456::10]:27015"}, selectPeerInvites({{"fd12:3456::10"}}, 27015).lan);
    // Nothing private: no LAN routes.
    EXPECT_TRUE(selectPeerInvites({{"127.0.0.1"}, {"100.64.0.5", true}, {"203.0.113.7", true}, {"fe80::1"}}, 27015).lan.empty());

    // The internet invite a host on that network copies.
    EXPECT_EQ("BOTF-[2001:db8::1]:27015,8.8.4.4:49155,192.168.1.10:27015,[fd12:3456::10]:27015",
              combinePeerInvites(invites.globalIpv6, "BOTF-8.8.4.4:49155", invites.lan));
}

TEST(NetJoinCode, service_addresses_and_base64) {
    std::string host;
    uint16_t port = 0;
    ASSERT_TRUE(parseServiceAddress("coop.example.org", host, port));
    EXPECT_EQ("coop.example.org", host);
    EXPECT_EQ(kDefaultServicePort, port);
    ASSERT_TRUE(parseServiceAddress("kc://10.0.0.5:27300/", host, port));
    EXPECT_EQ("10.0.0.5", host);
    EXPECT_EQ(27300, port);
    ASSERT_TRUE(parseServiceAddress("tcp://[::1]:9", host, port));
    EXPECT_EQ("::1", host);
    EXPECT_FALSE(parseServiceAddress("", host, port));
    EXPECT_FALSE(parseServiceAddress("host:0", host, port));
    EXPECT_FALSE(parseServiceAddress("host:99999", host, port));
    EXPECT_FALSE(parseServiceAddress("bad host", host, port));

    const uint8_t data[] {0, 1, 2, 250, 251, 252, 253};
    for (size_t n = 0; n <= sizeof(data); ++n) {
        auto text = base64Encode(data, n);
        std::vector<uint8_t> back;
        ASSERT_TRUE(base64Decode(text, back)) << text;
        EXPECT_EQ(std::vector<uint8_t>(data, data + n), back);
    }
    EXPECT_EQ("aGk=", base64Encode(reinterpret_cast<const uint8_t *>("hi"), 2));
    std::vector<uint8_t> out;
    EXPECT_FALSE(base64Decode("aGk", out));
    EXPECT_FALSE(base64Decode("a=Gk", out));
    EXPECT_FALSE(base64Decode("aG!k", out));
    EXPECT_FALSE(base64Decode("aGk=aGk=", out));
}

TEST(NetProtocol, snapshot_rejects_every_truncation_and_trailing_byte) {
    expectEveryTruncationRejected<Snapshot>(encode(sampleSnapshot()));
}

TEST(NetProtocol, snapshot_rejects_invalid_fields) {
    auto snapshot = sampleSnapshot();
    Snapshot out;

    auto zeroId = snapshot;
    zeroId.entities[1].state.id = 0;
    EXPECT_FALSE(decode(encode(zeroId), out));

    auto unknownField = snapshot;
    unknownField.entities[1].fields = 0x8000;
    EXPECT_FALSE(decode(encode(unknownField), out));

    auto badDoor = snapshot;
    badDoor.entities[0].state.doorState = 9;
    EXPECT_FALSE(decode(encode(badDoor), out));

    auto badFaction = snapshot;
    badFaction.entities[0].state.faction = static_cast<uint8_t>(kMaxFactions);
    EXPECT_FALSE(decode(encode(badFaction), out));
    auto noFaction = snapshot;
    noFaction.entities[0].state.faction = kNoFaction;
    EXPECT_TRUE(decode(encode(noFaction), out));
    EXPECT_EQ(kNoFaction, out.entities[0].state.faction);

    auto badFade = snapshot;
    badFade.world.fadeOpacity = 2.0f;
    EXPECT_FALSE(decode(encode(badFade), out));

    auto nanPosition = snapshot;
    nanPosition.entities[1].state.position.x = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(decode(encode(nanPosition), out));

    auto tooManyReplies = snapshot;
    tooManyReplies.world.conversation.replies.assign(kMaxReplies + 1, 1);
    EXPECT_FALSE(decode(encode(tooManyReplies), out));
}

TEST(NetProtocol, snapshot_carries_every_door_transition_including_the_second_side) {
    // Upstream's two-sided doors (#357) gave a door four transitions; the
    // reader stopped at 2, so a door swinging shut (sent as 3) or open to its
    // second side dropped every snapshot that carried it.
    auto snapshot = sampleSnapshot();
    Snapshot out;
    for (uint8_t transition : {kDoorStill, kDoorOpening1, kDoorClosing, kDoorOpening2}) {
        for (uint8_t state = 0; state <= kMaxDoorState; ++state) {
            auto door = snapshot;
            door.entities[0].state.doorState = state;
            door.entities[0].state.doorTransition = transition;
            ASSERT_TRUE(decode(encode(door), out)) << int(state) << "/" << int(transition) << ": " << lastSnapshotDecodeError();
            EXPECT_EQ(state, out.entities[0].state.doorState);
            EXPECT_EQ(transition, out.entities[0].state.doorTransition);
            EXPECT_EQ("", lastSnapshotDecodeError());
        }
    }
    auto bad = snapshot;
    bad.entities[0].state.doorTransition = kMaxDoorTransition + 1;
    EXPECT_FALSE(decode(encode(bad), out));
}

TEST(NetProtocol, a_failed_snapshot_decode_names_the_entity_and_field) {
    auto snapshot = sampleSnapshot();
    Snapshot out;
    auto id = std::to_string(snapshot.entities[0].state.id);

    auto badDoor = snapshot;
    badDoor.entities[0].state.doorTransition = kMaxDoorTransition + 1;
    ASSERT_FALSE(decode(encode(badDoor), out));
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("entity " + id + " door: door state out of range"))
        << lastSnapshotDecodeError();

    auto longAnim = snapshot;
    longAnim.entities[0].state.anim = std::string(kMaxStringBytes + 1, 'a');
    ASSERT_FALSE(decode(encode(longAnim), out));
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("entity " + id + " anim: string over the length limit"))
        << lastSnapshotDecodeError();
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("(length 129)")) << lastSnapshotDecodeError();

    auto nanFade = snapshot;
    nanFade.world.fadeOpacity = std::numeric_limits<float>::quiet_NaN();
    ASSERT_FALSE(decode(encode(nanFade), out));
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("world fade: non-finite float")) << lastSnapshotDecodeError();

    auto replies = snapshot;
    replies.world.conversation.replies.assign(kMaxReplies + 1, 1);
    ASSERT_FALSE(decode(encode(replies), out));
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("world conversation: too many replies")) << lastSnapshotDecodeError();

    auto bytes = encode(snapshot);
    bytes.push_back(0);
    ASSERT_FALSE(decode(bytes, out));
    EXPECT_NE(std::string::npos, lastSnapshotDecodeError().find("left over")) << lastSnapshotDecodeError();

    ASSERT_TRUE(decode(encode(snapshot), out));
    EXPECT_EQ("", lastSnapshotDecodeError()) << "a success clears the reason";
}

TEST(NetProtocol, command_round_trips_and_is_bounded) {
    Command command;
    command.seq = 17;
    command.generation = 42;
    command.type = CommandType::UseItem;
    command.actor = 9;
    command.target = 42;
    command.point = {1.0f, 2.0f, 3.0f};
    command.run = false;
    command.param = 5;
    command.item = "g_i_medeqpmnt01";
    auto bytes = encode(command);
    Command out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(17u, out.seq);
    EXPECT_EQ(42u, out.generation);
    EXPECT_EQ(CommandType::UseItem, out.type);
    EXPECT_EQ(9u, out.actor);
    EXPECT_EQ(42u, out.target);
    EXPECT_EQ(command.point, out.point);
    EXPECT_FALSE(out.run);
    EXPECT_EQ(5, out.param);
    EXPECT_EQ("g_i_medeqpmnt01", out.item);
    expectEveryTruncationRejected<Command>(bytes);

    for (uint8_t type : {0, 40, 255}) {
        auto bad = bytes;
        bad[5] = type; // type byte follows the u32 sequence number
        EXPECT_FALSE(decode(bad, out)) << int(type);
    }
    command.point.x = 1e9f;
    EXPECT_FALSE(decode(encode(command), out));
    command.point.x = 1.0f;
    command.item = std::string(100, 'i');
    EXPECT_FALSE(decode(encode(command), out));

    std::vector<uint8_t> oversized(kMaxClientMessageBytes + 1, 0);
    oversized[0] = static_cast<uint8_t>(MessageType::Command);
    EXPECT_FALSE(decode(oversized, out));
}

// The target menu's combat picks reach the host whole: the feat a guest chose
// rides in the command's parameter, and the round the host queues for it
// comes back as a full combat queue of feat entries (playtest 2026-12-06).
TEST(NetProtocol, a_guests_combat_picks_and_their_queue_round_trip) {
    std::vector<QueueEntry> queued;
    for (auto [type, feat] : {std::pair {CommandType::Attack, 0}, {CommandType::UseFeat, 8}, {CommandType::UseFeat, 11},
                              {CommandType::UseFeat, 28}}) {
        Command command;
        command.seq = 30;
        command.type = type;
        command.actor = 339;
        command.target = 23;
        command.param = feat;
        Command out;
        ASSERT_TRUE(decode(encode(command), out)) << commandTypeName(type);
        EXPECT_EQ(type, out.type);
        EXPECT_EQ(339u, out.actor);
        EXPECT_EQ(23u, out.target);
        EXPECT_EQ(feat, out.param) << "the feat travels with the pick";
        queued.push_back(feat ? QueueEntry {kQueueFeat, static_cast<uint16_t>(feat)} : QueueEntry {kQueueAttack, 0});
    }
    ASSERT_EQ(kMaxQueueEntries, queued.size());

    auto snapshot = sampleSnapshot();
    snapshot.entities[0].state.queue = queued;
    Snapshot out;
    ASSERT_TRUE(decode(encode(snapshot), out));
    ASSERT_FALSE(out.entities.empty());
    EXPECT_EQ(queued, out.entities[0].state.queue) << "all four entries, the feats with their ids";
}

TEST(NetProtocol, command_result_must_be_consistent) {
    CommandResult ok {3, true, CommandReject::None, 100};
    CommandResult out;
    ASSERT_TRUE(decode(encode(ok), out));
    EXPECT_TRUE(out.accepted);
    CommandResult rejected {4, false, CommandReject::TargetTooFar, 101};
    ASSERT_TRUE(decode(encode(rejected), out));
    EXPECT_EQ(CommandReject::TargetTooFar, out.reason);
    CommandResult contradictory {5, true, CommandReject::Busy, 0};
    EXPECT_FALSE(decode(encode(contradictory), out));
    CommandResult unknownReason {6, false, static_cast<CommandReject>(99), 0};
    EXPECT_FALSE(decode(encode(unknownReason), out));
}

TEST(NetProtocol, message_directions_partition_the_types) {
    for (uint8_t value = 1; value <= 15; ++value) {
        auto type = static_cast<MessageType>(value);
        if (type == MessageType::Bye) {
            EXPECT_TRUE(isClientMessage(type) && isHostMessage(type));
            continue;
        }
        EXPECT_NE(isClientMessage(type), isHostMessage(type)) << messageTypeName(type);
    }
    EXPECT_FALSE(peekType({}).has_value());
    EXPECT_FALSE(peekType({0}).has_value());
    EXPECT_FALSE(peekType({16}).has_value());
    EXPECT_EQ(MessageType::Snapshot, *peekType({7}));
}

TEST(NetProtocol, n2_session_commands_round_trip) {
    for (auto type : {CommandType::Ready, CommandType::Pause, CommandType::TakeItem, CommandType::CloseContainer,
                      CommandType::PickSlot}) {
        Command command;
        command.seq = 1;
        command.type = type;
        command.target = 77;
        command.param = 1;
        command.item = "end_trask";
        Command out;
        ASSERT_TRUE(decode(encode(command), out)) << commandTypeName(type);
        EXPECT_EQ(type, out.type);
        EXPECT_EQ(77u, out.target);
    }
    CommandResult refused {9, false, CommandReject::HostLeadsConversation, 5};
    CommandResult out;
    ASSERT_TRUE(decode(encode(refused), out));
    EXPECT_STREQ("host_leads_conversation", commandRejectName(out.reason));
    CommandResult last {9, false, CommandReject::ContainerNotOpen, 5};
    EXPECT_TRUE(decode(encode(last), out));
}

TEST(NetProtocol, notice_round_trips_and_rejects_control_characters) {
    Notice notice {NoticeKind::Refusal, "The host leads conversations"};
    auto bytes = encode(notice);
    Notice out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(NoticeKind::Refusal, out.kind);
    EXPECT_EQ(notice.text, out.text);
    expectEveryTruncationRejected<Notice>(bytes);
    notice.text = "bad\nline";
    EXPECT_FALSE(decode(encode(notice), out));
    bytes[1] = 9;
    EXPECT_FALSE(decode(bytes, out));
}

TEST(NetProtocol, container_view_round_trips_and_is_bounded) {
    ContainerView view;
    view.container = 55;
    view.items.push_back({101, "g_w_blstrpstl001", "G_W_BLSTRPSTL001", 1});
    view.items.push_back({102, "g_i_medeqpmnt01", "G_I_MEDEQPMNT01", 3});
    auto bytes = encode(view);
    ContainerView out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(55u, out.container);
    EXPECT_TRUE(out.open);
    ASSERT_EQ(2u, out.items.size());
    EXPECT_EQ(102u, out.items[1].id);
    EXPECT_EQ(3, out.items[1].stack);
    expectEveryTruncationRejected<ContainerView>(bytes);

    auto badRef = view;
    badRef.items[0].resref = "../x";
    EXPECT_FALSE(decode(encode(badRef), out));
    auto zeroStack = view;
    zeroStack.items[0].stack = 0;
    EXPECT_FALSE(decode(encode(zeroStack), out));
    auto zeroId = view;
    zeroId.items[1].id = 0;
    EXPECT_FALSE(decode(encode(zeroId), out));
    auto tooMany = view;
    tooMany.items.assign(kMaxContainerItems + 1, view.items[0]);
    EXPECT_FALSE(decode(encode(tooMany), out));
    ContainerView closed;
    closed.container = 55;
    closed.open = false;
    ASSERT_TRUE(decode(encode(closed), out));
    EXPECT_FALSE(out.open);
}

TEST(NetProtocol, ready_check_round_trips_and_is_bounded) {
    ReadyCheck check;
    check.id = 3;
    check.state = ReadyState::Active;
    check.initiator = "Host";
    check.destination = "end_m01ab";
    check.secondsLeft = 27;
    check.players.push_back({"Host", ReadyAnswer::Ready, false});
    check.players.push_back({"Guest", ReadyAnswer::Pending, true});
    auto bytes = encode(check);
    ReadyCheck out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(ReadyState::Active, out.state);
    EXPECT_EQ("end_m01ab", out.destination);
    EXPECT_EQ(27, out.secondsLeft);
    ASSERT_EQ(2u, out.players.size());
    EXPECT_EQ(ReadyAnswer::Pending, out.players[1].answer);
    EXPECT_TRUE(out.players[1].busy);
    expectEveryTruncationRejected<ReadyCheck>(bytes);
    auto badState = check;
    badState.state = static_cast<ReadyState>(7);
    EXPECT_FALSE(decode(encode(badState), out));
    auto badAnswer = check;
    badAnswer.players[0].answer = static_cast<ReadyAnswer>(5);
    EXPECT_FALSE(decode(encode(badAnswer), out));
    auto crowd = check;
    crowd.players.assign(kMaxReadyPlayers + 1, check.players[0]);
    EXPECT_FALSE(decode(encode(crowd), out));
}

TEST(NetProtocol, facing_quantizes_within_a_hundredth_of_a_degree) {
    for (float f : {0.0f, 0.001f, 1.0f, 3.14159f, 6.2f, -1.0f, 7.0f}) {
        float wrapped = std::fmod(f, 6.28318530718f);
        if (wrapped < 0.0f) {
            wrapped += 6.28318530718f;
        }
        float back = dequantizeFacing(quantizeFacing(f));
        float error = std::fabs(back - wrapped);
        error = std::min(error, 6.28318530718f - error);
        EXPECT_LT(error, 1e-4f) << f;
    }
}

TEST(NetProtocol, diff_names_each_changed_field_and_ignores_noise) {
    auto base = sampleEntity();
    EXPECT_EQ(0, diffEntity(base, base));

    auto moved = base;
    moved.position.x += 0.0005f;
    EXPECT_EQ(0, diffEntity(base, moved)) << "sub-millimetre motion is noise";
    moved.position.x += 0.01f;
    EXPECT_EQ(kFieldPosition, diffEntity(base, moved));

    auto hurt = base;
    hurt.hp = 3;
    EXPECT_EQ(kFieldVitals, diffEntity(base, hurt));

    auto dead = base;
    dead.dead = true;
    EXPECT_EQ(kFieldVitals, diffEntity(base, dead));

    auto swung = base;
    swung.anim = "g8a2";
    EXPECT_EQ(kFieldAnim, diffEntity(base, swung));

    auto rearmed = base;
    rearmed.armor = "g_a_class4001";
    EXPECT_EQ(kFieldWeapons, diffEntity(base, rearmed));

    auto opening = base;
    opening.doorTransition = 1;
    EXPECT_EQ(kFieldDoor, diffEntity(base, opening));

    auto unlocked = base;
    unlocked.locked = true;
    EXPECT_EQ(kFieldOpenLock, diffEntity(base, unlocked));

    auto turned = base;
    turned.facing += 0.1f;
    EXPECT_EQ(kFieldFacing, diffEntity(base, turned));

    auto retarget = base;
    retarget.attackTarget = 8;
    EXPECT_EQ(kFieldTarget, diffEntity(base, retarget));

    // ChangeToStandardFaction on the host: only the faction travels.
    auto turned_hostile = base;
    turned_hostile.faction = 3;
    EXPECT_EQ(kFieldFaction, diffEntity(base, turned_hostile));
    EXPECT_EQ(kFieldFaction, exactDiffEntity(base, turned_hostile));
    EntityState merged = base;
    mergeEntity(merged, turned_hostile, kFieldFaction);
    EXPECT_EQ(3, merged.faction);
    mergeEntity(merged, base, kFieldPosition);
    EXPECT_EQ(3, merged.faction) << "a delta without the faction keeps it";
}

TEST(NetProtocol, diff_ignores_small_anim_speed_jitter_and_flags_zero_crossing) {
    auto base = sampleEntity();
    base.animSpeed = 1.0f;

    auto jitter = base;
    jitter.animSpeed = 1.04f;
    EXPECT_EQ(0, diffEntity(base, jitter)) << "sub-epsilon animSpeed jitter does not churn kFieldAnim";
    EXPECT_EQ(kFieldAnim, exactDiffEntity(base, jitter)) << "exactDiffEntity remains exact for wire deltas";

    auto faster = base;
    faster.animSpeed = 1.06f;
    EXPECT_EQ(kFieldAnim, diffEntity(base, faster));

    auto stopped = base;
    stopped.animSpeed = 0.0f;
    auto crawling = stopped;
    crawling.animSpeed = 0.01f;
    EXPECT_EQ(kFieldAnim, diffEntity(stopped, crawling)) << "leaving zero animSpeed is always detected";
    EXPECT_EQ(kFieldAnim, diffEntity(crawling, stopped)) << "reaching zero animSpeed is always detected";
    EXPECT_EQ(0, diffEntity(stopped, stopped));

    // Host-only anim bookkeeping does not affect diffs, and travels with kFieldAnim in mergeEntity.
    auto bookkept = base;
    bookkept.animLength = 2.5f;
    bookkept.animFinished = true;
    EXPECT_EQ(0, diffEntity(base, bookkept));
    EXPECT_EQ(0, exactDiffEntity(base, bookkept));
    EntityState dst = base;
    mergeEntity(dst, bookkept, kFieldPosition);
    EXPECT_EQ(0.0f, dst.animLength);
    EXPECT_FALSE(dst.animFinished);
    mergeEntity(dst, bookkept, kFieldAnim);
    EXPECT_FLOAT_EQ(2.5f, dst.animLength);
    EXPECT_TRUE(dst.animFinished);
}

TEST(NetProtocol, merge_copies_only_the_masked_fields) {
    EntityState dst;
    dst.id = 42;
    auto src = sampleEntity();
    mergeEntity(dst, src, kFieldPosition | kFieldVitals);
    EXPECT_EQ(src.position, dst.position);
    EXPECT_EQ(src.hp, dst.hp);
    EXPECT_TRUE(dst.anim.empty());
    EXPECT_TRUE(dst.tag.empty());
    mergeEntity(dst, src, kFieldIdentity);
    EXPECT_EQ(src.tag, dst.tag);
    EXPECT_EQ(src.key, dst.key);
}

TEST(NetFingerprint, covers_key_modules_and_tlk) {
    auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "Modules");
    auto write = [](const std::filesystem::path &path, const std::string &text) {
        std::ofstream out(path, std::ios::binary);
        out << text;
    };
    write(root / "chitin.key", "KEY V1  data");
    write(root / "dialog.tlk", "TLK V3.0 lines");
    write(root / "Modules" / "END_M01AA.rim", "rim");
    write(root / "Modules" / "end_m01ab.rim", "rim2");

    auto a = fingerprintInstall(root);
    EXPECT_TRUE(a.present);
    EXPECT_NE(0u, a.key);
    EXPECT_NE(0u, a.tlk);
    EXPECT_EQ(a, fingerprintInstall(root)) << "fingerprints are stable";
    EXPECT_EQ("", fingerprintDifference(a, a));

    write(root / "Modules" / "end_m01ab.rim", "RIM2");
    auto edited = fingerprintInstall(root);
    EXPECT_FALSE(installsCompatible(a, edited)) << "equal-sized module edits must differ";

    std::filesystem::create_directories(root / "Override" / "nested");
    write(root / "Override" / "nested" / "script.ncs", "script A");
    auto modded = fingerprintInstall(root);
    EXPECT_FALSE(installsCompatible(edited, modded));
    write(root / "Override" / "nested" / "script.ncs", "script B");
    auto modified = fingerprintInstall(root);
    EXPECT_FALSE(installsCompatible(modded, modified)) << "Override bytes, not sizes";
    std::filesystem::create_directories(root / "saves");
    write(root / "saves" / "test.sav", "private save");
    write(root / "engine.log", "different runtime log");
    EXPECT_EQ(modified, fingerprintInstall(root)) << "runtime files are excluded";

    write(root / "Override" / "nested" / "script.ncs.BAK", "backup from another install");
    write(root / "Override" / "Thumbs.db", "Windows folder metadata");
    write(root / "Override" / ".DS_Store", "macOS folder metadata");
    EXPECT_EQ(modified, fingerprintInstall(root)) << "unmounted Override artifacts are excluded";
    const auto overrideTextures = root / "Override" / "textures.erf";
    write(overrideTextures, "separately mounted K1 texture archive");
    EXPECT_FALSE(installsCompatible(modified, fingerprintInstall(root)));
    std::filesystem::remove(overrideTextures);

    std::filesystem::remove(root / "Override" / "nested" / "script.ncs");
    EXPECT_EQ(edited, fingerprintInstall(root)) << "empty directories do not alter content";

    for (const auto *extension : {"nwm", "mod", "sav", "erf", "hak"}) {
        const auto archive = root / (std::string("players.") + extension);
        const auto beforeArchive = fingerprintInstall(root);
        write(archive, "archive A");
        const auto withArchive = fingerprintInstall(root);
        EXPECT_TRUE(withArchive.present) << extension;
        EXPECT_FALSE(installsCompatible(beforeArchive, withArchive)) << "root archive " << extension;
        write(archive, "archive B");
        EXPECT_FALSE(installsCompatible(withArchive, fingerprintInstall(root))) << "same-sized root archive edit " << extension;
        std::filesystem::remove(archive);
        EXPECT_EQ(beforeArchive, fingerprintInstall(root)) << extension;
    }

    std::filesystem::create_directories(root / "nwm");
    write(root / "nwm" / "custom.nwm", "module A");
    auto nwm = fingerprintInstall(root);
    EXPECT_TRUE(nwm.present);
    EXPECT_FALSE(installsCompatible(edited, nwm)) << "default nwm module sources are included";
    write(root / "nwm" / "custom.nwm", "module B");
    EXPECT_FALSE(installsCompatible(nwm, fingerprintInstall(root))) << "same-sized nwm edit";
    std::filesystem::remove_all(root / "nwm");
    write(root / "nwm", "not a directory");
    EXPECT_FALSE(fingerprintInstall(root).present) << "invalid resource roots fail closed";
    std::filesystem::remove(root / "nwm");

    write(root / "Modules" / "end_m01ab.rim", "rim22");
    auto sized = fingerprintInstall(root);
    EXPECT_EQ(a.key, sized.key);
    EXPECT_NE(a.modules, sized.modules);
    EXPECT_EQ("modules", fingerprintDifference(a, sized));

    write(root / "dialog.tlk", "TLK V3.0 other");
    auto tlk = fingerprintInstall(root);
    EXPECT_EQ("tlk", fingerprintDifference(sized, tlk));

    write(root / "chitin.key", "KEY V1  more");
    EXPECT_EQ("key", fingerprintDifference(tlk, fingerprintInstall(root)));

    Fingerprint absent;
    EXPECT_EQ("missing, unreadable or ambiguous resources", fingerprintDifference(a, absent));
    EXPECT_EQ("missing, unreadable or ambiguous resources", fingerprintDifference(absent, absent));
    EXPECT_EQ("absent", describeFingerprint(absent));
    EXPECT_FALSE(fingerprintInstall(root / "missing").present) << "missing install does not throw";
    std::filesystem::remove(root / "dialog.tlk");
    EXPECT_FALSE(fingerprintInstall(root).present) << "missing talk table fails closed";
    write(root / "dialog.tlk", "TLK V3.0 lines");
    std::filesystem::remove(root / "chitin.key");
    auto incomplete = fingerprintInstall(root);
    EXPECT_FALSE(incomplete.present);
    EXPECT_FALSE(installsCompatible(incomplete, incomplete));
    std::filesystem::remove_all(root);
}

TEST(NetFingerprint, case_and_creation_order_do_not_change_resource_fingerprints) {
    auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_case_order";
    std::filesystem::remove_all(root);
    auto first = root / "first";
    auto second = root / "second";
    std::filesystem::create_directories(first / "Override");
    std::filesystem::create_directories(second / "override");
    auto write = [](const std::filesystem::path &path, const std::string &text) {
        std::ofstream out(path, std::ios::binary);
        out << text;
    };
    write(first / "CHITIN.KEY", "key");
    write(first / "DIALOG.TLK", "tlk");
    write(first / "Override" / "A.ncs", "A");
    write(first / "Override" / "b.ncs", "B");
    write(second / "override" / "B.NCS", "B");
    write(second / "override" / "a.NCS", "A");
    write(second / "dialog.tlk", "tlk");
    write(second / "chitin.key", "key");
    auto a = fingerprintInstall(first);
    EXPECT_TRUE(a.present);
    EXPECT_EQ(a, fingerprintInstall(second));
    std::filesystem::remove_all(root);
}

TEST(NetFingerprint, ambiguous_case_collisions_fail_closed) {
    auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_case_collision";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "override");
    if (!std::filesystem::create_directory(root / "Override")) {
        std::filesystem::remove_all(root);
        GTEST_SKIP() << "filesystem cannot represent case-distinct sibling directories";
    }
    auto write = [](const std::filesystem::path &path, const std::string &text) {
        std::ofstream out(path, std::ios::binary);
        out << text;
    };
    write(root / "chitin.key", "key");
    write(root / "dialog.tlk", "tlk");
    write(root / "override" / "script.ncs", "lowercase");
    write(root / "Override" / "script.ncs", "uppercase");
    EXPECT_FALSE(fingerprintInstall(root).present) << "exact lowercase root must not hide a sibling";
    std::filesystem::remove_all(root / "Override");
    EXPECT_TRUE(fingerprintInstall(root).present);
    write(root / "CHITIN.KEY", "other key");
    EXPECT_FALSE(fingerprintInstall(root).present) << "required-file lookup is also unambiguous";
    std::filesystem::remove(root / "CHITIN.KEY");
    write(root / "override" / "SCRIPT.NCS", "other script");
    EXPECT_FALSE(fingerprintInstall(root).present) << "colliding resource names fail closed";
    std::filesystem::remove_all(root);
}

namespace {

// A scan that starts after the reuse window for everything changed so far has
// passed. Change times cannot be backdated, so the scan is told a later start
// time instead of the test sleeping through the window. The files' own
// timestamps stay real, and the window check compares them as in the game.
std::chrono::system_clock::time_point afterReuseWindow() {
    return std::chrono::system_clock::now() + std::chrono::milliseconds(3100);
}

// Long enough for two changes on either side of it to get different change
// times on every filesystem the cache supports.
void letChangeTimeAdvance() {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

} // namespace

TEST(NetFingerprint, persistent_cache_matches_uncached_skips_rehash_and_invalidates_edits) {
    auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_cache";
    std::filesystem::remove_all(root);
    auto game = root / "game";
    auto cacheFile = root / "cache" / "coop-fingerprint-k1.cache";
    std::filesystem::create_directories(game / "Override");
    auto write = [](const std::filesystem::path &path, const std::string &text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    };
    write(game / "chitin.key", "key-bytes-v1");
    write(game / "dialog.tlk", "tlk-bytes-v1");
    write(game / "Override" / "k_mod.ncs", "mod-bytes-v1");

    // Last-write times may be restored by installers; change time cannot be backdated
    // through that API. The scans below start after the real metadata change has
    // aged out of the reuse window.
    auto older = std::filesystem::file_time_type::clock::now() - std::chrono::seconds(30);
    for (const auto &p : {game / "chitin.key", game / "dialog.tlk", game / "Override" / "k_mod.ncs"}) {
        std::filesystem::last_write_time(p, older);
    }

    auto uncached = fingerprintInstall(game);
    ASSERT_TRUE(uncached.present);

    uint64_t coldBytes = 0;
    uint64_t coldFiles = 0;
    uint64_t coldCached = 0;
    const auto aged = afterReuseWindow();
    auto cold = fingerprintInstallAt(aged, game, [&](uint64_t b) { coldBytes += b; return true; }, cacheFile,
                                     [&](bool fromCache) {
                                         ++coldFiles;
                                         if (fromCache) ++coldCached;
                                     });
    EXPECT_EQ(uncached, cold);
    EXPECT_GT(coldBytes, 0u);
    EXPECT_EQ(3u, coldFiles) << "chitin.key, dialog.tlk and the Override file are reported";
    EXPECT_EQ(0u, coldCached) << "a first scan reads every covered file";
    // Unsupported filesystems need not create an empty cache.
    EXPECT_FALSE(std::filesystem::exists(game / "coop-fingerprint-k1.cache")) << "cache must stay outside game install";

    // Warm scans still verify each file, even when hashing reads no bytes.
    uint64_t warmBytes = 0;
    uint64_t warmFiles = 0;
    uint64_t warmCached = 0;
    auto warm = fingerprintInstallAt(
        aged, game, [&](uint64_t b) { warmBytes += b; return true; }, cacheFile, [&](bool fromCache) {
            ++warmFiles;
            if (fromCache) ++warmCached;
        });
    EXPECT_EQ(uncached, warm);
    EXPECT_EQ(3u, warmFiles);
    std::ifstream cached(cacheFile);
    std::string cacheLine;
    size_t cacheLines = 0;
    while (std::getline(cached, cacheLine)) ++cacheLines;
    cached.close();
    // Unsupported filesystems deliberately store no entries and re-read bytes.
    EXPECT_EQ(cacheLines > 2 ? 0u : coldBytes, warmBytes);
    EXPECT_EQ(cacheLines > 2 ? warmFiles : 0u, warmCached)
        << "warm activity distinguishes reused digests from files whose bytes were read";
#ifdef _WIN32
    // This test's standard Windows scratch volume is NTFS: retain its benefit.
    EXPECT_EQ(0u, warmBytes);
#endif

    // Same-size edit inside the racy window must re-hash and detect the change immediately.
    // This scan and every uncached one use the real clock.
    write(game / "Override" / "k_mod.ncs", "mod-bytes-v2");
    auto edited = fingerprintInstall(game, {}, cacheFile);
    EXPECT_NE(uncached, edited);
    EXPECT_EQ(fingerprintInstall(game), edited);

    // Populate a reusable cache, then simulate an installer overwriting bytes
    // while preserving file length and last-write time. Scan after the window so
    // this tests change identity rather than just recent-write protection.
    const auto mod = game / "Override" / "k_mod.ncs";
    std::filesystem::last_write_time(mod, older);
    edited = fingerprintInstallAt(afterReuseWindow(), game, {}, cacheFile);
    {
        // The edit below is only told apart if this scan stored the digest.
        std::ifstream populated(cacheFile);
        const std::string entries {std::istreambuf_iterator<char>(populated), {}};
        EXPECT_EQ(cacheLines > 2, entries.find("k_mod.ncs") != std::string::npos);
    }
    letChangeTimeAdvance();
    write(mod, "mod-bytes-v3");
    std::filesystem::last_write_time(mod, older);
    auto preservedTimeEdit = fingerprintInstallAt(afterReuseWindow(), game, {}, cacheFile);
    EXPECT_TRUE(preservedTimeEdit.present);
    EXPECT_NE(edited, preservedTimeEdit);
    EXPECT_EQ(fingerprintInstall(game), preservedTimeEdit);

    // Atomic replacement is another common installer path. The path and mtime
    // remain unchanged; file identity must invalidate the previous entry.
    const auto replacement = root / "replacement.ncs";
    write(replacement, "mod-bytes-v4");
    std::filesystem::last_write_time(replacement, older);
    std::filesystem::remove(mod);
    std::filesystem::rename(replacement, mod);
    edited = fingerprintInstallAt(afterReuseWindow(), game, {}, cacheFile);
    EXPECT_TRUE(edited.present);
    EXPECT_NE(preservedTimeEdit, edited);
    EXPECT_EQ(fingerprintInstall(game), edited);

    // Corrupted cache file falls back cleanly to full hashing.
    write(cacheFile, "corrupted-garbage\n");
    auto recovered = fingerprintInstall(game, {}, cacheFile);
    EXPECT_EQ(edited, recovered);

    std::filesystem::remove_all(root);
}

TEST(NetFingerprint, changing_file_during_hash_is_not_published) {
    const auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_race";
    std::filesystem::remove_all(root);
    const auto game = root / "game";
    std::filesystem::create_directories(game);
    const auto key = game / "chitin.key";
    const auto cache = root / "digest.cache";
    { std::ofstream out(key, std::ios::binary); out << std::string(131072, 'A'); }
    { std::ofstream out(game / "dialog.tlk"); out << "tlk"; }
    const auto originalTime = std::filesystem::last_write_time(key);
    const auto original = fingerprintInstall(game);
    bool attempted = false;
    bool wrote = false;
    const auto result = fingerprintInstall(game, [&](uint64_t bytes) {
        if (bytes && !attempted) {
            attempted = true;
            {
                std::fstream out(key, std::ios::in | std::ios::out | std::ios::binary);
                if (out) {
                    out.seekp(65536);
                    out << std::string(65536, 'B');
                    out.flush();
                    wrote = out.good();
                }
            }
#ifdef _WIN32
            // The locked read must deny both a writer and an atomic replacement.
            EXPECT_FALSE(wrote);
            HANDLE writer = CreateFileW(key.c_str(), GENERIC_WRITE,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            const DWORD openError = GetLastError();
            EXPECT_EQ(INVALID_HANDLE_VALUE, writer);
            if (writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
            EXPECT_EQ(ERROR_SHARING_VIOLATION, openError);
            EXPECT_FALSE(DeleteFileW(key.c_str()));
            EXPECT_EQ(ERROR_SHARING_VIOLATION, GetLastError());
#else
            EXPECT_TRUE(wrote);
            std::filesystem::last_write_time(key, originalTime);
#endif
        }
        return true;
    }, cache);
    EXPECT_TRUE(attempted);
#ifdef _WIN32
    EXPECT_TRUE(result.present);
    EXPECT_EQ(original, result) << "a denied write must leave the complete original digest";
    EXPECT_EQ(std::string(131072, 'A'), [&] {
        std::ifstream in(key, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }());
#else
    EXPECT_FALSE(result.present);
    EXPECT_FALSE(std::filesystem::exists(cache));
#endif
    EXPECT_TRUE(fingerprintInstall(game).present);
    std::filesystem::remove_all(root);
}

#ifdef _WIN32
TEST(NetFingerprint, active_writer_blocks_hashing_and_cancellation_releases_read_handle) {
    const auto root = std::filesystem::temp_directory_path() / "reone_coop_fingerprint_writer";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "game");
    const auto game = root / "game";
    const auto key = game / "chitin.key";
    const auto cache = root / "digest.cache";
    { std::ofstream out(key); out << std::string(131072, 'A'); }
    { std::ofstream out(game / "dialog.tlk"); out << "tlk"; }
    // Scans start after the reuse window, so the cache holds chitin.key.
    const auto aged = afterReuseWindow();
    const auto original = fingerprintInstallAt(aged, game, {}, cache);
    ASSERT_TRUE(original.present);
    HANDLE writer = CreateFileW(key.c_str(), GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(INVALID_HANDLE_VALUE, writer);
    // A file that has to be read is refused while it is open for writing.
    EXPECT_FALSE(fingerprintInstall(game).present);
    EXPECT_EQ(0u, hashFile(key));
    // A stored digest is reused on the file's metadata, without opening its
    // contents (the open is what antivirus scans), so the writer is not seen.
    uint64_t reusedBytes = 0;
    EXPECT_EQ(original, fingerprintInstallAt(aged, game, [&](uint64_t bytes) { reusedBytes += bytes; return true; }, cache));
    EXPECT_EQ(0u, reusedBytes);
    CloseHandle(writer);
    EXPECT_EQ(original, fingerprintInstallAt(aged, game, {}, cache));
    bool cancelled = false;
    EXPECT_EQ(0u, hashFile(key, [&](uint64_t bytes) {
        if (bytes) { cancelled = true; return false; }
        return true;
    }));
    EXPECT_TRUE(cancelled);
    // A cancelled hash must not leave its exclusive read-sharing handle open.
    writer = CreateFileW(key.c_str(), GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(INVALID_HANDLE_VALUE, writer);
    CloseHandle(writer);
    std::filesystem::remove_all(root);
}
#endif

TEST(NetFingerprint, installs_of_other_languages_are_compatible_but_flag_the_tlk) {
    Fingerprint en;
    en.present = true;
    en.key = 1;
    en.modules = 2;
    en.tlk = 3;
    auto fr = en;
    fr.tlk = 4;
    EXPECT_TRUE(installsCompatible(en, fr));
    EXPECT_TRUE(tlkDiffers(en, fr));
    EXPECT_FALSE(tlkDiffers(en, en));

    auto otherKey = en;
    otherKey.key = 9;
    EXPECT_FALSE(installsCompatible(en, otherKey));
    auto otherModules = en;
    otherModules.modules = 9;
    EXPECT_FALSE(installsCompatible(en, otherModules));

    Fingerprint absent;
    EXPECT_FALSE(installsCompatible(en, absent));
    EXPECT_FALSE(installsCompatible(absent, absent));
    EXPECT_FALSE(tlkDiffers(en, absent));
}

TEST(NetTransport, loopback_delivers_in_order_and_reports_close) {
    auto [host, client] = createLoopbackPair();
    std::vector<TransportEvent> events;
    host->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(TransportEventType::Connected, events[0].type);
    auto connection = events[0].connection;
    events.clear();
    client->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(TransportEventType::Connected, events[0].type);

    EXPECT_TRUE(client->send(connection, {1, 2}, SendMode::Reliable));
    EXPECT_TRUE(client->send(connection, {3}, SendMode::Reliable));
    events.clear();
    host->poll(events);
    ASSERT_EQ(2u, events.size());
    EXPECT_EQ((std::vector<uint8_t> {1, 2}), events[0].data);
    EXPECT_EQ((std::vector<uint8_t> {3}), events[1].data);
    EXPECT_EQ(3u, client->stats().bytesSent);
    EXPECT_EQ(3u, host->stats().bytesReceived);

    host->close(connection, "kicked");
    events.clear();
    client->poll(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(TransportEventType::Disconnected, events[0].type);
    EXPECT_EQ("kicked", events[0].reason);
    EXPECT_FALSE(client->send(connection, {4}, SendMode::Reliable));
}

TEST(NetTransport, socket_transport_rejects_a_malformed_address) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    EXPECT_EQ(nullptr, createClientTransport("not an address", error));
    EXPECT_FALSE(error.empty());
}

// A real GameNetworkingSockets host and client over UDP on the loopback address:
// connect, exchange reliable messages both ways in order, then close.
TEST(NetTransport, socket_host_and_client_exchange_messages_over_loopback_udp) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    auto host = createHostTransport(27931, 2, error);
    ASSERT_TRUE(host) << error;
    auto client = createClientTransport("127.0.0.1:27931", error);
    ASSERT_TRUE(client) << error;

    ConnectionId clientOnHost = 0;
    ConnectionId hostOnClient = 0;
    bool hostSawClient = false;
    std::vector<std::vector<uint8_t>> atHost;
    std::vector<std::vector<uint8_t>> atClient;
    bool sent = false;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline && (atHost.size() < 3 || atClient.size() < 3)) {
        std::vector<TransportEvent> events;
        host->poll(events);
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                clientOnHost = event.connection;
                hostSawClient = true;
            } else if (event.type == TransportEventType::Message) {
                atHost.push_back(event.data);
            }
        }
        events.clear();
        client->poll(events);
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                hostOnClient = event.connection;
            } else if (event.type == TransportEventType::Message) {
                atClient.push_back(event.data);
            }
        }
        if (!sent && hostSawClient && hostOnClient) {
            for (uint8_t i = 1; i <= 3; ++i) {
                EXPECT_TRUE(host->send(clientOnHost, {i, 'h'}, SendMode::Reliable));
                EXPECT_TRUE(client->send(hostOnClient, {i, 'c'}, SendMode::Reliable));
            }
            sent = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    ASSERT_TRUE(hostSawClient) << "the client never connected";
    ASSERT_EQ(3u, atHost.size());
    ASSERT_EQ(3u, atClient.size());
    for (uint8_t i = 0; i < 3; ++i) {
        EXPECT_EQ((std::vector<uint8_t> {static_cast<uint8_t>(i + 1), 'c'}), atHost[i]) << "client to host, in order";
        EXPECT_EQ((std::vector<uint8_t> {static_cast<uint8_t>(i + 1), 'h'}), atClient[i]) << "host to client, in order";
    }
}

// The transport's two lanes: an unreliable message (a snapshot) is not kept
// waiting by reliable ones queued before it. In one queue at the send rate it
// arrived after all of them, here most of a second later.
TEST(NetTransport, socket_transport_sends_unreliable_messages_ahead_of_queued_reliable_ones) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    auto host = createHostTransport(27941, 2, error);
    ASSERT_TRUE(host) << error;
    auto client = createClientTransport("127.0.0.1:27941", error);
    ASSERT_TRUE(client) << error;

    ConnectionId clientOnHost = 0;
    ConnectionId hostOnClient = 0;
    bool sent = false;
    bool snapshotArrived = false;
    size_t reliableBefore = 0; // reliable messages that arrived before the unreliable one
    size_t reliableArrived = 0;
    const std::vector<uint8_t> large(300 * 1024, 0x5a);
    const std::vector<uint8_t> snapshot {7, 's'};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline && (!snapshotArrived || reliableArrived < 3)) {
        std::vector<TransportEvent> events;
        host->poll(events);
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                clientOnHost = event.connection;
            }
        }
        events.clear();
        client->poll(events);
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                hostOnClient = event.connection;
            } else if (event.type == TransportEventType::Message) {
                if (event.data == snapshot) {
                    snapshotArrived = true;
                    reliableBefore = reliableArrived;
                } else {
                    EXPECT_EQ(large.size(), event.data.size());
                    ++reliableArrived;
                }
            }
        }
        if (!sent && clientOnHost && hostOnClient) {
            auto link = host->linkQuality(clientOnHost);
            EXPECT_TRUE(link.lanes);
            EXPECT_EQ(static_cast<int>(kTransportPacketBytes), link.packetBytes);
            // 900 KB of reliable messages, then the snapshot.
            for (int i = 0; i < 3; ++i) {
                ASSERT_TRUE(host->send(clientOnHost, large, SendMode::Reliable));
            }
            ASSERT_TRUE(host->send(clientOnHost, snapshot, SendMode::Unreliable));
            EXPECT_GT(host->pendingBytes(clientOnHost), 500u * 1024u);
            EXPECT_LE(host->pendingUnreliableBytes(clientOnHost), size_t {64}) << "what a snapshot sent now waits behind";
            sent = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    ASSERT_TRUE(sent);
    EXPECT_TRUE(snapshotArrived);
    EXPECT_EQ(3u, reliableArrived) << "the reliable ones all arrive";
    EXPECT_LT(reliableBefore, 3u) << "the snapshot did not wait for them";
}

TEST(NetTransport, dual_route_invite_uses_ipv4_when_ipv6_does_not_answer) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    auto host = createHostTransport(27932, 2, error);
    ASSERT_TRUE(host) << error;
    auto client = createClientTransport("BOTF-[::1]:27933,127.0.0.1:27932", error);
    ASSERT_TRUE(client) << error;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool received = false;
    int connected = 0;
    while (std::chrono::steady_clock::now() < deadline && !received) {
        std::vector<TransportEvent> events;
        client->poll(events);
        for (const auto &event : events) {
            ASSERT_NE(TransportEventType::Disconnected, event.type) << event.reason;
            if (event.type == TransportEventType::Connected) {
                ++connected;
                EXPECT_TRUE(client->send(event.connection, {1, 'c'}, SendMode::Reliable));
            }
        }
        events.clear();
        host->poll(events);
        for (const auto &event : events) {
            if (event.type == TransportEventType::Message) {
                EXPECT_EQ((std::vector<uint8_t> {1, 'c'}), event.data);
                received = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_TRUE(received);
    EXPECT_EQ(1, connected);
}

// The LAN route sits behind two silent public routes (no hairpin NAT): the
// staggered attempts reach it and exactly one connection is announced.
TEST(NetTransport, multi_route_invite_reaches_the_lan_route_after_silent_ones) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    auto host = createHostTransport(27936, 2, error);
    ASSERT_TRUE(host) << error;
    auto client = createClientTransport("BOTF-[::1]:27937,127.0.0.1:27938,127.0.0.1:27936", error);
    ASSERT_TRUE(client) << error;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    bool received = false;
    int connected = 0;
    int hostConnections = 0;
    while (std::chrono::steady_clock::now() < deadline && !received) {
        std::vector<TransportEvent> events;
        client->poll(events);
        for (const auto &event : events) {
            ASSERT_NE(TransportEventType::Disconnected, event.type) << event.reason;
            if (event.type == TransportEventType::Connected) {
                ++connected;
                EXPECT_TRUE(client->send(event.connection, {3, 'c'}, SendMode::Reliable));
            }
        }
        events.clear();
        host->poll(events);
        for (const auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                ++hostConnections;
            } else if (event.type == TransportEventType::Message) {
                EXPECT_EQ((std::vector<uint8_t> {3, 'c'}), event.data);
                received = true;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_TRUE(received);
    EXPECT_EQ(1, connected);
    EXPECT_EQ(1, hostConnections);
}

// Review R3 with the real transport: a client floods the host; each poll takes
// a bounded amount, the rest arrives on later polls in order, and a message
// over the client limit is refused without its bytes being copied.
TEST(NetTransport, socket_host_drains_a_flood_within_its_per_poll_budget) {
    if (!socketTransportAvailable()) {
        GTEST_SKIP() << "built without GameNetworkingSockets";
    }
    std::string error;
    auto host = createHostTransport(27097, 2, error);
    ASSERT_TRUE(host) << error;
    auto client = createClientTransport("127.0.0.1:27097", error);
    ASSERT_TRUE(client) << error;

    constexpr int kFlood = 1500;
    ConnectionId hostOnClient = 0;
    bool hostSawClient = false;
    bool sent = false;
    std::vector<int> order;
    size_t refused = 0;
    size_t refusedBytes = 0;
    size_t largestPoll = 0;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline && (order.size() < kFlood || !refused)) {
        std::vector<TransportEvent> events;
        host->poll(events);
        size_t messages = 0;
        size_t bytes = 0;
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                hostSawClient = true;
            } else if (event.type == TransportEventType::Message) {
                ++messages;
                bytes += event.data.size();
                if (event.oversizedBytes) {
                    ++refused;
                    refusedBytes = event.oversizedBytes;
                    EXPECT_TRUE(event.data.empty()) << "an oversized message is not copied";
                } else {
                    ASSERT_GE(event.data.size(), 3u);
                    order.push_back(event.data[1] | (event.data[2] << 8));
                }
            }
        }
        EXPECT_LE(messages, 512u);
        EXPECT_LE(bytes, 1024u * 1024u);
        largestPoll = std::max(largestPoll, messages);
        events.clear();
        client->poll(events);
        for (auto &event : events) {
            if (event.type == TransportEventType::Connected) {
                hostOnClient = event.connection;
            }
        }
        if (!sent && hostSawClient && hostOnClient) {
            for (int i = 0; i < kFlood; ++i) {
                std::vector<uint8_t> message(300, static_cast<uint8_t>(MessageType::Command));
                message[1] = static_cast<uint8_t>(i & 0xff);
                message[2] = static_cast<uint8_t>(i >> 8);
                ASSERT_TRUE(client->send(hostOnClient, message, SendMode::Reliable)) << i;
                if (i == kFlood / 2) {
                    ASSERT_TRUE(client->send(hostOnClient, std::vector<uint8_t>(kMaxClientMessageBytes + 1000, static_cast<uint8_t>(MessageType::Command)), SendMode::Reliable));
                }
            }
            sent = true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ASSERT_TRUE(hostSawClient);
    ASSERT_EQ(static_cast<size_t>(kFlood), order.size()) << "legitimate messages all arrive";
    for (int i = 0; i < kFlood; ++i) {
        ASSERT_EQ(i, order[i]) << "in order";
    }
    EXPECT_EQ(1u, refused);
    EXPECT_EQ(kMaxClientMessageBytes + 1000, refusedBytes);
    EXPECT_LE(largestPoll, 512u);
}

TEST(NetEntityDiff, a_look_change_is_its_own_field) {
    EntityState base;
    base.id = 1;
    EntityState named = base;
    named.look.playerName = "John";
    EXPECT_EQ(kFieldLook, diffEntity(base, named));
    EXPECT_EQ(kFieldLook, exactDiffEntity(base, named));
    EntityState equipped = named;
    equipped.look.slots.push_back({9, "g_i_implant01"});
    EXPECT_EQ(kFieldLook, diffEntity(named, equipped));
    EntityState merged = base;
    mergeEntity(merged, equipped, kFieldLook);
    EXPECT_EQ(equipped.look, merged.look);
    EXPECT_EQ(0, diffEntity(equipped, merged));
}

TEST(NetProtocol, saved_creature_identity_is_delta_merged_and_validated) {
    auto previous = sampleEntity();
    for (int field = 0; field < 3; ++field) {
        auto current = previous;
        if (field == 0) current.appearance = 42;
        if (field == 1) current.gender = 1;
        if (field == 2) current.displayName = "Canderous";
        EXPECT_EQ(kFieldIdentity, diffEntity(previous, current));
        EXPECT_EQ(kFieldIdentity, exactDiffEntity(previous, current));
        auto merged = previous;
        mergeEntity(merged, current, kFieldIdentity);
        EXPECT_EQ(0, exactDiffEntity(merged, current));
    }
    for (int bad = 0; bad < 4; ++bad) {
        auto snapshot = sampleSnapshot();
        auto &entity = snapshot.entities[0].state;
        if (bad == 0) entity.appearance = -2;
        if (bad == 1) entity.appearance = 100001;
        if (bad == 2) entity.gender = 5;
        if (bad == 3) entity.displayName = std::string(kMaxStringBytes + 1, 'x');
        Snapshot out;
        EXPECT_FALSE(decode(encode(snapshot), out));
    }
}

TEST(NetProtocol, protocol_28_steering_carries_its_input_tick_and_snapshots_the_guest_s_own_acknowledgement) {
    EXPECT_GE(kProtocolVersion, 28) << "a 27 peer would read both as trailing bytes";
    Steer input;
    input.seq = 7;
    input.actor = 9;
    input.moving = true;
    input.tick = 123456;
    input.reliableSeq = 5;
    Steer steer;
    ASSERT_TRUE(decode(encode(input), steer));
    EXPECT_EQ(123456u, steer.tick);
    EXPECT_EQ(5u, steer.reliableSeq);
    expectEveryTruncationRejected<Steer>(encode(input));
    auto ahead = input;
    ahead.reliableSeq = 8; // a start or stop sent after this one: none can be
    EXPECT_FALSE(decode(encode(ahead), steer));
    // A hostile tick past half the range would wrap the host's arithmetic.
    auto last = input;
    last.tick = kMaxSteerTick;
    EXPECT_TRUE(decode(encode(last), steer));
    last.tick = kMaxSteerTick + 1;
    EXPECT_FALSE(decode(encode(last), steer));
    last.tick = 0xFFFFFFFFu;
    EXPECT_FALSE(decode(encode(last), steer));

    auto snapshot = sampleSnapshot();
    snapshot.own.seq = 41;
    snapshot.own.tick = 900;
    snapshot.own.state = 2;
    snapshot.own.runSpeed = 5.4f;
    snapshot.own.walkSpeed = 1.75f;
    Snapshot back;
    ASSERT_TRUE(decode(encode(snapshot), back)) << lastSnapshotDecodeError();
    EXPECT_TRUE(back.own == snapshot.own);
    expectEveryTruncationRejected<Snapshot>(encode(snapshot));

    auto badState = snapshot;
    badState.own.state = kOwnSteerStates;
    EXPECT_FALSE(decode(encode(badState), back));
    auto badSpeed = snapshot;
    badSpeed.own.runSpeed = -1.0f;
    EXPECT_FALSE(decode(encode(badSpeed), back));
    auto nanSpeed = snapshot;
    nanSpeed.own.walkSpeed = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(decode(encode(nanSpeed), back));
}

TEST(NetProtocol, steering_round_trips_its_module_generation) {
    Steer input;
    input.seq = 7;
    input.actor = 9;
    input.moving = true;
    input.generation = 42;
    auto bytes = encode(input);
    Steer out;
    ASSERT_TRUE(decode(bytes, out));
    EXPECT_EQ(42u, out.generation);
    EXPECT_EQ(input.actor, out.actor);
    expectEveryTruncationRejected<Steer>(bytes);
}
