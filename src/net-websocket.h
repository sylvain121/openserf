/*
 * * net-websocket.h - Minimal RFC6455 WebSocket helpers (no external deps)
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
#ifndef SRC_NET_WEBSOCKET_H_
#define SRC_NET_WEBSOCKET_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace freeserf {

class WebSocket {
 public:
  enum class Opcode : uint8_t {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA,
  };

  struct DecodedMessage {
    std::vector<uint8_t> payload;
    uint8_t opcode; /* frame opcode */
    bool fin;
    bool is_control;
    DecodedMessage() : opcode(0), fin(false), is_control(false) {}
  };

  static const size_t kMaxHandshakeBytes = 16 * 1024;
  static const size_t kMaxPayloadBytes = 16 * 1024 * 1024;

  static std::string Sha1Base64(const std::string &input);
  static std::string Base64Encode(const std::vector<uint8_t> &data);
  static std::string MakeAcceptKey(const std::string &client_key);
  static std::vector<uint8_t> RandomBytes(size_t n);

  static std::string MakeClientHandshakeRequest(const std::string &host,
                                                uint16_t port,
                                                const std::string &path,
                                                const std::string &key);
  static bool ParseClientHandshakeResponse(const std::string &response,
                                           const std::string &expected_key,
                                           std::string *error);

  /* Server side: parse HTTP upgrade request. Returns true when a full HTTP
     request was consumed (erased from inbuf). On success sets sec_key.
     On error sets *error and returns true with sec_key empty only when
     unrecoverable parsing happened; caller should close.
     Returns false when more data is needed. */
  static bool TryParseServerHandshake(std::vector<uint8_t> *inbuf,
                                      std::string *sec_key,
                                      std::string *error);
  static std::string MakeServerHandshakeResponse(const std::string &sec_key);

  /* Frame encode. If mask=true (client->server), random mask is applied. */
  static std::vector<uint8_t> EncodeFrame(uint8_t opcode,
                                          const uint8_t *data,
                                          size_t len,
                                          bool mask);

  /* Decode one WS frame/message fragment from inbuf.
     Returns: 1 = produced a complete message in *out (for binary) or handled
                control frame (out->complete may be false for ping-only
                    consume);
              0 = need more data;
             -1 = protocol/error (close connection), *error set.
     expect_masked: server expects masked client frames; client expects
         unmasked.
     control_reply: optional raw frame to send (e.g. pong/close response). */
  static int ConsumeFrame(std::vector<uint8_t> *inbuf,
                          bool expect_masked,
                          DecodedMessage *out,
                          std::vector<uint8_t> *control_reply,
                          std::string *error);

  /* Incremental assembler for fragmented binary messages. */
  class MessageAssembler {
   public:
    MessageAssembler() : fragmented_(false), frag_opcode_(0) {}
    void Reset() { fragmented_ = false; frag_opcode_ = 0; buffer_.clear(); }
    /* Returns 1 complete message available in *out, 0 need more, -1 error. */
    int Consume(std::vector<uint8_t> *inbuf, bool expect_masked,
                DecodedMessage *out, std::vector<uint8_t> *control_reply,
                std::string *error);
   private:
    bool fragmented_;
    uint8_t frag_opcode_;
    std::vector<uint8_t> buffer_;
  };
};

}  // namespace freeserf

#endif  // SRC_NET_WEBSOCKET_H_
