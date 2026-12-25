/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "peer/PeerProtocol.h"

#include <QString>
#include <functional>
#include <memory>

class IEventQueue;
class SocketMultiplexer;

namespace deskflow::peer {

//! A single mutually authenticated, automatically reconnected peer session.
/*!
Use from the event-queue thread, including start(), stop(), and send(). Set the
isolated Settings profile and prepare its identity before start(). Addresses use
NetworkAddress syntax, with port 24801 by default; DNS is resolved once per start.

HELLO names must be distinct, nonempty, control-free and at most 255 bytes. Only
the lower-name peer's outgoing connection can become ready. TLS authentication
and a valid, compatible HELLO exchange precede connected() and all received().

Callbacks may call stop(); socket destruction is deferred out of their dispatch
context. Destroy the transport only after its callbacks have returned. The event
queue and socket multiplexer must outlive the transport.
*/
class PeerTransport
{
public:
  enum class PairingIssue { None, Fingerprint, DuplicateName };

  PeerTransport(
      IEventQueue *events, SocketMultiplexer *socketMultiplexer, QString remoteAddress, QString listenAddress,
      PeerProtocol::HelloInfo localHello
  );
  PeerTransport(const PeerTransport &) = delete;
  PeerTransport &operator=(const PeerTransport &) = delete;
  ~PeerTransport();

  //! Idempotent. Throws on invalid local configuration, resolution or bind failure.
  void start();
  //! Idempotent. Immediately disables delivery and reports an active disconnect.
  void stop();
  bool ready() const;
  PairingIssue pairingIssue() const;
  int latencyMs() const;

  //! Sends one codec frame; drops messages while disconnected (no stale input replay).
  //! HELLO, heartbeat and CLOSE messages are managed by the transport.
  void send(const Message &message);

  std::function<void(const PeerProtocol::HelloInfo &)> connected;
  std::function<void()> disconnected;
  std::function<void(const Message &)> received;

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace deskflow::peer
