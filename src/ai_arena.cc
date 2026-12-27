/*
 * ai_arena.cc - Headless AI competition test harness.
 *
 * Runs a 4-AI game without any UI/SDL dependency and outputs
 * detailed game state snapshots to a JSON file for analysis.
 *
 * Copyright (C) 2024  FreeSerf contributors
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

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <istream>
#include <fstream>
#include <sstream>
#include <chrono>

#include "src/game.h"
#include "src/game-manager.h"
#include "src/mission.h"
#include "src/player.h"
#include "src/ai.h"
#include "src/building.h"
#include "src/serf.h"
#include "src/resource.h"
#include "src/random.h"
#include "src/log.h"
#include "src/version.h"
#include "src/command_line.h"

/* ------------------------------------------------------------------ */
/* String helpers for enum-to-name mapping                            */
/* ------------------------------------------------------------------ */

static const char *building_type_name[] = {
  "None",
  "Fisher", "Lumberjack", "Boatbuilder", "Stonecutter",
  "StoneMine", "CoalMine", "IronMine", "GoldMine",
  "Forester", "Stock", "Hut", "Farm",
  "Butcher", "PigFarm", "Mill", "Baker",
  "Sawmill", "SteelSmelter", "ToolMaker", "WeaponSmith",
  "Tower", "Fortress", "GoldSmelter", "Castle"
};

static const char *resource_type_name[] = {
  "Fish", "Pig", "Meat", "Wheat", "Flour", "Bread",
  "Lumber", "Plank", "Boat", "Stone",
  "IronOre", "Steel", "Coal", "GoldOre", "GoldBar",
  "Shovel", "Hammer", "Rod", "Cleaver", "Scythe",
  "Axe", "Saw", "Pick", "Pincer", "Sword", "Shield"
};

static const char *serf_type_name[] = {
  "Transporter", "Sailor", "Digger", "Builder",
  "TransporterInventory", "Lumberjack", "Sawmiller",
  "Stonecutter", "Forester", "Miner", "Smelter",
  "Fisher", "PigFarmer", "Butcher", "Farmer",
  "Miller", "Baker", "BoatBuilder", "Toolmaker",
  "WeaponSmith", "Geologist", "Generic",
  "Knight0", "Knight1", "Knight2", "Knight3", "Knight4",
  "Dead"
};

/* ------------------------------------------------------------------ */
/* JSON writing helpers (no external dependency)                      */
/* ------------------------------------------------------------------ */

static void json_indent(FILE *f, int depth) {
  for (int i = 0; i < depth; i++) fprintf(f, "  ");
}

/* Write a JSON string value, escaping special characters. */
static void json_string(FILE *f, const char *s) {
  fprintf(f, "\"");
  for (const char *p = s; *p; p++) {
    switch (*p) {
      case '"':  fprintf(f, "\\\""); break;
      case '\\': fprintf(f, "\\\\"); break;
      case '\n': fprintf(f, "\\n");  break;
      default:   fputc(*p, f);       break;
    }
  }
  fprintf(f, "\"");
}

/* ------------------------------------------------------------------ */
/* Event log                                                          */
/* ------------------------------------------------------------------ */

struct ArenaEvent {
  unsigned int tick;
  std::string type;
  int player_index;
  std::string player_name;
  std::string detail;
};

static std::vector<ArenaEvent> events;

static void log_event(unsigned int tick, const std::string &type,
                      int player_index, const std::string &name,
                      const std::string &detail = "") {
  events.push_back({tick, type, player_index, name, detail});
  fprintf(stderr, "[tick %u] %s: Player %d (%s) %s\n",
          tick, type.c_str(), player_index, name.c_str(), detail.c_str());
}

/* ------------------------------------------------------------------ */
/* Mission index for 4-player missions with castles placed            */
/* ------------------------------------------------------------------ */

/*
 * Known 4-player missions with pre-placed castles:
 *   11 = GATE   (faces 12,5,6,7 / positions {53,13},{27,10},{29,38},{15,32})
 *   14 = PIECE  (faces 12,6,7,8 / positions {41,5},{19,49},{58,52},{43,31})
 *   16 = SAVAGE (faces 12,7,8,9 / positions {63,59},{29,24},{39,26},{42,49})
 *   20 = PASTURE(faces 12,8,9,10/ positions {38,17},{32,51},{1,50},{4,9})
 */
static const int kDefaultMission = 11;  /* GATE */

/* ------------------------------------------------------------------ */
/* Write a single player snapshot to JSON                             */
/* ------------------------------------------------------------------ */

static void write_player_snapshot(FILE *f, Player *player, int idx,
                                  bool alive, int depth) {
  json_indent(f, depth); fprintf(f, "{\n");
  int d = depth + 1;

  json_indent(f, d); fprintf(f, "\"index\": %d,\n", idx);
  json_indent(f, d); fprintf(f, "\"face\": %zu,\n", player->get_face());
  json_indent(f, d); fprintf(f, "\"name\": ");
  const Character *ch = GameInfo::get_character(player->get_face());
  json_string(f, ch ? ch->name : "Unknown");
  fprintf(f, ",\n");

  json_indent(f, d); fprintf(f, "\"alive\": %s,\n", alive ? "true" : "false");
  json_indent(f, d); fprintf(f, "\"score\": %d,\n", player->get_score());
  json_indent(f, d); fprintf(f, "\"land_area\": %d,\n",
                              player->get_land_area());
  json_indent(f, d); fprintf(f, "\"building_score\": %d,\n",
                              player->get_building_score());
  json_indent(f, d); fprintf(f, "\"military_score\": %d,\n",
                              player->get_military_score());
  json_indent(f, d); fprintf(f, "\"total_military_score\": %d,\n",
                              player->get_total_military_score());
  json_indent(f, d); fprintf(f, "\"knight_morale\": %d,\n",
                              player->get_knight_morale());
  json_indent(f, d); fprintf(f, "\"gold_deposited\": %d,\n",
                              player->get_gold_deposited());
  json_indent(f, d); fprintf(f, "\"castle_knights\": %d,\n",
                              player->get_castle_knights());

  /* Completed buildings (TypeCastle=24 is excluded: array is [24],
     valid indices 0-23, and castle uses has_castle() flag instead) */
  json_indent(f, d); fprintf(f, "\"completed_buildings\": {\n");
  bool first = true;
  for (int t = 1; t < 24; t++) {
    int count = player->get_completed_building_count(t);
    if (count > 0) {
      if (!first) fprintf(f, ",\n");
      json_indent(f, d + 1);
      fprintf(f, "\"%s\": %d", building_type_name[t], count);
      first = false;
    }
  }
  fprintf(f, "\n");
  json_indent(f, d); fprintf(f, "},\n");

  /* Incomplete buildings (same exclusion for TypeCastle=24) */
  json_indent(f, d); fprintf(f, "\"incomplete_buildings\": {\n");
  first = true;
  for (int t = 1; t < 24; t++) {
    int count = player->get_incomplete_building_count(t);
    if (count > 0) {
      if (!first) fprintf(f, ",\n");
      json_indent(f, d + 1);
      fprintf(f, "\"%s\": %d", building_type_name[t], count);
      first = false;
    }
  }
  fprintf(f, "\n");
  json_indent(f, d); fprintf(f, "},\n");

  /* Serf counts */
  json_indent(f, d); fprintf(f, "\"serfs\": {\n");
  int total_serfs = 0;
  first = true;
  for (int t = 0; t <= 27; t++) {
    unsigned int count = player->get_serf_count(t);
    total_serfs += count;
    if (count > 0) {
      if (!first) fprintf(f, ",\n");
      json_indent(f, d + 1);
      fprintf(f, "\"%s\": %u", serf_type_name[t], count);
      first = false;
    }
  }
  fprintf(f, "\n");
  json_indent(f, d); fprintf(f, "},\n");
  json_indent(f, d); fprintf(f, "\"total_serfs\": %d\n", total_serfs);

  json_indent(f, depth); fprintf(f, "}");
}

/* ------------------------------------------------------------------ */
/* Main                                                               */
/* ------------------------------------------------------------------ */

int
main(int argc, char *argv[]) {
  std::string output_file;
  int mission_index = kDefaultMission;
  unsigned int max_ticks = 500000;
  unsigned int report_interval = 5000;

  /* Parse command line */
  CommandLine command_line;
  command_line.add_option('h', "Show this help text", [&command_line]() {
    command_line.show_help();
    exit(EXIT_SUCCESS);
  });
  command_line.add_option('o', "Output JSON file (required)")
    .add_parameter("FILE", [&output_file](std::istream &s) {
      std::getline(s, output_file);
      return true;
    });
  command_line.add_option('m', "Mission index (default: 11 = GATE)")
    .add_parameter("INDEX", [&mission_index](std::istream &s) {
      s >> mission_index;
      return true;
    });
  command_line.add_option('t', "Max ticks before timeout (default: 500000)")
    .add_parameter("TICKS", [&max_ticks](std::istream &s) {
      s >> max_ticks;
      return true;
    });
  command_line.add_option('r', "Report interval in ticks (default: 5000)")
    .add_parameter("INTERVAL", [&report_interval](std::istream &s) {
      s >> report_interval;
      return true;
    });
  command_line.set_comment("AI Arena - Headless AI competition test harness");

  if (!command_line.process(argc, argv) || output_file.empty()) {
    fprintf(stderr, "Usage: ai_arena -o OUTPUT.json [-m MISSION] "
                    "[-t MAX_TICKS] [-r REPORT_INTERVAL]\n");
    return EXIT_FAILURE;
  }

  Log::Info["ai_arena"] << "AI Arena " << FREESERF_VERSION;

  /* Load mission */
  PGameInfo game_info = GameInfo::get_mission(mission_index);
  if (!game_info) {
    fprintf(stderr, "Error: Invalid mission index %d\n", mission_index);
    return EXIT_FAILURE;
  }

  /* Verify we have 4 players */
  if (game_info->get_player_count() != 4) {
    fprintf(stderr, "Error: Mission %d has %zu players (need 4).\n",
            mission_index,
            game_info->get_player_count());
    fprintf(stderr, "4-player missions: 11 (GATE), 14 (PIECE), "
                    "16 (SAVAGE), 20 (PASTURE)\n");
    return EXIT_FAILURE;
  }

  /* Replace human player (face 12) with AI if present */
  for (size_t i = 0; i < game_info->get_player_count(); i++) {
    PPlayerInfo pi = game_info->get_player(i);
    if (pi->get_face() == 12) {
      /* Replace with Count Aldaba (face 7) - a strong all-round AI */
      pi->set_character(7);
      Log::Info["ai_arena"] << "Player " << i
                            << ": replaced human with Count Aldaba (face 7)";
    }
  }

  /* Log player configuration */
  fprintf(stderr, "\n=== AI Arena Configuration ===\n");
  fprintf(stderr, "Mission: %d\n", mission_index);
  fprintf(stderr, "Max ticks: %u\n", max_ticks);
  fprintf(stderr, "Report interval: %u ticks\n", report_interval);
  fprintf(stderr, "Output: %s\n", output_file.c_str());
  fprintf(stderr, "Players:\n");
  for (size_t i = 0; i < game_info->get_player_count(); i++) {
    PPlayerInfo pi = game_info->get_player(i);
    const Character *ch = GameInfo::get_character(pi->get_face());
    fprintf(stderr, "  P%zu: %s (face=%u, int=%u, sup=%u, rep=%u)\n",
            i, ch ? ch->name : "?",
            pi->get_face(), pi->get_intelligence(),
            pi->get_supplies(), pi->get_reproduction());
  }
  fprintf(stderr, "==============================\n\n");

  /* Instantiate game */
  PGame game = game_info->instantiate();
  if (!game) {
    fprintf(stderr, "Error: Failed to instantiate game.\n");
    return EXIT_FAILURE;
  }

  /* Ensure game is running (speed_reset sets game_speed = 2) */
  game->speed_reset();

  /* Verify all players have castles */
  int player_count = 0;
  for (int i = 0; i < 4; i++) {
    Player *p = game->get_player(i);
    if (p == nullptr) continue;
    player_count++;
    if (!p->has_castle()) {
      fprintf(stderr, "Error: Player %d has no castle. "
                      "Use a mission with pre-placed castles.\n", i);
      return EXIT_FAILURE;
    }
  }

  Log::Info["ai_arena"] << "Game instantiated with " << player_count
                        << " players. Starting simulation...";

  /* Track elimination order */
  bool player_alive[4] = {true, true, true, true};
  int elimination_order[4] = {-1, -1, -1, -1};
  int eliminated_count = 0;

  /* Open output file */
  FILE *out = fopen(output_file.c_str(), "w");
  if (!out) {
    fprintf(stderr, "Error: Cannot open output file '%s'\n",
            output_file.c_str());
    return EXIT_FAILURE;
  }

  /* ---- Write JSON header ---- */
  fprintf(out, "{\n");

  /* Config section */
  fprintf(out, "  \"config\": {\n");
  fprintf(out, "    \"version\": ");
  json_string(out, FREESERF_VERSION); fprintf(out, ",\n");
  fprintf(out, "    \"mission_index\": %d,\n", mission_index);
  fprintf(out, "    \"map_size\": %u,\n", game_info->get_map_size());

  std::string seed_str = static_cast<std::string>(game_info->get_random_base());
  fprintf(out, "    \"seed\": \"%s\",\n", seed_str.c_str());
  fprintf(out, "    \"max_ticks\": %u,\n", max_ticks);
  fprintf(out, "    \"report_interval\": %u,\n", report_interval);
  fprintf(out, "    \"game_speed\": 2\n");
  fprintf(out, "  },\n");

  /* Players config section */
  fprintf(out, "  \"players_config\": [\n");
  for (size_t i = 0; i < game_info->get_player_count(); i++) {
    PPlayerInfo pi = game_info->get_player(i);
    const Character *ch = GameInfo::get_character(pi->get_face());
    fprintf(out, "    {\n");
    fprintf(out, "      \"index\": %zu,\n", i);
    fprintf(out, "      \"face\": %u,\n", pi->get_face());
    fprintf(out, "      \"name\": ");
    json_string(out, ch ? ch->name : "Unknown"); fprintf(out, ",\n");
    fprintf(out, "      \"intelligence\": %u,\n", pi->get_intelligence());
    fprintf(out, "      \"supplies\": %u,\n", pi->get_supplies());
    fprintf(out, "      \"reproduction\": %u\n", pi->get_reproduction());
    fprintf(out, "    }%s\n", (i < game_info->get_player_count() - 1) ?
                              "," : "");
  }
  fprintf(out, "  ],\n");

  /* Begin snapshots array */
  fprintf(out, "  \"snapshots\": [\n");

  /* ---- Main simulation loop ---- */
  auto wall_start = std::chrono::steady_clock::now();
  bool first_snapshot = true;
  unsigned int last_report_tick = 0;

  while (game->get_tick() < max_ticks) {
    game->update();

    unsigned int current_tick = game->get_tick();

    /* Check for eliminations */
    for (int i = 0; i < player_count; i++) {
      if (!player_alive[i]) continue;
      Player *p = game->get_player(i);
      if (p == nullptr || !p->has_castle()) {
        player_alive[i] = false;
        elimination_order[eliminated_count] = i;
        eliminated_count++;

        const Character *ch = GameInfo::get_character(p->get_face());
        std::string name = ch ? ch->name : "Unknown";
        std::ostringstream detail;
        detail << "eliminated (score=" << p->get_score()
               << ", land=" << p->get_land_area() << ")";
        log_event(current_tick, "elimination", i, name, detail.str());
      }
    }

    /* Check for game over */
    int alive_count = 0;
    int last_alive = -1;
    for (int i = 0; i < player_count; i++) {
      if (player_alive[i]) {
        alive_count++;
        last_alive = i;
      }
    }

    if (alive_count <= 1) {
      /* Force a final snapshot */
      if (current_tick != last_report_tick) {
        if (!first_snapshot) fprintf(out, ",\n");
        first_snapshot = false;

        fprintf(out, "    {\n");
        fprintf(out, "      \"tick\": %u,\n", current_tick);
        fprintf(out, "      \"const_tick\": %u,\n", game->get_const_tick());
        fprintf(out, "      \"alive_count\": %d,\n", alive_count);
        fprintf(out, "      \"players\": [\n");
        for (int i = 0; i < player_count; i++) {
          Player *p = game->get_player(i);
          if (p == nullptr) continue;
          if (i > 0) fprintf(out, ",\n");
          write_player_snapshot(out, p, i, player_alive[i], 4);
        }
        fprintf(out, "\n      ]\n");
        fprintf(out, "    }");
      }

      if (alive_count == 1 && last_alive >= 0) {
        Player *winner = game->get_player(last_alive);
        const Character *ch = GameInfo::get_character(winner->get_face());
        std::string name = ch ? ch->name : "Unknown";
        log_event(current_tick, "victory", last_alive, name, "last player standing");
      }
      break;
    }

    /* Periodic snapshot */
    if (current_tick >= last_report_tick + report_interval) {
      last_report_tick = current_tick;

      if (!first_snapshot) fprintf(out, ",\n");
      first_snapshot = false;

      fprintf(out, "    {\n");
      fprintf(out, "      \"tick\": %u,\n", current_tick);
      fprintf(out, "      \"const_tick\": %u,\n", game->get_const_tick());
      fprintf(out, "      \"alive_count\": %d,\n", alive_count);
      fprintf(out, "      \"players\": [\n");
      for (int i = 0; i < player_count; i++) {
        Player *p = game->get_player(i);
        if (p == nullptr) continue;
        if (i > 0) fprintf(out, ",\n");
        write_player_snapshot(out, p, i, player_alive[i], 4);
      }
      fprintf(out, "\n      ]\n");
      fprintf(out, "    }");

      /* Progress to stderr */
      auto now = std::chrono::steady_clock::now();
      double elapsed_sec = std::chrono::duration<double>(
          now - wall_start).count();
      double ticks_per_sec = current_tick / elapsed_sec;
      double progress = 100.0 * current_tick / max_ticks;
      fprintf(stderr, "tick %u/%u (%.1f%%) | %.0f ticks/s | alive: %d\n",
              current_tick, max_ticks, progress, ticks_per_sec, alive_count);
    }
  }

  /* Close snapshots array */
  fprintf(out, "\n  ],\n");

  /* ---- Events section ---- */
  fprintf(out, "  \"events\": [\n");
  for (size_t i = 0; i < events.size(); i++) {
    const ArenaEvent &e = events[i];
    fprintf(out, "    {\n");
    fprintf(out, "      \"tick\": %u,\n", e.tick);
    fprintf(out, "      \"type\": \"%s\",\n", e.type.c_str());
    fprintf(out, "      \"player\": %d,\n", e.player_index);
    fprintf(out, "      \"player_name\": ");
    json_string(out, e.player_name.c_str());
    fprintf(out, ",\n");
    fprintf(out, "      \"detail\": ");
    json_string(out, e.detail.c_str());
    fprintf(out, "\n");
    fprintf(out, "    }%s\n", (i < events.size() - 1) ? "," : "");
  }
  fprintf(out, "  ],\n");

  /* ---- Result section ---- */
  auto wall_end = std::chrono::steady_clock::now();
  double total_wall_sec = std::chrono::duration<double>(
      wall_end - wall_start).count();

  fprintf(out, "  \"result\": {\n");

  unsigned int final_tick = game->get_tick();

  /* Determine outcome */
  int alive_count = 0;
  int winner_index = -1;
  for (int i = 0; i < player_count; i++) {
    if (player_alive[i]) {
      alive_count++;
      winner_index = i;
    }
  }

  const char *outcome;
  if (alive_count == 1) {
    outcome = "victory";
  } else if (alive_count == 0) {
    outcome = "draw";
  } else {
    outcome = "timeout";
  }

  fprintf(out, "    \"outcome\": \"%s\",\n", outcome);
  fprintf(out, "    \"final_tick\": %u,\n", final_tick);
  fprintf(out, "    \"wall_time_seconds\": %.1f,\n", total_wall_sec);

  if (winner_index >= 0 && alive_count == 1) {
    Player *wp = game->get_player(winner_index);
    const Character *wch = GameInfo::get_character(wp->get_face());
    fprintf(out, "    \"winner\": %d,\n", winner_index);
    fprintf(out, "    \"winner_name\": ");
    json_string(out, wch ? wch->name : "Unknown");
    fprintf(out, ",\n");
    fprintf(out, "    \"winner_score\": %d,\n", wp->get_score());
  } else {
    fprintf(out, "    \"winner\": null,\n");
    fprintf(out, "    \"winner_name\": null,\n");
    fprintf(out, "    \"winner_score\": null,\n");
  }

  /* Ranking */
  fprintf(out, "    \"ranking\": [\n");

  /* Build ranking: alive players first (by score desc), then
     eliminated in reverse order of elimination */
  struct RankEntry {
    int player_index;
    int score;
    bool alive;
    unsigned int eliminated_tick;
  };
  std::vector<RankEntry> ranking;

  /* Alive players */
  for (int i = 0; i < player_count; i++) {
    if (player_alive[i]) {
      Player *p = game->get_player(i);
      ranking.push_back({i, p->get_score(), true, 0});
    }
  }
  /* Sort alive by score descending */
  for (size_t a = 0; a < ranking.size(); a++) {
    for (size_t b = a + 1; b < ranking.size(); b++) {
      if (ranking[b].score > ranking[a].score) {
        RankEntry tmp = ranking[a];
        ranking[a] = ranking[b];
        ranking[b] = tmp;
      }
    }
  }

  /* Eliminated players in reverse elimination order (last eliminated = best) */
  for (int e = eliminated_count - 1; e >= 0; e--) {
    int idx = elimination_order[e];
    Player *p = game->get_player(idx);
    /* Find the tick from events */
    unsigned int elim_tick = 0;
    for (const ArenaEvent &ev : events) {
      if (ev.type == "elimination" && ev.player_index == idx) {
        elim_tick = ev.tick;
        break;
      }
    }
    ranking.push_back({idx, p->get_score(), false, elim_tick});
  }

  for (size_t r = 0; r < ranking.size(); r++) {
    const RankEntry &re = ranking[r];
    Player *p = game->get_player(re.player_index);
    const Character *ch = GameInfo::get_character(p->get_face());

    fprintf(out, "      {\n");
    fprintf(out, "        \"rank\": %zu,\n", r + 1);
    fprintf(out, "        \"player\": %d,\n", re.player_index);
    fprintf(out, "        \"name\": ");
    json_string(out, ch ? ch->name : "Unknown");
    fprintf(out, ",\n");
    fprintf(out, "        \"face\": %zu,\n", p->get_face());
    fprintf(out, "        \"final_score\": %d,\n", re.score);
    fprintf(out, "        \"alive\": %s", re.alive ? "true" : "false");
    if (!re.alive) {
      fprintf(out, ",\n");
      fprintf(out, "        \"eliminated_at_tick\": %u", re.eliminated_tick);
    }
    fprintf(out, "\n");
    fprintf(out, "      }%s\n", (r < ranking.size() - 1) ? "," : "");
  }

  fprintf(out, "    ]\n");
  fprintf(out, "  }\n");
  fprintf(out, "}\n");

  fclose(out);

  /* Final summary to stderr */
  fprintf(stderr, "\n=== AI Arena Complete ===\n");
  fprintf(stderr, "Outcome: %s\n", outcome);
  fprintf(stderr, "Final tick: %u\n", final_tick);
  fprintf(stderr, "Wall time: %.1f seconds\n", total_wall_sec);
  if (winner_index >= 0 && alive_count == 1) {
    Player *wp = game->get_player(winner_index);
    const Character *wch = GameInfo::get_character(wp->get_face());
    fprintf(stderr, "Winner: Player %d - %s (score: %d)\n",
            winner_index, wch ? wch->name : "?", wp->get_score());
  }
  fprintf(stderr, "Results written to: %s\n", output_file.c_str());
  fprintf(stderr, "=========================\n");

  return EXIT_SUCCESS;
}
