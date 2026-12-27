/*
 * * multiplayer-protocol.h - Multiplayer wire protocol and command schema
 *
 * Copyright (C) 2026  The FreeSerf contributors
 *
 * This file is part of freeserf.
 *
 * freeserf is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * freeserf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with freeserf.  If not, see <http://www.gnu.org/licenses/>.
 */
#ifndef SRC_MULTIPLAYER_PROTOCOL_H_
#define SRC_MULTIPLAYER_PROTOCOL_H_

#include <cstdint>
#include <string>
#include <vector>

#include "src/game.h"
#include "src/resource.h"

namespace freeserf {

static const uint32_t kMpMagic = 0x46534D50u; /* 'FSMP' */
static const uint16_t kMpVersion = 5;
static const uint32_t kMpMaxFrame = 16 * 1024 * 1024;
/* Bounded TCP/WS output buffer cap; must fit at least one max protocol frame
 * plus WebSocket framing/handshake overhead. */
static const size_t kMpMaxOutbuf = static_cast<size_t>(kMpMaxFrame)
    + (1024 * 1024);
static const size_t kMpMaxNameLen = 64;
static const size_t kMpMaxRoomIdLen = 16;
static const size_t kMpMaxSignalPayload = 64 * 1024;
static const size_t kMpMaxIceServers = 8;
static const size_t kMpMaxIceUrlLen = 256;
static const size_t kMpMaxIceCredLen = 128;

enum class MpMsgType : uint8_t {
  Hello = 1,
  Welcome = 2,
  LobbyState = 3,
  SetReady = 4,
  MatchStart = 5,
  Snapshot = 6,
  Command = 7,
  CommandResult = 8,
  Error = 9,
  LobbySetSlot = 10,
  LobbySetTeam = 11,
  LobbySetAiFace = 12,
  LobbyStart = 13,
  CreateRoom = 14,
  JoinRoom = 15,
  LobbySetSettings = 16,
  LobbySetColor = 17,
  Signal = 18,
  PeerLeft = 19,
  MatchAborted = 20,
  IceConfig = 21,
};

enum class MpSignalKind : uint8_t {
  Offer = 1,
  Answer = 2,
  IceCandidate = 3,
};

enum class MpSlotController : uint8_t {
  Open = 0,
  Human = 1,
  AI = 2,
  Closed = 3,
};

struct MpLobbySlot {
  uint8_t controller;
  uint8_t team;      /* 0..3 */
  uint8_t ai_face;   /* character/face */
  uint8_t ready;     /* 0/1 */
  uint32_t client_id;
  uint8_t color;     /* 0..3 palette index */
  std::string name;

  MpLobbySlot()
    : controller(static_cast<uint8_t>(MpSlotController::Open)),
      team(0), ai_face(0), ready(0), client_id(0), color(0), name() {}
};

struct MpLobbyState {
  std::vector<MpLobbySlot> slots; /* always 4 */
  uint8_t started;
  uint32_t host_client_id; /* 0 = local GUI host, >0 = dedicated remote host */
  std::string room_id;     /* empty when not in a room */
  uint8_t map_size;        /* 3..10 */
  uint8_t human_count;     /* 1..4 */
  uint8_t ai_count;        /* 0..4-human_count */
  MpLobbyState()
    : started(0), host_client_id(0), room_id(), map_size(7), human_count(2),
        ai_count(0) {}
};

enum class MpCommandType : uint8_t {
  BuildFlag = 1,
  BuildBuilding = 2,
  BuildRoad = 3,
  DemolishFlag = 4,
  DemolishRoad = 5,
  DemolishBuilding = 6,
  SendGeologist = 7,
  SetInventoryResourceMode = 8,
  SetInventorySerfMode = 9,
  StartAttack = 10,
  DonateResource = 11,
  PlayerSetting = 12,
};

enum class MpPlayerSetting : uint8_t {
  FoodStonemine = 1,
  FoodCoalmine = 2,
  FoodIronmine = 3,
  FoodGoldmine = 4,
  PlanksConstruction = 5,
  PlanksBoatbuilder = 6,
  PlanksToolmaker = 7,
  SteelToolmaker = 8,
  SteelWeaponsmith = 9,
  CoalSteelsmelter = 10,
  CoalGoldsmelter = 11,
  CoalWeaponsmith = 12,
  WheatPigfarm = 13,
  WheatMill = 14,
  ToolPriority = 15,
  FlagPriority = 16,
  InventoryPriority = 17,
  ResetFoodPriority = 18,
  ResetPlanksPriority = 19,
  ResetSteelPriority = 20,
  ResetCoalPriority = 21,
  ResetWheatPriority = 22,
  ResetToolPriority = 23,
  ResetFlagPriority = 24,
  ResetInventoryPriority = 25,
  SerfToKnightRate = 26,
  SendStrongest = 27, /* val 0/1 */
  CycleKnights = 28,
  KnightOccupation = 29, /* idx=threat, val=delta, flag=adjust_max */
  CastleKnightsWantedInc = 30,
  CastleKnightsWantedDec = 31,
  PromoteSerfs = 32, /* arg2 = number */
};

struct MpPlayerCommand {
  uint32_t request_id;
  uint8_t type;
  /* common fields */
  int32_t x;
  int32_t y;
  int32_t arg1;
  int32_t arg2;
  int32_t arg3;
  int32_t arg4;
  std::vector<uint8_t> bytes; /* road directions */

  MpPlayerCommand()
    : request_id(0), type(0), x(0), y(0),
      arg1(0), arg2(0), arg3(0), arg4(0) {}
};

struct MpCommandResult {
  uint32_t request_id;
  uint8_t ok;
  int32_t reason;
  MpCommandResult() : request_id(0), ok(0), reason(0) {}
};

struct MpSignalMessage {
  uint32_t from_client_id;
  uint32_t to_client_id;
  uint8_t kind;
  std::string payload;
  MpSignalMessage() : from_client_id(0), to_client_id(0), kind(0), payload() {}
};

struct MpIceServer {
  std::string url;
  std::string username;
  std::string credential;
  MpIceServer() : url(), username(), credential() {}
};

class MpBufferWriter {
 public:
  std::vector<uint8_t> buf;
  void u8(uint8_t v);
  void u16(uint16_t v);
  void u32(uint32_t v);
  void i32(int32_t v);
  void str(const std::string &s);
  void bytes(const std::vector<uint8_t> &b);
};

class MpBufferReader {
 public:
  const uint8_t *data;
  size_t size;
  size_t pos;
  bool ok;

  MpBufferReader(const uint8_t *data_, size_t size_);

  bool remaining(size_t n) const;
  uint8_t u8();
  uint16_t u16();
  uint32_t u32();
  int32_t i32();
  std::string str(size_t max_len);
  std::vector<uint8_t> bytes(size_t max_len);
};

class MpProtocol {
 public:
  /* Recompute human_count/ai_count from slot controllers. */
  static void RefreshLobbyCounts(MpLobbyState *state);

  static std::vector<uint8_t> EncodeFrame(MpMsgType type,
                                          const std::vector<uint8_t> &payload);
  /* Returns true when a full frame was consumed from inbuf (erased). */
  static bool TryDecodeFrame(std::vector<uint8_t> *inbuf,
                             MpMsgType *type,
                             std::vector<uint8_t> *payload,
                             std::string *error,
                             size_t max_payload = kMpMaxFrame);

  static std::vector<uint8_t> EncodeHello(const std::string &name);
  static bool DecodeHello(const std::vector<uint8_t> &payload,
                          std::string *name);

  static std::vector<uint8_t> EncodeWelcome(uint32_t client_id);
  static bool DecodeWelcome(const std::vector<uint8_t> &payload,
                            uint32_t *client_id);

  static std::vector<uint8_t> EncodeLobbyState(const MpLobbyState &state);
  static bool DecodeLobbyState(const std::vector<uint8_t> &payload,
                               MpLobbyState *state);

  static std::vector<uint8_t> EncodeReady(bool ready);
  static bool DecodeReady(const std::vector<uint8_t> &payload, bool *ready);

  static std::vector<uint8_t> EncodeMatchStart(uint32_t player_index,
                                               const MpLobbyState &state);
  static bool DecodeMatchStart(const std::vector<uint8_t> &payload,
                               uint32_t *player_index,
                               MpLobbyState *state);

  static std::vector<uint8_t> EncodeSnapshot(uint32_t seq,
                                             const std::string &snapshot_text);
  static bool DecodeSnapshot(const std::vector<uint8_t> &payload,
                             uint32_t *seq,
                             std::string *snapshot_text);

  static std::vector<uint8_t> EncodeCommand(const MpPlayerCommand &cmd);
  static bool DecodeCommand(const std::vector<uint8_t> &payload,
                            MpPlayerCommand *cmd);

  static std::vector<uint8_t> EncodeCommandResult(const MpCommandResult &res);
  static bool DecodeCommandResult(const std::vector<uint8_t> &payload,
                                  MpCommandResult *res);

  static std::vector<uint8_t> EncodeError(const std::string &message);
  static bool DecodeError(const std::vector<uint8_t> &payload,
                          std::string *message);

  static std::vector<uint8_t> EncodeLobbySetSlot(uint8_t slot,
      uint8_t controller,
                                                 uint8_t team, uint8_t ai_face);
  static bool DecodeLobbySetSlot(const std::vector<uint8_t> &payload,
                                 uint8_t *slot, uint8_t *controller,
                                 uint8_t *team, uint8_t *ai_face);
  static std::vector<uint8_t> EncodeLobbySetTeam(uint8_t slot, uint8_t team);
  static bool DecodeLobbySetTeam(const std::vector<uint8_t> &payload,
                                 uint8_t *slot, uint8_t *team);
  static std::vector<uint8_t> EncodeLobbySetAiFace(uint8_t slot, uint8_t face);
  static bool DecodeLobbySetAiFace(const std::vector<uint8_t> &payload,
                                   uint8_t *slot, uint8_t *face);
  static std::vector<uint8_t> EncodeLobbyStart();
  static bool DecodeLobbyStart(const std::vector<uint8_t> &payload);

  static std::vector<uint8_t> EncodeCreateRoom();
  static bool DecodeCreateRoom(const std::vector<uint8_t> &payload);
  static std::vector<uint8_t> EncodeJoinRoom(const std::string &room_id);
  static bool DecodeJoinRoom(const std::vector<uint8_t> &payload,
      std::string *room_id);
  static std::vector<uint8_t> EncodeLobbySetSettings(uint8_t map_size,
                                                     uint8_t human_count,
                                                     uint8_t ai_count);
  static bool DecodeLobbySetSettings(const std::vector<uint8_t> &payload,
                                     uint8_t *map_size,
                                     uint8_t *human_count,
                                     uint8_t *ai_count);
  static std::vector<uint8_t> EncodeLobbySetColor(uint8_t slot, uint8_t color);
  static bool DecodeLobbySetColor(const std::vector<uint8_t> &payload,
                                  uint8_t *slot, uint8_t *color);

  static std::vector<uint8_t> EncodeSignal(const MpSignalMessage &msg);
  static bool DecodeSignal(const std::vector<uint8_t> &payload,
                           MpSignalMessage *msg);

  static std::vector<uint8_t> EncodePeerLeft(uint32_t client_id);
  static bool DecodePeerLeft(const std::vector<uint8_t> &payload,
                             uint32_t *client_id);

  static std::vector<uint8_t> EncodeMatchAborted(const std::string &reason);
  static bool DecodeMatchAborted(const std::vector<uint8_t> &payload,
                                 std::string *reason);

  static std::vector<uint8_t> EncodeIceConfig(const std::vector<MpIceServer>
      &servers);
  static bool DecodeIceConfig(const std::vector<uint8_t> &payload,
                              std::vector<MpIceServer> *servers);

  static bool ValidateLobbyState(const MpLobbyState &state);
  static bool ValidateCommand(const MpPlayerCommand &cmd);
};

/* Shared player-setting application helper (used by server and future UI). */
bool ApplyPlayerSetting(Player *player, MpPlayerSetting setting,
                        int index, int value, int flag, std::string *error);

}  // namespace freeserf

#endif  // SRC_MULTIPLAYER_PROTOCOL_H_
