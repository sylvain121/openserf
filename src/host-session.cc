/*
 * * host-session.cc - Authoritative host-side match session (no sockets)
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
#include "src/host-session.h"

#include <sstream>

#include "src/building.h"
#include "src/log.h"
#include "src/misc.h"
#include "src/multiplayer-lobby.h"
#include "src/savegame.h"

namespace freeserf {

const uint32_t HostSession::kBroadcastSlot;

static bool snapshot_frame_fits(const std::vector<uint8_t> &frame,
    std::string *err) {
  if (frame.empty() || frame.size() > kMpMaxFrame) {
    if (err) *err = "snapshot exceeds protocol frame limit";
    return false;
  }
  /* WS binary frame overhead is small (< 16 bytes header + optional mask). */
  size_t ws_overhead = 16;
  if (frame.size() + ws_overhead > kMpMaxOutbuf) {
    if (err) *err = "snapshot exceeds output buffer cap";
    return false;
  }
  return true;
}

HostSession::HostSession()
  : snapshot_seq_(0), last_snapshot_ms_(0) {
  LobbyRules::InitLobbyDefaults(&lobby_, "LOCAL", true);
  lobby_.started = 0;
}

bool
HostSession::Start(PGame game, const MpLobbyState &lobby, std::string *error) {
  if (!game) {
    if (error) *error = "no game";
    return false;
  }
  std::string err;
  if (!LobbyRules::ValidateLobbyForStart(lobby, &err)) {
    if (error) *error = err.empty() ? "invalid lobby" : err;
    return false;
  }
  /* Apply teams to players in compact active-slot order. */
  int player_index = 0;
  for (size_t i = 0; i < lobby.slots.size(); i++) {
    const MpLobbySlot &s = lobby.slots[i];
    if (!LobbyRules::IsActiveSlot(s)) continue;
    game->set_player_team(static_cast<unsigned int>(player_index), s.team);
    player_index++;
  }

  match_game_ = game;
  lobby_ = lobby;
  lobby_.started = 1;
  snapshot_seq_ = 0;
  last_snapshot_ms_ = 0;
  return true;
}

void
HostSession::HandlePeerFrame(uint32_t slot, MpMsgType type,
                             const std::vector<uint8_t> &payload,
                             uint64_t /*now_ms*/,
                             std::vector<OutgoingFrame> *out) {
  if (out == nullptr) return;
  if (!IsStarted() || !match_game_) return;
  if (type != MpMsgType::Command) return;

  MpPlayerCommand cmd;
  if (!MpProtocol::DecodeCommand(payload, &cmd)) {
    MpCommandResult bad;
    bad.request_id = 0;
    bad.ok = 0;
    bad.reason = 100;
    out->push_back(OutgoingFrame(slot, MpProtocol::EncodeCommandResult(bad)));
    return;
  }

  if (slot >= lobby_.slots.size() ||
      lobby_.slots[slot].controller !=
          static_cast<uint8_t>(MpSlotController::Human)) {
    MpCommandResult res;
    res.request_id = cmd.request_id;
    res.ok = 0;
    res.reason = 101;
    out->push_back(OutgoingFrame(slot, MpProtocol::EncodeCommandResult(res)));
    return;
  }
  int actor_player = LobbyRules::PlayerIndexForSlot(lobby_,
      static_cast<int>(slot));
  if (actor_player < 0) {
    MpCommandResult res;
    res.request_id = cmd.request_id;
    res.ok = 0;
    res.reason = 101;
    out->push_back(OutgoingFrame(slot, MpProtocol::EncodeCommandResult(res)));
    return;
  }

  MpCommandResult res = ExecuteCommand(actor_player, cmd, match_game_);
  out->push_back(OutgoingFrame(slot, MpProtocol::EncodeCommandResult(res)));
}

void
HostSession::Poll(uint64_t now_ms, std::vector<OutgoingFrame> *out,
                   bool force_snapshot, bool allow_snapshot) {
  if (out == nullptr) return;
  if (!IsStarted() || !match_game_) return;
  if (!force_snapshot && !allow_snapshot) return;
  if (!force_snapshot && (now_ms - last_snapshot_ms_) < 150) return;

  std::ostringstream os;
  if (!GameStore::get_instance().write(&os, match_game_.get())) {
    Log::Error["host-session"] << "snapshot serialize failed";
    return;
  }
  std::vector<uint8_t> frame = MpProtocol::EncodeSnapshot(snapshot_seq_,
      os.str());
  std::string size_err;
  if (!snapshot_frame_fits(frame, &size_err)) {
    Log::Error["host-session"] << size_err << " bytes=" << frame.size();
    /* Do not update last_snapshot_ms_ on failure. */
    return;
  }
  snapshot_seq_++;
  last_snapshot_ms_ = now_ms;
  out->push_back(OutgoingFrame(kBroadcastSlot, frame));
}

MpCommandResult
HostSession::ExecuteCommand(int actor_player, const MpPlayerCommand &cmd,
                            PGame game) {
  MpCommandResult res;
  res.request_id = cmd.request_id;
  res.ok = 0;
  res.reason = 1;
  if (!game) { res.reason = 2; return res; }
  if (actor_player < 0
      || actor_player >= GAME_MAX_PLAYER_COUNT) { res.reason = 3; return res; }
  Player *player = game->get_player(static_cast<unsigned int>(actor_player));
  if (player == nullptr) { res.reason = 4; return res; }
  PMap map = game->get_map();
  if (!map) { res.reason = 5; return res; }

  MpCommandType t = static_cast<MpCommandType>(cmd.type);
  auto check_pos = [&](MapPos &out_pos) -> bool {
    if (cmd.x < 0 || cmd.y < 0 ||
        cmd.x >= static_cast<int32_t>(map->get_cols()) ||
        cmd.y >= static_cast<int32_t>(map->get_rows())) {
      res.reason = 30;
      return false;
    }
    out_pos = map->pos(static_cast<unsigned int>(cmd.x),
        static_cast<unsigned int>(cmd.y));
    return true;
  };

  switch (t) {
    case MpCommandType::BuildFlag: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      res.ok = game->build_flag(pos, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::BuildBuilding: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      Building::Type bt = static_cast<Building::Type>(cmd.arg1);
      if (cmd.arg1 < 0 || cmd.arg1 > static_cast<int>(Building::TypeCastle)) {
        res.reason = 10;
        return res;
      }
      res.ok = game->build_building(pos, bt, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::BuildRoad: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      Road road;
      road.start(pos);
      for (size_t i = 0; i < cmd.bytes.size(); i++) {
        Direction d = static_cast<Direction>(cmd.bytes[i]);
        if (d < DirectionRight || d > DirectionUp) {
          res.reason = 11;
          return res;
        }
        if (!road.extend(d)) {
          res.reason = 12;
          return res;
        }
      }
      res.ok = game->build_road(road, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::DemolishFlag: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      res.ok = game->demolish_flag(pos, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::DemolishRoad: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      res.ok = game->demolish_road(pos, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::DemolishBuilding: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      res.ok = game->demolish_building(pos, player) ? 1 : 0;
      return res;
    }
    case MpCommandType::SendGeologist: {
      MapPos pos;
      if (!check_pos(pos)) {
        return res;
      }
      Flag *flag = game->get_flag_at_pos(pos);
      if (flag == nullptr) {
        res.reason = 13;
        return res;
      }
      if (flag->get_owner() != static_cast<unsigned int>(actor_player)) {
        res.reason = 14;
        return res;
      }
      res.ok = game->send_geologist(flag) ? 1 : 0;
      return res;
    }
    case MpCommandType::SetInventoryResourceMode: {
      if (cmd.arg1 < 0) {
        res.reason = 15;
        return res;
      }
      if (cmd.arg2 < 0 || cmd.arg2 > 2) { res.reason = 31; return res; }
      Inventory *inv = game->get_inventory(static_cast<unsigned int>(cmd.arg1));
      if (inv == nullptr) { res.reason = 16; return res; }
      if (inv->get_owner() != static_cast<unsigned int>(actor_player)) {
        res.reason = 17; return res;
      }
      game->set_inventory_resource_mode(inv, cmd.arg2);
      res.ok = 1; return res;
    }
    case MpCommandType::SetInventorySerfMode: {
      if (cmd.arg1 < 0) {
        res.reason = 15;
        return res;
      }
      if (cmd.arg2 < 0 || cmd.arg2 > 2) { res.reason = 31; return res; }
      Inventory *inv = game->get_inventory(static_cast<unsigned int>(cmd.arg1));
      if (inv == nullptr) { res.reason = 16; return res; }
      if (inv->get_owner() != static_cast<unsigned int>(actor_player)) {
        res.reason = 17; return res;
      }
      game->set_inventory_serf_mode(inv, cmd.arg2);
      res.ok = 1; return res;
    }
    case MpCommandType::StartAttack: {
      if (cmd.arg1 < 0) { res.reason = 18; return res; }
      Building *target = game->get_building(static_cast<unsigned
          int>(cmd.arg1));
      if (target == nullptr) { res.reason = 19; return res; }
      if (!target->is_military() || !target->is_done()
          || !target->is_active()) {
        res.reason = 20; return res;
      }
      if (!game->are_hostile(static_cast<unsigned int>(actor_player),
                             target->get_owner())) {
        res.reason = 21; return res;
      }
      int available =
          player->knights_available_for_attack(target->get_position());
      int requested = cmd.arg2;
      if (requested <= 0) { res.reason = 22; return res; }
      int to_send = requested;
      if (to_send > available) to_send = available;
      int max_by_type = 0;
      switch (target->get_type()) {
        case Building::TypeHut: max_by_type = 3; break;
        case Building::TypeTower: max_by_type = 6; break;
        case Building::TypeFortress: max_by_type = 9; break;
        case Building::TypeCastle: max_by_type = 12; break;
        default: max_by_type = 0; break;
      }
      if (to_send > max_by_type) to_send = max_by_type;
      if (to_send <= 0) { res.reason = 23; return res; }
      player->building_attacked = static_cast<int>(target->get_index());
      player->knights_attacking = to_send;
      player->start_attack();
      res.ok = 1;
      return res;
    }
    case MpCommandType::DonateResource: {
      Game::DonateResult dr = game->donate_resource(
          cmd.arg1, cmd.arg2,
          static_cast<Resource::Type>(cmd.arg3),
          cmd.arg4, actor_player);
      res.ok = (dr == Game::DonateResult::Success) ? 1 : 0;
      res.reason = static_cast<int32_t>(dr);
      return res;
    }
    case MpCommandType::PlayerSetting: {
      std::string err;
      bool ok = ApplyPlayerSetting(player,
                                   static_cast<MpPlayerSetting>(cmd.arg1),
                                   cmd.arg2, cmd.arg3, cmd.arg4, &err);
      res.ok = ok ? 1 : 0;
      res.reason = ok ? 0 : 24;
      return res;
    }
    default:
      res.reason = 99;
      return res;
  }
}

}  // namespace freeserf
