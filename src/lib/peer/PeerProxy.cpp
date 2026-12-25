/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerProxy.h"

PeerProxy::PeerProxy(const std::string &name) : BaseClientProxy(name)
{
}

void *PeerProxy::getEventTarget() const
{
  // The local Server treats PeerProxy as a "remote client", so any events
  // that fire on it land here and fall through the no-op overrides.
  return const_cast<PeerProxy *>(this);
}

bool PeerProxy::getClipboard(ClipboardID, IClipboard *) const
{
  return false;
}

void PeerProxy::getShape(int32_t &x, int32_t &y, int32_t &width, int32_t &height) const
{
  // Placeholder shape; PeerCoordinator updates it once the peer's real
  // screen size is known at handshake time. The default (0,0,1,1) keeps
  // edge-crossing math safe (no false positives) until the real values
  // arrive.
  x = 0;
  y = 0;
  width = 1;
  height = 1;
}

void PeerProxy::getCursorPos(int32_t &x, int32_t &y) const
{
  x = 0;
  y = 0;
}

void PeerProxy::enter(int32_t, int32_t, uint32_t, KeyModifierMask, bool)
{
}

bool PeerProxy::leave()
{
  return true;
}

void PeerProxy::setClipboard(ClipboardID, const IClipboard *)
{
}

void PeerProxy::grabClipboard(ClipboardID)
{
}

void PeerProxy::setClipboardDirty(ClipboardID, bool)
{
}

void PeerProxy::keyDown(KeyID, KeyModifierMask, KeyButton, const std::string &)
{
}

void PeerProxy::keyRepeat(KeyID, KeyModifierMask, int32_t, KeyButton, const std::string &)
{
}

void PeerProxy::keyUp(KeyID, KeyModifierMask, KeyButton)
{
}

void PeerProxy::mouseDown(ButtonID)
{
}

void PeerProxy::mouseUp(ButtonID)
{
}

void PeerProxy::mouseMove(int32_t, int32_t)
{
}

void PeerProxy::mouseRelativeMove(int32_t, int32_t)
{
}

void PeerProxy::mouseWheel(int32_t, int32_t)
{
}

void PeerProxy::screensaver(bool)
{
}

void PeerProxy::resetOptions()
{
}

void PeerProxy::setOptions(const OptionsList &)
{
}

void PeerProxy::sendDragInfo(uint32_t, const char *, size_t)
{
}

void PeerProxy::fileChunkSending(uint8_t, char *, size_t)
{
}

void PeerProxy::secureInputNotification(const std::string &) const
{
}
