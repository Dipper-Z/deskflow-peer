/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerCoordinator.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace deskflow::peer {

PeerCoordinator::PeerCoordinator(std::string name, Edge edge, int width, int height)
    : m_name(std::move(name)), m_edge(edge), m_width(width), m_height(height)
{
  if (width < 8 || height < 8 || width > 65535 || height > 65535)
    throw ProtocolError("peer screen dimensions must be between 8 and 65535 pixels");
}

void PeerCoordinator::setState(State state)
{
  if (m_state == state)
    return;
  m_state = state;
  if (stateChanged)
    stateChanged(state);
}

void PeerCoordinator::connect(const PeerProtocol::HelloInfo &peer)
{
  disconnect();
  if (peer.name == m_name || peer.screenW < 8 || peer.screenH < 8)
    throw ProtocolError("invalid peer name or screen dimensions");
  m_lowerName = m_name < peer.name;
  m_remoteWidth = peer.screenW;
  m_remoteHeight = peer.screenH;
  m_nextControl = 0;
  m_lastRemoteControl = 0;
  m_edgeArmed = true;
  setState(State::Local);
}

void PeerCoordinator::disconnect()
{
  reset(false);
  setState(State::Disconnected);
}

int PeerCoordinator::scale(int value, int from, int to) const
{
  return static_cast<int>((static_cast<int64_t>(std::clamp(value, 0, from - 1)) * (to - 1)) / (from - 1));
}

bool PeerCoordinator::atEdge(int x, int y, int margin) const
{
  switch (m_edge) {
  case Edge::Left: return x < margin;
  case Edge::Right: return x >= m_width - margin;
  case Edge::Top: return y < margin;
  case Edge::Bottom: return y >= m_height - margin;
  }
  return false;
}

void PeerCoordinator::localMotion(int x, int y, uint32_t modifiers)
{
  if (m_state != State::Local)
    return;
  m_localX = std::clamp(x, 0, m_width - 1);
  m_localY = std::clamp(y, 0, m_height - 1);
  if (!atEdge(x, y, 6))
    m_edgeArmed = true;
  if (!m_edgeArmed || !atEdge(x, y, 1))
    return;

  m_edgeArmed = false;
  if (!capture || !capture())
    return;

  m_remoteX = scale(m_localX, m_width, m_remoteWidth);
  m_remoteY = scale(m_localY, m_height, m_remoteHeight);
  switch (m_edge) {
  case Edge::Left: m_remoteX = m_remoteWidth - 2; break;
  case Edge::Right: m_remoteX = 1; break;
  case Edge::Top: m_remoteY = m_remoteHeight - 2; break;
  case Edge::Bottom: m_remoteY = 1; break;
  }
  m_control = (++m_nextControl << 1) | (m_lowerName ? 0u : 1u);
  m_pendingSince = std::chrono::steady_clock::now();
  m_pendingInput.clear();
  setState(State::Pending);
  send({MessageType::ScreenEnter,
        PeerProtocol::screenEnterPayload(m_control, m_remoteX, m_remoteY, modifiers)});
}

void PeerCoordinator::relativeMotion(int dx, int dy)
{
  if (m_state != State::Pending && m_state != State::Sending)
    return;
  const auto x = static_cast<int64_t>(m_remoteX) + dx;
  const auto y = static_cast<int64_t>(m_remoteY) + dy;
  const bool returning = (m_edge == Edge::Right && x < 0) ||
                         (m_edge == Edge::Left && x >= m_remoteWidth) ||
                         (m_edge == Edge::Bottom && y < 0) ||
                         (m_edge == Edge::Top && y >= m_remoteHeight);
  if (returning) {
    int localX = scale(m_remoteX, m_remoteWidth, m_width);
    int localY = scale(m_remoteY, m_remoteHeight, m_height);
    switch (m_edge) {
    case Edge::Left: localX = 3; break;
    case Edge::Right: localX = m_width - 4; break;
    case Edge::Top: localY = 3; break;
    case Edge::Bottom: localY = m_height - 4; break;
    }
    reset(true, localX, localY);
    return;
  }
  m_remoteX = static_cast<int>(std::clamp<int64_t>(x, 0, m_remoteWidth - 1));
  m_remoteY = static_cast<int>(std::clamp<int64_t>(y, 0, m_remoteHeight - 1));
  const Message motion{MessageType::MouseMoveAbs, PeerProtocol::mouseMoveAbsPayload(m_remoteX, m_remoteY)};
  if (m_state == State::Pending && !m_pendingInput.empty() &&
      m_pendingInput.back().type == MessageType::MouseMoveAbs)
    m_pendingInput.back() = motion;
  else
    localInput(motion);
}

void PeerCoordinator::localInput(const Message &message)
{
  if (m_state == State::Sending) {
    sendInput(message);
  } else if (m_state == State::Pending) {
    if (m_pendingInput.size() >= 256) {
      reset(true);
      return;
    }
    m_pendingInput.push_back(message);
  }
}

void PeerCoordinator::sendInput(const Message &message)
{
  send({message.type, PeerProtocol::inputPayload(m_control, message.payload)});
}

void PeerCoordinator::reset(bool notify, int x, int y)
{
  const auto previous = m_state;
  const auto control = m_control;
  m_control = 0;
  m_pendingInput.clear();
  if (previous != State::Disconnected)
    setState(State::Local);
  m_edgeArmed = false;
  if (previous == State::Pending || previous == State::Sending) {
    if (release)
      release(x < 0 ? m_localX : x, y < 0 ? m_localY : y);
  } else if (previous == State::Receiving) {
    if (endReceiving)
      endReceiving();
  }
  if (notify && control != 0 && send)
    send({MessageType::ScreenLeave, PeerProtocol::screenLeavePayload(control)});
}

void PeerCoordinator::setEdge(Edge edge)
{
  if (m_edge == edge)
    return;
  takeLocalControl();
  m_edge = edge;
}

void PeerCoordinator::takeLocalControl()
{
  reset(true);
}

void PeerCoordinator::enter(const PeerProtocol::ScreenEnterInfo &info)
{
  if (info.control == 0 || (info.control & 1u) != (m_lowerName ? 1u : 0u) ||
      info.x >= m_width || info.y >= m_height)
    throw ProtocolError("invalid control request");

  if (info.control <= m_lastRemoteControl) {
    send({MessageType::ScreenEnterAck,
          PeerProtocol::screenEnterAckPayload(info.control, m_state == State::Receiving && m_control == info.control)});
    return;
  }
  m_lastRemoteControl = info.control;

  if ((m_state == State::Pending && m_lowerName) || m_state == State::Sending || m_state == State::Receiving) {
    send({MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(info.control, false)});
    return;
  }
  if (m_state == State::Pending)
    reset(true);
  if (m_state != State::Local)
    return;

  if (!beginReceiving || !beginReceiving(info.x, info.y, info.modifiers)) {
    send({MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(info.control, false)});
    return;
  }
  m_control = info.control;
  m_edgeArmed = false;
  setState(State::Receiving);
  send({MessageType::ScreenEnterAck, PeerProtocol::screenEnterAckPayload(info.control, true)});
}

void PeerCoordinator::receive(const Message &message)
{
  if (m_state == State::Disconnected)
    return;
  switch (message.type) {
  case MessageType::ScreenEnter:
    enter(PeerProtocol::parseScreenEnter(message.payload));
    return;
  case MessageType::ScreenEnterAck: {
    const auto ack = PeerProtocol::parseScreenEnterAck(message.payload);
    if (m_state != State::Pending || ack.control != m_control)
      return;
    if (!ack.accepted) {
      reset(false);
      return;
    }
    setState(State::Sending);
    auto pending = std::move(m_pendingInput);
    m_pendingInput.clear();
    for (const auto &input : pending)
      sendInput(input);
    return;
  }
  case MessageType::ScreenLeave:
    if (PeerProtocol::parseScreenLeave(message.payload) == m_control && m_control != 0)
      reset(false);
    return;
  case MessageType::MouseMoveAbs:
  case MessageType::MouseMoveRel:
  case MessageType::MouseButton:
  case MessageType::MouseWheel:
  case MessageType::KeyDown:
  case MessageType::KeyUp:
  case MessageType::KeyRepeat: {
    const auto input = PeerProtocol::parseInput(message.payload);
    if (m_state == State::Receiving && input.control == m_control && inject)
      inject({message.type, input.payload});
    return;
  }
  default:
    throw ProtocolError("unexpected peer application message");
  }
}

void PeerCoordinator::tick()
{
  if (m_state == State::Pending && std::chrono::steady_clock::now() - m_pendingSince > std::chrono::seconds(2))
    reset(true);
}

} // namespace deskflow::peer
