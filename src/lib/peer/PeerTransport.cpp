/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerTransport.h"

#include "arch/Arch.h"
#include "base/IEventQueue.h"
#include "base/Log.h"
#include "common/Settings.h"
#include "net/IDataSocket.h"
#include "net/IListenSocket.h"
#include "net/NetworkAddress.h"
#include "net/TCPSocketFactory.h"

#include <QFileInfo>
#include <algorithm>
#include <array>
#include <chrono>
#include <list>
#include <stdexcept>
#include <utility>

namespace deskflow::peer {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr int kPeerPort = 24801;
constexpr std::size_t kMaxNameBytes = 255;
constexpr std::size_t kHelloFixedBytes = 13;
constexpr std::size_t kMaxPending = 8;
constexpr auto kRetryDelay = 2s;
constexpr auto kHeartbeatInterval = 1s;
constexpr auto kTimeout = 5s;
constexpr uint32_t kKnownCaps = kCapClipboard | kCapFileTransfer | kCapDragAndDrop | kCapMultiMonitor;
constexpr uint32_t kRequiredCaps = kCapClipboard;

bool isFileTransferMessage(MessageType type)
{
  return type == MessageType::FileTransferOffer || type == MessageType::FileTransferChunk ||
         type == MessageType::FileTransferFinish || type == MessageType::FileTransferAbort ||
         type == MessageType::FileTransferAck;
}

uint32_t readU32(const uint8_t *bytes)
{
  return (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
         (static_cast<uint32_t>(bytes[2]) << 8) | static_cast<uint32_t>(bytes[3]);
}

void validateHello(const PeerProtocol::HelloInfo &hello)
{
  if (hello.version != kProtocolVersion) {
    throw ProtocolError("incompatible peer protocol version");
  }
  if (hello.name.empty() || hello.name.size() > kMaxNameBytes ||
      std::any_of(hello.name.begin(), hello.name.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; })) {
    throw ProtocolError("peer name must contain 1 to 255 non-control bytes");
  }
  if (hello.screenW == 0 || hello.screenH == 0) {
    throw ProtocolError("peer screen dimensions must be positive");
  }
  if ((hello.caps & ~kKnownCaps) != 0) {
    throw ProtocolError("unknown peer capabilities");
  }
}

} // namespace

class PeerTransport::Impl
{
public:
  Impl(
      PeerTransport &owner, IEventQueue *events, SocketMultiplexer *socketMultiplexer, QString remoteAddress,
      QString listenAddress, PeerProtocol::HelloInfo localHello
  )
      : m_owner(owner),
        m_events(events),
        m_factory(events, socketMultiplexer),
        m_remoteText(std::move(remoteAddress)),
        m_listenText(std::move(listenAddress)),
        m_localHello(std::move(localHello))
  {
    if (!events || !socketMultiplexer) {
      throw std::invalid_argument("peer transport requires an event queue and socket multiplexer");
    }
    // This existing deferred-cleanup event is private to our own target, never
    // a socket target. A marker follows close() and its final queued events.
    m_events->addHandler(EventTypes::ClientDisconnectRequested, this, [this](const Event &event) {
      const auto *data = static_cast<const CleanupData *>(event.getDataObject());
      collectClosed(data->serial);
    });
  }

  ~Impl()
  {
    stop(false);
    m_events->removeHandlers(this);
    collectClosed(m_retirementSerial);
  }

  void start()
  {
    if (m_started) {
      return;
    }
    validateHello(m_localHello);
    if (m_remoteText.trimmed().isEmpty()) {
      throw std::invalid_argument("peer remote address is empty");
    }
    NetworkAddress remote(m_remoteText.trimmed().toStdString(), kPeerPort);
    NetworkAddress listen(m_listenText.trimmed().toStdString(), kPeerPort);
    if (remote.getHostname().empty() || remote.getPort() == 0 || listen.getPort() == 0) {
      throw std::invalid_argument("peer addresses require a remote host and nonzero ports");
    }
    // No resolver work occurs in retry callbacks.
    remote.resolve();
    listen.resolve();
    m_remoteAddress = remote;
    m_listenAddress = listen;
    if (!QFileInfo(Settings::value(Settings::Security::Certificate).toString()).isFile()) {
      throw std::runtime_error("peer certificate is missing; initialize the peer identity first");
    }

    m_started = true;
    m_pairingIssue = PairingIssue::None;
    try {
      m_listener.reset(
          m_factory.createListen(ARCH->getAddrFamily(m_listenAddress.getAddress()), SecurityLevel::PeerAuth)
      );
      m_events->addHandler(EventTypes::ListenSocketConnecting, m_listener->getEventTarget(), [this](const Event &) {
        acceptConnection();
      });
      m_listener->bind(m_listenAddress);

      m_tick = m_events->newTimer(0.25, nullptr);
      m_events->addHandler(EventTypes::Timer, m_tick, [this](const Event &) { maintain(); });
      m_nextConnect = Clock::now();
      connectOutgoing();
    } catch (...) {
      stop(false);
      throw;
    }
  }

  void stop(bool notify = true)
  {
    m_started = false;
    if (m_tick) {
      m_events->removeHandler(EventTypes::Timer, m_tick);
      m_events->deleteTimer(m_tick);
      m_tick = nullptr;
    }

    const bool wasReady = m_active != nullptr;
    for (const auto &connection : m_connections) {
      closeConnection(*connection, "transport stopped", false);
    }
    if (m_listener) {
      auto listener = std::move(m_listener);
      m_events->removeHandlers(listener->getEventTarget());
      try {
        listener->close();
      } catch (const std::exception &e) {
        LOG_DEBUG("closing peer listener: %s", e.what());
      }
      const auto serial = ++m_retirementSerial;
      m_retiredListeners.push_back({std::move(listener), serial});
      deferCleanup(serial);
    }

    if (wasReady && notify) {
      const auto callback = m_owner.disconnected;
      if (callback) {
        callback();
      }
    }
  }

  bool ready() const
  {
    return m_started && m_active != nullptr && !m_active->closing;
  }

  int latencyMs() const
  {
    return ready() ? m_active->latencyMs : -1;
  }

  PairingIssue pairingIssue() const
  {
    return m_pairingIssue;
  }

  void send(const Message &message)
  {
    if (ready()) {
      if (isFileTransferMessage(message.type) &&
          (m_active->hello.caps & m_localHello.caps & kCapFileTransfer) == 0) {
        throw ProtocolError("file transfer capability was not negotiated");
      }
      writeFrame(*m_active, message);
    }
  }

private:
  struct Connection
  {
    std::unique_ptr<IDataSocket> socket;
    bool outgoing = false;
    bool tlsReady = false;
    bool helloComplete = false;
    bool closing = false;
    bool awaitingPong = false;
    uint32_t nonce = 0;
    uint64_t retirementSerial = 0;
    Clock::time_point created = Clock::now();
    Clock::time_point lastPong;
    Clock::time_point lastPing;
    int latencyMs = -1;
    Clock::time_point nextHeartbeat;
    PeerProtocol::HelloInfo hello{};
    std::vector<uint8_t> input;
  };

  struct RetiredListener
  {
    std::unique_ptr<IListenSocket> socket;
    uint64_t serial;
  };

  struct CleanupData : EventData
  {
    explicit CleanupData(uint64_t value) : serial(value)
    {
    }
    uint64_t serial;
  };

  void deferCleanup(uint64_t serial)
  {
    m_events->addEvent(Event(EventTypes::ClientDisconnectRequested, this, new CleanupData(serial)));
  }

  void collectClosed(uint64_t serial)
  {
    for (auto i = m_connections.begin(); i != m_connections.end();) {
      auto &connection = **i;
      if (connection.closing && connection.retirementSerial <= serial) {
        m_events->removeHandlers(connection.socket->getEventTarget());
        i = m_connections.erase(i);
      } else {
        ++i;
      }
    }
    for (auto i = m_retiredListeners.begin(); i != m_retiredListeners.end();) {
      if (i->serial <= serial) {
        m_events->removeHandlers(i->socket->getEventTarget());
        i = m_retiredListeners.erase(i);
      } else {
        ++i;
      }
    }
  }

  void closeConnection(Connection &connection, const char *reason, bool notify = true)
  {
    if (connection.closing) {
      return;
    }
    connection.closing = true;
    const bool wasReady = m_active == &connection;
    if (wasReady) {
      m_active = nullptr;
    }
    if (m_started && (wasReady || connection.outgoing)) {
      m_nextConnect = Clock::now() + kRetryDelay;
    }
    LOG_DEBUG("closing peer connection: %s", reason);

    auto *target = connection.socket->getEventTarget();
    m_events->removeHandlers(target);
    // TCPSocket's failure data uses DontFreeData. Dispose of failures already
    // queued before close(), even though this candidate no longer accepts input.
    m_events->addHandler(EventTypes::DataSocketConnectionFailed, target, [](const Event &event) {
      delete static_cast<IDataSocket::ConnectionFailedInfo *>(event.getData());
    });
    try {
      connection.socket->close();
    } catch (const std::exception &e) {
      LOG_DEBUG("closing peer socket: %s", e.what());
    }
    connection.retirementSerial = ++m_retirementSerial;
    deferCleanup(connection.retirementSerial);

    if (wasReady && notify) {
      const auto callback = m_owner.disconnected;
      if (callback) {
        callback();
      }
    }
  }

  std::size_t pendingCount() const
  {
    return std::count_if(m_connections.begin(), m_connections.end(), [](const auto &connection) {
      return !connection->closing && !connection->helloComplete;
    });
  }

  Connection &adoptConnection(std::unique_ptr<IDataSocket> socket, bool outgoing)
  {
    auto owned = std::make_unique<Connection>();
    owned->socket = std::move(socket);
    owned->outgoing = outgoing;
    auto *connection = owned.get();
    m_connections.push_back(std::move(owned));
    auto *target = connection->socket->getEventTarget();

    const auto tlsEvent = outgoing ? EventTypes::DataSocketSecureConnected : EventTypes::ClientListenerAccepted;
    m_events->addHandler(tlsEvent, target, [this, connection](const Event &) { tlsConnected(*connection); });
    if (outgoing) {
      m_events->addHandler(EventTypes::DataSocketFingerprintRejected, target, [this](const Event &) {
        if (!m_active)
          m_pairingIssue = PairingIssue::Fingerprint;
      });
    }
    m_events->addHandler(EventTypes::DataSocketConnectionFailed, target, [this, connection](const Event &event) {
      std::unique_ptr<IDataSocket::ConnectionFailedInfo> info(
          static_cast<IDataSocket::ConnectionFailedInfo *>(event.getData())
      );
      closeConnection(*connection, info ? info->m_what.c_str() : "connection failed");
    });
    for (const auto type : {
             EventTypes::SocketDisconnected, EventTypes::ClientListenerDisconnectedOnAccept,
             EventTypes::StreamInputShutdown, EventTypes::StreamOutputShutdown, EventTypes::StreamOutputError,
             EventTypes::StreamInputFormatError
         }) {
      m_events->addHandler(type, target, [this, connection](const Event &) {
        closeConnection(*connection, "socket disconnected or stream failed");
      });
    }
    m_events->addHandler(EventTypes::StreamInputReady, target, [this, connection](const Event &) { drain(*connection); });
    // In particular, do not install DataSocketConnected: SecureSocket owns that
    // handler and uses it to begin the TLS handshake.
    drain(*connection);
    return *connection;
  }

  void acceptConnection()
  {
    if (!m_started || !m_listener) {
      return;
    }
    std::unique_ptr<IDataSocket> socket;
    try {
      // SecureListenSocket has already initialized server TLS and secureAccept.
      socket = m_listener->accept();
    } catch (const std::exception &e) {
      LOG_WARN("accepting peer connection: %s", e.what());
      return;
    }
    if (!socket) {
      return;
    }
    const bool reject = m_active != nullptr || pendingCount() >= kMaxPending;
    auto &connection = adoptConnection(std::move(socket), false);
    if (reject) {
      closeConnection(connection, "session active or handshake limit reached");
    }
  }

  void connectOutgoing()
  {
    if (!m_started || m_active || Clock::now() < m_nextConnect || pendingCount() >= kMaxPending) {
      return;
    }
    if (std::any_of(m_connections.begin(), m_connections.end(), [](const auto &connection) {
          return connection->outgoing && !connection->closing;
        })) {
      return;
    }
    m_nextConnect = Clock::now() + kRetryDelay;
    Connection *connection = nullptr;
    try {
      std::unique_ptr<IDataSocket> socket(
          m_factory.create(ARCH->getAddrFamily(m_remoteAddress.getAddress()), SecurityLevel::PeerAuth)
      );
      // TCPSocketFactory has already called initSsl(false).
      connection = &adoptConnection(std::move(socket), true);
      connection->socket->connect(m_remoteAddress);
    } catch (const std::exception &e) {
      if (connection) {
        closeConnection(*connection, e.what());
      } else {
        LOG_WARN("creating peer connection: %s", e.what());
      }
    }
  }

  bool writeFrame(Connection &connection, const Message &message)
  {
    const auto frame = PeerProtocol::encode(message);
    try {
      connection.socket->write(frame.data(), static_cast<uint32_t>(frame.size()));
    } catch (const std::exception &e) {
      closeConnection(connection, e.what());
      return false;
    }
    return !connection.closing;
  }

  void tlsConnected(Connection &connection)
  {
    if (!m_started || connection.closing || connection.tlsReady) {
      return;
    }
    if (Clock::now() - connection.created >= kTimeout) {
      closeConnection(connection, "TLS/HELLO timed out");
      return;
    }
    // These success events are the authentication boundary. isSecureReady()
    // becomes true BEFORE outgoing fingerprint verification and must not be used.
    connection.tlsReady = true;
    if (connection.outgoing &&
        !writeFrame(connection, {MessageType::Hello, localHelloPayload(m_localHello.caps)})) {
      return;
    }
    // StreamInputReady is edge-triggered; it may have arrived before TLS ready.
    drain(connection);
  }

  std::vector<uint8_t> localHelloPayload(uint32_t caps) const
  {
    return PeerProtocol::helloPayload(m_localHello.name, m_localHello.screenW, m_localHello.screenH, caps);
  }

  void drain(Connection &connection)
  {
    if (!m_started || connection.closing || !connection.tlsReady) {
      return;
    }
    std::array<uint8_t, 16384> bytes;
    while (m_started && !connection.closing) {
      uint32_t count;
      try {
        // TCPSocket::read is nonblocking and returns zero when its buffer is empty.
        count = connection.socket->read(bytes.data(), static_cast<uint32_t>(bytes.size()));
      } catch (const std::exception &e) {
        closeConnection(connection, e.what());
        return;
      }
      if (count == 0) {
        return;
      }
      connection.input.insert(connection.input.end(), bytes.begin(), bytes.begin() + count);
      std::size_t consumed = 0;
      try {
        while (connection.input.size() - consumed >= 8) {
          const auto *header = connection.input.data() + consumed;
          const auto bodyLength = readU32(header + 4);
          if (readU32(header) != kProtocolMagic || bodyLength == 0 || bodyLength > 1u + kMaxPayloadSize) {
            throw ProtocolError("invalid peer frame header or length");
          }
          if (!connection.helloComplete && bodyLength > 1u + kHelloFixedBytes + kMaxNameBytes) {
            throw ProtocolError("peer HELLO exceeds its size limit");
          }
          const auto frameLength = 8u + static_cast<std::size_t>(bodyLength);
          if (connection.input.size() - consumed < frameLength) {
            break;
          }
          const auto message = PeerProtocol::decode(header, frameLength);
          consumed += frameLength;
          handleMessage(connection, message);
          if (!m_started || connection.closing) {
            return;
          }
        }
      } catch (const ProtocolError &e) {
        closeConnection(connection, e.what());
        return;
      }
      if (consumed != 0) {
        connection.input.erase(connection.input.begin(), connection.input.begin() + consumed);
      }
      // Drain to zero, rather than waiting for a second edge on buffered input.
    }
  }

  void handleMessage(Connection &connection, const Message &message)
  {
    if (!connection.helloComplete) {
      const auto expected = connection.outgoing ? MessageType::HelloAck : MessageType::Hello;
      if (message.type != expected || Clock::now() - connection.created >= kTimeout) {
        throw ProtocolError("expected timely peer HELLO/HELLO_ACK");
      }
      if (message.payload.size() < kHelloFixedBytes + 1u ||
          message.payload.size() > kHelloFixedBytes + kMaxNameBytes) {
        throw ProtocolError("invalid peer HELLO size");
      }
      const auto nameLength = readU32(message.payload.data() + 1);
      if (nameLength == 0 || nameLength > kMaxNameBytes || message.payload.size() != kHelloFixedBytes + nameLength) {
        throw ProtocolError("invalid peer HELLO name length or trailing bytes");
      }
      const auto hello = PeerProtocol::parseHello(message.payload);
      validateHello(hello);
      if ((hello.caps & kRequiredCaps) != (m_localHello.caps & kRequiredCaps)) {
        throw ProtocolError("peer is missing a required capability");
      }
      if (hello.name == m_localHello.name) {
        if (!m_active)
          m_pairingIssue = PairingIssue::DuplicateName;
        throw ProtocolError("peer names must be distinct");
      }
      const bool canonical = connection.outgoing ? m_localHello.name < hello.name : hello.name < m_localHello.name;
      if (!canonical || (m_active && m_active != &connection)) {
        closeConnection(connection, "noncanonical or duplicate peer connection");
        return;
      }
      const uint32_t negotiatedCaps = m_localHello.caps & hello.caps;
      if (!connection.outgoing &&
          !writeFrame(connection, {MessageType::HelloAck, localHelloPayload(negotiatedCaps)})) {
        return;
      }

      connection.hello = hello;
      connection.helloComplete = true;
      connection.lastPong = Clock::now();
      connection.nextHeartbeat = connection.lastPong + kHeartbeatInterval;
      m_active = &connection;
      m_pairingIssue = PairingIssue::None;
      // Reject every other candidate before input activation, not after a
      // transient connected callback on each half of a simultaneous dial.
      for (const auto &other : m_connections) {
        if (other.get() != &connection) {
          closeConnection(*other, "another canonical session is ready", false);
        }
      }
      LOG_INFO("peer session ready: %s", hello.name.c_str());
      const auto callback = m_owner.connected;
      if (callback) {
        callback(connection.hello);
      }
      return;
    }

    if (isFileTransferMessage(message.type) &&
        (connection.hello.caps & m_localHello.caps & kCapFileTransfer) == 0) {
      throw ProtocolError("peer used file transfer without negotiating the capability");
    }

    switch (message.type) {
    case MessageType::Hello:
    case MessageType::HelloAck:
      throw ProtocolError("unexpected repeated peer HELLO");
    case MessageType::KeepAlive: {
      const auto nonce = PeerProtocol::parseKeepAlive(message.payload).nonce;
      writeFrame(connection, {MessageType::KeepAliveAck, PeerProtocol::keepAlivePayload(nonce)});
      return;
    }
    case MessageType::KeepAliveAck: {
      const auto nonce = PeerProtocol::parseKeepAlive(message.payload).nonce;
      if (connection.awaitingPong && nonce == connection.nonce) {
        connection.awaitingPong = false;
        connection.lastPong = Clock::now();
        connection.latencyMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            connection.lastPong - connection.lastPing).count());
      }
      return;
    }
    case MessageType::Close:
      PeerProtocol::parseClose(message.payload);
      closeConnection(connection, "peer closed the session");
      return;
    default: {
      const auto callback = m_owner.received;
      if (callback) {
        callback(message);
      }
      return;
    }
    }
  }

  void maintain()
  {
    if (!m_started) {
      return;
    }
    const auto now = Clock::now();
    for (const auto &connection : m_connections) {
      if (!connection->closing && !connection->helloComplete && now - connection->created >= kTimeout) {
        closeConnection(*connection, "TLS/HELLO timed out");
      }
    }
    if (m_active) {
      auto &connection = *m_active;
      if (now - connection.lastPong >= kTimeout) {
        closeConnection(connection, "peer heartbeat timed out");
      } else if (now >= connection.nextHeartbeat) {
        if (!connection.awaitingPong) {
          ++connection.nonce;
          connection.awaitingPong = true;
          connection.lastPing = now;
        }
        // Repeat an outstanding nonce so RTTs over one tick remain valid.
        // Unmatched/stale ACKs never extend the liveness deadline.
        connection.nextHeartbeat = now + kHeartbeatInterval;
        writeFrame(connection, {MessageType::KeepAlive, PeerProtocol::keepAlivePayload(connection.nonce)});
      }
    }
    connectOutgoing();
  }

  PeerTransport &m_owner;
  IEventQueue *m_events;
  TCPSocketFactory m_factory;
  QString m_remoteText;
  QString m_listenText;
  PeerProtocol::HelloInfo m_localHello;
  NetworkAddress m_remoteAddress;
  NetworkAddress m_listenAddress;
  std::unique_ptr<IListenSocket> m_listener;
  std::list<std::unique_ptr<Connection>> m_connections;
  std::list<RetiredListener> m_retiredListeners;
  Connection *m_active = nullptr;
  EventQueueTimer *m_tick = nullptr;
  Clock::time_point m_nextConnect;
  uint64_t m_retirementSerial = 0;
  bool m_started = false;
  PairingIssue m_pairingIssue = PairingIssue::None;
};

PeerTransport::PeerTransport(
    IEventQueue *events, SocketMultiplexer *socketMultiplexer, QString remoteAddress, QString listenAddress,
    PeerProtocol::HelloInfo localHello
)
    : m_impl(std::make_unique<Impl>(
          *this, events, socketMultiplexer, std::move(remoteAddress), std::move(listenAddress), std::move(localHello)
      ))
{
}

PeerTransport::~PeerTransport() = default;

void PeerTransport::start()
{
  m_impl->start();
}

void PeerTransport::stop()
{
  m_impl->stop();
}

bool PeerTransport::ready() const
{
  return m_impl->ready();
}

PeerTransport::PairingIssue PeerTransport::pairingIssue() const
{
  return m_impl->pairingIssue();
}

int PeerTransport::latencyMs() const
{
  return m_impl->latencyMs();
}

void PeerTransport::send(const Message &message)
{
  m_impl->send(message);
}

} // namespace deskflow::peer
