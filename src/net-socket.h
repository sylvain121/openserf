/*
 * * net-socket.h - Cross-platform TCP socket helpers for multiplayer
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
#ifndef SRC_NET_SOCKET_H_
#define SRC_NET_SOCKET_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET SocketHandle;
#else
typedef int SocketHandle;
#endif

namespace freeserf {

class NetSocket {
 public:
  static const SocketHandle kInvalid;

  NetSocket();
  ~NetSocket();

  static bool GlobalInit(std::string *error);
  static void GlobalCleanup();
  static void Close(SocketHandle *fd);

  static bool SetNonBlocking(SocketHandle fd, std::string *error);
  static bool SetNoDelay(SocketHandle fd, std::string *error);
  static bool SetReusable(SocketHandle fd, std::string *error);

  static SocketHandle Listen(uint16_t port, uint16_t *bound_port,
                             std::string *error);
  static SocketHandle Connect(const std::string &host, uint16_t port,
                              int timeout_ms, std::string *error);
  static SocketHandle Accept(SocketHandle listen_fd, std::string *error);
  static std::string GetPeerAddress(SocketHandle fd);

  /* Returns >0 bytes, 0 on orderly close, -1 on would-block, -2 on error. */
  static int RecvSome(SocketHandle fd, uint8_t *buf, size_t len);
  /* Returns >0 bytes, -1 on would-block, -2 on error/closed. */
  static int SendSome(SocketHandle fd, const uint8_t *buf, size_t len);

  static bool WaitReadable(SocketHandle fd, int timeout_ms);
  static bool WaitWritable(SocketHandle fd, int timeout_ms);
  static std::string LastErrorString();
};

}  // namespace freeserf

#endif  // SRC_NET_SOCKET_H_
