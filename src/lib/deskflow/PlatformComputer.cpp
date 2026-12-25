/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2004 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/PlatformComputer.h"
#include "base/DirectionTypes.h"
#include "deskflow/App.h"

PlatformComputer::PlatformComputer(IEventQueue *events) : IPlatformComputer(events), m_peerEvents(events)
{
  // do nothing
}

void PlatformComputer::updateKeyMap()
{
  if (m_peerMode) {
    notifyPeerInput(EventTypes::PeerInputReset);
  }
  getKeyState()->updateKeyMap();
  if (m_peerKeyState) {
    m_peerKeyState->updateKeyMap();
    m_peerKeyState->updateKeyState();
  }
}

void PlatformComputer::updateKeyState()
{
  // Never import remotely held keys into the physical capture state. The
  // receive teardown releases its private state before resynchronizing.
  if (m_peerReceiving) {
    return;
  }
  getKeyState()->updateKeyState();
  updateButtons();
}

void PlatformComputer::setHalfDuplexMask(KeyModifierMask mask)
{
  getKeyState()->setHalfDuplexMask(mask);
  if (m_peerKeyState) {
    m_peerKeyState->setHalfDuplexMask(mask);
  }
}

void PlatformComputer::fakeKeyDown(KeyID id, KeyModifierMask mask, KeyButton button, const std::string &lang)
{
  getInjectionKeyState()->fakeKeyDown(id, mask, button, lang);
}

bool PlatformComputer::fakeKeyRepeat(
    KeyID id, KeyModifierMask mask, int32_t count, KeyButton button, const std::string &lang
)
{
  return getInjectionKeyState()->fakeKeyRepeat(id, mask, count, button, lang);
}

bool PlatformComputer::fakeKeyUp(KeyButton button)
{
  return getInjectionKeyState()->fakeKeyUp(button);
}

void PlatformComputer::fakeAllKeysUp()
{
  getInjectionKeyState()->fakeAllKeysUp();
}

bool PlatformComputer::fakeCtrlAltDel()
{
  return getInjectionKeyState()->fakeCtrlAltDel();
}

bool PlatformComputer::isKeyDown(KeyButton button) const
{
  return getKeyState()->isKeyDown(button);
}

KeyModifierMask PlatformComputer::getActiveModifiers() const
{
  return getKeyState()->getActiveModifiers();
}

KeyModifierMask PlatformComputer::pollActiveModifiers() const
{
  return getKeyState()->pollActiveModifiers();
}

int32_t PlatformComputer::pollActiveGroup() const
{
  return getKeyState()->pollActiveGroup();
}

void PlatformComputer::pollPressedKeys(KeyButtonSet &pressedKeys) const
{
  getKeyState()->pollPressedKeys(pressedKeys);
}

void PlatformComputer::clearStaleModifiers()
{
  getKeyState()->clearStaleModifiers();
}

bool PlatformComputer::setPeerMode(bool enabled)
{
  if (enabled) {
    if (!isPrimary() || !m_peerKeyState) {
      return false;
    }
    m_peerMode = true;
  } else {
    setPeerReceiving(false);
    m_peerKeyState.reset();
    m_peerMode = false;
  }
  return true;
}

void PlatformComputer::setPeerReceiving(bool receiving, KeyModifierMask initialMask)
{
  if (!m_peerMode) {
    return;
  }
  if (receiving) {
    if (m_peerReceiving) {
      return;
    }
    // No synthetic keys are down here. Snapshot once, before accepting input;
    // subsequent capture updates must not reset this separate remote ledger.
    getKeyState()->updateKeyState();
    updateButtons();
    m_peerKeyState->updateKeyState();
    m_peerReceiving = true;
    m_peerKeyState->fakeKeyDown(kKeySetModifiers, initialMask, 0, {});
  } else {
    const bool wasReceiving = m_peerReceiving;
    // Keep the receiving gate up through native delivery of all releases.
    releasePeerInput();
    peerInputBarrier();
    m_peerReceiving = false;
    if (wasReceiving) {
      getKeyState()->updateKeyState();
      updateButtons();
    }
  }
}

bool PlatformComputer::isPeerReceiving() const
{
  return m_peerReceiving;
}

void PlatformComputer::releasePeerInput()
{
  if (!m_peerMode) {
    return;
  }
  m_peerKeyState->fakeAllKeysUp();
  const auto buttons = std::move(m_peerButtons);
  m_peerButtons.clear();
  for (const auto button : buttons) {
    fakeMouseButton(button, false);
  }
}

void PlatformComputer::rememberPeerButton(ButtonID button, bool pressed)
{
  if (!m_peerMode) {
    return;
  }
  if (pressed) {
    m_peerButtons.insert(button);
  } else {
    m_peerButtons.erase(button);
  }
}

void PlatformComputer::notifyPeerInput(EventTypes type)
{
  if (!m_peerMode || m_peerNotifying) {
    return;
  }
  m_peerNotifying = true;
  // This must not be queued: the application's receiver ledger must be torn
  // down before the native handler observes the physical key/button.
  m_peerEvents->addEvent(Event(type, getEventTarget(), nullptr, Event::EventFlags::DeliverImmediately));
  // Also release if there was no application handler (e.g. during shutdown).
  setPeerReceiving(false);
  m_peerNotifying = false;
}

void PlatformComputer::peerInputBarrier()
{
}

IKeyState *PlatformComputer::getInjectionKeyState() const
{
  return m_peerMode ? m_peerKeyState.get() : getKeyState();
}

std::string PlatformComputer::sidesMaskToString(uint32_t sides)
{
  using enum DirectionMask;
  std::string sidesText;
  if ((sides & static_cast<int>(LeftMask)) != 0) {
    sidesText += "L";
  }
  if ((sides & static_cast<int>(RightMask)) != 0) {
    sidesText += "R";
  }
  if ((sides & static_cast<int>(TopMask)) != 0) {
    sidesText += "T";
  }
  if ((sides & static_cast<int>(BottomMask)) != 0) {
    sidesText += "B";
  }
  return sidesText;
}
