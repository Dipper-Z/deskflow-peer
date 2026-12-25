/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/KeyTypes.h"
#include "deskflow/MouseTypes.h"

#include <string>

class IPlatformComputer;

namespace deskflow {
class Computer;
}

namespace deskflow::peer {

// Non-owning peer input adapter. The one Computer remains primary throughout
// its lifetime. Construct before enable(), destroy before the Computer, and
// keep the receiver entered (only a sender leaves/grabs).
// Capture uses the existing primary/key-state events on Computer's target.
// PeerLocalInput and PeerInputReset are immediate, payloadless notifications;
// their handlers must finish cancelling the receive session before returning.
class PeerInput
{
public:
  explicit PeerInput(Computer &computer);
  ~PeerInput();
  PeerInput(const PeerInput &) = delete;
  PeerInput &operator=(const PeerInput &) = delete;

  void beginReceiving(KeyModifierMask initialMask);
  void endReceiving();
  void setReceiving(bool receiving, KeyModifierMask initialMask = 0);
  bool isReceiving() const;
  void releaseAll();

  void injectMouseMove(int32_t x, int32_t y);
  void injectMouseButton(ButtonID button, bool pressed);
  void injectMouseWheel(int32_t xDelta, int32_t yDelta);
  void injectKeyDown(KeyID key, KeyModifierMask mask, KeyButton button, const std::string &language);
  void injectKeyRepeat(KeyID key, KeyModifierMask mask, int32_t count, KeyButton button, const std::string &language);
  void injectKeyUp(KeyButton button, KeyModifierMask mask);

private:
  Computer &m_computer;
  IPlatformComputer &m_platform;
};

} // namespace deskflow::peer
