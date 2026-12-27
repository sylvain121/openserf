/*
 * * net-socket.cc - Cross-platform TCP socket helpers for multiplayer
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
#include "src/net-socket.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#ifdef __EMSCRIPTEN__
/* Browser build: raw TCP sockets unavailable. Keep stubs so code links. */
#else
#ifdef _WIN32
#include <fcntl.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif
#endif

namespace freeserf {

#ifdef __EMSCRIPTEN__

const SocketHandle NetSocket::kInvalid = -1;
NetSocket::NetSocket() {}
NetSocket::~NetSocket() {}

bool NetSocket::GlobalInit(std::string *error) {
  if (error) *error = "Networking not supported in browser build";
  return false;
}
void NetSocket::GlobalCleanup() {}
void NetSocket::Close(SocketHandle *fd) {
  if (fd) *fd = kInvalid;
}
bool NetSocket::SetNonBlocking(SocketHandle, std::string *error) {
  if (error) *error = "not supported";
  return false;
}
bool NetSocket::SetNoDelay(SocketHandle, std::string *error) {
  if (error) *error = "not supported";
  return false;
}
bool NetSocket::SetReusable(SocketHandle, std::string *error) {
  if (error) *error = "not supported";
  return false;
}
SocketHandle NetSocket::Listen(uint16_t, uint16_t *, std::string *error) {
  if (error) {
    *error = "Local hosting not supported in browser build; "
             "use dedicated server";
  }
  return kInvalid;
}
SocketHandle NetSocket::Connect(const std::string &, uint16_t, int,
                                std::string *error) {
  if (error) *error = "Raw TCP not supported in browser build";
  return kInvalid;
}
SocketHandle NetSocket::Accept(SocketHandle, std::string *error) {
  if (error) *error = "not supported";
  return kInvalid;
}
std::string NetSocket::GetPeerAddress(SocketHandle) {
  return std::string();
}
int NetSocket::RecvSome(SocketHandle, uint8_t *, size_t) { return -2; }
int NetSocket::SendSome(SocketHandle, const uint8_t *, size_t) { return -2; }
bool NetSocket::WaitReadable(SocketHandle, int) { return false; }
bool NetSocket::WaitWritable(SocketHandle, int) { return false; }
std::string NetSocket::LastErrorString() {
  return "not supported in browser build";
}

#else

#ifdef _WIN32
const SocketHandle NetSocket::kInvalid = INVALID_SOCKET;
#else
const SocketHandle NetSocket::kInvalid = -1;
#endif

static int g_net_init_refcount = 0;

NetSocket::NetSocket() {}
NetSocket::~NetSocket() {}

bool
NetSocket::GlobalInit(std::string *error) {
#ifdef _WIN32
  if (g_net_init_refcount == 0) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
      if (error) *error = "WSAStartup failed";
      return false;
    }
  }
#else
  (void)error;
#endif
  ++g_net_init_refcount;
  return true;
}

void
NetSocket::GlobalCleanup() {
  if (g_net_init_refcount <= 0) {
    g_net_init_refcount = 0;
    return;
  }
  --g_net_init_refcount;
#ifdef _WIN32
  if (g_net_init_refcount == 0) {
    WSACleanup();
  }
#endif
}

void
NetSocket::Close(SocketHandle *fd) {
  if (fd == nullptr || *fd == kInvalid) {
    return;
  }
#ifdef _WIN32
  closesocket(*fd);
#else
  ::close(*fd);
#endif
  *fd = kInvalid;
}

std::string
NetSocket::LastErrorString() {
#ifdef _WIN32
  int err = WSAGetLastError();
  char buf[256];
  snprintf(buf, sizeof(buf), "winsock error %d", err);
  return std::string(buf);
#else
  return std::string(strerror(errno));
#endif
}

bool
NetSocket::SetNonBlocking(SocketHandle fd, std::string *error) {
#ifdef _WIN32
  u_long mode = 1;
  if (ioctlsocket(fd, FIONBIO, &mode) != 0) {
    if (error) *error = LastErrorString();
    return false;
  }
#else
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) {
    if (error) *error = LastErrorString();
    return false;
  }
  if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    if (error) *error = LastErrorString();
    return false;
  }
#endif
  return true;
}

bool
NetSocket::SetNoDelay(SocketHandle fd, std::string *error) {
  int yes = 1;
  if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY,
                 reinterpret_cast<const char*>(&yes),
                 sizeof(yes)) != 0) {
    if (error) *error = LastErrorString();
    return false;
  }
  return true;
}

bool
NetSocket::SetReusable(SocketHandle fd, std::string *error) {
  int yes = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&yes),
                 sizeof(yes)) != 0) {
    if (error) *error = LastErrorString();
    return false;
  }
  return true;
}

SocketHandle
NetSocket::Listen(uint16_t port, uint16_t *bound_port, std::string *error) {
  SocketHandle fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd == kInvalid) {
    if (error) *error = LastErrorString();
    return kInvalid;
  }

  std::string opt_err;
  if (!SetReusable(fd, &opt_err)) {
    /* Non-fatal, continue. */
  }
  if (!SetNonBlocking(fd, &opt_err)) {
    if (error) *error = "set nonblocking failed: " + opt_err;
    Close(&fd);
    return kInvalid;
  }

  sockaddr_in addr;
  std::memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(port);

  if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    if (error) *error = "bind failed: " + LastErrorString();
    Close(&fd);
    return kInvalid;
  }
  if (::listen(fd, 8) != 0) {
    if (error) *error = "listen failed: " + LastErrorString();
    Close(&fd);
    return kInvalid;
  }

  sockaddr_in bound;
  socklen_t blen = sizeof(bound);
  std::memset(&bound, 0, sizeof(bound));
  if (getsockname(fd, reinterpret_cast<sockaddr*>(&bound), &blen) == 0) {
    if (bound_port) *bound_port = ntohs(bound.sin_port);
  } else {
    if (bound_port) *bound_port = port;
  }

  return fd;
}

SocketHandle
NetSocket::Connect(const std::string &host, uint16_t port, int timeout_ms,
                   std::string *error) {
  if (timeout_ms < 0) timeout_ms = 0;
  struct addrinfo hints;
  struct addrinfo *res = nullptr;
  std::memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  char portbuf[16];
  snprintf(portbuf, sizeof(portbuf), "%u", static_cast<unsigned int>(port));
  int gai = getaddrinfo(host.c_str(), portbuf, &hints, &res);
  if (gai != 0 || res == nullptr) {
    if (error) *error = "getaddrinfo failed";
    if (res) freeaddrinfo(res);
    return kInvalid;
  }

  SocketHandle fd = kInvalid;
  for (struct addrinfo *ai = res; ai != nullptr; ai = ai->ai_next) {
    fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd == kInvalid) continue;
    std::string opt_err;
    if (!SetNonBlocking(fd, &opt_err)) {
      Close(&fd);
      continue;
    }

    int rc = ::connect(fd, ai->ai_addr, static_cast<int>(ai->ai_addrlen));
    if (rc == 0) {
      SetNoDelay(fd, nullptr);
      freeaddrinfo(res);
      return fd;
    }

#ifdef _WIN32
    int err = WSAGetLastError();
    bool in_progress = (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
    int err = errno;
    bool in_progress = (err == EINPROGRESS);
#endif
    if (!in_progress) {
      Close(&fd);
      continue;
    }

    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    rc = select(static_cast<int>(fd + 1), nullptr, &wfds, nullptr, &tv);
    if (rc > 0 && FD_ISSET(fd, &wfds)) {
      int soerr = 0;
      socklen_t slen = sizeof(soerr);
      getsockopt(fd, SOL_SOCKET, SO_ERROR,
                 reinterpret_cast<char*>(&soerr), &slen);
      if (soerr == 0) {
        SetNoDelay(fd, nullptr);
        freeaddrinfo(res);
        return fd;
      }
    }
    Close(&fd);
  }

  freeaddrinfo(res);
  if (error) *error = "connect failed: " + LastErrorString();
  return kInvalid;
}

SocketHandle
NetSocket::Accept(SocketHandle listen_fd, std::string *error) {
  sockaddr_in addr;
  socklen_t len = sizeof(addr);
  std::memset(&addr, 0, sizeof(addr));
#ifdef _WIN32
  SocketHandle fd =
      ::accept(listen_fd, reinterpret_cast<sockaddr*>(&addr), &len);
#else
  SocketHandle fd =
      ::accept(listen_fd, reinterpret_cast<sockaddr*>(&addr), &len);
#endif
  if (fd == kInvalid) {
#ifdef _WIN32
    int err = WSAGetLastError();
    if (err == WSAEWOULDBLOCK) return kInvalid;
#else
    if (errno == EAGAIN || errno == EWOULDBLOCK) return kInvalid;
#endif
    if (error) *error = LastErrorString();
    return kInvalid;
  }
  SetNonBlocking(fd, nullptr);
  SetNoDelay(fd, nullptr);
  return fd;
}

std::string
NetSocket::GetPeerAddress(SocketHandle fd) {
  if (fd == kInvalid) return std::string();
  sockaddr_storage addr;
  std::memset(&addr, 0, sizeof(addr));
  socklen_t len = sizeof(addr);
  if (::getpeername(fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
    return std::string();
  }
  char host[128];
  host[0] = '\0';
  if (::getnameinfo(reinterpret_cast<sockaddr*>(&addr), len, host,
                    sizeof(host), NULL, 0,
                    NI_NUMERICHOST | NI_NUMERICSERV) != 0) {
    return std::string();
  }
  return std::string(host);
}

int
NetSocket::RecvSome(SocketHandle fd, uint8_t *buf, size_t len) {
#ifdef _WIN32
  int rc = ::recv(fd, reinterpret_cast<char*>(buf), static_cast<int>(len), 0);
  if (rc > 0) return rc;
  if (rc == 0) return 0;
  int err = WSAGetLastError();
  if (err == WSAEWOULDBLOCK) return -1;
  return -2;
#else
  ssize_t rc = ::recv(fd, buf, len, 0);
  if (rc > 0) return static_cast<int>(rc);
  if (rc == 0) return 0;
  if (errno == EAGAIN || errno == EWOULDBLOCK) return -1;
  return -2;
#endif
}

int
NetSocket::SendSome(SocketHandle fd, const uint8_t *buf, size_t len) {
  int flags = 0;
#ifdef MSG_NOSIGNAL
  flags |= MSG_NOSIGNAL;
#endif
#ifdef _WIN32
  int rc = ::send(fd, reinterpret_cast<const char*>(buf),
                  static_cast<int>(len), flags);
  if (rc > 0) return rc;
  int err = WSAGetLastError();
  if (err == WSAEWOULDBLOCK) return -1;
  return -2;
#else
  ssize_t rc = ::send(fd, buf, len, flags);
  if (rc > 0) return static_cast<int>(rc);
  if (errno == EAGAIN || errno == EWOULDBLOCK) return -1;
  if (errno == EPIPE) return -2;
  return -2;
#endif
}

bool
NetSocket::WaitReadable(SocketHandle fd, int timeout_ms) {
  if (timeout_ms < 0) timeout_ms = 0;
  fd_set rfds;
  FD_ZERO(&rfds);
  FD_SET(fd, &rfds);
  struct timeval tv;
  tv.tv_sec = timeout_ms / 1000;
  tv.tv_usec = (timeout_ms % 1000) * 1000;
  int rc = select(static_cast<int>(fd + 1), &rfds, nullptr, nullptr, &tv);
  return rc > 0 && FD_ISSET(fd, &rfds);
}

bool
NetSocket::WaitWritable(SocketHandle fd, int timeout_ms) {
  if (timeout_ms < 0) timeout_ms = 0;
  fd_set wfds;
  FD_ZERO(&wfds);
  FD_SET(fd, &wfds);
  struct timeval tv;
  tv.tv_sec = timeout_ms / 1000;
  tv.tv_usec = (timeout_ms % 1000) * 1000;
  int rc = select(static_cast<int>(fd + 1), nullptr, &wfds, nullptr, &tv);
  return rc > 0 && FD_ISSET(fd, &wfds);
}

#endif /* __EMSCRIPTEN__ */

}  // namespace freeserf
