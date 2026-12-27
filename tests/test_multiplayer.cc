/*
 * test_multiplayer.cc - Multiplayer/team/donation tests
 */

#include <gtest/gtest.h>

#include <chrono>
#include <sstream>
#include <thread>

#include "src/game.h"
#include "src/inventory.h"
#include "src/building.h"
#include "src/multiplayer-client.h"
#include "src/multiplayer-lobby.h"
#include "src/host-session.h"
#include "src/signaling-server.h"
#include "src/multiplayer-protocol.h"
#include "src/multiplayer-server.h"
#include "src/net-websocket.h"
#include "src/misc.h"
#include "src/savegame.h"
#include "src/multiplayer-match.h"
#include "src/p2p-chunk.h"
#include "src/p2p-session.h"

using namespace freeserf;

static void SleepMs(int ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

TEST(Teams, DefaultsAndHelpers) {
  PGame game = std::make_shared<Game>();
  EXPECT_EQ(game->get_player_team(0), 0);
  EXPECT_EQ(game->get_player_team(1), 1);
  EXPECT_EQ(game->get_player_team(2), 2);
  EXPECT_EQ(game->get_player_team(3), 3);
  EXPECT_TRUE(game->are_allies(0, 0));
  EXPECT_FALSE(game->are_allies(0, 1));
  EXPECT_TRUE(game->are_hostile(0, 1));
  game->set_player_team(1, 0);
  EXPECT_TRUE(game->are_allies(0, 1));
  EXPECT_FALSE(game->are_hostile(0, 1));
  EXPECT_TRUE(game->are_hostile(1, 2));
}


static PGame MakeGameWithCastles(Inventory **out_src, Inventory **out_dst) {
  MpLobbyState lobby;
  lobby.started = 0;
  lobby.host_client_id = 0;
  lobby.room_id = "TEST";
  lobby.map_size = 5;
  lobby.human_count = 2;
  lobby.ai_count = 0;
  lobby.slots.clear();
  for (int i = 0; i < 4; i++) {
    MpLobbySlot s;
    s.color = static_cast<uint8_t>(i);
    s.team = 0; /* allies for donation test */
    s.ai_face = static_cast<uint8_t>((i % 11) + 1);
    if (i < 2) {
      s.controller = static_cast<uint8_t>(MpSlotController::Human);
      s.client_id = (i == 0) ? 1 : 2;
      s.ready = 1;
      s.name = (i == 0) ? "P1" : "P2";
    } else {
      s.controller = static_cast<uint8_t>(MpSlotController::Closed);
    }
    lobby.slots.push_back(s);
  }

  PGame game;
  std::string err;
  if (!CreateMatchGame(lobby, &game, &err)) {
    ADD_FAILURE() << "CreateMatchGame failed: " << err;
    return PGame();
  }

  Player *pl0 = game->get_player(0);
  Player *pl1 = game->get_player(1);
  if (pl0 == nullptr || pl1 == nullptr) return game;

  /* Force construction complete for test. */
  for (int pi = 0; pi < 2; pi++) {
    Player *pl = game->get_player(pi);
    if (pl == nullptr) continue;
    for (Building *b : game->get_player_buildings(pl)) {
      int guard = 0;
      while (b != NULL && !b->is_done() && guard++ < 100000) { b->build_progress(); }
    }
  }

  *out_src = nullptr;
  *out_dst = nullptr;
  for (Inventory *inv : game->get_player_inventories(pl0)) {
    *out_src = inv; break;
  }
  for (Inventory *inv : game->get_player_inventories(pl1)) {
    *out_dst = inv; break;
  }
  return game;
}

TEST(Donation, RealCastlesSuccessAndErrors) {
  Inventory *src = nullptr;
  Inventory *dst = nullptr;
  PGame game = MakeGameWithCastles(&src, &dst);
  ASSERT_NE(src, nullptr);
  ASSERT_NE(dst, nullptr);

  /* Add some planks */
  /* src should have initial supplies; but ensure enough */
  while (src->get_count_of(Resource::TypePlank) < 10) {
    if (!src->add_resource(Resource::TypePlank, 1)) break;
  }
  unsigned int src_before = src->get_count_of(Resource::TypePlank);
  unsigned int dst_before = dst->get_count_of(Resource::TypePlank);
  ASSERT_GE(src_before, 5u);

  /* invalid: non-allies */
  game->set_player_team(1, 1);
  auto r = game->donate_resource(src->get_index(), dst->get_index(),
                                 Resource::TypePlank, 2, 0);
  EXPECT_EQ(r, Game::DonateResult::NotAllies);
  EXPECT_EQ(src->get_count_of(Resource::TypePlank), src_before);
  EXPECT_EQ(dst->get_count_of(Resource::TypePlank), dst_before);

  /* restore allies */
  game->set_player_team(1, 0);
  r = game->donate_resource(src->get_index(), dst->get_index(),
                            Resource::TypePlank, 2, 1);
  EXPECT_EQ(r, Game::DonateResult::NotOwner);
  EXPECT_EQ(src->get_count_of(Resource::TypePlank), src_before);

  /* success */
  r = game->donate_resource(src->get_index(), dst->get_index(),
                            Resource::TypePlank, 2, 0);
  EXPECT_EQ(r, Game::DonateResult::Success);
  EXPECT_EQ(src->get_count_of(Resource::TypePlank), src_before - 2);
  EXPECT_EQ(dst->get_count_of(Resource::TypePlank), dst_before + 2);

  /* insufficient */
  unsigned int have = src->get_count_of(Resource::TypePlank);
  r = game->donate_resource(src->get_index(), dst->get_index(),
                            Resource::TypePlank, static_cast<int>(have + 1), 0);
  EXPECT_EQ(r, Game::DonateResult::InsufficientResources);
  EXPECT_EQ(src->get_count_of(Resource::TypePlank), have);

  /* bad type */
  r = game->donate_resource(src->get_index(), dst->get_index(),
                            Resource::TypeNone, 1, 0);
  EXPECT_EQ(r, Game::DonateResult::InvalidArgument);

  /* same inventory */
  r = game->donate_resource(src->get_index(), src->get_index(),
                            Resource::TypePlank, 1, 0);
  EXPECT_EQ(r, Game::DonateResult::SameInventory);

  /* destination full */
  /* fill dst near cap */
  while (dst->get_count_of(Resource::TypeStone) < Inventory::kMaxResourceCount) {
    if (!dst->add_resource(Resource::TypeStone, 1000)) {
      while (dst->get_count_of(Resource::TypeStone) < Inventory::kMaxResourceCount) {
        if (!dst->add_resource(Resource::TypeStone, 1)) break;
      }
      break;
    }
  }
  while (src->get_count_of(Resource::TypeStone) < 5) {
    if (!src->add_resource(Resource::TypeStone, 1)) break;
  }
  unsigned int src_stone = src->get_count_of(Resource::TypeStone);
  unsigned int dst_stone = dst->get_count_of(Resource::TypeStone);
  if (dst_stone == Inventory::kMaxResourceCount && src_stone > 0) {
    r = game->donate_resource(src->get_index(), dst->get_index(),
                              Resource::TypeStone, 1, 0);
    EXPECT_EQ(r, Game::DonateResult::DestinationFull);
    EXPECT_EQ(src->get_count_of(Resource::TypeStone), src_stone);
    EXPECT_EQ(dst->get_count_of(Resource::TypeStone), dst_stone);
  }
}

TEST(Protocol, FrameFragmentationAndMalformed) {
  MpPlayerCommand cmd;
  cmd.request_id = 42;
  cmd.type = static_cast<uint8_t>(MpCommandType::BuildFlag);
  cmd.x = 10;
  cmd.y = 20;
  std::vector<uint8_t> frame = MpProtocol::EncodeCommand(cmd);

  /* fragmentation */
  std::vector<uint8_t> inbuf;
  MpMsgType type;
  std::vector<uint8_t> payload;
  std::string err;
  for (size_t i = 0; i + 1 < frame.size(); i++) {
    inbuf.push_back(frame[i]);
    EXPECT_FALSE(MpProtocol::TryDecodeFrame(&inbuf, &type, &payload, &err));
    EXPECT_TRUE(err.empty());
  }
  inbuf.push_back(frame.back());
  EXPECT_TRUE(MpProtocol::TryDecodeFrame(&inbuf, &type, &payload, &err));
  EXPECT_TRUE(err.empty());
  EXPECT_EQ(type, MpMsgType::Command);
  MpPlayerCommand decoded;
  EXPECT_TRUE(MpProtocol::DecodeCommand(payload, &decoded));
  EXPECT_EQ(decoded.request_id, 42u);
  EXPECT_EQ(decoded.x, 10);
  EXPECT_EQ(decoded.y, 20);

  /* coalesced */
  std::vector<uint8_t> in2 = frame;
  in2.insert(in2.end(), frame.begin(), frame.end());
  EXPECT_TRUE(MpProtocol::TryDecodeFrame(&in2, &type, &payload, &err));
  EXPECT_TRUE(MpProtocol::TryDecodeFrame(&in2, &type, &payload, &err));
  EXPECT_TRUE(in2.empty());

  /* malformed magic */
  std::vector<uint8_t> bad = frame;
  bad[0] ^= 0xff;
  err.clear();
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&bad, &type, &payload, &err));
  EXPECT_FALSE(err.empty());

  /* version */
  std::vector<uint8_t> badv = frame;
  badv[4] = 99; /* version low byte */
  err.clear();
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&badv, &type, &payload, &err));
  EXPECT_FALSE(err.empty());

  /* oversized length */
  std::vector<uint8_t> big;
  MpBufferWriter w;
  w.u32(kMpMagic);
  w.u16(kMpVersion);
  w.u16(static_cast<uint16_t>(MpMsgType::Hello));
  w.u32(kMpMaxFrame + 1);
  big = w.buf;
  err.clear();
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&big, &type, &payload, &err));
  EXPECT_FALSE(err.empty());

  /* DecodeMatchStart validates lobby state (invalid controller/team) */
  MpLobbyState bad_state;
  bad_state.started = 1;
  bad_state.slots.assign(4, MpLobbySlot());
  bad_state.slots[0].controller = 99; /* invalid */
  MpBufferWriter mw;
  mw.u32(0);
  mw.u8(bad_state.started);
  mw.u8(static_cast<uint8_t>(bad_state.slots.size()));
  for (size_t i = 0; i < bad_state.slots.size(); i++) {
    mw.u8(bad_state.slots[i].controller);
    mw.u8(bad_state.slots[i].team);
    mw.u8(bad_state.slots[i].ai_face);
    mw.u8(bad_state.slots[i].ready);
    mw.u32(bad_state.slots[i].client_id);
    mw.str(bad_state.slots[i].name);
  }
  uint32_t pidx = 0;
  MpLobbyState out_state;
  EXPECT_FALSE(MpProtocol::DecodeMatchStart(mw.buf, &pidx, &out_state));

  MpLobbyState bad_team = bad_state;
  bad_team.slots[0].controller = static_cast<uint8_t>(MpSlotController::Human);
  bad_team.slots[0].team = 9;
  MpBufferWriter mw2;
  mw2.u32(0);
  mw2.u8(bad_team.started);
  mw2.u8(static_cast<uint8_t>(bad_team.slots.size()));
  for (size_t i = 0; i < bad_team.slots.size(); i++) {
    mw2.u8(bad_team.slots[i].controller);
    mw2.u8(bad_team.slots[i].team);
    mw2.u8(bad_team.slots[i].ai_face);
    mw2.u8(bad_team.slots[i].ready);
    mw2.u32(bad_team.slots[i].client_id);
    mw2.str(bad_team.slots[i].name);
  }
  EXPECT_FALSE(MpProtocol::DecodeMatchStart(mw2.buf, &pidx, &out_state));
}

static bool PollUntil(bool (*pred)(void*), void *ctx, int timeout_ms) {
  int elapsed = 0;
  while (elapsed < timeout_ms) {
    if (pred(ctx)) return true;
    SleepMs(10);
    elapsed += 10;
  }
  return pred(ctx);
}

struct LobbyCtx {
  MultiplayerServer *server;
  MultiplayerClient *c1;
  MultiplayerClient *c2;
  PGame game;
};

static bool CtxClientsReady(void *p) {
  LobbyCtx *c = static_cast<LobbyCtx*>(p);
  c->c1->Poll(0);
  c->c2->Poll(0);
  c->server->Poll(c->game, 0);
  c->c1->Poll(0);
  c->c2->Poll(0);
  bool s1 = false, s2 = false;
  const MpLobbyState &st = c->server->GetLobbyState();
  for (size_t i = 0; i < st.slots.size(); i++) {
    if (st.slots[i].client_id != 0 && st.slots[i].ready) {
      if (!s1) s1 = true; else s2 = true;
    }
  }
  return s1 && s2;
}

TEST(Network, LobbyFlowAndCommands) {
  /* Deterministic match game (uses production PlaceAllCastles). */
  MpLobbyState lobby_tpl;
  lobby_tpl.started = 0;
  lobby_tpl.host_client_id = 0;
  lobby_tpl.room_id = "LOCAL";
  lobby_tpl.map_size = 5;
  lobby_tpl.human_count = 3;
  lobby_tpl.ai_count = 1;
  lobby_tpl.slots.clear();
  for (int i = 0; i < 4; i++) {
    MpLobbySlot s;
    s.color = static_cast<uint8_t>(i);
    s.team = static_cast<uint8_t>((i < 2) ? 0 : 1);
    s.ai_face = static_cast<uint8_t>((i % 11) + 1);
    if (i < 3) {
      s.controller = static_cast<uint8_t>(MpSlotController::Human);
      s.ready = 1;
      s.name = (i == 0) ? "Host" : "Client";
      s.client_id = (i == 0) ? 0 : static_cast<uint32_t>(i);
    } else {
      s.controller = static_cast<uint8_t>(MpSlotController::AI);
      s.ready = 1;
      s.name = "AI";
      s.client_id = 0;
    }
    lobby_tpl.slots.push_back(s);
  }
  PGame game;
  std::string err;
  ASSERT_TRUE(CreateMatchGame(lobby_tpl, &game, &err)) << err;
  ASSERT_TRUE(game);

  /* Force construction complete for deterministic inventory access. */
  for (unsigned int pi = 0; pi < GAME_MAX_PLAYER_COUNT; pi++) {
    Player *pp = game->get_player(pi);
    if (pp == NULL) continue;
    for (Building *b : game->get_player_buildings(pp)) {
      int guard = 0;
      while (b != NULL && !b->is_done() && guard++ < 100000) { b->build_progress(); }
    }
  }

  MultiplayerServer server;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  ASSERT_GT(port, 0);

  /* Configure: 3 humans (host + c1 + c2) + 1 AI.
   * Defaults: slot0 Human host, slots1..3 Open. */
  ASSERT_TRUE(server.SetLobbySettings(5, 1, 0, &err)) << err;
  ASSERT_TRUE(server.SetSlotController(3, MpSlotController::AI, &err)) << err;
  ASSERT_TRUE(server.SetSlotTeam(0, 0, &err)) << err;
  ASSERT_TRUE(server.SetSlotTeam(3, 1, &err)) << err;

  MultiplayerClient c1, c2;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "C1", 2000, &err)) << err;
  ASSERT_TRUE(c2.Connect("127.0.0.1", port, "C2", 2000, &err)) << err;

  LobbyCtx ctx{&server, &c1, &c2, game};
  /* Poll until both have welcome/lobby */
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_TRUE(c1.IsConnected());
  EXPECT_TRUE(c2.IsConnected());
  EXPECT_NE(c1.GetClientId(), 0u);

  ASSERT_TRUE(server.SetSlotTeam(1, 0, &err)) << err;
  ASSERT_TRUE(server.SetSlotTeam(2, 1, &err)) << err;

  c1.SendReady(true);
  c2.SendReady(true);
  ASSERT_TRUE(PollUntil(CtxClientsReady, &ctx, 2000));

  /* start match */
  ASSERT_TRUE(server.StartMatch(game, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); c2.Poll(0); SleepMs(5); }

  EXPECT_TRUE(c1.HasMatchStarted());
  EXPECT_TRUE(c2.HasMatchStarted());
  EXPECT_TRUE(server.IsMatchStarted());

  uint32_t seq = 0;
  std::string snap;
  bool got_snap = c1.TakeLatestSnapshot(&seq, &snap);
  for (int i=0; i<200 && !got_snap; i++) {
    server.Poll(game, static_cast<uint64_t>(10*i));
    c1.Poll(0);
    c2.Poll(0);
    SleepMs(10);
    got_snap = c1.TakeLatestSnapshot(&seq, &snap);
  }
  EXPECT_TRUE(got_snap);
  EXPECT_FALSE(snap.empty());
  EXPECT_NE(snap.find("player_team"), std::string::npos);

  /* Find inventories */
  Player *pl0 = game->get_player(0);
  Player *pl1 = game->get_player(1);
  ASSERT_NE(pl0, nullptr);
  ASSERT_NE(pl1, nullptr);
  Inventory *inv0 = nullptr;
  Inventory *inv1 = nullptr;
  for (Inventory *inv : game->get_player_inventories(pl0)) { inv0 = inv; break; }
  for (Inventory *inv : game->get_player_inventories(pl1)) { inv1 = inv; break; }
  ASSERT_NE(inv0, nullptr);
  ASSERT_NE(inv1, nullptr);
  while (inv0->get_count_of(Resource::TypePlank) < 10) { if (!inv0->add_resource(Resource::TypePlank, 1)) break; }
  unsigned int before0 = inv0->get_count_of(Resource::TypePlank);
  unsigned int before1 = inv1->get_count_of(Resource::TypePlank);

  /* determine slots */
  uint32_t c1_slot = c1.GetLocalPlayerIndex();
  uint32_t c2_slot = c2.GetLocalPlayerIndex();
  MultiplayerClient *slot1_client = nullptr;
  MultiplayerClient *other_client = nullptr;
  if (c1_slot == 1) { slot1_client = &c1; other_client = &c2; }
  else if (c2_slot == 1) { slot1_client = &c2; other_client = &c1; }
  ASSERT_NE(slot1_client, nullptr) << "expected one client to claim slot 1";

  /* slot 1 client tries to donate from player0 inventory -> should fail NotOwner */
  MpPlayerCommand bad;
  bad.request_id = 100;
  bad.type = static_cast<uint8_t>(MpCommandType::DonateResource);
  bad.arg1 = static_cast<int32_t>(inv0->get_index());
  bad.arg2 = static_cast<int32_t>(inv1->get_index());
  bad.arg3 = static_cast<int32_t>(Resource::TypePlank);
  bad.arg4 = 1;
  ASSERT_TRUE(slot1_client->SendCommand(bad));
  MpCommandResult res;
  bool got_res = false;
  for (int i=0;i<400 && !got_res;i++) {
    server.Poll(game, static_cast<uint64_t>(100+i));
    c1.Poll(0); c2.Poll(0);
    while (slot1_client->PopCommandResult(&res)) {
      if (res.request_id == 100) { got_res = true; break; }
    }
    if (!got_res) SleepMs(5);
  }
  ASSERT_TRUE(got_res);
  EXPECT_EQ(res.ok, 0);
  EXPECT_EQ(res.reason, static_cast<int32_t>(Game::DonateResult::NotOwner));

  /* valid donation from owner slot 1 (inv1 owned by player1) to inv0 (player0, ally team 0) */
  while (inv1->get_count_of(Resource::TypePlank) < 5) { if (!inv1->add_resource(Resource::TypePlank, 1)) break; }
  unsigned int b1 = inv1->get_count_of(Resource::TypePlank);
  unsigned int b0 = inv0->get_count_of(Resource::TypePlank);
  MpPlayerCommand okcmd;
  okcmd.request_id = 200;
  okcmd.type = static_cast<uint8_t>(MpCommandType::DonateResource);
  okcmd.arg1 = static_cast<int32_t>(inv1->get_index());
  okcmd.arg2 = static_cast<int32_t>(inv0->get_index());
  okcmd.arg3 = static_cast<int32_t>(Resource::TypePlank);
  okcmd.arg4 = 2;
  ASSERT_TRUE(slot1_client->SendCommand(okcmd));
  got_res = false;
  for (int i=0;i<400 && !got_res;i++) {
    server.Poll(game, static_cast<uint64_t>(200+i));
    c1.Poll(0); c2.Poll(0);
    while (slot1_client->PopCommandResult(&res)) {
      if (res.request_id == 200) { got_res = true; break; }
    }
    if (!got_res) SleepMs(5);
  }
  ASSERT_TRUE(got_res);
  EXPECT_EQ(res.ok, 1);
  EXPECT_EQ(inv1->get_count_of(Resource::TypePlank), b1 - 2);
  EXPECT_EQ(inv0->get_count_of(Resource::TypePlank), b0 + 2);

  /* setting command applies */
  Player *p_slot1 = game->get_player(slot1_client->GetLocalPlayerIndex());
  int before_rate = p_slot1->get_serf_to_knight_rate();
  MpPlayerCommand setcmd;
  setcmd.request_id = 300;
  setcmd.type = static_cast<uint8_t>(MpCommandType::PlayerSetting);
  setcmd.arg1 = static_cast<int32_t>(MpPlayerSetting::SerfToKnightRate);
  setcmd.arg3 = before_rate + 5;
  ASSERT_TRUE(slot1_client->SendCommand(setcmd));
  got_res = false;
  for (int i=0;i<400 && !got_res;i++) {
    server.Poll(game, static_cast<uint64_t>(300+i));
    c1.Poll(0); c2.Poll(0);
    while (slot1_client->PopCommandResult(&res)) {
      if (res.request_id == 300) { got_res = true; break; }
    }
    if (!got_res) SleepMs(5);
  }
  ASSERT_TRUE(got_res);
  EXPECT_EQ(res.ok, 1);
  EXPECT_EQ(p_slot1->get_serf_to_knight_rate(), before_rate + 5);

  /* invalid donation rejected */
  MpPlayerCommand invcmd;
  invcmd.request_id = 400;
  invcmd.type = static_cast<uint8_t>(MpCommandType::DonateResource);
  invcmd.arg1 = static_cast<int32_t>(inv0->get_index());
  invcmd.arg2 = static_cast<int32_t>(inv1->get_index());
  invcmd.arg3 = static_cast<int32_t>(Resource::TypeNone);
  invcmd.arg4 = 1;
  ASSERT_TRUE(slot1_client->SendCommand(invcmd));
  got_res = false;
  for (int i=0;i<400 && !got_res;i++) {
    server.Poll(game, static_cast<uint64_t>(400+i));
    c1.Poll(0); c2.Poll(0);
    while (slot1_client->PopCommandResult(&res)) {
      if (res.request_id == 400) { got_res = true; break; }
    }
    if (!got_res) SleepMs(5);
  }
  ASSERT_TRUE(got_res);
  EXPECT_EQ(res.ok, 0);

  /* snapshot after mutation exists and contains teams */
  bool got_snap2 = false;
  uint32_t seq2 = 0; std::string snap2;
  for (int i=0;i<100 && !got_snap2; i++) {
    server.Poll(game, static_cast<uint64_t>(1000 + i*10));
    c1.Poll(0); c2.Poll(0);
    SleepMs(10);
    got_snap2 = slot1_client->TakeLatestSnapshot(&seq2, &snap2);
  }
  EXPECT_TRUE(got_snap2);
  EXPECT_FALSE(snap2.empty());
  EXPECT_NE(snap2.find("player_team"), std::string::npos);

  c1.Close();
  c2.Close();
  server.Stop();
  (void)other_client;
  (void)before0;
  (void)before1;
}

TEST(Network, RejectLateHelloAndNoOpenSlotsAndMidMatchDisconnect) {
  PGame game = std::make_shared<Game>();
  Random rnd;
  game->init(3, rnd);
  game->add_player(40, 40, 40);
  game->add_player(20, 20, 20);
  game->add_player(20, 20, 20);
  game->add_player(20, 20, 20);

  MultiplayerServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  /* host + 1 remote human (slot1 open) + 2 AI (slots2,3). */
  ASSERT_TRUE(server.SetLobbySettings(7, 1, 0, &err)) << err;
  ASSERT_TRUE(server.SetSlotController(2, MpSlotController::AI, &err)) << err;
  ASSERT_TRUE(server.SetSlotController(3, MpSlotController::AI, &err)) << err;
  /* leave slot 1 open for one client */
  MultiplayerClient c1;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "C1", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.IsConnected());
  c1.SendReady(true);
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }

  /* No open slots now: slot0 host, slot1 claimed by c1, slot2/3 AI */
  MultiplayerClient c_extra;
  ASSERT_TRUE(c_extra.Connect("127.0.0.1", port, "EXTRA", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); c_extra.Poll(0); SleepMs(5); }
  /* server should reject and close */
  EXPECT_FALSE(c_extra.IsConnected());
  c_extra.Close();

  /* Start match */
  ASSERT_TRUE(server.StartMatch(game, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }
  EXPECT_TRUE(c1.HasMatchStarted());

  /* Mid-match disconnect preserves slot */
  uint32_t slot = c1.GetLocalPlayerIndex();
  c1.Close();
  for (int i=0;i<200;i++) { server.Poll(game, 0); SleepMs(5); }
  const MpLobbyState &st = server.GetLobbyState();
  ASSERT_LT(slot, st.slots.size());
  EXPECT_EQ(st.slots[slot].controller, static_cast<uint8_t>(MpSlotController::Human));
  EXPECT_EQ(st.slots[slot].team, static_cast<uint8_t>(slot)); /* default identity */
  EXPECT_NE(st.slots[slot].name, std::string());
  EXPECT_EQ(st.slots[slot].client_id, 0u);

  /* Late hello rejected */
  MultiplayerClient late;
  ASSERT_TRUE(late.Connect("127.0.0.1", port, "LATE", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game, 0); late.Poll(0); SleepMs(5); }
  EXPECT_FALSE(late.IsConnected());
  late.Close();

  server.Stop();
}

TEST(Network, OobCoordsAndInvalidInventoryModeRejected) {
  PGame game = std::make_shared<Game>();
  Random rnd;
  game->init(3, rnd);
  game->add_player(40, 40, 40);
  game->add_player(20, 20, 20);
  game->add_player(20, 20, 20);
  game->add_player(20, 20, 20);

  MultiplayerServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  /* host + 1 remote human (slot1 open) + 2 AI (slots2,3). */
  ASSERT_TRUE(server.SetLobbySettings(7, 1, 0, &err)) << err;
  ASSERT_TRUE(server.SetSlotController(2, MpSlotController::AI, &err)) << err;
  ASSERT_TRUE(server.SetSlotController(3, MpSlotController::AI, &err)) << err;

  MultiplayerClient c1;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "C1", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.IsConnected());
  c1.SendReady(true);
  for (int i=0;i<200;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(server.StartMatch(game, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.HasMatchStarted());

  /* OOB build flag */
  MpPlayerCommand oob;
  oob.request_id = 10;
  oob.type = static_cast<uint8_t>(MpCommandType::BuildFlag);
  oob.x = 999999; oob.y = 0;
  c1.SendCommand(oob);
  for (int i=0;i<120;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  MpCommandResult res; bool got=false;
  while (c1.PopCommandResult(&res)) { if (res.request_id == 10) { got=true; break; } }
  ASSERT_TRUE(got);
  EXPECT_EQ(res.ok, 0);
  EXPECT_EQ(res.reason, 30);

  /* invalid inventory mode */
  MpPlayerCommand badmode;
  badmode.request_id = 11;
  badmode.type = static_cast<uint8_t>(MpCommandType::SetInventoryResourceMode);
  badmode.arg1 = 0;
  badmode.arg2 = 7;
  c1.SendCommand(badmode);
  for (int i=0;i<120;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  got=false;
  while (c1.PopCommandResult(&res)) { if (res.request_id == 11) { got=true; break; } }
  ASSERT_TRUE(got);
  EXPECT_EQ(res.ok, 0);
  EXPECT_EQ(res.reason, 31);

  /* BuildRoad direction with Left/UpLeft/Up should not be rejected as reason 11 */
  MpPlayerCommand road;
  road.request_id = 12;
  road.type = static_cast<uint8_t>(MpCommandType::BuildRoad);
  road.x = 5; road.y = 5;
  road.bytes = {static_cast<uint8_t>(DirectionLeft),
                static_cast<uint8_t>(DirectionUpLeft),
                static_cast<uint8_t>(DirectionUp)};
  c1.SendCommand(road);
  for (int i=0;i<120;i++) { server.Poll(game,0); c1.Poll(0); SleepMs(5); }
  got=false;
  while (c1.PopCommandResult(&res)) { if (res.request_id == 12) { got=true; break; } }
  ASSERT_TRUE(got);
  EXPECT_NE(res.reason, 11); /* may fail for geometry, but must not fail direction-range */

  c1.Close();
  server.Stop();
}

TEST(GameSave, TeamRoundTripText) {
  PGame game = std::make_shared<Game>();
  Random rnd;
  game->init(3, rnd);
  game->add_player(40,40,40);
  game->add_player(20,20,20);
  game->set_player_team(0, 1);
  game->set_player_team(1, 2);
  game->set_player_team(2, 3);
  game->set_player_team(3, 0);

  std::stringstream ss;
  ASSERT_TRUE(GameStore::get_instance().write(&ss, game.get()));

  Game loaded;
  ASSERT_TRUE(GameStore::get_instance().read(&ss, &loaded));
  EXPECT_EQ(loaded.get_player_team(0), 1);
  EXPECT_EQ(loaded.get_player_team(1), 2);
  EXPECT_EQ(loaded.get_player_team(2), 3);
  EXPECT_EQ(loaded.get_player_team(3), 0);
}

TEST(Network, RepeatedStartStop) {
  MultiplayerServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t p1 = server.GetBoundPort();
  ASSERT_GT(p1, 0);
  server.Stop();
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t p2 = server.GetBoundPort();
  ASSERT_GT(p2, 0);
  server.Stop();
}


TEST(Network, ProtocolLobbyControlAndHostId) {
  MpLobbyState st;
  st.started = 0;
  st.host_client_id = 42;
  st.room_id = "ABC234";
  st.map_size = 5;
  st.human_count = 2;
  st.ai_count = 1;
  st.slots.clear();
  for (int i = 0; i < 4; i++) {
    MpLobbySlot s;
    s.team = static_cast<uint8_t>(i);
    s.ai_face = static_cast<uint8_t>(i + 1);
    s.color = static_cast<uint8_t>(i);
    if (i < 2) {
      s.controller = static_cast<uint8_t>(MpSlotController::Human);
      if (i == 0) { s.client_id = 42; s.name = "Host"; s.ready = 1; }
    } else if (i == 2) {
      s.controller = static_cast<uint8_t>(MpSlotController::AI);
      s.ready = 1; s.name = "AI";
    } else {
      s.controller = static_cast<uint8_t>(MpSlotController::Closed);
    }
    st.slots.push_back(s);
  }

  std::vector<uint8_t> frame = MpProtocol::EncodeLobbyState(st);
  MpMsgType type = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::string err;
  std::vector<uint8_t> in = frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err)) << err;
  EXPECT_EQ(type, MpMsgType::LobbyState);
  MpLobbyState dec;
  ASSERT_TRUE(MpProtocol::DecodeLobbyState(payload, &dec));
  EXPECT_EQ(dec.host_client_id, 42u);
  EXPECT_EQ(dec.room_id, "ABC234");
  EXPECT_EQ(dec.map_size, 5);
  EXPECT_EQ(dec.human_count, 2);
  EXPECT_EQ(dec.ai_count, 1);
  EXPECT_EQ(dec.slots[0].client_id, 42u);
  EXPECT_EQ(dec.slots[0].color, 0u);

  uint32_t pidx = 0;
  MpLobbyState st2;
  std::vector<uint8_t> ms = MpProtocol::EncodeMatchStart(2, st);
  in = ms;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err)) << err;
  ASSERT_TRUE(MpProtocol::DecodeMatchStart(payload, &pidx, &st2));
  EXPECT_EQ(pidx, 2u);
  EXPECT_EQ(st2.host_client_id, 42u);
  EXPECT_EQ(st2.room_id, "ABC234");

  uint8_t slot=0, ctl=0, team=0, face=0;
  in = MpProtocol::EncodeLobbySetSlot(1, static_cast<uint8_t>(MpSlotController::AI), 2, 7);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err)) << err;
  EXPECT_EQ(type, MpMsgType::LobbySetSlot);
  ASSERT_TRUE(MpProtocol::DecodeLobbySetSlot(payload, &slot, &ctl, &team, &face));
  EXPECT_EQ(slot, 1);

  in = MpProtocol::EncodeLobbySetTeam(3, 1);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  ASSERT_TRUE(MpProtocol::DecodeLobbySetTeam(payload, &slot, &team));
  EXPECT_EQ(slot, 3);
  EXPECT_EQ(team, 1);

  in = MpProtocol::EncodeLobbySetAiFace(2, 9);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  ASSERT_TRUE(MpProtocol::DecodeLobbySetAiFace(payload, &slot, &face));
  EXPECT_EQ(slot, 2);
  EXPECT_EQ(face, 9);

  in = MpProtocol::EncodeLobbySetSettings(6, 3, 1);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  uint8_t ms_map=0, ms_h=0, ms_ai=0;
  ASSERT_TRUE(MpProtocol::DecodeLobbySetSettings(payload, &ms_map, &ms_h, &ms_ai));
  EXPECT_EQ(ms_map, 6); EXPECT_EQ(ms_h, 3); EXPECT_EQ(ms_ai, 1);

  in = MpProtocol::EncodeLobbySetColor(1, 3);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  uint8_t cslot=0, ccolor=0;
  ASSERT_TRUE(MpProtocol::DecodeLobbySetColor(payload, &cslot, &ccolor));
  EXPECT_EQ(cslot, 1); EXPECT_EQ(ccolor, 3);

  in = MpProtocol::EncodeCreateRoom();
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  EXPECT_EQ(type, MpMsgType::CreateRoom);
  EXPECT_TRUE(MpProtocol::DecodeCreateRoom(payload));

  in = MpProtocol::EncodeJoinRoom("ABC234");
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  std::string rid;
  ASSERT_TRUE(MpProtocol::DecodeJoinRoom(payload, &rid));
  EXPECT_EQ(rid, "ABC234");

  in = MpProtocol::EncodeLobbyStart();
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  EXPECT_EQ(type, MpMsgType::LobbyStart);
  EXPECT_TRUE(MpProtocol::DecodeLobbyStart(payload));

  /* malformed/bounds */
  MpBufferWriter w;
  w.u8(9); w.u8(1); w.u8(0); w.u8(1);
  EXPECT_FALSE(MpProtocol::DecodeLobbySetSlot(w.buf, &slot, &ctl, &team, &face));
}

TEST(Network, SignalingServerLobbyFlowStartNoGameNoSnapshot) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  ASSERT_GT(port, 0);

  MultiplayerClient c1, c2;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "HostClient", 2000, &err)) << err;
  ASSERT_TRUE(c2.Connect("127.0.0.1", port, "Client2", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.IsConnected());
  ASSERT_TRUE(c2.IsConnected());

  // Default ICE config received after Welcome.
  EXPECT_TRUE(c1.HasIceConfig());
  ASSERT_FALSE(c1.GetIceServers().empty());
  EXPECT_EQ(c1.GetIceServers()[0].url, "stun:stun.l.google.com:19302");

  ASSERT_TRUE(c1.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.InRoom());
  EXPECT_TRUE(c1.IsHost());
  std::string room_id = c1.GetRoomId();
  ASSERT_FALSE(room_id.empty());
  ASSERT_NE(server.GetRoomLobby(room_id), nullptr);
  EXPECT_EQ(server.GetRoomLobby(room_id)->host_client_id, c1.GetClientId());

  ASSERT_TRUE(c2.SendJoinRoom(room_id));
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c2.InRoom());
  EXPECT_FALSE(c2.IsHost());

  // Non-host cannot control lobby settings.
  ASSERT_TRUE(c2.SendLobbySetTeam(0, 2));
  for (int i=0;i<100;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_EQ(server.GetRoomLobby(room_id)->slots[0].team, 0); /* unchanged */

  // Host configures: 2 humans (host+c2) + 2 AI.
  ASSERT_TRUE(c1.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::AI), 2, 2));
  ASSERT_TRUE(c1.SendLobbySetSlot(
      3, static_cast<uint8_t>(MpSlotController::AI), 3, 3));
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.SendLobbySetSettings(5, 2, 2));
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  const MpLobbyState *ls = server.GetRoomLobby(room_id);
  ASSERT_NE(ls, nullptr);
  EXPECT_EQ(ls->map_size, 5);
  EXPECT_EQ(ls->human_count, 2);
  EXPECT_EQ(ls->ai_count, 2);
  EXPECT_EQ(ls->slots[2].controller, static_cast<uint8_t>(MpSlotController::AI));

  ASSERT_TRUE(c1.SendLobbySetTeam(1, 0));
  ASSERT_TRUE(c1.SendLobbySetTeam(2, 1));
  ASSERT_TRUE(c1.SendLobbySetAiFace(2, 3));
  ASSERT_TRUE(c1.SendLobbySetColor(0, 1)); // swap
  for (int i=0;i<100;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }
  ls = server.GetRoomLobby(room_id);
  ASSERT_NE(ls, nullptr);
  EXPECT_EQ(ls->slots[2].ai_face, 3);
  EXPECT_EQ(ls->slots[0].color, 1);
  EXPECT_EQ(ls->slots[1].color, 0);

  c2.SendReady(true);
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); c2.Poll(0); SleepMs(5); }

  ASSERT_TRUE(c1.SendLobbyStart());
  bool started = false;
  for (int i=0;i<400 && !started;i++) {
    server.Poll(static_cast<uint64_t>(i*16));
    c1.Poll(0); c2.Poll(0);
    started = c1.HasMatchStarted() && c2.HasMatchStarted();
    if (!started) SleepMs(5);
  }
  ASSERT_TRUE(started) << "start failed, c2err=" << c2.GetLastError() << " c1err=" << c1.GetLastError();
  ls = server.GetRoomLobby(room_id);
  ASSERT_NE(ls, nullptr);
  EXPECT_EQ(ls->started, 1);

  // No snapshots from signaling server.
  uint32_t seq = 0; std::string snap;
  for (int i=0;i<100;i++) { server.Poll(static_cast<uint64_t>(1000+i*16)); c1.Poll(0); c2.Poll(0); SleepMs(2); }
  EXPECT_FALSE(c1.TakeLatestSnapshot(&seq, &snap));
  EXPECT_FALSE(c2.TakeLatestSnapshot(&seq, &snap));

  c1.Close(); c2.Close(); server.Stop();
}

TEST(Network, SignalingServerIsolationFullBadRoomPromotionCleanup) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient a1, a2, b1;
  ASSERT_TRUE(a1.Connect("127.0.0.1", port, "A1", 2000, &err)) << err;
  ASSERT_TRUE(a2.Connect("127.0.0.1", port, "A2", 2000, &err)) << err;
  ASSERT_TRUE(b1.Connect("127.0.0.1", port, "B1", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); a1.Poll(0); a2.Poll(0); b1.Poll(0); SleepMs(5); }

  ASSERT_TRUE(a1.SendCreateRoom());
  ASSERT_TRUE(b1.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); a1.Poll(0); a2.Poll(0); b1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(a1.InRoom());
  ASSERT_TRUE(b1.InRoom());
  EXPECT_NE(a1.GetRoomId(), b1.GetRoomId());
  EXPECT_EQ(a1.GetRoomId().size(), 6u);

  // wrong room id
  MultiplayerClient bad;
  ASSERT_TRUE(bad.Connect("127.0.0.1", port, "BAD", 2000, &err)) << err;
  for (int i=0;i<100;i++) { server.Poll(0); bad.Poll(0); SleepMs(5); }
  ASSERT_TRUE(bad.SendJoinRoom("ZZZZ99"));
  for (int i=0;i<100;i++) { server.Poll(0); bad.Poll(0); SleepMs(5); }
  EXPECT_FALSE(bad.InRoom());
  EXPECT_FALSE(bad.GetLastError().empty());

  // join room A
  ASSERT_TRUE(a2.SendJoinRoom(a1.GetRoomId()));
  for (int i=0;i<200;i++) { server.Poll(0); a1.Poll(0); a2.Poll(0); b1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(a2.InRoom());
  EXPECT_EQ(a2.GetRoomId(), a1.GetRoomId());

  // room full: close remaining open slots, then a3 cannot join.
  ASSERT_TRUE(a1.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::Closed), 2, 1));
  ASSERT_TRUE(a1.SendLobbySetSlot(
      3, static_cast<uint8_t>(MpSlotController::Closed), 3, 1));
  for (int i=0;i<200;i++) { server.Poll(0); a1.Poll(0); a2.Poll(0); SleepMs(5); }
  MultiplayerClient a3;
  ASSERT_TRUE(a3.Connect("127.0.0.1", port, "A3", 2000, &err)) << err;
  for (int i=0;i<100;i++) { server.Poll(0); a3.Poll(0); SleepMs(5); }
  ASSERT_TRUE(a3.SendJoinRoom(a1.GetRoomId()));
  for (int i=0;i<100;i++) { server.Poll(0); a1.Poll(0); a2.Poll(0); a3.Poll(0); SleepMs(5); }
  EXPECT_FALSE(a3.InRoom());

  // isolation: settings in room A don't affect room B
  ASSERT_TRUE(a1.SendLobbySetSettings(6, 2, 0));
  for (int i=0;i<100;i++) { server.Poll(0); a1.Poll(0); b1.Poll(0); SleepMs(5); }
  EXPECT_EQ(server.GetRoomLobby(a1.GetRoomId())->map_size, 6);
  EXPECT_EQ(server.GetRoomLobby(b1.GetRoomId())->map_size, 7);

  // host promotion before match
  a1.Close();
  bool promoted = false;
  for (int i=0;i<300 && !promoted;i++) {
    server.Poll(0);
    a2.Poll(0);
    promoted = a2.IsHost();
    if (!promoted) SleepMs(5);
  }
  ASSERT_TRUE(promoted);
  EXPECT_EQ(server.GetRoomLobby(a2.GetRoomId())->host_client_id, a2.GetClientId());

  // cleanup empty room
  a2.Close();
  b1.Close();
  bad.Close(); a3.Close();
  for (int i=0;i<100;i++) { server.Poll(static_cast<uint64_t>(i)); SleepMs(2); }
  EXPECT_EQ(server.GetRoomCount(), 0u);
  server.Stop();
}

TEST(Network, SignalingServerLobbySetSlotSupported) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  MultiplayerClient c1;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.InRoom());
  std::string room_id = c1.GetRoomId();
  const MpLobbyState *before = server.GetRoomLobby(room_id);
  ASSERT_NE(before, nullptr);
  EXPECT_EQ(before->slots[2].controller,
            static_cast<uint8_t>(MpSlotController::Open));

  ASSERT_TRUE(c1.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::AI), 3, 5));
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); SleepMs(5); }
  const MpLobbyState *after = server.GetRoomLobby(room_id);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(after->slots[2].controller,
            static_cast<uint8_t>(MpSlotController::AI));
  EXPECT_EQ(after->slots[2].team, 3);
  EXPECT_EQ(after->slots[2].ai_face, 5);

  ASSERT_TRUE(c1.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::Closed), 1, 2));
  for (int i=0;i<200;i++) { server.Poll(0); c1.Poll(0); SleepMs(5); }
  after = server.GetRoomLobby(room_id);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(after->slots[2].controller,
            static_cast<uint8_t>(MpSlotController::Closed));

  c1.Close();
  server.Stop();
}

static bool send_raw_ws_frame(uint16_t port, const std::string &name,
                              const std::vector<uint8_t> &frame_to_send_after_hello,
                              std::string *last_error_out,
                              bool *got_error_out) {
  // Minimal raw WS client for negative tests.
  std::string err;
  if (!NetSocket::GlobalInit(&err)) return false;
  SocketHandle fd = NetSocket::Connect("127.0.0.1", port, 2000, &err);
  if (fd == NetSocket::kInvalid) { NetSocket::GlobalCleanup(); return false; }
  std::string key = WebSocket::Base64Encode(WebSocket::RandomBytes(16));
  std::string req = WebSocket::MakeClientHandshakeRequest("127.0.0.1", port, "/", key);
  std::vector<uint8_t> out(req.begin(), req.end());
  auto flush = [&]() -> bool {
    while (!out.empty()) {
      int n = NetSocket::SendSome(fd, out.data(), out.size());
      if (n > 0) { out.erase(out.begin(), out.begin()+n); continue; }
      if (n == -1) { SleepMs(1); continue; }
      return false;
    }
    return true;
  };
  auto queue = [&](const std::vector<uint8_t> &f) {
    std::vector<uint8_t> ws = WebSocket::EncodeFrame(static_cast<uint8_t>(WebSocket::Opcode::Binary),
                                                     f.empty()?NULL:&f[0], f.size(), true);
    out.insert(out.end(), ws.begin(), ws.end());
  };
  if (!flush()) { NetSocket::Close(&fd); NetSocket::GlobalCleanup(); return false; }
  // read handshake
  std::vector<uint8_t> in;
  bool open = false;
  for (int i = 0; i < 400 && !open; i++) {
    uint8_t buf[1024]; int n = NetSocket::RecvSome(fd, buf, sizeof(buf));
    if (n > 0) in.insert(in.end(), buf, buf+n);
    else if (n < -1) break;
    std::string s(in.begin(), in.end());
    size_t he = s.find("\r\n\r\n");
    if (he != std::string::npos) {
      std::string resp = s.substr(0, he+4);
      std::string hs_err;
      if (!WebSocket::ParseClientHandshakeResponse(resp, key, &hs_err)) break;
      in.erase(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(he+4));
      open = true;
    }
    SleepMs(5);
  }
  if (!open) { NetSocket::Close(&fd); NetSocket::GlobalCleanup(); return false; }
  queue(MpProtocol::EncodeHello(name));
  if (!frame_to_send_after_hello.empty()) queue(frame_to_send_after_hello);
  if (!flush()) { NetSocket::Close(&fd); NetSocket::GlobalCleanup(); return false; }
  // read a bit and look for Error
  WebSocket::MessageAssembler asm_;
  std::vector<uint8_t> app;
  bool got_error = false;
  std::string last_error;
  for (int i = 0; i < 400; i++) {
    uint8_t buf[2048]; int n = NetSocket::RecvSome(fd, buf, sizeof(buf));
    if (n > 0) in.insert(in.end(), buf, buf+n);
    else if (n == 0) break;
    else if (n < -1) break;
    for (;;) {
      WebSocket::DecodedMessage msg; std::vector<uint8_t> control; std::string ws_err;
      int r = asm_.Consume(&in, false, &msg, &control, &ws_err);
      if (!control.empty()) { out.insert(out.end(), control.begin(), control.end()); flush(); }
      if (r <= 0) break;
      if (msg.is_control) continue;
      app.insert(app.end(), msg.payload.begin(), msg.payload.end());
      for (;;) {
        MpMsgType t = MpMsgType::Hello; std::vector<uint8_t> pl; std::string perr;
        bool got = MpProtocol::TryDecodeFrame(&app, &t, &pl, &perr);
        if (!got || !perr.empty()) break;
        if (t == MpMsgType::Error) {
          got_error = true;
          MpProtocol::DecodeError(pl, &last_error);
        }
      }
    }
    if (got_error) break;
    SleepMs(5);
  }
  if (last_error_out) *last_error_out = last_error;
  if (got_error_out) *got_error_out = got_error;
  NetSocket::Close(&fd);
  NetSocket::GlobalCleanup();
  return true;
}

TEST(Protocol, V4SignalPeerLeftMatchAbortedIceConfigRoundTrip) {
  // Signal round-trip
  MpSignalMessage msg;
  msg.from_client_id = 42;
  msg.to_client_id = 7;
  msg.kind = static_cast<uint8_t>(MpSignalKind::Offer);
  msg.payload = "sdp-offer";
  std::vector<uint8_t> frame = MpProtocol::EncodeSignal(msg);
  MpMsgType type = MpMsgType::Hello; std::vector<uint8_t> payload; std::string err;
  std::vector<uint8_t> in = frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err)) << err;
  EXPECT_EQ(type, MpMsgType::Signal);
  MpSignalMessage decoded;
  ASSERT_TRUE(MpProtocol::DecodeSignal(payload, &decoded));
  EXPECT_EQ(decoded.from_client_id, 42u);
  EXPECT_EQ(decoded.to_client_id, 7u);
  EXPECT_EQ(decoded.kind, static_cast<uint8_t>(MpSignalKind::Offer));
  EXPECT_EQ(decoded.payload, "sdp-offer");

  msg.kind = static_cast<uint8_t>(MpSignalKind::Answer);
  msg.payload = "sdp-answer";
  in = MpProtocol::EncodeSignal(msg);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  ASSERT_TRUE(MpProtocol::DecodeSignal(payload, &decoded));
  EXPECT_EQ(decoded.kind, static_cast<uint8_t>(MpSignalKind::Answer));

  msg.kind = static_cast<uint8_t>(MpSignalKind::IceCandidate);
  msg.payload = "cand";
  in = MpProtocol::EncodeSignal(msg);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  ASSERT_TRUE(MpProtocol::DecodeSignal(payload, &decoded));
  EXPECT_EQ(decoded.kind, static_cast<uint8_t>(MpSignalKind::IceCandidate));

  // PeerLeft
  in = MpProtocol::EncodePeerLeft(99);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  EXPECT_EQ(type, MpMsgType::PeerLeft);
  uint32_t left = 0;
  ASSERT_TRUE(MpProtocol::DecodePeerLeft(payload, &left));
  EXPECT_EQ(left, 99u);

  // MatchAborted
  in = MpProtocol::EncodeMatchAborted("host left");
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  EXPECT_EQ(type, MpMsgType::MatchAborted);
  std::string reason;
  ASSERT_TRUE(MpProtocol::DecodeMatchAborted(payload, &reason));
  EXPECT_EQ(reason, "host left");

  // IceConfig
  std::vector<MpIceServer> servers;
  MpIceServer stun; stun.url = "stun:stun.example.com:19302"; servers.push_back(stun);
  MpIceServer turn; turn.url = "turn:turn.example.com:3478"; turn.username = "u"; turn.credential = "p"; servers.push_back(turn);
  in = MpProtocol::EncodeIceConfig(servers);
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err));
  EXPECT_EQ(type, MpMsgType::IceConfig);
  std::vector<MpIceServer> decoded_servers;
  ASSERT_TRUE(MpProtocol::DecodeIceConfig(payload, &decoded_servers));
  ASSERT_EQ(decoded_servers.size(), 2u);
  EXPECT_EQ(decoded_servers[0].url, "stun:stun.example.com:19302");
  EXPECT_EQ(decoded_servers[1].url, "turn:turn.example.com:3478");
  EXPECT_EQ(decoded_servers[1].username, "u");
  EXPECT_EQ(decoded_servers[1].credential, "p");

  // Invalid signal kind
  MpBufferWriter w;
  w.u32(1); w.u32(2); w.u8(9); w.str("x");
  EXPECT_FALSE(MpProtocol::DecodeSignal(w.buf, &decoded));

  // Payload too large
  MpSignalMessage big;
  big.from_client_id = 1; big.to_client_id = 2; big.kind = static_cast<uint8_t>(MpSignalKind::Offer);
  big.payload.assign(kMpMaxSignalPayload + 1, 'a');
  // EncodeSignal will encode it, but DecodeSignal must reject.
  // Build a frame manually.
  MpBufferWriter w2;
  w2.u32(1); w2.u32(2); w2.u8(1); w2.str(big.payload);
  EXPECT_FALSE(MpProtocol::DecodeSignal(w2.buf, &decoded));

  // Extra fields
  MpBufferWriter w3;
  w3.u32(1); w3.u32(2); w3.u8(1); w3.str("ok"); w3.u8(0);
  EXPECT_FALSE(MpProtocol::DecodeSignal(w3.buf, &decoded));

  // Missing fields
  MpBufferWriter w4;
  w4.u32(1); w4.u32(2);
  EXPECT_FALSE(MpProtocol::DecodeSignal(w4.buf, &decoded));

  // Oversized frame header rejection (no huge allocation)
  std::vector<uint8_t> in2;
  MpBufferWriter wh;
  wh.u32(kMpMagic);
  wh.u16(kMpVersion);
  wh.u16(static_cast<uint16_t>(MpMsgType::Snapshot));
  wh.u32(kMpMaxFrame + 1);
  in2 = wh.buf;
  MpMsgType t2 = MpMsgType::Hello; std::vector<uint8_t> p2; std::string e2;
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&in2, &t2, &p2, &e2));
  EXPECT_NE(e2.find("too large"), std::string::npos);
}

TEST(Network, SignalingServerIceConfigAndSignalRelay) {
  SignalingServer server;
  std::vector<MpIceServer> ice;
  MpIceServer stun; stun.url = "stun:my.stun:19302"; ice.push_back(stun);
  MpIceServer turn; turn.url = "turn:my.turn:3478"; turn.username = "u"; turn.credential = "p"; ice.push_back(turn);
  server.SetIceServers(ice);

  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient a, b, c;
  ASSERT_TRUE(a.Connect("127.0.0.1", port, "A", 2000, &err)) << err;
  ASSERT_TRUE(b.Connect("127.0.0.1", port, "B", 2000, &err)) << err;
  ASSERT_TRUE(c.Connect("127.0.0.1", port, "C", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); a.Poll(0); b.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(a.HasIceConfig());
  ASSERT_EQ(a.GetIceServers().size(), 2u);
  EXPECT_EQ(a.GetIceServers()[0].url, "stun:my.stun:19302");
  EXPECT_EQ(a.GetIceServers()[1].url, "turn:my.turn:3478");
  EXPECT_EQ(a.GetIceServers()[1].username, "u");

  // Put A and B in same room, C in different room.
  ASSERT_TRUE(a.SendCreateRoom());
  ASSERT_TRUE(c.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); a.Poll(0); b.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(a.InRoom()); ASSERT_TRUE(c.InRoom());
  ASSERT_TRUE(b.SendJoinRoom(a.GetRoomId()));
  for (int i=0;i<200;i++) { server.Poll(0); a.Poll(0); b.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(b.InRoom());

  // A -> B signal relay: B receives, from overwritten with A's server id.
  ASSERT_TRUE(a.SendSignal(b.GetClientId(), MpSignalKind::Offer, "hello-sdp"));
  bool got = false;
  MpSignalMessage got_msg;
  for (int i=0;i<200 && !got;i++) { server.Poll(0); a.Poll(0); b.Poll(0); c.Poll(0); got = b.PopSignal(&got_msg); if(!got) SleepMs(5); }
  ASSERT_TRUE(got);
  EXPECT_EQ(got_msg.from_client_id, a.GetClientId());
  EXPECT_EQ(got_msg.to_client_id, b.GetClientId());
  EXPECT_EQ(got_msg.kind, static_cast<uint8_t>(MpSignalKind::Offer));
  EXPECT_EQ(got_msg.payload, "hello-sdp");
  // A does not receive it
  MpSignalMessage tmp;
  EXPECT_FALSE(a.PopSignal(&tmp));

  // Unknown target rejected
  a.ClearLastError();
  ASSERT_TRUE(a.SendSignal(999999, MpSignalKind::IceCandidate, "x"));
  for (int i=0;i<100;i++) { server.Poll(0); a.Poll(0); b.Poll(0); SleepMs(5); }
  EXPECT_FALSE(a.GetLastError().empty());
  EXPECT_FALSE(b.PopSignal(&tmp));

  // Target in other room rejected, nothing at C
  a.ClearLastError();
  ASSERT_TRUE(a.SendSignal(c.GetClientId(), MpSignalKind::Answer, "nope"));
  for (int i=0;i<100;i++) { server.Poll(0); a.Poll(0); b.Poll(0); c.Poll(0); SleepMs(5); }
  EXPECT_FALSE(a.GetLastError().empty());
  EXPECT_FALSE(c.PopSignal(&tmp));

  // Self target rejected
  a.ClearLastError();
  ASSERT_TRUE(a.SendSignal(a.GetClientId(), MpSignalKind::Offer, "self"));
  for (int i=0;i<100;i++) { server.Poll(0); a.Poll(0); SleepMs(5); }
  EXPECT_FALSE(a.GetLastError().empty());

  a.Close(); b.Close(); c.Close(); server.Stop();
}

TEST(Network, SignalingServerRejectsGameMessages) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient c;
  ASSERT_TRUE(c.Connect("127.0.0.1", port, "C", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c.IsConnected());

  // Command must be rejected
  c.ClearLastError();
  MpPlayerCommand cmd; cmd.request_id = 1; cmd.type = static_cast<uint8_t>(MpCommandType::BuildFlag); cmd.x = 1; cmd.y = 2;
  ASSERT_TRUE(c.SendCommand(cmd));
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  EXPECT_NE(c.GetLastError().find("game messages not handled"), std::string::npos);

  // CommandResult rejected (raw frame via send helper path not needed; server treats as game msg)
  // Snapshot/MatchStart also rejected by same switch; covered by protocol/server switch.

  c.Close();
  server.Stop();
}

TEST(Network, SignalingServerDisconnectFlows) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  // Guest leaves before match -> slot freed + lobby state.
  MultiplayerClient host, guest;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  ASSERT_TRUE(guest.Connect("127.0.0.1", port, "Guest", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  std::string room_id = host.GetRoomId();
  ASSERT_TRUE(guest.SendJoinRoom(room_id));
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.InRoom());
  guest.Close();
  bool freed = false;
  for (int i=0;i<300 && !freed;i++) {
    server.Poll(0); host.Poll(0);
    const MpLobbyState *ls = server.GetRoomLobby(room_id);
    freed = (ls != nullptr && ls->slots[1].client_id == 0 && ls->slots[1].name.empty());
    if (!freed) SleepMs(5);
  }
  ASSERT_TRUE(freed);
  EXPECT_EQ(server.GetRoomCount(), 1u); // host still there

  // Host leaves before match -> room deleted (no other members) / promotion case tested elsewhere.
  host.Close();
  for (int i=0;i<100;i++) { server.Poll(0); SleepMs(2); }
  EXPECT_EQ(server.GetRoomCount(), 0u);

  // Mid-match disconnects
  MultiplayerClient h2, g2;
  ASSERT_TRUE(h2.Connect("127.0.0.1", port, "Host2", 2000, &err)) << err;
  ASSERT_TRUE(g2.Connect("127.0.0.1", port, "Guest2", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); h2.Poll(0); g2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(h2.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); h2.Poll(0); g2.Poll(0); SleepMs(5); }
  room_id = h2.GetRoomId();
  ASSERT_TRUE(g2.SendJoinRoom(room_id));
  for (int i=0;i<200;i++) { server.Poll(0); h2.Poll(0); g2.Poll(0); SleepMs(5); }
  g2.SendReady(true);
  for (int i=0;i<200;i++) { server.Poll(0); h2.Poll(0); g2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(h2.SendLobbyStart());
  bool started = false;
  for (int i=0;i<400 && !started;i++) { server.Poll(0); h2.Poll(0); g2.Poll(0); started = h2.HasMatchStarted() && g2.HasMatchStarted(); if(!started) SleepMs(5); }
  ASSERT_TRUE(started);

  // Guest leaves mid-match -> PeerLeft to host
  g2.Close();
  bool got_peer_left = false;
  uint32_t left_id = 0;
  for (int i=0;i<300 && !got_peer_left;i++) { server.Poll(0); h2.Poll(0); got_peer_left = h2.PopPeerLeft(&left_id); if(!got_peer_left) SleepMs(5); }
  EXPECT_TRUE(got_peer_left);
  EXPECT_NE(left_id, 0u);

  // Host leaves mid-match -> MatchAborted to remaining (create a new scenario)
  // Reuse h2 connection (still open) to create a new room? h2 was in started room; server should have cleaned it up.
  // h2's room membership was cleared? host is still in room (guest left). host leaving now:
  h2.Close();
  for (int i=0;i<100;i++) { server.Poll(0); SleepMs(2); }

  MultiplayerClient h3, g3;
  ASSERT_TRUE(h3.Connect("127.0.0.1", port, "Host3", 2000, &err)) << err;
  ASSERT_TRUE(g3.Connect("127.0.0.1", port, "Guest3", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); h3.Poll(0); g3.Poll(0); SleepMs(5); }
  ASSERT_TRUE(h3.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); h3.Poll(0); g3.Poll(0); SleepMs(5); }
  room_id = h3.GetRoomId();
  ASSERT_TRUE(g3.SendJoinRoom(room_id));
  for (int i=0;i<200;i++) { server.Poll(0); h3.Poll(0); g3.Poll(0); SleepMs(5); }
  g3.SendReady(true);
  for (int i=0;i<200;i++) { server.Poll(0); h3.Poll(0); g3.Poll(0); SleepMs(5); }
  ASSERT_TRUE(h3.SendLobbyStart());
  started = false;
  for (int i=0;i<400 && !started;i++) { server.Poll(0); h3.Poll(0); g3.Poll(0); started = h3.HasMatchStarted() && g3.HasMatchStarted(); if(!started) SleepMs(5); }
  ASSERT_TRUE(started);

  h3.Close(); // host leaves mid-match
  bool got_abort = false;
  std::string abort_reason;
  for (int i=0;i<300 && !got_abort;i++) { server.Poll(0); g3.Poll(0); got_abort = g3.PopMatchAborted(&abort_reason); if(!got_abort) SleepMs(5); }
  EXPECT_TRUE(got_abort);
  EXPECT_EQ(abort_reason, "host left");
  // room deleted
  EXPECT_EQ(server.GetRoomLobby(room_id), nullptr);
  // g3 can create a new room
  g3.ClearLastError();
  ASSERT_TRUE(g3.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); g3.Poll(0); SleepMs(5); }
  EXPECT_TRUE(g3.InRoom());

  g3.Close();
  for (int i=0;i<100;i++) { server.Poll(0); SleepMs(2); }
  EXPECT_EQ(server.GetRoomCount(), 0u);
  server.Stop();
}

TEST(HostSession, StartAppliesTeamsAndHandlesCommands) {
  MpLobbyState lobby;
  LobbyRules::InitLobbyDefaults(&lobby, "LOCAL", true);
  std::string err;
  ASSERT_TRUE(LobbyRules::ApplyLobbySettings(&lobby, 3, 1, 0, &err)) << err;
  ASSERT_TRUE(LobbyRules::SetSlotController(&lobby, 1,
      static_cast<int>(MpSlotController::AI), &err)) << err;
  lobby.slots[0].team = 2;
  lobby.slots[1].team = 3;
  lobby.host_client_id = 0;

  PGame game;
  ASSERT_TRUE(CreateMatchGame(lobby, &game, &err)) << err;

  HostSession host;
  ASSERT_TRUE(host.Start(game, lobby, &err)) << err;
  EXPECT_TRUE(host.IsStarted());
  EXPECT_EQ(game->get_player_team(0), 2);
  EXPECT_EQ(game->get_player_team(1), 3);

  // Invalid command -> ok=0 reason=100
  std::vector<uint8_t> bad_payload; bad_payload.push_back(0xFF);
  std::vector<HostSession::OutgoingFrame> out;
  host.HandlePeerFrame(0, MpMsgType::Command, bad_payload, 0, &out);
  ASSERT_EQ(out.size(), 1u);
  MpMsgType t; std::vector<uint8_t> p; std::string perr;
  std::vector<uint8_t> in = out[0].frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &t, &p, &perr));
  EXPECT_EQ(t, MpMsgType::CommandResult);
  MpCommandResult res;
  ASSERT_TRUE(MpProtocol::DecodeCommandResult(p, &res));
  EXPECT_EQ(res.ok, 0);
  EXPECT_EQ(res.reason, 100);

  // Snapshot forced
  out.clear();
  host.Poll(0, &out, true);
  ASSERT_EQ(out.size(), 1u);
  EXPECT_EQ(out[0].slot, HostSession::kBroadcastSlot);
  in = out[0].frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &t, &p, &perr));
  EXPECT_EQ(t, MpMsgType::Snapshot);
}

TEST(Protocol, RejectsOversizedFrameHeaderAndCapPolicy) {
  /* No huge allocation: header declares oversize length only. */
  std::vector<uint8_t> in;
  MpBufferWriter w;
  w.u32(kMpMagic);
  w.u16(kMpVersion);
  w.u16(static_cast<uint16_t>(MpMsgType::Snapshot));
  w.u32(kMpMaxFrame + 1);
  in = w.buf;
  MpMsgType t = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::string err;
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&in, &t, &payload, &err));
  EXPECT_NE(err.find("too large"), std::string::npos);

  /* Output cap must fit a max protocol frame plus WS overhead. */
  EXPECT_GE(kMpMaxOutbuf, static_cast<size_t>(kMpMaxFrame) + 64);
  EXPECT_EQ(WebSocket::kMaxPayloadBytes, static_cast<size_t>(kMpMaxFrame));
}

TEST(WebSocket, RejectsOversizedDeclaredPayload) {
  /* 2-byte header + extended 64-bit length = 0xFFFFFFFF (too large), no body. */
  std::vector<uint8_t> frame;
  frame.push_back(0x82); /* FIN + binary */
  frame.push_back(127);  /* 64-bit length */
  uint64_t big = static_cast<uint64_t>(WebSocket::kMaxPayloadBytes) + 1;
  for (int i = 7; i >= 0; --i) frame.push_back(static_cast<uint8_t>((big >> (8*i)) & 0xff));
  WebSocket::MessageAssembler a;
  WebSocket::DecodedMessage msg;
  std::vector<uint8_t> control;
  std::string err;
  int r = a.Consume(&frame, /*expect_masked=*/false, &msg, &control, &err);
  EXPECT_EQ(r, -1);
  EXPECT_NE(err.find("too large"), std::string::npos);
}

TEST(Network, SignalingServerSettingsValidationAndStartRejection) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient host, c2;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  ASSERT_TRUE(c2.Connect("127.0.0.1", port, "C2", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  std::string room_id = host.GetRoomId();
  ASSERT_TRUE(c2.SendJoinRoom(room_id));
  for (int i=0;i<200;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }

  const MpLobbyState *before = server.GetRoomLobby(room_id);
  ASSERT_NE(before, nullptr);
  MpLobbyState snap = *before;
  ASSERT_TRUE(host.SendLobbySetSettings(2, 2, 0)); /* invalid map size */
  for (int i=0;i<100;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_EQ(server.GetRoomLobby(room_id)->map_size, snap.map_size);
  ASSERT_TRUE(host.SendLobbySetSettings(7, 0, 0));
  for (int i=0;i<100;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_EQ(server.GetRoomLobby(room_id)->human_count, snap.human_count);
  ASSERT_TRUE(host.SendLobbySetSettings(7, 2, 3)); /* ai too many */
  for (int i=0;i<100;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_EQ(server.GetRoomLobby(room_id)->ai_count, snap.ai_count);

  // Start rejected when remote human not ready.
  ASSERT_TRUE(host.SendLobbySetSettings(5, 2, 0));
  for (int i=0;i<100;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendLobbyStart());
  for (int i=0;i<100;i++) { server.Poll(0); host.Poll(0); c2.Poll(0); SleepMs(5); }
  EXPECT_FALSE(host.HasMatchStarted());
  EXPECT_EQ(server.GetRoomLobby(room_id)->started, 0);

  host.Close(); c2.Close(); server.Stop();
}

TEST(Network, MultiplayerClientCloseResetsStateAndReconnects) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient c;
  ASSERT_TRUE(c.Connect("127.0.0.1", port, "Alice", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c.IsConnected());
  EXPECT_NE(c.GetClientId(), 0u);
  EXPECT_TRUE(c.HasIceConfig());
  ASSERT_TRUE(c.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c.InRoom());
  EXPECT_FALSE(c.GetLobbyState().slots.empty());

  c.ClearLastError();
  ASSERT_TRUE(c.SendJoinRoom("ZZZZ99")); // already in room
  for (int i=0;i<100;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }

  c.Close();
  EXPECT_FALSE(c.IsConnected());
  EXPECT_EQ(c.GetClientId(), 0u);
  EXPECT_EQ(c.GetLocalPlayerIndex(), 0u);
  EXPECT_FALSE(c.HasMatchStarted());
  EXPECT_FALSE(c.InRoom());
  EXPECT_TRUE(c.GetRoomId().empty());
  EXPECT_TRUE(c.GetLobbyState().slots.empty());
  EXPECT_FALSE(c.HasIceConfig());
  EXPECT_TRUE(c.GetIceServers().empty());
  EXPECT_TRUE(c.GetLastError().empty());
  uint32_t seq=0; std::string snap;
  EXPECT_FALSE(c.TakeLatestSnapshot(&seq, &snap));
  MpCommandResult cr;
  EXPECT_FALSE(c.PopCommandResult(&cr));
  MpSignalMessage sig;
  EXPECT_FALSE(c.PopSignal(&sig));
  uint32_t left=0;
  EXPECT_FALSE(c.PopPeerLeft(&left));
  std::string reason;
  EXPECT_FALSE(c.PopMatchAborted(&reason));

  // reconnect works
  err.clear();
  ASSERT_TRUE(c.Connect("127.0.0.1", port, "Bob", 2000, &err)) << err;
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c.IsConnected());
  EXPECT_NE(c.GetClientId(), 0u);
  EXPECT_TRUE(c.HasIceConfig());
  ASSERT_TRUE(c.SendCreateRoom());
  for (int i=0;i<200;i++) { server.Poll(0); c.Poll(0); SleepMs(5); }
  EXPECT_TRUE(c.InRoom());

  c.Close();
  server.Stop();
}

TEST(P2pChunk, HeaderRoundTrip) {
  P2pChunk::Header in;
  in.flags = static_cast<uint8_t>(P2pChunk::kFlagFirst | P2pChunk::kFlagLast);
  in.transfer_id = 42;
  in.total_len = 12;
  in.offset = 0;
  std::vector<uint8_t> buf;
  P2pChunk::WriteHeader(in, &buf);
  ASSERT_EQ(buf.size(), P2pChunk::kHeaderSize);
  /* Provide a payload matching total_len so ParseHeader accepts the chunk. */
  buf.resize(P2pChunk::kHeaderSize + 12, 0);
  P2pChunk::Header out;
  std::string err;
  ASSERT_TRUE(P2pChunk::ParseHeader(&buf[0], buf.size(), &out, &err)) << err;
  EXPECT_EQ(out.flags, in.flags);
  EXPECT_EQ(out.transfer_id, in.transfer_id);
  EXPECT_EQ(out.total_len, in.total_len);
  EXPECT_EQ(out.offset, in.offset);
}

TEST(P2pChunkReassembler, SmallSingleChunk) {
  std::vector<uint8_t> frame;
  frame.push_back(1); frame.push_back(2); frame.push_back(3);
  /* build a fake "protocol frame" sized >= 12 by padding */
  std::vector<uint8_t> proto(12, 0);
  proto.insert(proto.end(), frame.begin(), frame.end());

  P2pChunk::Header h;
  h.flags = static_cast<uint8_t>(P2pChunk::kFlagFirst | P2pChunk::kFlagLast);
  h.transfer_id = 7;
  h.total_len = static_cast<uint32_t>(proto.size());
  h.offset = 0;
  std::vector<uint8_t> chunk;
  P2pChunk::WriteHeader(h, &chunk);
  chunk.insert(chunk.end(), proto.begin(), proto.end());

  P2pChunkReassembler r;
  std::vector<uint8_t> out;
  std::string err;
  int res = r.Push(&chunk[0], chunk.size(), &out, &err);
  EXPECT_EQ(res, 1) << err;
  EXPECT_EQ(out, proto);
}

TEST(P2pChunkReassembler, FragmentedLargeFrame) {
  std::vector<uint8_t> proto(20000, 0);
  for (size_t i = 0; i < proto.size(); i++) proto[i] = static_cast<uint8_t>(i & 0xff);

  P2pChunkReassembler r;
  size_t offset = 0;
  uint32_t tid = 99;
  std::vector<uint8_t> out;
  std::string err;
  int last_res = 0;
  while (offset < proto.size()) {
    size_t payload = proto.size() - offset;
    if (payload > P2pChunk::kMaxPayloadBytes) payload = P2pChunk::kMaxPayloadBytes;
    P2pChunk::Header h;
    h.transfer_id = tid;
    h.total_len = static_cast<uint32_t>(proto.size());
    h.offset = static_cast<uint32_t>(offset);
    h.flags = 0;
    if (offset == 0) h.flags |= P2pChunk::kFlagFirst;
    if (offset + payload == proto.size()) h.flags |= P2pChunk::kFlagLast;
    std::vector<uint8_t> chunk;
    P2pChunk::WriteHeader(h, &chunk);
    chunk.insert(chunk.end(), proto.begin() + offset, proto.begin() + offset + payload);
    err.clear();
    out.clear();
    last_res = r.Push(&chunk[0], chunk.size(), &out, &err);
    if (offset + payload < proto.size()) {
      EXPECT_EQ(last_res, 0) << err;
    }
    offset += payload;
  }
  EXPECT_EQ(last_res, 1) << err;
  EXPECT_EQ(out, proto);
}

TEST(P2pChunkReassembler, SnapshotFrameRoundTrip) {
  std::string snap(20000, 'S');
  for (size_t i = 0; i < snap.size(); i++) snap[i] = static_cast<char>('A' + (i % 23));
  std::vector<uint8_t> frame = MpProtocol::EncodeSnapshot(123, snap);

  P2pChunkReassembler r;
  size_t offset = 0;
  uint32_t tid = 5;
  std::vector<uint8_t> out;
  std::string err;
  int res = 0;
  while (offset < frame.size()) {
    size_t payload = frame.size() - offset;
    if (payload > P2pChunk::kMaxPayloadBytes) payload = P2pChunk::kMaxPayloadBytes;
    P2pChunk::Header h;
    h.transfer_id = tid;
    h.total_len = static_cast<uint32_t>(frame.size());
    h.offset = static_cast<uint32_t>(offset);
    h.flags = 0;
    if (offset == 0) h.flags |= P2pChunk::kFlagFirst;
    if (offset + payload == frame.size()) h.flags |= P2pChunk::kFlagLast;
    std::vector<uint8_t> chunk;
    P2pChunk::WriteHeader(h, &chunk);
    chunk.insert(chunk.end(), frame.begin() + offset, frame.begin() + offset + payload);
    out.clear(); err.clear();
    res = r.Push(&chunk[0], chunk.size(), &out, &err);
    offset += payload;
  }
  ASSERT_EQ(res, 1) << err;
  EXPECT_EQ(out, frame);

  std::vector<uint8_t> inbuf = out;
  MpMsgType type = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::string derr;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&inbuf, &type, &payload, &derr));
  EXPECT_TRUE(derr.empty());
  EXPECT_TRUE(inbuf.empty());
  EXPECT_EQ(type, MpMsgType::Snapshot);
  uint32_t seq = 0;
  std::string decoded;
  ASSERT_TRUE(MpProtocol::DecodeSnapshot(payload, &seq, &decoded));
  EXPECT_EQ(seq, 123u);
  EXPECT_EQ(decoded, snap);
}

TEST(P2pChunkReassembler, RejectsInvalid) {
  P2pChunkReassembler r;
  std::vector<uint8_t> out;
  std::string err;

  /* bad magic */
  std::vector<uint8_t> bad(20, 0);
  bad[0]='X'; bad[1]='S'; bad[2]='C'; bad[3]='1'; bad[4]=1;
  EXPECT_EQ(r.Push(&bad[0], bad.size(), &out, &err), -1);

  /* bad version */
  std::vector<uint8_t> proto(12, 0);
  P2pChunk::Header h;
  h.flags = static_cast<uint8_t>(P2pChunk::kFlagFirst | P2pChunk::kFlagLast);
  h.transfer_id = 1; h.total_len = 12; h.offset = 0;
  std::vector<uint8_t> chunk;
  P2pChunk::WriteHeader(h, &chunk);
  chunk.insert(chunk.end(), proto.begin(), proto.end());
  chunk[4] = 2;
  r.Reset(); err.clear();
  EXPECT_EQ(r.Push(&chunk[0], chunk.size(), &out, &err), -1);

  /* total_len too large */
  P2pChunk::Header h2 = h;
  h2.total_len = static_cast<uint32_t>(kMpMaxFrame + 1);
  std::vector<uint8_t> chunk2;
  P2pChunk::WriteHeader(h2, &chunk2);
  chunk2.insert(chunk2.end(), proto.begin(), proto.end());
  r.Reset(); err.clear();
  EXPECT_EQ(r.Push(&chunk2[0], chunk2.size(), &out, &err), -1);

  /* offset mismatch / wrong order */
  std::vector<uint8_t> big(100, 0);
  P2pChunk::Header first;
  first.flags = P2pChunk::kFlagFirst; first.transfer_id = 9;
  first.total_len = 100; first.offset = 0;
  std::vector<uint8_t> c1; P2pChunk::WriteHeader(first, &c1);
  c1.insert(c1.end(), big.begin(), big.begin() + 16);
  r.Reset(); out.clear(); err.clear();
  EXPECT_EQ(r.Push(&c1[0], c1.size(), &out, &err), 0);

  P2pChunk::Header wrong;
  wrong.flags = 0; wrong.transfer_id = 9; wrong.total_len = 100; wrong.offset = 32; /* skips 16 */
  std::vector<uint8_t> c2; P2pChunk::WriteHeader(wrong, &c2);
  c2.insert(c2.end(), big.begin()+32, big.begin()+48);
  err.clear();
  EXPECT_EQ(r.Push(&c2[0], c2.size(), &out, &err), -1);

  /* transfer id mismatch */
  r.Reset(); out.clear(); err.clear();
  EXPECT_EQ(r.Push(&c1[0], c1.size(), &out, &err), 0);
  P2pChunk::Header other = wrong; other.transfer_id = 77; other.offset = 16;
  std::vector<uint8_t> c3; P2pChunk::WriteHeader(other, &c3);
  c3.insert(c3.end(), big.begin()+16, big.begin()+32);
  err.clear();
  EXPECT_EQ(r.Push(&c3[0], c3.size(), &out, &err), -1);

  /* bad flags (reserved bit) */
  P2pChunk::Header hf = h;
  std::vector<uint8_t> c4; P2pChunk::WriteHeader(hf, &c4);
  c4[5] = 0xFF;
  c4.insert(c4.end(), proto.begin(), proto.end());
  r.Reset(); err.clear();
  EXPECT_EQ(r.Push(&c4[0], c4.size(), &out, &err), -1);
}

TEST(P2pChunkReassembler, ResetClearsState) {
  std::vector<uint8_t> big(100, 7);
  P2pChunk::Header first;
  first.flags = P2pChunk::kFlagFirst; first.transfer_id = 1;
  first.total_len = 100; first.offset = 0;
  std::vector<uint8_t> c1; P2pChunk::WriteHeader(first, &c1);
  c1.insert(c1.end(), big.begin(), big.begin() + 16);
  P2pChunkReassembler r;
  std::vector<uint8_t> out; std::string err;
  EXPECT_EQ(r.Push(&c1[0], c1.size(), &out, &err), 0);
  r.Reset();
  /* After reset, a non-first chunk should fail (no active transfer). */
  P2pChunk::Header mid;
  mid.flags = 0; mid.transfer_id = 1; mid.total_len = 100; mid.offset = 16;
  std::vector<uint8_t> c2; P2pChunk::WriteHeader(mid, &c2);
  c2.insert(c2.end(), big.begin()+16, big.begin()+32);
  err.clear();
  EXPECT_EQ(r.Push(&c2[0], c2.size(), &out, &err), -1);
}

TEST(P2pSession, DesktopUnsupportedAndFailsCleanly) {
  EXPECT_FALSE(P2pSession::IsSupported());
  P2pSession s;
  std::string err;
  std::vector<MpIceServer> ice;
  EXPECT_FALSE(s.StartHost(1, ice, &err));
  EXPECT_FALSE(err.empty());
  err.clear();
  EXPECT_FALSE(s.StartGuest(2, 1, ice, &err));
  EXPECT_FALSE(err.empty());
  P2pSession::Event ev;
  EXPECT_FALSE(s.PopEvent(&ev));
}


TEST(Lobby, DefaultsAndOpenSlotJoinAndHoles) {
  MpLobbyState lobby;
  LobbyRules::InitLobbyDefaults(&lobby, "LOCAL", true);
  ASSERT_EQ(lobby.slots.size(), 4u);
  EXPECT_EQ(lobby.human_count, 1);
  EXPECT_EQ(lobby.ai_count, 0);
  EXPECT_EQ(lobby.slots[0].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  EXPECT_EQ(lobby.slots[0].name, "Host");
  EXPECT_EQ(lobby.slots[0].ready, 1);
  for (int i = 1; i < 4; i++) {
    EXPECT_EQ(lobby.slots[i].controller,
              static_cast<uint8_t>(MpSlotController::Open));
  }

  MpLobbyState room;
  LobbyRules::InitLobbyDefaults(&room, "ROOM1", false);
  EXPECT_EQ(room.slots[0].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  for (int i = 1; i < 4; i++) {
    EXPECT_EQ(room.slots[i].controller,
              static_cast<uint8_t>(MpSlotController::Open));
  }
  EXPECT_EQ(room.human_count, 1);
  EXPECT_EQ(room.ai_count, 0);

  EXPECT_EQ(LobbyRules::FindOpenSlot(room), 1);
  room.slots[1].controller = static_cast<uint8_t>(MpSlotController::Closed);
  room.slots[2].controller = static_cast<uint8_t>(MpSlotController::AI);
  room.slots[2].ready = 1;
  MpProtocol::RefreshLobbyCounts(&room);
  EXPECT_EQ(LobbyRules::FindOpenSlot(room), 3);

  /* Simulate join into first open slot (slot 3). */
  room.slots[3].controller = static_cast<uint8_t>(MpSlotController::Human);
  room.slots[3].client_id = 99;
  room.slots[3].name = "Guest";
  room.slots[3].ready = 0;
  LobbyRules::EnsureUniqueColors(&room);
  MpProtocol::RefreshLobbyCounts(&room);
  EXPECT_EQ(room.human_count, 2);
  EXPECT_EQ(room.ai_count, 1);
  EXPECT_EQ(LobbyRules::FindOpenSlot(room), -1);
}

TEST(Lobby, HostControlsTransitionsAndSettingsMapOnly) {
  MpLobbyState lobby;
  LobbyRules::InitLobbyDefaults(&lobby, "LOCAL", true);
  std::string err;
  EXPECT_TRUE(LobbyRules::SetSlotController(&lobby, 1,
      static_cast<int>(MpSlotController::Closed), &err)) << err;
  EXPECT_EQ(lobby.slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Closed));
  EXPECT_TRUE(LobbyRules::SetSlotController(&lobby, 1,
      static_cast<int>(MpSlotController::AI), &err)) << err;
  EXPECT_EQ(lobby.slots[1].controller,
            static_cast<uint8_t>(MpSlotController::AI));
  EXPECT_EQ(lobby.slots[1].ready, 1);
  EXPECT_TRUE(LobbyRules::SetSlotController(&lobby, 1,
      static_cast<int>(MpSlotController::Open), &err)) << err;
  EXPECT_EQ(lobby.slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Open));

  /* Cannot target Human / cannot change Human source. */
  EXPECT_FALSE(LobbyRules::SetSlotController(&lobby, 0,
      static_cast<int>(MpSlotController::Open), &err));
  EXPECT_FALSE(LobbyRules::SetSlotController(&lobby, 1,
      static_cast<int>(MpSlotController::Human), &err));

  /* Map-only settings; stale counts rejected. */
  EXPECT_TRUE(LobbyRules::ApplyLobbySettings(&lobby, 9, 1, 0, &err)) << err;
  EXPECT_EQ(lobby.map_size, 9);
  EXPECT_EQ(lobby.slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Open));
  EXPECT_FALSE(LobbyRules::ApplyLobbySettings(&lobby, 8, 2, 0, &err));

  /* DecodeLobbySetSlot accepts Closed; rejects Human. */
  std::vector<uint8_t> frame = MpProtocol::EncodeLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::Closed), 1, 3);
  MpMsgType type = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::vector<uint8_t> in = frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &type, &payload, &err)) << err;
  uint8_t slot=0, ctl=0, team=0, face=0;
  EXPECT_TRUE(MpProtocol::DecodeLobbySetSlot(payload, &slot, &ctl, &team,
                                             &face));
  EXPECT_EQ(ctl, static_cast<uint8_t>(MpSlotController::Closed));

  MpBufferWriter bad;
  bad.u8(1);
  bad.u8(static_cast<uint8_t>(MpSlotController::Human));
  bad.u8(0);
  bad.u8(1);
  EXPECT_FALSE(MpProtocol::DecodeLobbySetSlot(bad.buf, &slot, &ctl, &team,
                                              &face));

  /* Version 4 rejected. */
  MpBufferWriter w;
  w.u32(kMpMagic);
  w.u16(4);
  w.u16(static_cast<uint16_t>(MpMsgType::Hello));
  w.u32(0);
  std::vector<uint8_t> in2 = w.buf;
  MpMsgType t2; std::vector<uint8_t> p2; std::string e2;
  EXPECT_FALSE(MpProtocol::TryDecodeFrame(&in2, &t2, &p2, &e2));
}

TEST(Network, StartWithHolesMappingAndCommandRouting) {
  MpLobbyState lobby;
  LobbyRules::InitLobbyDefaults(&lobby, "LOCAL", true);
  lobby.slots[0].client_id = 0;
  lobby.slots[1].controller = static_cast<uint8_t>(MpSlotController::Closed);
  lobby.slots[2].controller = static_cast<uint8_t>(MpSlotController::AI);
  lobby.slots[2].ready = 1;
  lobby.slots[2].ai_face = 3;
  lobby.slots[2].team = 2;
  lobby.slots[3].controller = static_cast<uint8_t>(MpSlotController::Human);
  lobby.slots[3].client_id = 77;
  lobby.slots[3].name = "Guest";
  lobby.slots[3].ready = 1;
  lobby.slots[3].team = 3;
  lobby.slots[3].color = 3;
  LobbyRules::EnsureUniqueColors(&lobby);
  MpProtocol::RefreshLobbyCounts(&lobby);
  ASSERT_EQ(lobby.human_count, 2);
  ASSERT_EQ(lobby.ai_count, 1);

  EXPECT_EQ(LobbyRules::PlayerIndexForSlot(lobby, 0), 0);
  EXPECT_EQ(LobbyRules::PlayerIndexForSlot(lobby, 1), -1);
  EXPECT_EQ(LobbyRules::PlayerIndexForSlot(lobby, 2), 1);
  EXPECT_EQ(LobbyRules::PlayerIndexForSlot(lobby, 3), 2);
  EXPECT_EQ(LobbyRules::SlotForPlayerIndex(lobby, 0), 0);
  EXPECT_EQ(LobbyRules::SlotForPlayerIndex(lobby, 1), 2);
  EXPECT_EQ(LobbyRules::SlotForPlayerIndex(lobby, 2), 3);

  PGame game;
  std::string err;
  ASSERT_TRUE(CreateMatchGame(lobby, &game, &err)) << err;
  ASSERT_TRUE(game);
  EXPECT_NE(game->get_player(0), nullptr);
  EXPECT_NE(game->get_player(1), nullptr);
  EXPECT_NE(game->get_player(2), nullptr);
  EXPECT_EQ(game->get_player(3), nullptr);
  EXPECT_EQ(game->get_player_team(0), lobby.slots[0].team);
  EXPECT_EQ(game->get_player_team(1), lobby.slots[2].team);
  EXPECT_EQ(game->get_player_team(2), lobby.slots[3].team);

  HostSession host;
  ASSERT_TRUE(host.Start(game, lobby, &err)) << err;
  /* Command from lobby slot 3 should target compact player 2. */
  PMap map = game->get_map();
  ASSERT_TRUE(map);
  MpPlayerCommand cmd;
  cmd.request_id = 42;
  cmd.type = static_cast<uint8_t>(MpCommandType::BuildFlag);
  cmd.x = 5;
  cmd.y = 5;
  std::vector<uint8_t> frame = MpProtocol::EncodeCommand(cmd);
  MpMsgType t = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::vector<uint8_t> in = frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&in, &t, &payload, &err)) << err;
  std::vector<HostSession::OutgoingFrame> out;
  host.HandlePeerFrame(3, t, payload, 0, &out);
  ASSERT_EQ(out.size(), 1u);
  EXPECT_EQ(out[0].slot, 3u); /* routed back to lobby slot */
  MpCommandResult res;
  MpMsgType rt = MpMsgType::Hello;
  std::vector<uint8_t> rp;
  std::vector<uint8_t> rin = out[0].frame;
  ASSERT_TRUE(MpProtocol::TryDecodeFrame(&rin, &rt, &rp, &err)) << err;
  ASSERT_TRUE(MpProtocol::DecodeCommandResult(rp, &res));
  EXPECT_EQ(res.request_id, 42u);
  /* result may be ok or fail depending on terrain, but routing/actor is what
   * matters: command must not crash and must be addressed to slot 3. */
  (void)res;

  /* P2P: only human non-self peers, by lobby slot. */
  P2pSession p2p;
  std::string perr;
  if (P2pSession::IsSupported()) {
    /* Cannot fully connect without WebRTC in this test env; just ensure
     * AddHostPeer accepts lobby slots for humans and rejects bad ones. */
  }
}


TEST(Network, LocalServerRejectsLobbyMutationAfterStart) {
  PGame game = std::make_shared<Game>();
  Random rnd;
  game->init(3, rnd);
  game->add_player(40, 40, 40);
  game->add_player(20, 20, 20);

  MultiplayerServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();
  /* default: slot0 host, slot1 open. connect one guest. */
  MultiplayerClient c1;
  ASSERT_TRUE(c1.Connect("127.0.0.1", port, "C1", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(c1.IsConnected());
  c1.SendReady(true);
  for (int i = 0; i < 200; i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(server.StartMatch(game, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }
  ASSERT_TRUE(server.IsMatchStarted());

  MpLobbyState before = server.GetLobbyState();
  ASSERT_EQ(before.slots[1].ready, 1); /* was ready before start */

  c1.SendReady(false);
  c1.SendLobbySetColor(1, 2);
  for (int i = 0; i < 200; i++) { server.Poll(game, 0); c1.Poll(0); SleepMs(5); }

  MpLobbyState after = server.GetLobbyState();
  EXPECT_EQ(after.started, before.started);
  EXPECT_EQ(after.slots[1].ready, before.slots[1].ready);
  EXPECT_EQ(after.slots[1].color, before.slots[1].color);
  EXPECT_EQ(after.slots[1].controller, before.slots[1].controller);
  EXPECT_EQ(after.slots[1].client_id, before.slots[1].client_id);

  c1.Close();
  server.Stop();
}

TEST(Network, SignalingGuestLeaveAfterStartKeepsSlotAndPeerLeft) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient host;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.InRoom());
  std::string room_id = host.GetRoomId();

  MultiplayerClient guest;
  ASSERT_TRUE(guest.Connect("127.0.0.1", port, "Guest", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.SendJoinRoom(room_id));
  for (int i = 0; i < 300; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.InRoom());
  guest.SendReady(true);
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }

  const MpLobbyState *before = server.GetRoomLobby(room_id);
  ASSERT_NE(before, nullptr);
  ASSERT_EQ(before->slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  uint32_t guest_id = guest.GetClientId();
  uint8_t team_before = before->slots[1].team;
  std::string name_before = before->slots[1].name;
  uint8_t color_before = before->slots[1].color;

  ASSERT_TRUE(host.SendLobbyStart());
  bool started = false;
  for (int i = 0; i < 400 && !started; i++) {
    server.Poll(static_cast<uint64_t>(i * 16));
    host.Poll(0); guest.Poll(0);
    started = host.HasMatchStarted() && guest.HasMatchStarted();
    if (!started) SleepMs(5);
  }
  ASSERT_TRUE(started);

  guest.Close();
  bool got_peer_left = false;
  uint32_t left_id = 0;
  for (int i = 0; i < 300 && !got_peer_left; i++) {
    server.Poll(0); host.Poll(0);
    got_peer_left = host.PopPeerLeft(&left_id);
    if (!got_peer_left) SleepMs(5);
  }
  EXPECT_TRUE(got_peer_left);
  EXPECT_EQ(left_id, guest_id);

  const MpLobbyState *after = server.GetRoomLobby(room_id);
  ASSERT_NE(after, nullptr); /* room not deleted, host still there */
  EXPECT_EQ(after->started, 1);
  EXPECT_EQ(after->slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  EXPECT_EQ(after->slots[1].client_id, 0u);
  EXPECT_EQ(after->slots[1].ready, 0);
  EXPECT_EQ(after->slots[1].team, team_before);
  EXPECT_EQ(after->slots[1].name, name_before);
  EXPECT_EQ(after->slots[1].color, color_before);

  host.Close();
  for (int i = 0; i < 100; i++) { server.Poll(0); SleepMs(2); }
  server.Stop();
}

TEST(Network, SignalingStartWithHoleSendsCompactPlayerIndex) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient host;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  std::string room_id = host.GetRoomId();

  /* slot1 Closed, slot2 AI, slot3 Open for guest. */
  ASSERT_TRUE(host.SendLobbySetSlot(
      1, static_cast<uint8_t>(MpSlotController::Closed), 1, 1));
  ASSERT_TRUE(host.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::AI), 2, 2));
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }

  MultiplayerClient guest;
  ASSERT_TRUE(guest.Connect("127.0.0.1", port, "Guest", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.SendJoinRoom(room_id));
  for (int i = 0; i < 300; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.InRoom());
  const MpLobbyState *st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  EXPECT_EQ(st->slots[3].client_id, guest.GetClientId());
  EXPECT_EQ(st->slots[3].controller,
            static_cast<uint8_t>(MpSlotController::Human));

  guest.SendReady(true);
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendLobbyStart());
  bool started = false;
  for (int i = 0; i < 400 && !started; i++) {
    server.Poll(static_cast<uint64_t>(i * 16));
    host.Poll(0); guest.Poll(0);
    started = host.HasMatchStarted() && guest.HasMatchStarted();
    if (!started) SleepMs(5);
  }
  ASSERT_TRUE(started);
  EXPECT_EQ(host.GetLocalPlayerIndex(), 0u); /* slot0 host -> player 0 */
  EXPECT_EQ(guest.GetLocalPlayerIndex(), 2u); /* slot3 guest -> player 2 */

  host.Close();
  guest.Close();
  for (int i = 0; i < 100; i++) { server.Poll(0); SleepMs(2); }
  server.Stop();
}

TEST(Protocol, DecodeRejectsInconsistentLobbyCounts) {
  MpLobbyState st;
  st.started = 0;
  st.host_client_id = 0;
  st.room_id = "R";
  st.map_size = 5;
  st.human_count = 1;
  st.ai_count = 0;
  st.slots.clear();
  for (int i = 0; i < 4; i++) {
    MpLobbySlot s;
    s.color = static_cast<uint8_t>(i);
    s.team = static_cast<uint8_t>(i);
    s.ai_face = static_cast<uint8_t>((i % 11) + 1);
    if (i == 0) {
      s.controller = static_cast<uint8_t>(MpSlotController::Human);
      s.name = "Host";
      s.ready = 1;
    } else {
      s.controller = static_cast<uint8_t>(MpSlotController::Open);
    }
    st.slots.push_back(s);
  }
  /* Build a payload manually with inconsistent counts. */
  MpBufferWriter w;
  w.u8(st.started);
  w.u32(st.host_client_id);
  w.str(st.room_id);
  w.u8(st.map_size);
  w.u8(2); /* wrong human_count (actual 1) */
  w.u8(0);
  w.u8(static_cast<uint8_t>(st.slots.size()));
  for (size_t i = 0; i < st.slots.size(); i++) {
    w.u8(st.slots[i].controller);
    w.u8(st.slots[i].team);
    w.u8(st.slots[i].ai_face);
    w.u8(st.slots[i].ready);
    w.u32(st.slots[i].client_id);
    w.u8(st.slots[i].color);
    w.str(st.slots[i].name);
  }
  MpLobbyState dec;
  EXPECT_FALSE(MpProtocol::DecodeLobbyState(w.buf, &dec));

  /* MatchStart with inconsistent counts also rejected. */
  MpBufferWriter w2;
  w2.u32(0); /* player_index */
  w2.u8(st.started);
  w2.u32(st.host_client_id);
  w2.str(st.room_id);
  w2.u8(st.map_size);
  w2.u8(1);
  w2.u8(1); /* wrong ai_count (actual 0) */
  w2.u8(static_cast<uint8_t>(st.slots.size()));
  for (size_t i = 0; i < st.slots.size(); i++) {
    w2.u8(st.slots[i].controller);
    w2.u8(st.slots[i].team);
    w2.u8(st.slots[i].ai_face);
    w2.u8(st.slots[i].ready);
    w2.u32(st.slots[i].client_id);
    w2.u8(st.slots[i].color);
    w2.str(st.slots[i].name);
  }
  MpLobbyState dec2;
  uint32_t pidx = 0;
  EXPECT_FALSE(MpProtocol::DecodeMatchStart(w2.buf, &pidx, &dec2));
}
TEST(Network, SignalingPromotionAndDisconnectSemantics) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient host;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.InRoom());
  std::string room_id = host.GetRoomId();

  /* Open slot1 for join, keep slot2 AI, slot3 open. */
  ASSERT_TRUE(host.SendLobbySetSlot(
      2, static_cast<uint8_t>(MpSlotController::AI), 2, 2));
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  MultiplayerClient guest;
  ASSERT_TRUE(guest.Connect("127.0.0.1", port, "Guest", 2000, &err)) << err;
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.SendJoinRoom(room_id));
  for (int i = 0; i <300; i++) { server.Poll(0); host.Poll(0); guest.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest.InRoom());
  const MpLobbyState *st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  /* guest should take slot1 (first open). */
  EXPECT_EQ(st->slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  EXPECT_EQ(st->slots[1].client_id, guest.GetClientId());

  /* Guest leaves pre-match -> slot becomes Open. */
  guest.Close();
  for (int i = 0; i <300; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  EXPECT_EQ(st->slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Open));
  EXPECT_EQ(st->slots[1].client_id, 0u);

  /* Rejoin guest into slot1, then also join guest2 into slot3. */
  MultiplayerClient guest2;
  ASSERT_TRUE(guest2.Connect("127.0.0.1", port, "Guest2", 2000, &err)) << err;
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); guest2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest2.SendJoinRoom(room_id));
  for (int i = 0; i <300; i++) { server.Poll(0); host.Poll(0); guest2.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest2.InRoom());
  st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  EXPECT_EQ(st->slots[1].client_id, guest2.GetClientId());

  MultiplayerClient guest3;
  ASSERT_TRUE(guest3.Connect("127.0.0.1", port, "Guest3", 2000, &err)) << err;
  for (int i = 0; i <200; i++) { server.Poll(0); host.Poll(0); guest2.Poll(0); guest3.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest3.SendJoinRoom(room_id));
  for (int i = 0; i <300; i++) { server.Poll(0); host.Poll(0); guest2.Poll(0); guest3.Poll(0); SleepMs(5); }
  ASSERT_TRUE(guest3.InRoom());
  st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  EXPECT_EQ(st->slots[3].client_id, guest3.GetClientId());

  /* Host leaves -> smallest Human connected promoted (slot1 guest2). */
  host.Close();
  bool promoted = false;
  for (int i = 0; i <400 && !promoted; i++) {
    server.Poll(0); guest2.Poll(0); guest3.Poll(0);
    promoted = guest2.IsHost();
    if (!promoted) SleepMs(5);
  }
  ASSERT_TRUE(promoted);
  st = server.GetRoomLobby(room_id);
  ASSERT_NE(st, nullptr);
  EXPECT_EQ(st->host_client_id, guest2.GetClientId());
  EXPECT_EQ(st->slots[1].client_id, guest2.GetClientId());
  EXPECT_EQ(st->slots[1].controller,
            static_cast<uint8_t>(MpSlotController::Human));
  /* Old host slot becomes Open. */
  EXPECT_EQ(st->slots[0].controller,
            static_cast<uint8_t>(MpSlotController::Open));

  guest2.Close();
  guest3.Close();
  for (int i = 0; i <100; i++) { server.Poll(0); SleepMs(2); }
  server.Stop();
}

TEST(Network, SignalingServerRewriteLocalIceCandidate) {
  const std::string payload =
      "{\"candidate\":\"candidate:2953293625 1 udp 2113937151 "
      "f887cd22-3eeb-40c3-b59d-7d192b5439a1.local 50309 typ host "
      "generation 0 ufrag i+HQ network-cost 999\",\"sdpMid\":\"0\","
      "\"sdpMLineIndex\":0}";
  std::string rewritten =
      SignalingServer::RewriteIceCandidateForPeer(payload, "192.168.2.42");
  EXPECT_NE(rewritten.find("192.168.2.42 50309 typ host"), std::string::npos);
  EXPECT_EQ(rewritten.find(".local"), std::string::npos);
  EXPECT_NE(rewritten.find("\"sdpMid\":\"0\""), std::string::npos);
  EXPECT_NE(rewritten.find("ufrag i+HQ"), std::string::npos);

  const std::string srflx =
      "{\"candidate\":\"candidate:842163049 1 udp 1677729535 "
      "86.250.219.212 50309 typ srflx raddr 0.0.0.0 rport 0\"}";
  EXPECT_EQ(SignalingServer::RewriteIceCandidateForPeer(srflx,
                                                        "192.168.2.42"),
            srflx);

  EXPECT_EQ(SignalingServer::RewriteIceCandidateForPeer(payload,
                                                        "86.250.219.212"),
            payload);

  EXPECT_EQ(SignalingServer::RewriteIceCandidateForPeer("not-json",
                                                        "192.168.2.42"),
            "not-json");
  EXPECT_EQ(SignalingServer::RewriteIceCandidateForPeer("{\"sdpMid\":\"0\"}",
                                                        "192.168.2.42"),
            "{\"sdpMid\":\"0\"}");

  EXPECT_TRUE(SignalingServer::IsPrivatePeerAddress("192.168.2.42"));
  EXPECT_TRUE(SignalingServer::IsPrivatePeerAddress("127.0.0.1"));
  EXPECT_TRUE(SignalingServer::IsPrivatePeerAddress("10.0.0.5"));
  EXPECT_TRUE(SignalingServer::IsPrivatePeerAddress("172.16.1.2"));
  EXPECT_TRUE(SignalingServer::IsPrivatePeerAddress("169.254.1.2"));
  EXPECT_FALSE(SignalingServer::IsPrivatePeerAddress("86.250.219.212"));
  EXPECT_FALSE(SignalingServer::IsPrivatePeerAddress("172.32.0.1"));
  EXPECT_FALSE(SignalingServer::IsPrivatePeerAddress("not-an-ip"));
}

TEST(Network, SignalingServerRelaysRewrittenLocalCandidate) {
  SignalingServer server;
  std::string err;
  ASSERT_TRUE(server.Start(0, &err)) << err;
  uint16_t port = server.GetBoundPort();

  MultiplayerClient host;
  ASSERT_TRUE(host.Connect("127.0.0.1", port, "Host", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.SendCreateRoom());
  for (int i = 0; i < 200; i++) { server.Poll(0); host.Poll(0); SleepMs(5); }
  ASSERT_TRUE(host.InRoom());
  std::string room_id = host.GetRoomId();

  MultiplayerClient guest;
  ASSERT_TRUE(guest.Connect("127.0.0.1", port, "Guest", 2000, &err)) << err;
  for (int i = 0; i < 200; i++) {
    server.Poll(0);
    host.Poll(0);
    guest.Poll(0);
    SleepMs(5);
  }
  ASSERT_TRUE(guest.SendJoinRoom(room_id));
  for (int i = 0; i < 300; i++) {
    server.Poll(0);
    host.Poll(0);
    guest.Poll(0);
    SleepMs(5);
  }
  ASSERT_TRUE(guest.InRoom());

  const std::string local_payload =
      "{\"candidate\":\"candidate:2953293625 1 udp 2113937151 "
      "f887cd22-3eeb-40c3-b59d-7d192b5439a1.local 50309 typ host "
      "generation 0 ufrag i+HQ network-cost 999\",\"sdpMid\":\"0\","
      "\"sdpMLineIndex\":0}";
  ASSERT_TRUE(host.SendSignal(guest.GetClientId(),
                              MpSignalKind::IceCandidate,
                              local_payload));

  bool got_signal = false;
  MpSignalMessage sig;
  for (int i = 0; i < 300 && !got_signal; i++) {
    server.Poll(0);
    host.Poll(0);
    guest.Poll(0);
    got_signal = guest.PopSignal(&sig);
    if (!got_signal) SleepMs(5);
  }
  ASSERT_TRUE(got_signal);
  EXPECT_EQ(sig.from_client_id, host.GetClientId());
  EXPECT_EQ(sig.to_client_id, guest.GetClientId());
  EXPECT_EQ(sig.kind, static_cast<uint8_t>(MpSignalKind::IceCandidate));
  EXPECT_NE(sig.payload.find("127.0.0.1 50309 typ host"),
            std::string::npos);
  EXPECT_EQ(sig.payload.find(".local"), std::string::npos);
  EXPECT_NE(sig.payload.find("\"sdpMid\":\"0\""), std::string::npos);

  guest.Close();
  host.Close();
  for (int i = 0; i < 100; i++) { server.Poll(0); SleepMs(2); }
  server.Stop();
}
