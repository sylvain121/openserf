/*
 * * p2p-chunk.h - P2P chunking/framing for WebRTC data channel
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
#ifndef SRC_P2P_CHUNK_H_
#define SRC_P2P_CHUNK_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace freeserf {

class P2pChunk {
 public:
  static const size_t kHeaderSize = 20;
  static const size_t kMaxPayloadBytes = 16 * 1024;
  static const uint8_t kVersion = 1;
  static const uint8_t kFlagFirst = 1;
  static const uint8_t kFlagLast = 2;

  struct Header {
    uint8_t flags;
    uint32_t transfer_id;
    uint32_t total_len;
    uint32_t offset;
    Header() : flags(0), transfer_id(0), total_len(0), offset(0) {}
  };

  static void WriteHeader(const Header &header, std::vector<uint8_t> *out);
  static bool ParseHeader(const uint8_t *data, size_t len,
                          Header *header, std::string *error);
};

class P2pChunkReassembler {
 public:
  P2pChunkReassembler();

  void Reset();
  /* 1 = complete frame produced, 0 = need more, -1 = error. */
  int Push(const uint8_t *data, size_t len,
           std::vector<uint8_t> *frame, std::string *error);

 private:
  bool active_;
  uint32_t transfer_id_;
  uint32_t total_len_;
  uint32_t received_;
  std::vector<uint8_t> buffer_;
};

}  // namespace freeserf

#endif  // SRC_P2P_CHUNK_H_
