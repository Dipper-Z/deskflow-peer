/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "peer/PeerInput.h"

#include "deskflow/Computer.h"
#include "deskflow/IPlatformComputer.h"

#include <stdexcept>

namespace deskflow::peer {

PeerInput::PeerInput(Computer &computer) : m_computer(computer), m_platform(*computer.getPlatformComputer())
{
  if (!m_platform.isPrimary() || !m_platform.setPeerMode(true)) {
    throw std::runtime_error("peer input requires a supported, permanently primary platform computer");
  }
}

PeerInput::~PeerInput()
{
  endReceiving();
  m_platform.setPeerMode(false);
}

void PeerInput::beginReceiving(KeyModifierMask initialMask)
{
  if (!m_computer.isOnComputer()) {
    throw std::logic_error("a peer receiver must remain entered and ungrabbed");
  }
  m_platform.setPeerReceiving(true, initialMask);
}

void PeerInput::endReceiving()
{
  m_platform.setPeerReceiving(false);
}

void PeerInput::setReceiving(bool receiving, KeyModifierMask initialMask)
{
  if (receiving) {
    beginReceiving(initialMask);
  } else {
    endReceiving();
  }
}

bool PeerInput::isReceiving() const
{
  return m_platform.isPeerReceiving();
}

void PeerInput::releaseAll()
{
  m_platform.releasePeerInput();
}

void PeerInput::injectMouseMove(int32_t x, int32_t y)
{
  if (isReceiving()) {
    m_platform.fakeMouseMove(x, y);
  }
}

void PeerInput::injectMouseButton(ButtonID button, bool pressed)
{
  if (isReceiving()) {
    m_platform.fakeMouseButton(button, pressed);
  }
}

void PeerInput::injectMouseWheel(int32_t xDelta, int32_t yDelta)
{
  if (isReceiving()) {
    m_platform.fakeMouseWheel({xDelta, yDelta});
  }
}

void PeerInput::injectKeyDown(KeyID key, KeyModifierMask mask, KeyButton button, const std::string &language)
{
  if (isReceiving()) {
    // Retain Deskflow's platform-specific Ctrl+Alt+Del handling as well as its
    // semantic key mapper. Other injection goes straight to the platform: the
    // Computer's secondary-only repeat/motion entry points are not appropriate.
    m_computer.keyDown(key, mask, button, language);
  }
}

void PeerInput::injectKeyRepeat(
    KeyID key, KeyModifierMask mask, int32_t count, KeyButton button, const std::string &language
)
{
#ifdef _WIN32
  if (isReceiving() && count > 0)
    m_platform.fakeKeyRepeat(key, mask, count, button, language);
#else
  // X11 repeats held XTEST keys locally. Do not change the global server
  // repeat setting: a crash must not leave the user's keyboard reconfigured.
  (void)key;
  (void)mask;
  (void)count;
  (void)button;
  (void)language;
#endif
}

void PeerInput::injectKeyUp(KeyButton button, KeyModifierMask mask)
{
  if (isReceiving()) {
    // KeyState uses nine-bit remote button slots. Its release implementation
    // indexes the slot again without masking, unlike down/repeat.
    m_platform.fakeKeyUp(button & (IKeyState::s_numButtons - 1));
    // A handoff's initial modifiers use the reserved server button zero, so
    // their eventual physical key-up has no matching server slot. Reconcile
    // after releasing the ordinary key so modifier bookkeeping stays balanced.
    m_platform.fakeKeyDown(kKeySetModifiers, mask, 0, {});
  }
}

} // namespace deskflow::peer
