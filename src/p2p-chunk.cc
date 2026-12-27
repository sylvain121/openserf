/*
 * * p2p-chunk.cc - P2P chunking/framing for WebRTC data channel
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
#include "src/p2p-chunk.h"

#include <cstring>

#include "src/multiplayer-protocol.h"

namespace freeserf {

const size_t P2pChunk::kHeaderSize;
const size_t P2pChunk::kMaxPayloadBytes;
const uint8_t P2pChunk::kVersion;
const uint8_t P2pChunk::kFlagFirst;
const uint8_t P2pChunk::kFlagLast;

static void write_u16_le(uint16_t v, uint8_t *out) {
  out[0] = static_cast<uint8_t>(v & 0xff);
  out[1] = static_cast<uint8_t>((v >> 8) & 0xff);
}

static void write_u32_le(uint32_t v, uint8_t *out) {
  out[0] = static_cast<uint8_t>(v & 0xff);
  out[1] = static_cast<uint8_t>((v >> 8) & 0xff);
  out[2] = static_cast<uint8_t>((v >> 16) & 0xff);
  out[3] = static_cast<uint8_t>((v >> 24) & 0xff);
}

static uint16_t read_u16_le(const uint8_t *in) {
  return static_cast<uint16_t>(in[0]) |
         (static_cast<uint16_t>(in[1]) << 8);
}

static uint32_t read_u32_le(const uint8_t *in) {
  return static_cast<uint32_t>(in[0]) |
         (static_cast<uint32_t>(in[1]) << 8) |
         (static_cast<uint32_t>(in[2]) << 16) |
         (static_cast<uint32_t>(in[3]) << 24);
}

void
P2pChunk::WriteHeader(const Header &header, std::vector<uint8_t> *out) {
  if (out == NULL) return;
  out->assign(kHeaderSize, 0);
  (*out)[0] = 'F';
  (*out)[1] = 'S';
  (*out)[2] = 'C';
  (*out)[3] = '1';
  (*out)[4] = kVersion;
  (*out)[5] = header.flags;
  write_u16_le(0, &(*out)[6]);
  write_u32_le(header.transfer_id, &(*out)[8]);
  write_u32_le(header.total_len, &(*out)[12]);
  write_u32_le(header.offset, &(*out)[16]);
}

bool
P2pChunk::ParseHeader(const uint8_t *data, size_t len,
                      Header *header, std::string *error) {
  if (header == NULL) {
    if (error) *error = "null header";
    return false;
  }
  if (data == NULL || len < kHeaderSize) {
    if (error) *error = "chunk too small";
    return false;
  }
  if (data[0] != 'F' || data[1] != 'S' || data[2] != 'C' || data[3] != '1') {
    if (error) *error = "bad chunk magic";
    return false;
  }
  if (data[4] != kVersion) {
    if (error) *error = "bad chunk version";
    return false;
  }
  uint8_t flags = data[5];
  const uint8_t known_flags =
      static_cast<uint8_t>(kFlagFirst | kFlagLast);
  if ((flags & static_cast<uint8_t>(~known_flags)) != 0) {
    if (error) *error = "bad chunk flags";
    return false;
  }
  uint16_t reserved = read_u16_le(data + 6);
  if (reserved != 0) {
    if (error) *error = "bad chunk reserved";
    return false;
  }
  uint32_t transfer_id = read_u32_le(data + 8);
  uint32_t total_len = read_u32_le(data + 12);
  uint32_t offset = read_u32_le(data + 16);

  if (total_len < 12 || total_len > kMpMaxFrame) {
    if (error) *error = "bad chunk total length";
    return false;
  }
  if (offset > total_len) {
    if (error) *error = "bad chunk offset";
    return false;
  }

  bool first = (flags & kFlagFirst) != 0;
  bool last = (flags & kFlagLast) != 0;
  if (first && offset != 0) {
    if (error) *error = "first chunk offset not zero";
    return false;
  }
  if (!first && offset == 0) {
    if (error) *error = "missing first chunk";
    return false;
  }
  size_t payload_len = len - kHeaderSize;
  if (payload_len > kMaxPayloadBytes) {
    if (error) *error = "chunk payload too large";
    return false;
  }
  if (offset + static_cast<uint32_t>(payload_len) > total_len) {
    if (error) *error = "chunk exceeds total length";
    return false;
  }
  if (last && (offset + static_cast<uint32_t>(payload_len) != total_len)) {
    if (error) *error = "last chunk size mismatch";
    return false;
  }
  if (!last && (offset + static_cast<uint32_t>(payload_len) == total_len)) {
    /* total complete but LAST missing */
    if (error) *error = "missing last chunk flag";
    return false;
  }
  (void)transfer_id;

  header->flags = flags;
  header->transfer_id = transfer_id;
  header->total_len = total_len;
  header->offset = offset;
  return true;
}

P2pChunkReassembler::P2pChunkReassembler()
  : active_(false), transfer_id_(0), total_len_(0), received_(0) {}

void
P2pChunkReassembler::Reset() {
  active_ = false;
  transfer_id_ = 0;
  total_len_ = 0;
  received_ = 0;
  std::vector<uint8_t>().swap(buffer_);
}

int
P2pChunkReassembler::Push(const uint8_t *data, size_t len,
                          std::vector<uint8_t> *frame, std::string *error) {
  if (frame == NULL) {
    if (error) *error = "null frame output";
    return -1;
  }
  frame->clear();
  P2pChunk::Header h;
  std::string err;
  if (!P2pChunk::ParseHeader(data, len, &h, &err)) {
    if (error) *error = err;
    Reset();
    return -1;
  }

  size_t payload_len = len - P2pChunk::kHeaderSize;
  bool first = (h.flags & P2pChunk::kFlagFirst) != 0;
  bool last = (h.flags & P2pChunk::kFlagLast) != 0;

  if (!active_) {
    if (!first || h.offset != 0) {
      if (error) *error = "unexpected chunk (no active transfer)";
      return -1;
    }
    /* Bounded allocation: reserve exactly total_len. */
    active_ = true;
    transfer_id_ = h.transfer_id;
    total_len_ = h.total_len;
    received_ = 0;
    buffer_.clear();
    buffer_.reserve(total_len_);
  } else {
    if (h.transfer_id != transfer_id_) {
      if (error) *error = "chunk transfer id mismatch";
      Reset();
      return -1;
    }
    if (h.total_len != total_len_) {
      if (error) *error = "chunk total length mismatch";
      Reset();
      return -1;
    }
    if (h.offset != received_) {
      if (error) *error = "chunk offset mismatch";
      Reset();
      return -1;
    }
    if (first) {
      if (error) *error = "unexpected first chunk";
      Reset();
      return -1;
    }
  }

  if (h.offset != received_) {
    if (error) *error = "chunk offset mismatch";
    Reset();
    return -1;
  }
  if (received_ + static_cast<uint32_t>(payload_len) > total_len_) {
    if (error) *error = "chunk exceeds total length";
    Reset();
    return -1;
  }

  const uint8_t *payload = data + P2pChunk::kHeaderSize;
  if (payload_len > 0) {
    buffer_.insert(buffer_.end(), payload, payload + payload_len);
  }
  received_ += static_cast<uint32_t>(payload_len);

  if (last) {
    if (received_ != total_len_) {
      if (error) *error = "incomplete frame on last chunk";
      Reset();
      return -1;
    }
    frame->assign(buffer_.begin(), buffer_.end());
    Reset();
    return 1;
  }

  return 0;
}

}  // namespace freeserf
