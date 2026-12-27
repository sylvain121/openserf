/*
 * * net-websocket.cc - Minimal RFC6455 WebSocket helpers (no external deps)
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
#include "src/net-websocket.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sstream>

namespace freeserf {

const size_t WebSocket::kMaxPayloadBytes;

namespace {

static inline uint32_t rol(uint32_t v, unsigned int n) {
  return (v << n) | (v >> (32 - n));
}

struct Sha1Ctx {
  uint32_t h[5];
  uint64_t len;
  uint8_t block[64];
  size_t block_len;
};

static void sha1_init(Sha1Ctx *c) {
  c->h[0] = 0x67452301u;
  c->h[1] = 0xEFCDAB89u;
  c->h[2] = 0x98BADCFEu;
  c->h[3] = 0x10325476u;
  c->h[4] = 0xC3D2E1F0u;
  c->len = 0;
  c->block_len = 0;
}

static void sha1_process(Sha1Ctx *c, const uint8_t block[64]) {
  uint32_t w[80];
  for (int i = 0; i < 16; i++) {
    w[i] = (static_cast<uint32_t>(block[i*4]) << 24) |
           (static_cast<uint32_t>(block[i*4+1]) << 16) |
           (static_cast<uint32_t>(block[i*4+2]) << 8) |
           (static_cast<uint32_t>(block[i*4+3]));
  }
  for (int i = 16; i < 80; i++) {
    w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
  }
  uint32_t a = c->h[0];
  uint32_t b = c->h[1];
  uint32_t cc = c->h[2];
  uint32_t d = c->h[3];
  uint32_t e = c->h[4];
  for (int i = 0; i < 80; i++) {
    uint32_t f, k;
    if (i < 20) {
      f = (b & cc) | ((~b) & d);
      k = 0x5A827999u;
    } else if (i < 40) {
      f = b ^ cc ^ d;
      k = 0x6ED9EBA1u;
    } else if (i < 60) {
      f = (b & cc) | (b & d) | (cc & d);
      k = 0x8F1BBCDCu;
    } else {
      f = b ^ cc ^ d;
      k = 0xCA62C1D6u;
    }
    uint32_t temp = rol(a, 5) + f + e + k + w[i];
    e = d;
    d = cc;
    cc = rol(b, 30);
    b = a;
    a = temp;
  }
  c->h[0] += a;
  c->h[1] += b;
  c->h[2] += cc;
  c->h[3] += d;
  c->h[4] += e;
}

static void sha1_update(Sha1Ctx *c, const uint8_t *data, size_t len) {
  c->len += static_cast<uint64_t>(len) * 8;
  while (len > 0) {
    size_t take = std::min(len, 64 - c->block_len);
    std::memcpy(c->block + c->block_len, data, take);
    c->block_len += take;
    data += take;
    len -= take;
    if (c->block_len == 64) {
      sha1_process(c, c->block);
      c->block_len = 0;
    }
  }
}

static void sha1_final(Sha1Ctx *c, uint8_t out[20]) {
  uint64_t orig_len_bits = c->len;
  uint8_t pad[64];
  std::memset(pad, 0, sizeof(pad));
  pad[0] = 0x80;
  size_t rem = c->block_len;
  size_t pad_len = (rem < 56) ? (56 - rem) : (120 - rem);
  /* append padding (updates c->len, but we'll use orig_len_bits for footer) */
  sha1_update(c, pad, pad_len);
  /* append original length in bits as 64-bit big endian */
  uint8_t lenbuf[8];
  for (int i = 0; i < 8; i++) {
    lenbuf[7-i] = static_cast<uint8_t>((orig_len_bits >> (8*i)) & 0xff);
  }
  /* append directly without disturbing length semantics */
  for (int i = 0; i < 8; i++) {
    c->block[c->block_len++] = lenbuf[i];
    if (c->block_len == 64) {
      sha1_process(c, c->block);
      c->block_len = 0;
    }
  }
  for (int i = 0; i < 5; i++) {
    out[i*4] = static_cast<uint8_t>((c->h[i] >> 24) & 0xff);
    out[i*4+1] = static_cast<uint8_t>((c->h[i] >> 16) & 0xff);
    out[i*4+2] = static_cast<uint8_t>((c->h[i] >> 8) & 0xff);
    out[i*4+3] = static_cast<uint8_t>(c->h[i] & 0xff);
  }
}

static std::string to_lower(std::string s) {
  for (size_t i = 0; i < s.size(); i++) s[i] =
      static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
  return s;
}

static std::string trim(const std::string &s) {
  size_t a = 0;
  while (a < s.size()
      && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
  size_t b = s.size();
  while (b > a
      && (s[b-1] == ' ' || s[b-1] == '\t' || s[b-1] == '\r'
          || s[b-1] == '\n')) b--;
  return s.substr(a, b-a);
}

static bool header_has_token(const std::string &value,
    const std::string &token) {
  /* comma-separated tokens, case-insensitive */
  std::string v = to_lower(value);
  std::string t = to_lower(token);
  size_t start = 0;
  while (start <= v.size()) {
    size_t comma = v.find(',', start);
    std::string part = (comma == std::string::npos) ? v.substr(start) :
        v.substr(start, comma - start);
    if (trim(part) == t) return true;
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return false;
}

static bool find_header(const std::string &headers, const std::string &name,
                        std::string *value) {
  std::string needle = to_lower(name) + ":";
  size_t pos = 0;
  while (pos < headers.size()) {
    size_t eol = headers.find("\r\n", pos);
    if (eol == std::string::npos) eol = headers.size();
    std::string line = headers.substr(pos, eol - pos);
    std::string lower = to_lower(line);
    if (lower.compare(0, needle.size(), needle) == 0) {
      *value = trim(line.substr(needle.size()));
      return true;
    }
    if (eol == headers.size()) break;
    pos = eol + 2;
  }
  return false;
}

}  // namespace

std::string
WebSocket::Base64Encode(const std::vector<uint8_t> &data) {
  static const char *k =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  size_t i = 0;
  while (i < data.size()) {
    uint32_t n = static_cast<uint32_t>(data[i]) << 16;
    if (i + 1 < data.size()) n |= static_cast<uint32_t>(data[i+1]) << 8;
    if (i + 2 < data.size()) n |= static_cast<uint32_t>(data[i+2]);
    out.push_back(k[(n >> 18) & 63]);
    out.push_back(k[(n >> 12) & 63]);
    out.push_back((i + 1 < data.size()) ? k[(n >> 6) & 63] : '=');
    out.push_back((i + 2 < data.size()) ? k[n & 63] : '=');
    i += 3;
  }
  return out;
}

std::string
WebSocket::Sha1Base64(const std::string &input) {
  Sha1Ctx c;
  sha1_init(&c);
  sha1_update(&c, reinterpret_cast<const uint8_t*>(input.data()), input.size());
  uint8_t digest[20];
  sha1_final(&c, digest);
  std::vector<uint8_t> v(digest, digest + 20);
  return Base64Encode(v);
}

std::string
WebSocket::MakeAcceptKey(const std::string &client_key) {
  static const char *guid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  return Sha1Base64(trim(client_key) + guid);
}

std::vector<uint8_t>
WebSocket::RandomBytes(size_t n) {
  std::vector<uint8_t> out(n, 0);
  /* Try /dev/urandom first (POSIX). */
  FILE *f = std::fopen("/dev/urandom", "rb");
  if (f != NULL) {
    size_t got = std::fread(&out[0], 1, n, f);
    std::fclose(f);
    if (got == n) return out;
  }
  static bool seeded = false;
  if (!seeded) {
    std::srand(static_cast<unsigned int>(std::time(NULL) ^
        (reinterpret_cast<uintptr_t>(&out) & 0xffffffffu)));
    seeded = true;
  }
  for (size_t i = 0; i < n; i++) out[i] = static_cast<uint8_t>(std::rand() &
      0xff);
  return out;
}

std::string
WebSocket::MakeClientHandshakeRequest(const std::string &host,
                                      uint16_t port,
                                      const std::string &path,
                                      const std::string &key) {
  std::ostringstream os;
  os << "GET " << (path.empty() ? "/" : path) << " HTTP/1.1\r\n";
  os << "Host: " << host << ":" << port << "\r\n";
  os << "Upgrade: websocket\r\n";
  os << "Connection: Upgrade\r\n";
  os << "Sec-WebSocket-Key: " << key << "\r\n";
  os << "Sec-WebSocket-Version: 13\r\n";
  os << "\r\n";
  return os.str();
}

bool
WebSocket::ParseClientHandshakeResponse(const std::string &response,
                                        const std::string &expected_key,
                                        std::string *error) {
  size_t header_end = response.find("\r\n\r\n");
  if (header_end == std::string::npos) {
    if (error) *error = "incomplete handshake response";
    return false;
  }
  std::string head = response.substr(0, header_end);
  size_t line_end = head.find("\r\n");
  std::string status = (line_end == std::string::npos) ? head : head.substr(0,
      line_end);
  if (status.find(" 101 ") == std::string::npos) {
    if (error) *error = "bad websocket status: " + status;
    return false;
  }
  std::string upgrade, connection, accept;
  if (!find_header(head, "Upgrade", &upgrade)
      || to_lower(trim(upgrade)) != "websocket") {
    if (error) *error = "missing/invalid Upgrade";
    return false;
  }
  if (!find_header(head, "Connection", &connection)
      || !header_has_token(connection, "upgrade")) {
    if (error) *error = "missing/invalid Connection";
    return false;
  }
  if (!find_header(head, "Sec-WebSocket-Accept", &accept)) {
    if (error) *error = "missing Sec-WebSocket-Accept";
    return false;
  }
  std::string expected = MakeAcceptKey(expected_key);
  if (trim(accept) != expected) {
    if (error) *error = "bad Sec-WebSocket-Accept";
    return false;
  }
  return true;
}

bool
WebSocket::TryParseServerHandshake(std::vector<uint8_t> *inbuf,
                                   std::string *sec_key,
                                   std::string *error) {
  if (inbuf == nullptr || sec_key == nullptr) {
    if (error) *error = "invalid args";
    return true;
  }
  sec_key->clear();
  if (inbuf->size() > kMaxHandshakeBytes) {
    if (error) *error = "handshake too large";
    return true;
  }
  std::string s(inbuf->begin(), inbuf->end());
  size_t header_end = s.find("\r\n\r\n");
  if (header_end == std::string::npos) {
    return false; /* need more */
  }
  std::string head = s.substr(0, header_end);
  /* consume header + CRLFCRLF */
  inbuf->erase(inbuf->begin(),
      inbuf->begin() + static_cast<std::ptrdiff_t>(header_end + 4));

  size_t line_end = head.find("\r\n");
  std::string reqline = (line_end == std::string::npos) ? head : head.substr(0,
      line_end);
  /* Expect GET ... HTTP/1.1 */
  if (reqline.compare(0, 4, "GET ") != 0) {
    if (error) *error = "not GET";
    return true;
  }
  std::string upgrade, connection, version, key;
  if (!find_header(head, "Upgrade", &upgrade)
      || to_lower(trim(upgrade)) != "websocket") {
    if (error) *error = "missing/invalid Upgrade";
    return true;
  }
  if (!find_header(head, "Connection", &connection)
      || !header_has_token(connection, "upgrade")) {
    if (error) *error = "missing/invalid Connection";
    return true;
  }
  if (!find_header(head, "Sec-WebSocket-Version", &version)
      || trim(version) != "13") {
    if (error) *error = "missing/invalid Sec-WebSocket-Version";
    return true;
  }
  if (!find_header(head, "Sec-WebSocket-Key", &key) || trim(key).empty()) {
    if (error) *error = "missing Sec-WebSocket-Key";
    return true;
  }
  *sec_key = trim(key);
  return true;
}

std::string
WebSocket::MakeServerHandshakeResponse(const std::string &sec_key) {
  std::ostringstream os;
  os << "HTTP/1.1 101 Switching Protocols\r\n";
  os << "Upgrade: websocket\r\n";
  os << "Connection: Upgrade\r\n";
  os << "Sec-WebSocket-Accept: " << MakeAcceptKey(sec_key) << "\r\n";
  os << "\r\n";
  return os.str();
}

std::vector<uint8_t>
WebSocket::EncodeFrame(uint8_t opcode, const uint8_t *data, size_t len,
    bool mask) {
  std::vector<uint8_t> out;
  // FIN + opcode
  out.push_back(static_cast<uint8_t>(0x80 | (opcode & 0x0f)));
  uint8_t maskbit = mask ? 0x80 : 0x00;
  if (len < 126) {
    out.push_back(static_cast<uint8_t>(maskbit | static_cast<uint8_t>(len)));
  } else if (len <= 0xffff) {
    out.push_back(static_cast<uint8_t>(maskbit | 126));
    out.push_back(static_cast<uint8_t>((len >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>(len & 0xff));
  } else {
    out.push_back(static_cast<uint8_t>(maskbit | 127));
    uint64_t l = static_cast<uint64_t>(len);
    for (int i = 7; i >= 0; i--) {
      out.push_back(static_cast<uint8_t>((l >> (8*i)) & 0xff));
    }
  }
  uint8_t m[4] = {0, 0, 0, 0};
  if (mask) {
    std::vector<uint8_t> rb = RandomBytes(4);
    for (int i = 0; i < 4; i++) { m[i] = rb[i]; out.push_back(m[i]); }
  }
  size_t start = out.size();
  if (data != NULL && len > 0) {
    out.insert(out.end(), data, data + len);
  } else {
    /* nothing */
  }
  if (mask && len > 0) {
    for (size_t i = 0; i < len; i++) {
      out[start + i] ^= m[i % 4];
    }
  }
  return out;
}

int
WebSocket::ConsumeFrame(std::vector<uint8_t> *inbuf,
                        bool expect_masked,
                        DecodedMessage *out,
                        std::vector<uint8_t> *control_reply,
                        std::string *error) {
  if (out) { out->fin = false; out->is_control = false; out->payload.clear();
      out->opcode = 0; }
  if (inbuf == nullptr || out == nullptr) {
    if (error) *error = "invalid args";
    return -1;
  }
  if (inbuf->size() < 2) return 0;
  const uint8_t *p = inbuf->data();
  size_t n = inbuf->size();
  uint8_t b0 = p[0];
  uint8_t b1 = p[1];
  bool fin = (b0 & 0x80) != 0;
  bool rsv = (b0 & 0x70) != 0;
  uint8_t opcode = b0 & 0x0f;
  bool masked = (b1 & 0x80) != 0;
  uint64_t payload_len = (b1 & 0x7f);
  size_t off = 2;

  if (rsv) {
    if (error) *error = "reserved bits set";
    return -1;
  }
  bool is_control = (opcode == 0x8 || opcode == 0x9 || opcode == 0xA);
  if (opcode != 0x0 && opcode != 0x1 && opcode != 0x2 && !is_control) {
    if (error) *error = "unsupported opcode";
    return -1;
  }
  if (is_control && !fin) {
    if (error) *error = "fragmented control frame";
    return -1;
  }
  if (is_control && payload_len > 125) {
    if (error) *error = "control frame too large";
    return -1;
  }
  if (payload_len == 126) {
    if (n < off + 2) return 0;
    payload_len = (static_cast<uint64_t>(p[off]) << 8) | p[off+1];
    off += 2;
  } else if (payload_len == 127) {
    if (n < off + 8) return 0;
    payload_len = 0;
    for (int i = 0; i < 8; i++) payload_len = (payload_len << 8) | p[off+i];
    off += 8;
    if (payload_len & (static_cast<uint64_t>(1) << 63)) {
      if (error) *error = "invalid payload length";
      return -1;
    }
  }
  if (payload_len > kMaxPayloadBytes) {
    if (error) *error = "frame too large";
    return -1;
  }
  if (masked) off += 4;
  if (n < off + static_cast<size_t>(payload_len)) return 0;

  if (expect_masked && !masked) {
    if (error) *error = "client frame not masked";
    return -1;
  }
  if (!expect_masked && masked) {
    if (error) *error = "server frame masked";
    return -1;
  }

  std::vector<uint8_t> payload(static_cast<size_t>(payload_len));
  if (payload_len > 0) {
    const uint8_t *maskp = masked ? (p + off - 4) : NULL;
    for (size_t i = 0; i < static_cast<size_t>(payload_len); i++) {
      uint8_t b = p[off + i];
      if (masked) b ^= maskp[i % 4];
      payload[i] = b;
    }
  }

  /* consume frame */
  inbuf->erase(inbuf->begin(),
      inbuf->begin() + static_cast<std::ptrdiff_t>(off
          + static_cast<size_t>(payload_len)));

  /* Control frames */
  if (opcode == static_cast<uint8_t>(Opcode::Ping)) {
    if (control_reply) {
      std::vector<uint8_t> pong =
          EncodeFrame(static_cast<uint8_t>(Opcode::Pong),
                                              payload.empty() ? NULL :
                                                  &payload[0],
                                              payload.size(),
                                              /*mask=*/!expect_masked);
      control_reply->insert(control_reply->end(), pong.begin(), pong.end());
    }
    out->opcode = opcode;
    out->is_control = true;
    out->fin = true;
    return 1;
  }
  if (opcode == static_cast<uint8_t>(Opcode::Pong)) {
    out->opcode = opcode;
    out->is_control = true;
    out->fin = true;
    return 1;
  }
  if (opcode == static_cast<uint8_t>(Opcode::Close)) {
    if (control_reply) {
      std::vector<uint8_t> close =
          EncodeFrame(static_cast<uint8_t>(Opcode::Close),
                                               NULL, 0, !expect_masked);
      control_reply->insert(control_reply->end(), close.begin(), close.end());
    }
    out->opcode = opcode;
    out->is_control = true;
    out->fin = true;
    return 1;
  }

  /* Data frames: text rejected (binary protocol only) */
  if (opcode == static_cast<uint8_t>(Opcode::Text)) {
    if (error) *error = "text frames not supported";
    return -1;
  }

  out->opcode = opcode;
  out->fin = fin;
  out->is_control = false;
  out->payload.swap(payload);
  return 1;
}

int
WebSocket::MessageAssembler::Consume(std::vector<uint8_t> *inbuf,
                                     bool expect_masked,
                                     DecodedMessage *out,
                                     std::vector<uint8_t> *control_reply,
                                     std::string *error) {
  if (out) { out->fin = false; out->is_control = false; out->opcode = 0;
      out->payload.clear(); }
  DecodedMessage frame;
  int r = WebSocket::ConsumeFrame(inbuf, expect_masked, &frame, control_reply,
      error);
  if (r <= 0) return r;

  if (frame.is_control) {
    /* Close/ping/pong: pass through. */
    *out = frame;
    return 1;
  }

  if (frame.opcode == static_cast<uint8_t>(Opcode::Binary)) {
    if (fragmented_) {
      if (error) *error = "unexpected binary frame during fragment";
      return -1;
    }
    if (frame.fin) {
      *out = frame;
      return 1;
    }
    fragmented_ = true;
    frag_opcode_ = frame.opcode;
    buffer_ = frame.payload;
    if (buffer_.size() > kMaxPayloadBytes) {
      if (error) *error = "fragmented message too large";
      return -1;
    }
    return 0; /* need more frames */
  }

  if (frame.opcode == static_cast<uint8_t>(Opcode::Continuation)) {
    if (!fragmented_) {
      if (error) *error = "unexpected continuation";
      return -1;
    }
    if (buffer_.size() + frame.payload.size() > kMaxPayloadBytes) {
      if (error) *error = "fragmented message too large";
      return -1;
    }
    buffer_.insert(buffer_.end(), frame.payload.begin(), frame.payload.end());
    if (!frame.fin) {
      return 0;
    }
    out->opcode = frag_opcode_;
    out->fin = true;
    out->is_control = false;
    out->payload.swap(buffer_);
    buffer_.clear();
    fragmented_ = false;
    frag_opcode_ = 0;
    return 1;
  }

  if (error) *error = "unexpected opcode";
  return -1;
}

}  // namespace freeserf
