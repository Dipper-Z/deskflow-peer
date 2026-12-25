/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "peer/PeerProtocol.h"

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace deskflow::peer {

//! Coordinates one pair of screens without sharing platform input ownership.
class PeerCoordinator
{
public:
  enum class State { Disconnected, Local, Pending, Sending, Receiving };
  enum class Edge { Left, Right, Top, Bottom };

  PeerCoordinator(std::string name, Edge edge, int width, int height);
  void connect(const PeerProtocol::HelloInfo &peer);
  void disconnect();
  void receive(const Message &message);
  void localMotion(int x, int y, uint32_t modifiers);
  void relativeMotion(int dx, int dy);
  void localInput(const Message &message);
  void setEdge(Edge edge);
  void takeLocalControl();
  void tick();

  State state() const { return m_state; }
  uint32_t control() const { return m_control; }

  std::function<void(const Message &)> send;
  std::function<bool()> capture;
  std::function<void(int, int)> release;
  std::function<bool(int, int, uint32_t)> beginReceiving;
  std::function<void()> endReceiving;
  std::function<void(const Message &)> inject;
  std::function<void(State)> stateChanged;

private:
  void setState(State state);
  void reset(bool notify, int x = -1, int y = -1);
  void enter(const PeerProtocol::ScreenEnterInfo &info);
  void sendInput(const Message &message);
  bool atEdge(int x, int y, int margin) const;
  int scale(int value, int from, int to) const;

  std::string m_name;
  Edge m_edge;
  int m_width;
  int m_height;
  int m_remoteWidth = 0;
  int m_remoteHeight = 0;
  int m_remoteX = 0;
  int m_remoteY = 0;
  int m_localX = 0;
  int m_localY = 0;
  bool m_lowerName = false;
  bool m_edgeArmed = true;
  uint32_t m_control = 0;
  uint32_t m_nextControl = 0;
  uint32_t m_lastRemoteControl = 0;
  State m_state = State::Disconnected;
  std::vector<Message> m_pendingInput;
  std::chrono::steady_clock::time_point m_pendingSince;
};

} // namespace deskflow::peer
